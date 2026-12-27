#include "features/waveform/Spectrum.h"
#include "features/waveform/TrackPreparation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace dj::wave
{
namespace
{
constexpr std::size_t kWindow = 2048, kBins = 99, kBassBins = 10;
constexpr std::size_t kBar = 4, kContext = 2 * kBar, kSections = 3;
using Signature = std::array<double, kBins>;
using Audio = std::span<const float>;
using Beats = std::span<const std::int64_t>;
using Scores = std::array<double, kBar>;

struct SpectrumReader
{
    std::array<double, kWindow> window{};

    SpectrumReader()
    {
        for (std::size_t i = 0; i < kWindow; ++i)
            window[i] =
                .5 - .5 * std::cos(2. * std::numbers::pi * static_cast<double>(i) / kWindow);
    }

    // Sample four windows relative to each observed interval. Do not stretch
    // samples or assume the next beat is one nominal period away.
    auto read(Audio left, Audio right) const -> Signature
    {
        Signature profile{};
        std::array<std::complex<double>, kWindow> bins;
        for (std::size_t part = 0; part < 4; ++part)
        {
            const auto at = (left.size() - kWindow) * part / 3;
            for (std::size_t j = 0; j < kWindow; ++j)
                bins[j] = std::complex<double>(left[at + j], right[at + j]) * window[j];
            spectrum::transform(bins);
            for (std::size_t i = 1; i <= kBins; ++i)
            {
                const auto power = std::norm(bins[i]) + std::norm(bins[kWindow - i]);
                profile[i - 1] += std::log1p(2. * std::sqrt(power));
            }
        }
        return profile;
    }
};

struct Difference
{
    double bass{}, broad{};
};

auto contrast(const Signature &a, const Signature &b) -> Difference
{
    double dot{}, left{}, right{};
    const auto distance = [&]
    {
        const auto norm = left * right;
        return norm > .01 ? std::clamp(1. - dot / std::sqrt(norm), 0., 1.) : 0.;
    };
    Difference result;
    for (std::size_t i = 0; i < kBins; ++i)
    {
        dot += a[i] * b[i];
        left += a[i] * a[i];
        right += b[i] * b[i];
        if (i + 1 == kBassBins)
            result.bass = distance();
    }
    result.broad = distance();
    return result;
}

struct Votes
{
    Scores all{};
    std::array<Scores, kSections> local{};

    void add(std::size_t i, std::size_t count, double strength)
    {
        all[i % kBar] += strength;
        local[i * kSections / count][i % kBar] += strength;
    }

    auto winner(std::size_t bars, double floor) const -> std::optional<int>
    {
        const auto best = static_cast<std::size_t>(std::ranges::max_element(all) - all.begin());
        if (all[best] < floor * static_cast<double>(bars))
            return {};
        for (std::size_t i = 0; i < kBar; ++i)
        {
            if (i == best)
                continue;
            if (all[i] >= .8 * all[best])
                return {};
            for (const auto &part : local)
                if (part[i] >= .96 * part[best] || part[best] < .1 * all[best])
                    return {};
        }
        return static_cast<int>(best);
    }
};

struct Evidence
{
    Votes bass, broad, novelty, boundary;

    void observe(std::span<const Signature> profiles, std::size_t i, std::size_t count)
    {
        const auto at = i + kContext;
        const auto change = contrast(profiles[at], profiles[at - 1]);
        bass.add(i, count, change.bass);
        broad.add(i, count, change.broad);

        // Compare the incoming bass timbre to two bars before and after.
        // An opening should persist. Compare how different the new beat is
        // from the previous context to the reverse transition as well.
        double persistence{}, transition{};
        for (std::size_t lag = 1; lag <= kContext; ++lag)
        {
            const auto before = contrast(profiles[at], profiles[at - lag]);
            const auto after = contrast(profiles[at], profiles[at + lag]);
            const auto reverse = contrast(profiles[at - 1], profiles[at - 1 + lag]);
            persistence += before.bass - after.bass;
            transition += before.broad - reverse.broad;
        }
        novelty.add(i, count, std::max(0., persistence / kContext));
        boundary.add(i, count, std::max(0., transition / kContext));
    }

    auto decide(std::size_t bars) const -> std::optional<int>
    {
        const auto immediate = bass.winner(bars, .009);
        const auto contextual = novelty.winner(bars, .005);
        const bool edge = immediate && immediate == broad.winner(bars, .012);
        const bool phrase = contextual && contextual == boundary.winner(bars, .004);
        if (edge && phrase && immediate != contextual)
            return {};
        return edge ? immediate : phrase ? contextual : std::nullopt;
    }
};
} // namespace

auto patternOffset(Audio left, Audio right, Beats beats, const std::function<bool()> &cancelled)
    -> std::optional<int>
{
    if (left.size() != right.size() || left.size() > audio::kMaxTrackFrames ||
        beats.size() < 2 * kContext + 6 * kBar * kSections + 1 ||
        beats.size() > left.size() / kWindow + 1 || beats.front() < 0 ||
        beats.back() > static_cast<std::int64_t>(left.size()) || cancelled())
        return {};

    SpectrumReader reader;
    std::vector<Signature> profiles;
    profiles.reserve(beats.size() - 1);
    for (std::size_t i = 1; i < beats.size(); ++i)
    {
        if (beats[i] < beats[i - 1] || beats[i] > static_cast<std::int64_t>(left.size()) ||
            cancelled())
            return {};
        const auto length = static_cast<std::size_t>(beats[i] - beats[i - 1]);
        if (length < kWindow)
            return {};
        const auto at = static_cast<std::size_t>(beats[i - 1]);
        const auto profile = reader.read(left.subspan(at, length), right.subspan(at, length));
        if (!std::isfinite(profile.front()))
            return {};
        profiles.push_back(profile);
    }

    // Compare the same number of complete bars in every section, preserving
    // the phase relative to beats[0] by skipping a whole number of bars.
    const auto count = (profiles.size() - 2 * kContext) / (kBar * kSections) * (kBar * kSections);
    Evidence evidence;
    for (std::size_t i = 0; i < count; ++i)
    {
        if (cancelled())
            return {};
        evidence.observe(profiles, i, count);
    }
    return evidence.decide(count / kBar);
}
} // namespace dj::wave
