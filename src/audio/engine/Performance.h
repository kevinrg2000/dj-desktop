#pragma once

#include <cmath>
#include <limits>

namespace dj::audio
{
enum class Effect
{
    highPass,
    lowPass,
    flanger,
    echo,
    reverb,
    phaser
};

struct Performance
{
    float gain{1.0F};
    float high{}, mid{}, low{}, filter{};
    float speed{1.0F};
    float wet{0.4F}, beats{1.0F}, bpm{120.0F};
    Effect effect{Effect::echo};
    bool fx{};
    double loopStart{}, loopEnd{}; // Seconds in the source track, end exclusive.
    bool loop{};
    bool keyLock{};
};
// Project both positive and negative seeks into the same half-open interval.
inline auto loopPosition(double position, double begin, double end) noexcept -> double
{
    if (position >= begin && position < end)
        return position;
    const auto length = end - begin;
    if (!(length > 0))
        return begin;
    const auto remainder = std::fmod(position - begin, length);
    const auto wrapped = (remainder < 0 ? end : begin) + remainder;
    const auto tolerance = 8. * std::numeric_limits<double>::epsilon() *
                           (std::abs(position) + std::abs(begin) + std::abs(end));
    return wrapped >= begin && end - wrapped > tolerance ? wrapped : begin;
}
} // namespace dj::audio
