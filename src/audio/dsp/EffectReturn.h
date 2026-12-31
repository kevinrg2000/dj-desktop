#pragma once

#include "audio/engine/Mixer.h"

#include <algorithm>
#include <cmath>

namespace dj::audio::detail
{
// Compress only the added signal as it approaches the available headroom. Keeping
// channels independent prevents an isolated transient from gating the opposite side.
inline auto addReturn(Stereo direct, Stereo repeat) noexcept -> Stereo
{
    const auto mix = [](float dry, float tail)
    {
        const auto ceiling = std::max(1.F, std::abs(dry));
        const auto room = ceiling - std::copysign(1.F, tail) * dry;
        const auto knee = .25F * std::min(room, std::abs(dry));
        const auto excess = std::abs(tail) - (room - knee);
        if (excess <= 0.F)
            return dry + tail;
        return std::copysign(ceiling - knee * (knee / (knee + excess)), tail);
    };
    return {mix(direct.left, repeat.left), mix(direct.right, repeat.right)};
}
} // namespace dj::audio::detail
