#include "KeyLock.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>

namespace dj::audio::detail
{
namespace
{
// Two grains advance at the native pitch. Every 20 ms, anchor the next grain
// to the transport at the centre of its window, never to the previous match.
constexpr double kHopSeconds = 0.020;
constexpr double kMaxSampleRate = 768000.0;
constexpr double kSearchSeconds = 0.004;
constexpr int kMaxRadius = 192;
constexpr int kProbes = 16;

struct Source
{
    const Track &track;
    double begin, end;
    bool loop, reverse;

    // Mirror reads and alignment probes in the same half-open source interval.
    auto physical(std::size_t index) const noexcept -> std::size_t
    {
        return reverse ? static_cast<std::size_t>(begin + end - 1.) - index : index;
    }

    auto grainStart(double position, double speed, double span) const noexcept -> double
    {
        const auto target = position + (speed - 1.0) * span;
        if (loop)
            return constrain(target);

        // The last grain must meet the transport at EOF instead of holding the
        // final sample for a partial window when slowing down.
        const auto remaining = (end - position) / speed;
        if (remaining <= 2.0 * span)
            return constrain(end - remaining);
        return constrain(std::min(target, end - 2.0 * span));
    }

    auto constrain(double frame) const noexcept -> double
    {
        if (!loop)
            return std::clamp(frame, 0.0, end - 1.0);
        if (frame >= begin && frame < end)
            return frame;
        const auto length = end - begin;
        const auto wrapped = frame - std::floor((frame - begin) / length) * length;
        return wrapped < begin || wrapped >= end ? begin : wrapped;
    }

    auto read(double frame) const noexcept -> Stereo
    {
        // Zero-pad a shifted grain instead of repeating a boundary transient.
        if (!loop && (frame < begin || frame >= end))
            return {};
        const auto position = constrain(frame);
        const auto index = static_cast<std::size_t>(position);
        auto next = index + 1;
        if (next >= static_cast<std::size_t>(end))
            next = loop ? static_cast<std::size_t>(begin) : index;
        const auto sample = [this](std::size_t i)
        {
            const auto frameIndex = physical(i);
            return Stereo{safeSample(track.left[frameIndex]), safeSample(track.right[frameIndex])};
        };
        return blend(sample(index), sample(next),
                     static_cast<float>(position - static_cast<double>(index)));
    }
};

struct Grain
{
    double position, span, speed, ratio;
};

// A guard on either side of both grains keeps a short burst inside the
// detection window throughout the overlap. Reject sustained or periodic peaks.
auto attack(const Source &source, Grain grain) noexcept -> std::optional<double>
{
    constexpr double kMaxFrames = 8192.;
    constexpr double kCrestSquared = 25.; // 5 times the local stereo RMS.
    const auto guard = 1.5 * grain.span;
    const auto begin = std::max(source.begin, std::floor(grain.position - guard));
    const auto end =
        std::min(source.end, std::ceil(grain.position + 2. * grain.speed * grain.span + guard));
    if (end - begin > kMaxFrames || end - begin < 64.)
        return {};
    const auto start = static_cast<std::size_t>(begin);
    const auto count = static_cast<std::size_t>(end - begin);
    std::array<float, 8> peaks{};
    double sum{};
    float peak{};
    std::size_t pivot{};
    for (std::size_t bin = 0; bin < peaks.size(); ++bin)
    {
        const auto limit = start + (bin + 1) * count / peaks.size();
        for (auto i = start + bin * count / peaks.size(); i < limit; ++i)
        {
            const auto frame = source.physical(i);
            const auto l = source.track.left[frame], r = source.track.right[frame];
            const auto energy = l * l + r * r;
            sum += energy;
            peaks[bin] = std::max(peaks[bin], energy);
            if (energy > peak)
            {
                peak = energy;
                pivot = i;
            }
        }
    }
    if (!(peak * (end - begin) > sum * kCrestSquared) ||
        std::ranges::count_if(peaks, [peak](float e) { return e >= .25F * peak; }) > 3)
        return {};
    return static_cast<double>(pivot);
}

// Both grains must place the landmark on the same output sample. Near an
// endpoint, pin that endpoint instead so the attack cannot truncate the track.
auto attackStart(const Source &source, Grain grain) noexcept -> std::optional<double>
{
    if (grain.speed < .4 || grain.ratio < 1. / kMaxSampleRate)
        return {};
    const auto landmark = attack(source, grain);
    if (!landmark)
        return {};
    auto pivot = *landmark;
    const auto last = source.end - 1.;
    if (pivot <= grain.span)
        pivot = 0.;
    else if (pivot >= last - grain.span)
        pivot = last;
    // EOF has to land on the last available output sample, never one past it.
    const auto rounding = pivot == last ? 0. : .5;
    constexpr double kSampleRoundoff = 1.e-7;
    const auto step = grain.speed * grain.ratio;
    const auto frames = std::floor((pivot - grain.position) / step + rounding + kSampleRoundoff);
    return pivot - frames * grain.ratio;
}

// One shared offset preserves the stereo image, including anti-phase channels.
// Stagger sparse probes to avoid repeatedly comparing the same phase.
// At most 385 candidates x 16 pairs per hop. Skip search across a boundary.
auto align(const Source &source, double outgoing, double target, double span) noexcept -> double
{
    const auto radius = std::min(static_cast<double>(kMaxRadius),
                                 std::floor(source.track.sampleRateHz * kSearchSeconds));
    const auto step = std::max(1, static_cast<int>(span / (2 * kProbes)));
    const auto offset = std::floor(span * 0.25);
    const auto extent = offset + step * kProbes;
    if (outgoing < source.begin || outgoing + extent >= source.end ||
        target - radius < source.begin ||
        target + radius + std::max(extent, 2.0 * span) >= source.end || radius < 1)
        return target;

    const auto first = static_cast<std::size_t>(std::floor(outgoing) + offset);
    const auto nominal = std::round(target - outgoing);
    std::array<std::size_t, kProbes> probes{};
    for (int i = 0; i < kProbes; ++i)
        probes[static_cast<std::size_t>(i)] = static_cast<std::size_t>(i * step + (i * i % step));
    double best = target;
    double bestError = std::numeric_limits<double>::infinity();
    for (int delta = -static_cast<int>(radius); delta <= static_cast<int>(radius); ++delta)
    {
        const auto candidate = outgoing + nominal + delta;
        if (candidate < source.begin || candidate + extent >= source.end)
            continue;
        const auto second = static_cast<std::size_t>(std::floor(candidate) + offset);
        auto error = 0.0;
        for (const auto i : probes)
        {
            const auto a = source.physical(first + i);
            const auto b = source.physical(second + i);
            const auto left = source.track.left[a] - source.track.left[b];
            const auto right = source.track.right[a] - source.track.right[b];
            error += static_cast<double>(left * left + right * right);
        }
        if (error < bestError ||
            (error == bestError && std::abs(candidate - target) < std::abs(best - target)))
        {
            best = candidate;
            bestError = error;
        }
    }
    return best;
}
} // namespace

void KeyLock::reset() noexcept { *this = {}; }

auto KeyLock::next(const Track &track, double position, double ratio, double speed,
                   double loopStart, double loopEnd, bool reverse) noexcept -> Stereo
{
    const auto length = static_cast<double>(std::min(track.left.size(), track.right.size()));
    const auto validClock = ratio > 0 && ratio <= kMaxSampleRate && speed > 0 && speed <= 2;
    const auto validTrack = position >= 0 && position < length && track.sampleRateHz >= 1 &&
                            track.sampleRateHz <= kMaxSampleRate;
    if (!validClock || !validTrack)
    {
        reset();
        return {};
    }

    // During pre-roll a faster incoming grain may lead the cursor. Keep the
    // loop end exclusive even before the transport enters the loop.
    const bool bounded = loopStart >= 0 && loopEnd <= length && loopEnd > loopStart &&
                         std::floor(loopStart) == loopStart && std::floor(loopEnd) == loopEnd;
    const bool loop = bounded && position >= loopStart;
    const Source source{track, loop ? loopStart : 0.0, bounded ? loopEnd : length, loop, reverse};
    if (reverse)
        position = source.constrain(source.begin + source.end - 1. - position);
    if (speed == 1.0 && (hop == 0 || (phase == hop && unityIncoming)))
    {
        reset();
        return source.read(position);
    }

    if (phase == hop)
    {
        outgoing = hop == 0 ? position : (loop ? source.constrain(incoming) : incoming);
        phase = 0;
        const auto desired = std::min(track.sampleRateHz * kHopSeconds, length * 0.25);
        hop = static_cast<int>(
            std::clamp(std::round(desired / ratio), 1.0, kMaxSampleRate * kHopSeconds));
        const auto span = hop * ratio;
        const auto target = source.grainStart(position, speed, span);
        unityIncoming = speed == 1.0;
        // A loop may contain intentional repetitions. Preserve its original grain search.
        const auto start = !bounded && !unityIncoming
                               ? attackStart(source, {position, span, speed, ratio})
                               : std::nullopt;
        if (start)
            incoming = *start;
        else
            incoming = unityIncoming ? position : align(source, outgoing, target, span);
    }

    const auto x = static_cast<float>(phase) / static_cast<float>(hop);
    const auto result =
        blend(source.read(outgoing), source.read(incoming), x * x * (3.0F - 2.0F * x));
    outgoing += ratio;
    incoming += ratio;
    ++phase;
    return result;
}
} // namespace dj::audio::detail
