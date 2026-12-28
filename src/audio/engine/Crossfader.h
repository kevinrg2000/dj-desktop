#pragma once

#include "Engine.h"
#include "Mixer.h"

#include <algorithm>
#include <cmath>

namespace dj::audio::detail
{
// Smooth the actual gains, so even a jump across the 5% cut region takes
// the full fade. Curve changes never move the physical slider.
class Crossfader
{
  public:
    struct Gains
    {
        float a{}, b{};
    };

    static auto valid(CrossfaderCurve value) noexcept -> bool
    {
        return value == CrossfaderCurve::linear || value == CrossfaderCurve::power ||
               value == CrossfaderCurve::cut;
    }

    void set(float position, CrossfaderCurve selected, int frames) noexcept
    {
        if (frames > 0 && position == target && selected == curve)
            return;
        target = position;
        curve = selected;
        a = Ramp{current.a};
        b = Ramp{current.b};
        a.set(gain(1.F - position), frames);
        b.set(gain(position), frames);
        if (curve == CrossfaderCurve::power)
        {
            length = Ramp{norm(current)};
            length.set(1.F, frames);
        }
        if (frames <= 0)
            current = {a.current, b.current};
    }

    auto next() noexcept -> Gains
    {
        current = {a.next(), b.next()};
        // Straight interpolation between endpoints dips by 3 dB halfway.
        // Preserve power during travel and ramp into it when changing modes.
        if (curve == CrossfaderCurve::power && (a.remaining || b.remaining))
        {
            const auto scale = length.next() / norm(current);
            current.a = std::min(1.F, current.a * scale);
            current.b = std::min(1.F, current.b * scale);
        }
        return current;
    }

    float target{.5F};
    CrossfaderCurve curve{CrossfaderCurve::linear};

  private:
    static auto norm(Gains gains) noexcept -> float
    {
        return std::sqrt(gains.a * gains.a + gains.b * gains.b);
    }

    auto gain(float x) const noexcept -> float
    {
        if (curve == CrossfaderCurve::power)
            return std::sqrt(x);
        if (curve == CrossfaderCurve::cut)
            return std::min(1.F, x / .05F);
        return x;
    }
    Ramp a{.5F}, b{.5F}, length{1.F};
    Gains current{.5F, .5F};
};
} // namespace dj::audio::detail
