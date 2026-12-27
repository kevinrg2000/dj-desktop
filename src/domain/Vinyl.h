#pragma once

#include <cmath>

namespace dj::vinyl
{
inline constexpr float kMaxRate = 12.F;

inline auto validRate(float rate) noexcept -> bool
{
    return std::isfinite(rate) && std::abs(rate) <= kMaxRate;
}

// Preserve measured speed through 8x. Compress faster bursts continuously,
// with unit slope at the knee and no hard plateau at ordinary hand speeds.
inline auto wheelRate(double rate) noexcept -> float
{
    constexpr double kKnee = 8.;
    constexpr double kRoom = kMaxRate - kKnee;
    if (!std::isfinite(rate))
        return 0.F;
    const auto excess = std::abs(rate) - kKnee;
    if (excess <= 0.)
        return static_cast<float>(rate);
    const auto curved = kKnee + kRoom * (excess / (excess + kRoom));
    return static_cast<float>(std::copysign(curved, rate));
}

inline auto returnSeconds(float rate) noexcept -> double
{
    return .19 + .15 * std::abs(static_cast<double>(rate));
}
} // namespace dj::vinyl
