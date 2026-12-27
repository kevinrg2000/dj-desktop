#include "features/waveform/TrackPreparation.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace dj::wave
{
namespace
{
constexpr auto kBar = 4U;
constexpr auto kSections = 3U;
constexpr auto kMaxSectionBeats = 128U;
using Scores = std::array<double, kBar>;

// Compare the two beats before a possible boundary with the two after it.
// A sustained change survives smoothing, unlike an isolated melodic note.
auto boundary(std::span<const Chroma> beats) -> double
{
    double dot{}, a{}, b{};
    for (std::size_t i = 0; i < Chroma{}.size(); ++i)
    {
        const auto left = beats[0][i] + beats[1][i], right = beats[2][i] + beats[3][i];
        dot += left * right;
        a += left * left;
        b += right * right;
    }
    if (!std::isfinite(dot) || !std::isfinite(a) || !std::isfinite(b) || a <= .01 || b <= .01)
        return 0.;
    return std::clamp(1. - dot / std::sqrt(a * b), 0., 1.);
}

auto choose(const Scores &scores, double ratio) -> int
{
    const auto best = std::ranges::max_element(scores);
    if (*best < .4)
        return -1;
    for (const auto &value : scores)
        if (&value != &*best && value >= *best * ratio)
            return -1;
    return static_cast<int>(best - scores.begin());
}
} // namespace

auto barOffset(std::span<const Chroma> observations) -> std::optional<int>
{
    if (observations.size() < 72 || observations.size() % (kSections * kBar))
        return {};
    const auto length = observations.size() / kSections;
    Scores total{};
    std::array<Scores, kSections> parts{};
    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        const auto segment = observations.subspan(i * length, length);
        for (std::size_t beat = kBar; beat < length - kBar; ++beat)
        {
            const auto change = boundary(segment.subspan(beat - 2, kBar));
            parts[i][beat % kBar] += change;
            total[beat % kBar] += change;
        }
    }
    const auto best = choose(total, .87);
    if (best < 0)
        return {};
    int agreement{};
    for (const auto &part : parts)
    {
        if (choose(part, .93) == best)
            ++agreement;
        else if (choose(part, .8) >= 0)
            return {};
    }
    return agreement >= 2 ? std::optional{best} : std::nullopt;
}

auto harmonicBar(std::span<const float> left, std::span<const float> right, const Waveform &wave,
                 const std::function<bool()> &cancelled) -> std::optional<std::int64_t>
{
    if (!wave.pulseFrame || *wave.pulseFrame < 0 || left.size() != right.size() ||
        left.size() != wave.frameCount() || !std::isfinite(wave.bpm) || wave.bpm < 60. ||
        wave.bpm > 200. || *wave.pulseFrame >= static_cast<std::int64_t>(left.size()))
        return {};
    const auto bars = wave.completeBars();
    if (bars < 18)
        return {};
    const auto length = std::min<std::size_t>(kMaxSectionBeats, bars / kSections * kBar);
    std::vector<Chroma> observations;
    observations.reserve(kSections * length);
    for (std::size_t i = 0; i < kSections; ++i)
    {
        const auto start = i * (bars - length / kBar) / (kSections - 1) * kBar;
        for (std::size_t j = 0; j < length; ++j)
        {
            if (cancelled())
                return {};
            const auto at = static_cast<std::size_t>(wave.beatFrame(start + j));
            if (at >= left.size())
                return {};
            observations.push_back(
                chromaWindow(left.subspan(at), right.subspan(at), wave.sampleRate()));
        }
    }
    const auto offset = barOffset(observations);
    return offset ? std::optional<std::int64_t>{wave.beatFrame(static_cast<std::size_t>(*offset))}
                  : std::nullopt;
}
} // namespace dj::wave
