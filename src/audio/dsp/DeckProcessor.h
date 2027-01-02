#pragma once

#include "ChannelEq.h"
#include "RoomReverb.h"
#include "audio/engine/Mixer.h"
#include "audio/engine/Performance.h"

#include <array>
#include <vector>

namespace dj::audio::detail
{
struct Parameters
{
    Performance values;
    EqTargets eq;
    float phaseStep{}, echoFrames{};
    float filterOutput{1.F};
};

auto valid(const Performance &values) noexcept -> bool;
auto prepareParameters(const Performance &values, double rate) noexcept -> Parameters;

class DeckProcessor
{
  public:
    // Control thread only, while the device is stopped.
    void prepare(double rate);
    void reset() noexcept;
    void set(const Parameters &parameters, bool immediate = false) noexcept;
    auto process(Stereo input) noexcept -> Stereo;

  private:
    friend class ChannelFx;
    auto processEffect(Stereo input, bool timeOnly = false) noexcept -> Stereo;
    void resetEffect() noexcept;
    auto equalize(Stereo input) noexcept -> Stereo;
    auto effect(Stereo input) noexcept -> Stereo;
    auto delay(float frames) const noexcept -> Stereo;
    void push(Stereo frame) noexcept;
    auto modulatedDelay(Stereo input, float frames) noexcept -> Stereo;
    auto echo(Stereo input) noexcept -> Stereo;
    auto timeEffect() const noexcept -> bool;
    void releaseEffect() noexcept;
    auto mixTimeEffect(Stereo input, float amount) noexcept -> Stereo;
    auto phaser(Stereo input, float sweep) noexcept -> Stereo;

    std::vector<Stereo> history;
    std::size_t cursor{}, filled{};
    int fade{1};
    float sampleRate{48000.0F};
    ChannelEq eq;
    Ramp gain{1};
    Ramp wet{0}, phaseStep{0}, send{1}, tapMix{1}, echoArrival{0};
    Ramp echoBlend{0};
    std::size_t sendAge{};
    float tap{1}, nextTap{1}, targetTap{1};
    int tailFrames{};
    Effect active{Effect::echo}, requested{Effect::echo};
    float requestedWet{}, phase{};
    // Echo, flanger and room use the same preallocated storage, one effect at a time.
    RoomReverb room;
    float damping{}, bassCut{};
    Stereo feedbackBass{};
    Stereo sweepState{};
    std::array<Stereo, 4> stages{};
};
} // namespace dj::audio::detail
