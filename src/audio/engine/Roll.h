#pragma once

#include "Engine.h"
#include "audio/dsp/KeyLock.h"

namespace dj::audio::detail
{
// Both relative jumps and rolls use the loop and map seen by the producer.
// The ring retains ownership of the map until the published block is reclaimed.
struct BeatEdit
{
    std::uint64_t generation{};
    int beats{};
    grid::BeatGrid timing{};
    unsigned slot{};
    bool oneShot{};
    double beginFrame{}, endFrame{};

    [[nodiscard]] auto fitsRoll(double rate) const noexcept -> bool;
    [[nodiscard]] auto rollLength(double rate, double position, bool reverse) const noexcept
        -> double;
};

// Distance is along the audible fragment, never the slip playhead.
struct Roll
{
    std::optional<unsigned> slot{};
    KeyRegion region{};
    double length{}, cursor{}, seam{}, scale{}, roundoff{};
    std::size_t frames{};
    unsigned passes{};
    bool preserveAttack{};

    void start(const BeatEdit &edit, const Track &track, double position, bool reverse) noexcept;
    [[nodiscard]] auto read(const Track &track, KeyLock *key, double ratio,
                            double speed) const noexcept -> Stereo;
};
} // namespace dj::audio::detail
