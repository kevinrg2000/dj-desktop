#include "features/waveform/Waveform.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace dj::wave
{
namespace
{
constexpr std::size_t kBins = 96;
constexpr int kBeats = 4;
constexpr std::size_t kMinBeats = 24;
using Histogram = std::array<double, kBins>;

// Fold onsets onto one beat. A weighted neighbourhood tolerates the 10 ms analysis step.
auto pulsePhase(std::span<const double> activity, double period,
                const std::function<bool()> &cancelled) -> std::optional<double>
{
    Histogram bins{};
    for (std::size_t i = 0; i < activity.size(); ++i)
    {
        if ((i % 256 == 0 && cancelled()) || !std::isfinite(activity[i]) || activity[i] < 0)
            return {};
        if (activity[i] < .02)
            continue;
        const auto phase = std::fmod(static_cast<double>(i), period) / period;
        const auto bin = static_cast<std::size_t>(std::round(phase * kBins)) % kBins;
        const auto weight = std::min(activity[i], 2.);
        bins[bin] += weight * weight;
    }
    Histogram smoothed{};
    for (std::size_t i = 0; i < kBins; ++i)
    {
        smoothed[i] = bins[i];
        for (std::size_t n = 1; n < 6; ++n)
            smoothed[i] += (bins[(i + n) % kBins] + bins[(i + kBins - n) % kBins]) *
                           (1. - static_cast<double>(n) / 6.);
    }
    const auto peak = std::max_element(smoothed.begin(), smoothed.end());
    const auto centre = static_cast<std::size_t>(peak - smoothed.begin());
    const auto total = std::accumulate(bins.begin(), bins.end(), 0.);
    if (total == 0 || *peak < .14 * total)
        return {};
    for (std::size_t i = 10; i <= kBins - 10; ++i)
        if (smoothed[(centre + i) % kBins] >= .8 * *peak)
            return {};
    return static_cast<double>(centre) * period / kBins;
}

struct Accent
{
    double sum{};
    std::size_t wins{};
    std::optional<std::size_t> first;
};

struct Evidence
{
    std::array<Accent, kBeats> accents{};
    std::size_t bars{};

    void add(const std::array<double, kBeats> &levels, std::size_t offset)
    {
        const auto strongest = std::max_element(levels.begin(), levels.end());
        if (*strongest < .08 ||
            std::count_if(levels.begin(), levels.end(), [](double v) { return v >= .04; }) < 3)
            return;
        ++bars;
        for (std::size_t i = 0; i < levels.size(); ++i)
        {
            auto &accent = accents[i];
            accent.sum += levels[i] / *strongest;
            if (levels[i] == *strongest && std::ranges::count(levels, *strongest) == 1)
            {
                ++accent.wins;
                if (!accent.first)
                    accent.first = offset + i;
            }
        }
    }

    auto strongest() const -> std::optional<std::size_t>
    {
        const auto best = std::ranges::max_element(accents, {}, &Accent::sum);
        if (bars < kMinBeats / kBeats || best->wins * 3 < bars * 2)
            return {};
        for (const auto &accent : accents)
            if (&accent != &*best && accent.sum > best->sum * .88)
                return {};
        return best->first;
    }
};
} // namespace

auto Waveform::beatFrame(std::size_t index) const -> std::int64_t
{
    if (!beatFrames.empty())
        return index < beatFrames.size() ? beatFrames[index] : -1;
    if (!pulseFrame || *pulseFrame < 0 || *pulseFrame >= static_cast<std::int64_t>(frames) ||
        !std::isfinite(bpm) || bpm < 60. || bpm > 200. || index > 2048)
        return -1;
    return *pulseFrame +
           std::llround(static_cast<double>(index) * rate * 6000. / std::round(bpm * 100.));
}

auto Waveform::completeBars() const -> std::size_t
{
    if (!beatFrames.empty())
        return (beatFrames.size() - 1) / 4;
    if (beatFrame(0) < 0 || rate <= 0.)
        return 0;
    const auto period = rate * 6000. / std::round(bpm * 100.);
    return static_cast<std::size_t>(
        (static_cast<double>(frames) - static_cast<double>(*pulseFrame)) / (4. * period));
}

auto Waveform::pulseAtTempo(int bpm100) const -> std::optional<std::int64_t>
{
    return bpm100 > 0 && bpm100 == std::round(bpm * 100.) ? pulseFrame : std::nullopt;
}

auto gridFromActivity(std::span<const double> activity, double bpm, int rate,
                      const std::function<bool()> &cancelled) -> PulseGrid
{
    if (!std::isfinite(bpm) || bpm < 60 || bpm > 200 || (rate != 44100 && rate != 48000) ||
        activity.size() < 1200 || activity.size() > 60000)
        return {};
    const auto period = 6000. / (std::round(bpm * 100.) / 100.);
    const auto phase = pulsePhase(activity, period, cancelled);
    if (!phase)
        return {};
    const auto radius = static_cast<int>(std::round(.065 * period));
    const auto count = static_cast<int>(activity.size());
    Evidence evidence;
    std::size_t observed{}, matches{};
    std::array<double, kBeats> levels{};
    for (std::size_t i = 0;; ++i)
    {
        if (i % 32 == 0 && cancelled())
            return {};
        const auto centre = static_cast<int>(std::round(*phase + static_cast<double>(i) * period));
        if (centre >= count)
            break;
        const auto begin =
            activity.subspan(static_cast<std::size_t>(std::max(0, centre - radius)),
                             static_cast<std::size_t>(std::min(count, centre + radius + 1) -
                                                      std::max(0, centre - radius)));
        levels[i % kBeats] = *std::ranges::max_element(begin);
        if (levels[i % kBeats] >= .055)
            ++matches;
        ++observed;
        if (i % kBeats == kBeats - 1)
            evidence.add(levels, i + 1 - kBeats);
    }
    if (matches < kMinBeats || matches * 3 < observed || cancelled())
        return {};
    const auto origin = std::llround(*phase * rate / 100.);
    const auto first = evidence.strongest();
    if (!first)
        return {origin, std::nullopt};
    const auto time = *phase + static_cast<double>(*first) * period;
    return {origin, std::llround(time * rate / 100.)};
}
} // namespace dj::wave
