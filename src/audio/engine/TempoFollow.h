#pragma once
#include "BeatPhase.h"
#include "Latest.h"
#include "Voice.h"

#include <algorithm>
#include <cmath>

namespace dj::audio::detail
{
// One producer owns requested. Only the render thread writes status.
class TempoFollow
{
    struct Request
    {
        std::uint64_t ticket{};
        std::size_t index{kDeckCount};
        std::array<std::uint64_t, kDeckCount> generations{};
        std::optional<PhaseGrid> grid{};
    };
    Request requested;
    Latest<Request> incoming;
    FollowStatus status;
    std::size_t activeIndex{kDeckCount};

    static auto playable(const DeckSnapshot &d) noexcept -> bool
    {
        return d.state == State::playing && !d.commandPending && !d.spinning && !d.reversing &&
               !d.confirmedLoop && !d.rollSlot && d.loadGeneration;
    }

  public:
    auto start(Deck id, const Snapshot &view, const std::optional<PhaseGrid> &grid) noexcept
        -> std::uint64_t
    {
        const auto index = static_cast<std::size_t>(id);
        if (index >= kDeckCount || !view.connected || !std::ranges::all_of(view.decks, playable))
            return 0;
        requested = {requested.ticket + 1,
                     index,
                     {view.decks[0].loadGeneration, view.decks[1].loadGeneration},
                     grid};
        incoming.publish(requested);
        return requested.ticket;
    }

    void refresh(std::uint64_t ticket, const std::optional<PhaseGrid> &grid) noexcept
    {
        if (requested.index >= kDeckCount || requested.ticket != ticket)
            return;
        requested.grid = grid;
        incoming.publish(requested);
    }

    void cancel() noexcept
    {
        if (requested.index >= kDeckCount)
            return;
        requested.index = kDeckCount;
        incoming.publish(requested);
    }

    auto targets(std::size_t index) const noexcept -> bool { return requested.index == index; }

    void adjust(const std::array<Voice, kDeckCount> &voices,
                std::array<Parameters, kDeckCount> &parameters, bool connected,
                bool aligning) noexcept
    {
        const auto &link = incoming.read();
        const bool starting = status.ticket != link.ticket;
        if (!starting && !status.active)
            return;
        status = {.ticket = link.ticket};
        const auto i = link.index;
        if (!connected || i >= kDeckCount)
            return;
        Snapshot view;
        for (std::size_t j = 0; j < kDeckCount; ++j)
        {
            auto &deck = view.decks[j];
            deck = voices[j].snapshot();
            if (!playable(deck) || deck.loadGeneration != link.generations[j] ||
                parameters[j].values.loop)
                return;
        }
        activeIndex = i;
        status.active = true;
        // The one-shot request may arrive several blocks after the link.
        // It predicts the speed ramp and must see the nominal target.
        if (starting || aligning || !link.grid)
            return;
        auto &speed = parameters[i].values.speed;
        const auto &grid = *link.grid;
        if (std::abs(grid[0].bpm * parameters[0].values.speed -
                     grid[1].bpm * parameters[1].values.speed) > .001)
            return;
        const auto error = phaseErrorSeconds(grid, static_cast<Deck>(i), view, speed,
                                             parameters[1U - i].values.speed);
        if (!error || !std::isfinite(*error))
            return;
        status.aligned = std::abs(*error) <= .010;
        if (std::abs(*error) <= .001)
            return;
        const auto adjusted = std::clamp(speed * (1. + std::clamp(*error, -.01, .01)), .5, 1.5);
        const auto next = static_cast<float>(adjusted);
        status.correcting = !status.aligned && next != speed;
        speed = next;
    }

    void report(Snapshot &view) const noexcept
    {
        view.follow = status;
        if (status.active)
            view.decks[activeIndex].stableSpeed = 0.;
    }
};
} // namespace dj::audio::detail
