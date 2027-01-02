#pragma once

#include "DeckProcessor.h"

namespace dj::audio::detail
{
// The preview and public delays must have separate histories. A hidden channel
// can be auditioned at full level without ever seeding a future public return.
class ChannelFx
{
  public:
    void prepare(double rate)
    {
        cue.prepare(rate);
        bus.prepare(rate);
    }
    void reset() noexcept
    {
        cue.reset();
        bus.reset();
    }
    void set(const Parameters &p, bool immediate) noexcept
    {
        cue.set(p, immediate);
        bus.set(p, immediate);
    }
    // A new Play behind a closed fader must not seed the public delay during
    // the last milliseconds of the previous send's ramp.
    void gate(bool starting, bool closed) noexcept
    {
        mutedStart = closed && (starting || mutedStart);
    }
    void begin(float gain) noexcept
    {
        padGain = gain;
        send = mutedStart ? 0.F : gain;
        pending = {};
    }
    auto process(Stereo input) noexcept -> Stereo
    {
        const auto source = cue.equalize(input);
        const auto time = cue.timeEffect();
        const auto sample = cue.processEffect(source);
        // Advance both control envelopes. Non-time effects have a single signal path.
        const auto post = bus.processEffect(scaled(source, send), true);
        // A silent send cannot prime a full-wet echo for reopening. Keep the
        // existing delay line audible, but wait a fresh tap before ducking dry.
        if (send == 0 && bus.active == Effect::echo)
        {
            bus.sendAge = 0;
            bus.echoBlend = Ramp{0};
        }
        pending = time ? post : scaled(sample, send);
        return sample;
    }
    void start(int frames) noexcept
    {
        preFade.start(frames);
        postFade.start(frames);
    }
    void silence() noexcept
    {
        preFade.silence();
        postFade.silence();
    }
    auto next(Stereo sample, float scale = 1.F) noexcept -> Stereo
    {
        output = postFade.next(scaled(pending, scale));
        return preFade.next(scaled(sample, scale));
    }
    auto master(Stereo pads) const noexcept -> Stereo
    {
        return {output.left + pads.left * padGain, output.right + pads.right * padGain};
    }

  private:
    DeckProcessor cue, bus;
    Transition preFade, postFade;
    Stereo pending{}, output{};
    float send{}, padGain{};
    bool mutedStart{};
};
} // namespace dj::audio::detail
