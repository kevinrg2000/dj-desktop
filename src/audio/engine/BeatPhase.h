#pragma once

#include "Engine.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace dj::audio
{
namespace detail
{
inline auto validWindow(const PhaseWindow &window, double duration) noexcept -> bool
{
    if (window.count < 2 || window.count > window.seconds.size() ||
        (window.divisor != 1 && window.divisor != 2) || window.firstIndex < -3 ||
        window.firstIndex >= static_cast<int>(kMaxTrackFrames))
        return false;
    double last = -1.;
    for (std::size_t i = 0; i < window.count; ++i)
    {
        const auto t = window.seconds[i];
        if (!std::isfinite(t) || t < 0. || t >= duration || t <= last)
            return false;
        last = t;
    }
    return true;
}

inline auto validReference(const BeatReference &ref, const DeckSnapshot &deck) noexcept -> bool
{
    return ref.generation && ref.generation == deck.loadGeneration && ref.bpm >= 30. &&
           ref.bpm <= 300. && ref.anchorSeconds >= 0. && ref.anchorSeconds < deck.durationSeconds &&
           (!ref.window || validWindow(*ref.window, deck.durationSeconds));
}

// Reject extrapolation, but clamp frame/second roundoff at an exact map edge.
// At 48 kHz these tolerances are smaller than 1/10000 of a source sample.
inline constexpr double kBeatRoundoff = 1.e-10;
inline constexpr double kSecondRoundoff = 1.e-11;

struct PhaseClock
{
    const BeatReference &reference;
    double seconds;
    double duration;
    double speed{1.};

    auto inWindow(double position) const noexcept -> std::optional<double>
    {
        if (!std::isfinite(position) || position < 0. || position >= duration)
            return {};
        if (!reference.window)
            return position;
        const auto &w = *reference.window;
        const auto edge = std::clamp(position, w.seconds[0], w.seconds[w.count - 1]);
        if (std::abs(edge - position) > kSecondRoundoff)
            return {};
        return edge;
    }

    auto phase() const noexcept -> std::optional<double>
    {
        const auto cursor = inWindow(seconds);
        if (!cursor)
            return {};
        if (!reference.window)
            return (seconds - reference.anchorSeconds) * reference.bpm / 60.;
        const auto &w = *reference.window;
        std::size_t i = 1;
        while (i + 1 < w.count && w.seconds[i] < *cursor)
            ++i;
        const auto fraction = (*cursor - w.seconds[i - 1]) / (w.seconds[i] - w.seconds[i - 1]);
        return (w.firstIndex + static_cast<double>(i - 1) + fraction) / w.divisor;
    }

    auto positionAt(double beat) const noexcept -> std::optional<double>
    {
        double result{};
        if (!reference.window)
            result = reference.anchorSeconds + beat * 60. / reference.bpm;
        else
        {
            const auto &w = *reference.window;
            const auto raw = beat * w.divisor - w.firstIndex;
            const auto index = std::clamp(raw, 0., static_cast<double>(w.count - 1));
            if (!std::isfinite(raw) || std::abs(index - raw) > kBeatRoundoff)
                return {};
            const auto left = std::min(static_cast<std::size_t>(index), w.count - 2);
            result =
                std::lerp(w.seconds[left], w.seconds[left + 1], index - static_cast<double>(left));
        }
        return inWindow(result);
    }
};

struct PhaseAdjustment
{
    double correction{}, followerPhase{}, masterPhase{};
};

inline auto adjustment(const PhaseClock &follower, const PhaseClock &master) noexcept
    -> std::optional<PhaseAdjustment>
{
    const auto current = follower.phase(), reference = master.phase();
    if (!current || !reference)
        return {};
    const auto phase = *current + std::remainder(*reference - *current, 1.);
    const auto target = follower.positionAt(phase);
    if (!target)
        return {};
    return PhaseAdjustment{*target - follower.seconds, phase, *reference};
}

inline auto nextPulseMatches(const PhaseClock &follower, const PhaseClock &master,
                             const PhaseAdjustment &shift) noexcept -> bool
{
    // A source frame converted to seconds may land a few ULPs below a pulse.
    // Test the upcoming interval, not the rounding residue at that pulse.
    const auto next = std::floor(shift.masterPhase + kBeatRoundoff) + 1.;
    const auto masterPulse = master.positionAt(next);
    const auto followerPulse =
        follower.positionAt(next + std::round(shift.followerPhase - shift.masterPhase));
    if (!masterPulse || !followerPulse)
        return false;
    const auto untilMaster = (*masterPulse - master.seconds) / master.speed;
    const auto untilFollower =
        (*followerPulse - follower.seconds - shift.correction) / follower.speed;
    return std::abs(untilFollower - untilMaster) <= .010 + 1.e-12;
}
} // namespace detail

// Signed wall-clock correction at the displayed playheads, with no ramp prediction.
[[nodiscard]] inline auto phaseErrorSeconds(const PhaseGrid &grid, Deck follower,
                                            const Snapshot &snapshot, double followerSpeed,
                                            std::optional<double> masterSpeed = {}) noexcept
    -> std::optional<double>
{
    const auto i = static_cast<std::size_t>(follower);
    if (i >= kDeckCount || !std::isfinite(followerSpeed) || followerSpeed <= 0.)
        return {};
    for (std::size_t deck = 0; deck < kDeckCount; ++deck)
        if (!detail::validReference(grid[deck], snapshot.decks[deck]))
            return {};
    const auto &a = snapshot.decks[i], &b = snapshot.decks[1U - i];
    const detail::PhaseClock slave{grid[i], a.positionSeconds, a.durationSeconds, followerSpeed};
    const detail::PhaseClock master{grid[1U - i], b.positionSeconds, b.durationSeconds,
                                    masterSpeed.value_or(1.)};
    const auto shift = detail::adjustment(slave, master);
    if (!shift)
        return {};
    // A phase reading alone cannot certify the upcoming interval of a variable grid.
    if (masterSpeed && (slave.reference.window || master.reference.window) &&
        (!std::isfinite(*masterSpeed) || *masterSpeed <= 0. ||
         !detail::nextPulseMatches(slave, master, *shift)))
        return {};
    return shift->correction / followerSpeed;
}
} // namespace dj::audio
