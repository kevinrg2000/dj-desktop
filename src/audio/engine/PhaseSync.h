#pragma once
#include "Latest.h"
#include "Voice.h"

#include <cmath>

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
            if (!beat.generation || deck.loadGeneration != beat.generation ||
                deck.state != State::playing || deck.commandPending || deck.spinning ||
                deck.reversing || !std::isfinite(beat.bpm) || beat.bpm < 30. || beat.bpm > 300. ||
                !std::isfinite(beat.anchorSeconds) || beat.anchorSeconds < 0. ||
                beat.anchorSeconds >= deck.durationSeconds)
                return 0;
        }
        incoming.publish({++submitted, sequence, index, grid});
        return submitted;
    }

    void cancel() noexcept { incoming.publish({}); }

    auto pending() noexcept -> const Request & { return incoming.read(); }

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
        const auto current = slave.phaseAtSpeed(grid[i]);
        const auto target = master.phaseAtSpeed(grid[j]);
        if (!current || !target ||
            std::abs(slave.multiplier() * grid[i].bpm - master.multiplier() * grid[j].bpm) > .001)
            return;
        const auto delta = std::remainder(*target - *current, 1.) * 60. / grid[i].bpm;
        const auto snapshot = slave.snapshot();
        const auto seconds = snapshot.positionSeconds + delta;
        if (!std::isfinite(seconds) || seconds < 0. || seconds >= snapshot.durationSeconds)
            return;
        if (std::abs(delta) > 1.e-6)
            slave.seek(seconds);
        aligned = true;
    }
    void report(Snapshot &view) const noexcept
    {
        view.phaseTicket = processed;
        view.aligned = aligned;
    }

  private:
    Latest<Request> incoming;
    std::uint64_t submitted{}, processed{};
    bool aligned{};
};
} // namespace dj::audio::detail
