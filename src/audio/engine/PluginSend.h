#pragma once

#include "Mixer.h"
#include "PluginExchange.h"
#include "audio/dsp/EffectReturn.h"

namespace dj::audio::detail
{
class PluginSend
{
  public:
    explicit PluginSend(PluginExchange *exchange) noexcept : link(exchange) {}

    void configure(double rate) noexcept
    {
        invalidate();
        if (link)
            link->rate.store(static_cast<unsigned>(rate));
    }

    void invalidate() noexcept
    {
        if (link)
            link->token.store(0);
        restart(0);
        discardReturn();
    }

    void begin(std::uint64_t a, std::uint64_t b) noexcept
    {
        if (!link)
            return;
        const auto next = link->token.load();
        const auto generation = (next & 1U) ? b : a;
        if (next != token || generation != track)
        {
            const bool replaced = token && next == token && generation != track;
            restart(next);
            if (replaced)
                discardReturn();
            track = generation;
        }
        level.set(static_cast<float>(std::min(100U, link->percent.load())) * .01F, 256);
    }

    auto mix(Stereo a, Stereo b) noexcept -> Stereo
    {
        const Stereo dry{a.left + b.left, a.right + b.right};
        if (!token && !fade)
            return dry;
        Stereo wet{};
        if (token)
        {
            if (!offset && elapsed >= kPluginDelay)
                receive();
            const auto selected = (token & 1U) ? b : a;
            send.left[offset] = safeSample(selected.left);
            send.right[offset] = safeSample(selected.right);
            if (ready)
                wet = scaled({safeSample(packet.left[offset]), safeSample(packet.right[offset])},
                             level.next());
            if (++offset == kPluginBlock)
            {
                send.frame = elapsed;
                send.epoch = epoch;
                send.activation = token;
                if (!link->input.push(send))
                    link->misses.fetch_add(1);
                elapsed += kPluginBlock;
                offset = 0;
            }
        }
        if (fade)
            wet = blend(wet, held, static_cast<float>(--fade) / kFade);
        last = wet;
        return addReturn(dry, wet);
    }

  private:
    void discardReturn() noexcept
    {
        // Device invalidation and track replacement have no shared audio timeline.
        held = last = {};
        fade = 0;
    }

    void smooth() noexcept
    {
        held = last;
        fade = kFade;
    }

    void restart(unsigned next) noexcept
    {
        smooth();
        token = next;
        elapsed = offset = 0;
        pending = ready = false;
        ++epoch;
    }

    void receive() noexcept
    {
        const bool previous = ready;
        ready = false;
        const auto target = elapsed - kPluginDelay;
        // Bound work even when the helper falls behind or returns bad timestamps.
        for (int i = 0; i < 16; ++i)
        {
            if (!pending && !link->output.pop(packet))
                break;
            pending = false;
            if (packet.epoch != epoch || packet.activation != token || packet.frame < target ||
                packet.frame >= elapsed || packet.frame % kPluginBlock != 0)
                continue;
            pending = packet.frame > target;
            ready = !pending;
            break;
        }
        if (previous != ready)
            smooth();
        if (!ready)
            link->misses.fetch_add(1);
    }

    static constexpr unsigned kFade = 128;
    PluginExchange *link{};
    PluginPacket send, packet;
    std::uint64_t epoch{}, elapsed{}, track{};
    unsigned token{}, offset{}, fade{};
    bool pending{}, ready{};
    Ramp level{0};
    Stereo last{}, held{};
};
} // namespace dj::audio::detail
