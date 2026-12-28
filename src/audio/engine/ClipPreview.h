#pragma once
#include "Engine.h"
#include "Latest.h"
#include "Mixer.h"

#include <array>
#include <atomic>
#include <cmath>
#include <utility>

namespace dj::audio::detail
{
// One control producer owns and reclaims all PCM. At most one current voice, a
// replacement for the next loop, a command being consumed, a mailbox entry and
// a producer staging slot coexist. Newer edits supersede unpublished versions.
class ClipPreview
{
    struct Slot
    {
        std::unique_ptr<Track> track;
        std::uint64_t serial{}, epoch{};
        PreviewRoute destination{};
        bool loop{};
        std::atomic<bool> borrowed{};
    };
    struct Status
    {
        std::uint64_t serial{};
        double seconds{};
        bool active{};
    };
    static constexpr unsigned kSlots = 5, kNone = kSlots, kStop = kSlots + 1;
    std::array<Slot, kSlots> slots{};
    std::atomic<unsigned> inbox{kNone};
    std::atomic<std::uint64_t> routeEpoch{};
    Latest<Status> progress;

    // Control.
    std::uint64_t requested{}, serial{};
    PreviewRoute requestedRoute{};

    // Audio.
    unsigned current{kNone}, pending{kNone};
    std::uint64_t accepted{}, activeEpoch{};
    PreviewRoute destination{}; // Retained through the stop fade after releasing the PCM.
    // Count source frames multiplied by the output rate. Integer clock rates
    // stay exact across repeated 44.1/48 kHz wraps without fractional drift.
    double position{}, outputHz{48000};
    Transition fade;
    int ramp{1}, tail{};

    void release(unsigned index) noexcept
    {
        if (index < kSlots)
            slots[index].borrowed.store(false, std::memory_order_release);
    }

    void clear(bool immediate) noexcept
    {
        release(std::exchange(pending, kNone));
        if (current != kNone)
        {
            release(std::exchange(current, kNone));
            fade.start(ramp);
            tail = ramp;
        }
        if (immediate)
        {
            tail = 0;
            fade.silence();
        }
        position = 0;
    }

    void activate(unsigned index, double offset) noexcept
    {
        release(current);
        current = index;
        position = offset;
        fade.start(ramp);
        tail = 0;
    }

    void advance(double step, double length) noexcept
    {
        position += step;
        if (position < length)
            return;
        if (!slots[current].loop)
            return clear(false);
        position = std::fmod(position, length);
        if (pending != kNone)
        {
            const auto &next = *slots[pending].track;
            const auto gap = position / slots[current].track->sampleRateHz;
            activate(std::exchange(pending, kNone),
                     std::fmod(gap * next.sampleRateHz,
                               static_cast<double>(next.left.size()) * outputHz));
        }
        else
        {
            // Smooth the seam from the last output sample while the cursor
            // continues at the exact wrap point, even for mixed sample rates.
            fade.start(ramp);
        }
    }

  public:
    // Control only. An interrupted route discards an in-flight start and any
    // transition tail, even if a new start overtakes the stop in the mailbox.
    void invalidate() noexcept
    {
        routeEpoch.fetch_add(1, std::memory_order_release);
        stop();
    }
    auto epoch() const noexcept -> std::uint64_t
    {
        return routeEpoch.load(std::memory_order_acquire);
    }
    void stop() noexcept
    {
        requested = 0;
        release(inbox.exchange(kStop, std::memory_order_acq_rel));
    }
    void reclaim() noexcept
    {
        for (auto &slot : slots)
            if (!slot.borrowed.load(std::memory_order_acquire))
                slot.track.reset();
    }
    auto start(std::unique_ptr<Track> track, bool loop, bool atWrap, PreviewRoute route) noexcept
        -> bool
    {
        if (!track || (track->sampleRateHz != 44100 && track->sampleRateHz != 48000) ||
            track->left.empty() || track->left.size() > 128 * 48000 ||
            track->right.size() != track->left.size() ||
            (route != PreviewRoute::headphones && route != PreviewRoute::master) ||
            (atWrap && (requestedRoute != route || !active())))
            return false;
        reclaim();
        for (unsigned i = 0; i < kSlots; ++i)
        {
            auto &slot = slots[i];
            if (slot.borrowed.load(std::memory_order_acquire))
                continue;
            slot.track = std::move(track);
            // Edits belong to the same Play, even if they supersede it in the mailbox.
            if (!atWrap)
                requested = ++serial;
            slot.serial = requested;
            slot.destination = requestedRoute = route;
            slot.epoch = epoch();
            slot.loop = loop;
            slot.borrowed.store(true, std::memory_order_relaxed);
            release(inbox.exchange(i, std::memory_order_acq_rel));
            return true;
        }
        return false;
    }
    auto active() noexcept -> bool
    {
        const auto &now = progress.read();
        return requested && (now.serial != requested || now.active);
    }
    auto seconds() noexcept -> double
    {
        const auto &now = progress.read();
        return requested == now.serial && now.active ? now.seconds : 0.;
    }

    // Called with the audio thread quiescent.
    void configure(double sampleRate) noexcept
    {
        invalidate();
        clear(true);
        reclaim();
        outputHz = sampleRate;
        ramp = std::max(1, static_cast<int>(sampleRate * .001 + .5));
        activeEpoch = epoch();
        progress.publish({});
    }

    // Render thread only.
    void begin(bool connected, bool stereoCue) noexcept
    {
        const auto incoming = inbox.exchange(kNone, std::memory_order_acq_rel);
        const auto token = epoch();
        const auto available = [=](PreviewRoute route)
        { return connected && (route == PreviewRoute::master || stereoCue); };
        if (token != activeEpoch || !available(destination))
            clear(true);
        activeEpoch = token;
        if (incoming == kStop)
            clear(false);
        if (incoming >= kSlots)
            return;
        const auto &command = slots[incoming];
        const bool edit = std::exchange(accepted, command.serial) == command.serial;
        // An edit arriving after route loss must never bring playback back.
        if (command.epoch != token ||
            (edit && (current == kNone || destination != command.destination)))
            return release(incoming);
        if (destination != command.destination)
            clear(true);
        destination = command.destination;
        if (!available(destination))
            return release(incoming);
        release(std::exchange(pending, kNone));
        if (edit && slots[current].loop)
            pending = incoming;
        else
            activate(incoming, 0.);
    }
    auto cue() noexcept -> Stereo
    {
        return destination == PreviewRoute::headphones ? next() : Stereo{};
    }
    auto feedsMaster() const noexcept -> bool
    {
        return destination == PreviewRoute::master && (current != kNone || tail);
    }
    auto mixMaster(Stereo main, float gain) noexcept -> Stereo
    {
        if (!feedsMaster())
            return main;
        const auto sample = scaled(next(), gain);
        return {main.left + sample.left, main.right + sample.right};
    }
    void publish() noexcept
    {
        const auto seconds =
            current == kNone ? 0. : position / outputHz / slots[current].track->sampleRateHz;
        progress.publish({accepted, seconds, current != kNone});
    }

  private:
    auto next() noexcept -> Stereo
    {
        if (current == kNone)
        {
            if (!tail)
                return {};
            --tail;
            return fade.next({});
        }
        const auto &pcm = *slots[current].track;
        const auto cursor = position / outputHz;
        const auto i = std::min(static_cast<std::size_t>(cursor), pcm.left.size() - 1);
        const auto j = std::min(i + 1, pcm.left.size() - 1);
        const auto fraction = static_cast<float>(cursor - static_cast<double>(i));
        const auto interpolate = [&](const auto &plane)
        { return safeSample(std::lerp(plane[i], plane[j], fraction)); };
        const auto sample = fade.next({interpolate(pcm.left), interpolate(pcm.right)});
        advance(pcm.sampleRateHz, static_cast<double>(pcm.left.size()) * outputHz);
        return sample;
    }
};
} // namespace dj::audio::detail
