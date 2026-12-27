#pragma once

#include "audio/engine/Engine.h"
#include "audio/engine/Mixer.h"

namespace dj::audio::detail
{
// Owned by one voice on the audio thread. Reset after a seek, track change or bypass.
class KeyLock
{
  public:
    auto next(const Track &track, double sourcePositionFrames, double sourceRateOverOutputRate,
              double speed, double loopStart, double loopEnd, bool reverse = false) noexcept
        -> Stereo;
    void reset() noexcept;

  private:
    double outgoing{}, incoming{};
    int phase{}, hop{};
    bool unityIncoming{};
};
} // namespace dj::audio::detail
