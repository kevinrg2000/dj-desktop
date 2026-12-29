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
// Half a cycle at 30 Hz, with room for rounding at either take rate.
constexpr double kTakeSearchSeconds = .017;
constexpr int kMaxTakeRadius = 816;
constexpr int kProbes = 16;

} // namespace

struct KeySource
{
    const Track &track;
    double begin, end;
    bool loop, reverse, preRoll;
    const KeyRegion *region;

    // Mirror reads and alignment probes in the same half-open source interval.
    auto physical(std::size_t index) const noexcept -> std::size_t
    {
        const auto i = reverse ? static_cast<std::size_t>(begin + end - 1.) - index : index;
        return region ? region->physical(i) : i;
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

namespace
{
struct Grain
{
    double position, span, speed, ratio;
};

struct Peak
{
    float energy{}, previousMax{};
    std::size_t frame{};
};

// When an entire short cycle fits in the scan, center a burst on its shorter
// arc. A boundary cutting through the burst must not split it into two events.
auto burstCentre(const std::array<Peak, 8> &bins, Peak peak, double width) noexcept -> double
{
    double lo{}, hi{};
    for (const auto &bin : bins)
    {
        if (bin.energy < .25F * peak.energy)
            continue;
        const auto offset =
            std::remainder(static_cast<double>(bin.frame) - static_cast<double>(peak.frame), width);
        lo = std::min(lo, offset);
        hi = std::max(hi, offset);
    }
    return hi - lo < width * .25 ? 0. : std::floor(.5 * (lo + hi) + .5);
}

struct Landmark
{
    double position{}, start{};
    bool quietLead{};
};

// A guard on either side of both grains keeps a short burst inside the
// detection window throughout the overlap. Reject sustained or periodic peaks.
auto attack(const KeySource &source, Grain grain) noexcept -> std::optional<Landmark>
{
    constexpr double kMaxFrames = 8192.;
    constexpr double kCrestSquared = 25.; // 5 times the local stereo RMS.
    const auto guard = 1.5 * grain.span;
    const auto width = source.end - source.begin;
    const auto radius =
        source.loop ? std::max(2.5 * (grain.span + grain.ratio), grain.speed * grain.span + guard)
                    : grain.speed * grain.span + guard;
    const auto middle = grain.position + grain.speed * grain.span;
    const auto begin = source.loop ? std::floor(middle - std::min(width * .5, radius))
                                   : std::max(source.begin, std::floor(grain.position - guard));
    const auto end = source.loop ? begin + std::min(width, std::ceil(2. * radius))
                                 : std::min(source.end, std::ceil(middle + radius));
    if (end - begin > kMaxFrames || end - begin < 64.)
        return {};
    const auto start = static_cast<std::size_t>(source.constrain(begin));
    const auto count = static_cast<std::size_t>(end - begin);
    std::array<Peak, 8> bins{};
    double sum{};
    for (std::size_t bin = 0; bin < bins.size(); ++bin)
    {
        const auto limit = start + (bin + 1) * count / bins.size();
        for (auto i = start + bin * count / bins.size(); i < limit; ++i)
        {
            const auto index =
                i < static_cast<std::size_t>(source.end) ? i : i - static_cast<std::size_t>(width);
            const auto frame = source.physical(index);
            const auto l = source.track.left[frame], r = source.track.right[frame];
            const auto energy = l * l + r * r;
            if (energy > bins[bin].energy)
                bins[bin] = {energy, bins[bin].energy, i};
            sum += energy;
        }
    }
    const auto peak = std::ranges::max(bins, {}, &Peak::energy);
    if (!(peak.energy * (end - begin) > sum * kCrestSquared) ||
        std::ranges::count_if(bins, [peak](Peak p) { return p.energy >= .25F * peak.energy; }) > 3)
        return {};
    auto offset = static_cast<double>(peak.frame - start);
    if (source.loop && width == end - begin)
    {
        offset += burstCentre(bins, peak, width);
        offset -= std::floor(offset / width) * width;
    }
    // The previous maximum in the winning bin and the peaks in earlier
    // bins cover every preceding sample. Protect precursors down to -40 dB.
    const auto limit = 1.e-4F * peak.energy;
    const bool quiet =
        peak.previousMax < limit &&
        std::ranges::none_of(
            bins, [=](Peak bin) { return bin.frame < peak.frame && bin.energy >= limit; });
    return Landmark{begin + offset, 0., quiet};
}

auto attackStart(const KeySource &source, Grain grain) noexcept -> std::optional<Landmark>
{
    if (grain.speed < .4 || grain.ratio < 1. / kMaxSampleRate)
        return {};
    const auto landmark = attack(source, grain);
    if (!landmark)
        return {};
    auto pivot = landmark->position;
    const auto last = source.end - 1.;
    if (!source.loop && pivot <= grain.span)
        pivot = 0.;
    else if (!source.loop && pivot >= last - grain.span)
        pivot = last;
    const auto rounding = !source.loop && pivot == last ? 0. : .5;
    constexpr double kSampleRoundoff = 1.e-7;
    const auto step = grain.speed * grain.ratio;
    const auto frames = std::floor((pivot - grain.position) / step + rounding + kSampleRoundoff);
    return Landmark{pivot, pivot - frames * grain.ratio, landmark->quietLead};
}

// One shared offset preserves the stereo image, including anti-phase channels.
// Stagger sparse probes to avoid repeatedly comparing the same phase.
// At most 385 candidates per live hop or 1633 offline, each with 16 pairs.
auto align(const KeySource &source, double outgoing, double target, double span,
           bool offline) noexcept -> double
{
    const auto radius = std::min(
        static_cast<double>(offline ? kMaxTakeRadius : kMaxRadius),
        std::floor(source.track.sampleRateHz * (offline ? kTakeSearchSeconds : kSearchSeconds)));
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

auto KeyLock::forOfflineTake() noexcept -> KeyLock
{
    KeyLock lock;
    lock.offlineTake = true;
    return lock;
}

void KeyLock::reset() noexcept
{
    const bool offline = offlineTake;
    *this = {};
    offlineTake = offline;
}

void KeyLock::beginGrain(const KeySource &source, double position, double ratio,
                         double speed) noexcept
{
    const bool first = hop == 0;
    outgoing = first ? position : (source.loop ? source.constrain(incoming) : incoming);
    // Align only the first offline reader. Attack prediction needs the exact cursor.
    if (first && offlineTake)
        outgoing = std::round(outgoing);
    phase = 0;
    const auto desired = std::min(
        source.track.sampleRateHz * kHopSeconds,
        static_cast<double>(std::min(source.track.left.size(), source.track.right.size())) * 0.25);
    hop = static_cast<int>(
        std::clamp(std::round(desired / ratio), 1.0, kMaxSampleRate * kHopSeconds));
    const auto width = source.end - source.begin;
    // Use at least five overlaps per short cycle only for confident attacks.
    const auto narrow = source.loop && width >= 64. && width < 5. * hop * ratio;
    const auto attackHop = narrow ? std::max(1, static_cast<int>(width / (5. * ratio))) : hop;
    const auto attackSpan = attackHop * ratio;
    const auto candidate = !source.preRoll && (speed != 1. || lastPeak >= 0.)
                               ? attackStart(source, {position, attackSpan, speed, ratio})
                               : std::nullopt;
    // A speed ramp may change the predicted arrival time between hops.
    // Keep the outgoing alignment only for the same occurrence, not the next turn.
    const bool same = candidate && lastPeak == source.constrain(candidate->position) &&
                      std::abs(candidate->position - candidate->start - untilPeak) < attackSpan;
    coherent = same && !source.loop && lastPeak > 0. && lastPeak < source.end - 1.;
    if (!same)
        forecast = speed;
    const bool leavingUnity = first && unityIncoming;
    unityIncoming = speed == 1. && !same;
    if (candidate && !unityIncoming)
    {
        hop = attackHop;
        quietLead = candidate->quietLead;
        incoming = same ? outgoing : candidate->start;
        lastPeak = source.constrain(candidate->position);
        untilPeak = (same ? untilPeak : candidate->position - candidate->start) - attackSpan;
        // Leaving the unity bypass, finish the first blend in 2 ms to free
        // the other reader during the ramp. Start only with a 10 ms lead.
        if (leavingUnity && !source.loop && lastPeak < source.end - 1. &&
            lastPeak - std::max(outgoing, incoming) > .5 * attackSpan)
        {
            blendFrames = blendRemaining = std::max(1, hop / 10);
            coherent = true;
        }
        if (first && source.loop)
            outgoing = incoming;
    }
    else
    {
        lastPeak = -1.;
        const auto span = hop * ratio;
        const auto target = source.grainStart(position, speed, span);
        incoming = unityIncoming ? position : align(source, outgoing, target, span, offlineTake);
    }
}

// While both readers already coincide, use the spare reader to crossfade
// to a revised arrival prediction. Finish before either can reach the attack.
void KeyLock::retime(double position, double speed, double ratio) noexcept
{
    if (speed == forecast || speed < .4 || ratio < 1. / kMaxSampleRate || blendRemaining)
        return;
    // Allow a 1 ms handover, then protect 8 ms of native playback
    // for a possible precursor. A quiet lead-in needs only 4 ms.
    const auto duration = std::max(1, hop / 20);
    if (phase + duration > hop)
        return;
    const auto predicted = (lastPeak - position) / (speed * ratio);
    const auto prior = (lastPeak - incoming) / ratio;
    if (std::min(prior, predicted) <= duration + (quietLead ? .2 : .4) * hop)
        return;
    const auto step = (std::round(prior) - std::round(predicted)) * ratio;
    if (step == 0.)
        return;
    forecast = speed;
    untilPeak -= step;
    incoming += step;
    blendFrames = blendRemaining = duration;
}

auto KeyLock::next(const Track &track, double position, double ratio, double speed,
                   double loopStart, double loopEnd, bool reverse, const KeyRegion *region) noexcept
    -> Stereo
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
    if (region && (!bounded || loopStart != 0. || region->anchor < region->begin ||
                   region->anchor >= region->end || region->end > track.left.size() ||
                   region->end > track.right.size() ||
                   loopEnd > static_cast<double>(region->end - region->begin)))
    {
        reset();
        return {};
    }
    const bool loop = bounded && position >= loopStart;
    const KeySource source{
        track, loop ? loopStart : 0.0, bounded ? loopEnd : length, loop, reverse, bounded && !loop,
        region};
    if (reverse)
        position = source.constrain(source.begin + source.end - 1. - position);
    if (speed == 1.0 && (hop == 0 || (phase == hop && unityIncoming)))
    {
        reset();
        unityIncoming = true;
        return source.read(position);
    }

    if (phase == hop)
        beginGrain(source, position, ratio, speed);

    if (coherent)
        retime(position, speed, ratio);
    const auto x = blendRemaining > 0
                       ? 1.F - static_cast<float>(blendRemaining) / static_cast<float>(blendFrames)
                       : static_cast<float>(phase) / static_cast<float>(hop);
    const auto result =
        blend(source.read(outgoing), source.read(incoming), x * x * (3.0F - 2.0F * x));
    if (blendRemaining && --blendRemaining == 0)
        outgoing = incoming;
    outgoing += ratio;
    incoming += ratio;
    ++phase;
    return result;
}
} // namespace dj::audio::detail
