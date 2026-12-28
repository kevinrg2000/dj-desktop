#pragma once

#include "Engine.h"
#include "Mixer.h"

#include <array>
#include <atomic>
#include <cmath>

namespace dj::audio::detail
{
// One render producer and one control consumer. Entries survive subsequent
// loads and opt-outs until drained. No track pointer or user metadata crosses.
class PlayHistory
{
    struct Counter
    {
        std::uint64_t generation{};
        double remaining{};
        HistoryEvent first;
    };

  public:
    void request(std::uint64_t id) noexcept { requested.store(id, std::memory_order_release); }
    auto overflowed() const noexcept -> bool { return full.load(std::memory_order_acquire); }
    auto pop(HistoryEvent &event) noexcept -> bool
    {
        const auto head = read.load(std::memory_order_relaxed);
        if (head == written.load(std::memory_order_acquire))
            return false;
        event = events[head % events.size()];
        read.store(head + 1, std::memory_order_release);
        return true;
    }

    // Audio thread. Commit session changes at the same boundary as track loads.
    void begin(std::uint64_t frame, double rate,
               std::array<std::uint64_t, kDeckCount> generations) noexcept
    {
        const auto id = requested.load(std::memory_order_acquire);
        if (id != active)
        {
            active = id;
            counters = {};
            segment = frame;
            elapsed = 0.;
            hz = rate;
            halted = false;
            if (id)
                full.store(false, std::memory_order_release);
        }
        if (!listening())
            return;
        if (hz != rate)
        {
            elapsed += static_cast<double>(frame - segment) / hz;
            segment = frame;
            for (auto &counter : counters)
                counter.remaining *= rate / hz;
            hz = rate;
        }
        for (std::size_t i = 0; i < counters.size(); ++i)
            if (counters[i].generation != generations[i])
                counters[i] = {generations[i], 10. * rate, {}};
    }

    auto session() const noexcept -> std::uint64_t { return active; }
    auto listening() const noexcept -> bool { return active && !halted; }

    void count(Deck deck, std::uint64_t frame, Stereo sample, float gain) noexcept
    {
        auto &counter = counters[static_cast<std::size_t>(deck)];
        if (!counter.generation || counter.remaining <= 0. || halted)
            return;
        const auto contribution = scaled(sample, gain);
        // Count a frame once if either channel exceeds -100 dBFS after the
        // filter, fader, crossfader and master. Silence and NaNs never qualify.
        constexpr auto audible = [](float x) { return std::isfinite(x) && std::abs(x) > 1.e-5F; };
        if (!audible(contribution.left) && !audible(contribution.right))
            return;
        if (!counter.first.session)
            counter.first = {active, counter.generation,
                             frame,  deck,
                             hz,     elapsed + static_cast<double>(frame - segment) / hz};
        // Tolerance is in fractions of a frame, only for rate conversion roundoff.
        if (--counter.remaining > 1.e-7)
            return;
        counter.remaining = 0.;
        push(counter.first);
    }

  private:
    void push(const HistoryEvent &event) noexcept
    {
        const auto tail = written.load(std::memory_order_relaxed);
        if (tail - read.load(std::memory_order_acquire) >= events.size())
        {
            halted = true;
            full.store(true, std::memory_order_release);
            return;
        }
        events[tail % events.size()] = event;
        written.store(tail + 1, std::memory_order_release);
    }

    std::array<HistoryEvent, 64> events{};
    std::atomic<std::uint64_t> requested{}, read{}, written{};
    std::atomic<bool> full{};
    std::array<Counter, kDeckCount> counters{};
    std::uint64_t active{}, segment{};
    double hz{48000.}, elapsed{};
    bool halted{};
};
} // namespace dj::audio::detail
