#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace dj::tempo
{
inline constexpr std::array kRanges{.08, .16, .50};

struct Fader
{
    double original{}, current{}, bend{};
    int range{};
};

struct Match
{
    double ratio{1.}, pitch{};
    int range{};
};

// Match a decimal grid endpoint exactly even if fma rounds its binary
// representation one ULP inside the range (e.g. 60.12 at +50% is 90.18).
[[nodiscard]] inline auto boundary(double original, double shift, double target) -> double
{
    const auto cents = std::round(original * 100.);
    const auto percent = std::round(shift * 100.);
    if (original == cents / 100. && shift == percent / 100. &&
        target == cents * (100. + percent) / 10000.)
        return target;
    return std::fma(original, shift, original);
}

[[nodiscard]] inline auto position(const Fader &fader, double target) -> std::optional<Match>
{
    if (!std::isfinite(target) || !std::isfinite(fader.original) || !std::isfinite(fader.bend) ||
        fader.original <= 0. || fader.range < 0 ||
        target < boundary(fader.original, -kRanges.back(), target) ||
        target > boundary(fader.original, kRanges.back(), target))
        return {};
    for (int i = fader.range; i < static_cast<int>(kRanges.size()); ++i)
    {
        const auto extent = kRanges[static_cast<std::size_t>(i)];
        const auto low = boundary(fader.original, fader.bend - extent, target);
        const auto high = boundary(fader.original, fader.bend + extent, target);
        if (target >= low && target <= high && high > low)
            return Match{1., std::clamp((target - low) / (high - low), 0., 1.), i};
    }
    return {};
}

[[nodiscard]] inline auto nearest(const Fader &fader, double reference) -> std::optional<Match>
{
    if (!std::isfinite(fader.current) || fader.current <= 0. || reference <= 0.)
        return {};
    std::optional<Match> best;
    double distance{};
    for (const auto ratio : {1., .5, 2.})
    {
        const auto target = reference * ratio;
        const auto move = std::abs(target - fader.current);
        if (best && move + 1.e-10 >= distance)
            continue;
        if (auto choice = position(fader, target))
        {
            best = choice;
            best->ratio = ratio;
            distance = move;
        }
    }
    return best;
}
} // namespace dj::tempo
