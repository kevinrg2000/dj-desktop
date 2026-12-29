#pragma once
#include "BeatPhase.h"
#include "Latest.h"
#include "Voice.h"

#include <cmath>
#include <type_traits>

namespace dj::audio::detail
{
// A single operation per block. Subsequent transport edits invalidate an old request.
class PhaseSync
{
    struct Request
    {
        std::uint64_t ticket{}, sequence{};
        std::size_t follower{};
        PhaseGrid grid{};
    };
    static_assert(std::is_trivially_copyable_v<Request>);

  public:
    auto request(Deck id, const PhaseGrid &grid, std::uint64_t sequence,
                 const Snapshot &view) noexcept -> std::uint64_t
    {
        const auto index = static_cast<std::size_t>(id);
        if (index >= kDeckCount)
            return 0;
        for (std::size_t i = 0; i < grid.size(); ++i)
        {
            const auto &deck = view.decks[i];
            const auto &beat = grid[i];
            if (!validReference(beat, deck) || deck.state != State::playing ||
                deck.commandPending || deck.spinning || deck.reversing)
                return 0;
        }
        requestedFollower = index;
        incoming.publish({++submitted, sequence, index, grid});
        return submitted;
    }

    // Control-thread only. A pending phase jump has not yet reached the published cursor.
    auto awaiting(std::size_t index, std::uint64_t reported) const noexcept -> bool
    {
        return index == requestedFollower && submitted != reported;
    }

    void cancel() noexcept
    {
        requestedFollower = kDeckCount;
        incoming.publish({});
    }

    auto pending() noexcept -> const Request & { return incoming.read(); }

    auto needsAlignment(const Request &request) const noexcept -> bool
    {
        return request.ticket && request.ticket != processed;
    }

    void consume(const Request &request, std::uint64_t sequence,
                 std::array<Voice, kDeckCount> &voices, bool allowed) noexcept
    {
        if (processed == request.ticket)
            return;
        processed = request.ticket;
        aligned = false;
        if (!request.ticket || !allowed || request.sequence != sequence)
            return;
        const auto i = request.follower, j = 1U - i;
        const auto &grid = request.grid;
        auto &slave = voices[i];
        const auto &master = voices[j];
        const auto current = slave.secondsAtSpeed(grid[i]);
        const auto target = master.secondsAtSpeed(grid[j]);
        if (!current || !target ||
            std::abs(slave.multiplier() * grid[i].bpm - master.multiplier() * grid[j].bpm) > .001)
            return;
        const auto a = slave.snapshot(), b = master.snapshot();
        const PhaseClock follower{grid[i], *current, a.durationSeconds, slave.multiplier()};
        const PhaseClock reference{grid[j], *target, b.durationSeconds, master.multiplier()};
        const auto shift = adjustment(follower, reference);
        if (!shift || !follower.inWindow(a.positionSeconds) ||
            !reference.inWindow(b.positionSeconds))
            return;
        const auto seconds = follower.inWindow(a.positionSeconds + shift->correction);
        if (!seconds ||
            ((grid[i].window || grid[j].window) && !nextPulseMatches(follower, reference, *shift)))
            return;
        if (std::abs(shift->correction) > 1.e-6)
            slave.seek(*seconds);
        aligned = true;
    }
    void report(Snapshot &view) const noexcept
    {
        view.phaseTicket = processed;
        view.aligned = aligned;
    }

  private:
    Latest<Request> incoming;
    std::size_t requestedFollower{kDeckCount};
    std::uint64_t submitted{}, processed{};
    bool aligned{};
};
} // namespace dj::audio::detail
