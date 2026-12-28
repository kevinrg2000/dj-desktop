#include "features/waveform/TrackPreparation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace dj::wave
{
namespace
{
constexpr std::size_t kBar = 4, kSections = 3;
using Scores = std::array<double, kBar>;

struct Energy
{
    double low{}, mid{}, high{}, attackLow{};
};

struct Split
{
    double bass{}, body{};

    void observe(double sample, double lowStep, double midStep, Energy &energy)
    {
        bass += lowStep * (sample - bass);
        body += midStep * (sample - body);
        const double mid = body - bass, high = sample - body;
        energy.low += bass * bass;
        energy.mid += mid * mid;
        energy.high += high * high;
    }
};

struct Bands
{
    Split left{}, right{};
    double lowStep{}, midStep{};

    explicit Bands(double rate)
        : lowStep(1. - std::exp(-2. * std::numbers::pi * 130. / rate)),
          midStep(1. - std::exp(-2. * std::numbers::pi * 1400. / rate))
    {
    }

    // Keep filter state across beat boundaries. Sum channel energies to retain
    // stereo differences even when the channels cancel in a mono downmix.
    auto measure(std::span<const float> l, std::span<const float> r) -> Energy
    {
        Energy energy;
        for (std::size_t i = 0; i < l.size(); ++i)
        {
            if (i == l.size() / 4)
                energy.attackLow = energy.low;
            left.observe(l[i], lowStep, midStep, energy);
            right.observe(r[i], lowStep, midStep, energy);
        }
        return energy;
    }
};

// A bounded positive difference prevents a loud drop from dominating a section.
auto rise(double now, double previous) -> double
{
    return std::max(0., (now - previous) / (now + previous + .01));
}

struct Evidence
{
    Scores contrast{}, attack{};
    std::array<unsigned, kBar> hits{};
    unsigned bars{};

    void add(std::size_t position, const Energy &now, const Energy &previous)
    {
        if (position == 0)
            ++bars;
        // Ignore isolated clicks. A phrase opening should extend into the beat.
        if (now.low - now.attackLow < .05 * now.low)
            return;
        const auto increase = .5 * rise(now.low, previous.low) + .25 * rise(now.mid, previous.mid) +
                              .25 * rise(now.high, previous.high);
        contrast[position] += increase;
        attack[position] += rise(now.attackLow, previous.attackLow);
        if (increase >= .08)
            ++hits[position];
    }

    auto winner() const -> std::optional<std::size_t>
    {
        const auto peak = std::ranges::max_element(contrast);
        const auto best = static_cast<std::size_t>(peak - contrast.begin());
        if (*peak < .10 * bars || hits[best] < .3 * bars)
            return {};
        for (std::size_t i = 0; i < kBar; ++i)
            if (i != best && contrast[i] >= .8 * *peak)
                return {};
        return best;
    }

    // A louder second or fourth beat is insufficient if the opposite position
    // has comparable support or if the initial bass attacks favour another beat.
    auto supported(std::size_t best) const -> bool
    {
        return hits[best] > 1.2 * hits[(best + 2) % kBar] && attack[best] >= .1 * bars &&
               attack[best] >= .9 * *std::ranges::max_element(attack);
    }
};

auto offset(const std::array<Evidence, kSections> &parts, const Evidence &total)
    -> std::optional<std::size_t>
{
    const auto best = total.winner();
    if (!best || !total.supported(*best))
        return {};
    unsigned agreement{};
    for (const auto &part : parts)
    {
        const auto local = part.winner();
        if (!local)
            continue;
        if (local != best)
            return {};
        ++agreement;
    }
    return agreement >= 2 ? best : std::nullopt;
}

auto validClock(const Waveform &wave, std::size_t frames) -> bool
{
    return !wave.firstBeatFrame && wave.pulseFrame && *wave.pulseFrame >= 0 &&
           *wave.pulseFrame < static_cast<std::int64_t>(frames) && wave.frameCount() == frames &&
           (wave.sampleRate() == 44100. || wave.sampleRate() == 48000.) &&
           std::isfinite(wave.bpm) && wave.bpm >= 60. && wave.bpm <= 200.;
}
} // namespace

auto phraseBar(std::span<const float> left, std::span<const float> right, const Waveform &wave,
               const std::function<bool()> &cancelled) -> std::optional<std::int64_t>
{
    if (left.size() != right.size() || !validClock(wave, left.size()) || cancelled())
        return {};
    const auto bars = wave.completeBars();
    const auto length = bars / kSections * kBar;
    if (length < 8 * kBar)
        return {};
    std::array<Evidence, kSections> parts{};
    Evidence total;
    Bands bands(wave.sampleRate());
    Energy previous;
    auto start = static_cast<std::size_t>(*wave.pulseFrame);
    for (std::size_t beat = 0; beat < kSections * length; ++beat)
    {
        if (cancelled())
            return {};
        const auto end = static_cast<std::size_t>(wave.beatFrame(beat + 1));
        if (end <= start || end > left.size())
            return {};
        const auto current =
            bands.measure(left.subspan(start, end - start), right.subspan(start, end - start));
        if (!std::isfinite(current.low + current.mid + current.high))
            return {};
        // The first bar in each section provides context, never a vote from
        // the neighbouring section. Compare equal numbers of all four phases.
        if (beat % length >= kBar)
        {
            parts[beat / length].add(beat % kBar, current, previous);
            total.add(beat % kBar, current, previous);
        }
        previous = current;
        start = end;
    }
    const auto result = offset(parts, total);
    if (!result || cancelled())
        return {};
    return wave.beatFrame(*result);
}
} // namespace dj::wave
