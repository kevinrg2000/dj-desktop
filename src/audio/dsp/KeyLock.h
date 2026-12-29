#pragma once

#include "audio/engine/Engine.h"
#include "audio/engine/Mixer.h"

namespace dj::audio::detail
{
struct KeySource;

// A Roll presents a contiguous virtual track, even when the fragment
// crosses the outer loop seam. All indices are relative to its first frame.
struct KeyRegion
{
    std::size_t begin{}, end{}, anchor{};
    bool reverse{};

    [[nodiscard]] auto physical(std::size_t offset) const noexcept -> std::size_t
    {
        if (reverse)
            return offset <= anchor - begin ? anchor - offset : end - (offset - (anchor - begin));
        return offset < end - anchor ? anchor + offset : begin + (offset - (end - anchor));
    }
};

// Owned by one voice on the audio thread. Reset after a seek, track change or bypass.
class KeyLock
{
  public:
    // Only a take rendered off the audio thread can afford the wider search.
    [[nodiscard]] static auto forOfflineTake() noexcept -> KeyLock;
    auto next(const Track &track, double sourcePositionFrames, double sourceRateOverOutputRate,
              double speed, double loopStart, double loopEnd, bool reverse = false,
              const KeyRegion *region = nullptr) noexcept -> Stereo;
    void reset() noexcept;

  private:
    void beginGrain(const KeySource &source, double position, double ratio, double speed) noexcept;
    void retime(double position, double speed, double ratio) noexcept;
    double forecast{};
    int blendFrames{}, blendRemaining{};
    bool coherent{}, quietLead{};
    double outgoing{}, incoming{};
    double lastPeak{-1.}, untilPeak{};
    int phase{}, hop{};
    bool unityIncoming{}, offlineTake{};
};
} // namespace dj::audio::detail
