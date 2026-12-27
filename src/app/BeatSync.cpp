#include "LiveControls.h"
#include "Text.h"
#include "audio/engine/BeatPhase.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace dj::app
{
namespace
{
auto measuredWindow(const DeckControls &side, double seconds, int divisor)
    -> std::optional<audio::PhaseWindow>
{
    const auto &map = side.measuredGrid;
    const auto &frames = *map.beatFrames;
    if (frames.size() < 4 || !(side.sourceRate > 0.) || !std::isfinite(seconds))
        return {};
    const auto origin = map.firstFrame
                            ? std::find(frames.begin(), frames.begin() + 4, *map.firstFrame)
                            : frames.begin();
    if (origin == frames.begin() + 4)
        return {};
    const auto inSeconds = [&](std::int64_t frame)
    { return static_cast<double>(frame) / side.sourceRate; };
    // A seek and the first rendered samples can land a few ULP before the first beat.
    const auto margin =
        8. * std::numeric_limits<double>::epsilon() * std::max(1., std::abs(seconds));
    const auto next = std::ranges::upper_bound(frames, seconds + margin, {}, inSeconds);
    if (next == frames.begin() || next == frames.end())
        return {};

    // Copy only the adjacent pulses. Audio owns this small value until the next request.
    const auto first = next - frames.begin() > 4 ? next - 4 : frames.begin();
    audio::PhaseWindow window;
    window.firstIndex = static_cast<int>(first - origin);
    window.divisor = divisor;
    for (auto it = first; it != frames.end() && window.count < window.seconds.size(); ++it)
        window.seconds[window.count++] = inSeconds(*it);
    return window;
}

auto phaseReferences(const std::array<DeckControls, 2> &decks, std::size_t follower,
                     const audio::Snapshot &snapshot) -> std::optional<audio::PhaseGrid>
{
    audio::PhaseGrid grid{};
    const auto ratio = decks[follower].syncRatio;
    for (std::size_t i = 0; i < decks.size(); ++i)
    {
        const auto &d = decks[i];
        const auto &voice = snapshot.decks[i];
        if (!d.trackReady || d.sound.loop || d.touch || d.audition || d.reverseHeld ||
            voice.reversing || voice.spinning || voice.commandPending ||
            voice.state != audio::State::playing || d.generation != voice.loadGeneration)
            return {};
        // On the faster side count every second pulse relative to its own downbeat.
        const int divisor = (i == follower ? ratio == 2. : ratio == .5) ? 2 : 1;
        grid[i] = {d.generation, d.tempo / divisor, 0.};
        if (const auto anchor = d.pulse())
            grid[i].anchorSeconds = *anchor;
        else if (d.performanceGrid().beatFrames)
        {
            grid[i].window = measuredWindow(d, voice.positionSeconds, divisor);
            if (!grid[i].window)
                return {};
        }
        else
            return {};
    }
    return grid;
}
} // namespace

void LiveControls::invalidatePhase()
{
    session.cancelPhase();
    for (auto &side : decks)
    {
        side.phaseSynced = false;
        side.phaseTicket = 0;
    }
}

void LiveControls::match(Deck id)
{
    auto &d = state(id);
    const auto otherId = id == Deck::a ? Deck::b : Deck::a;
    const auto snapshot = session.snapshot();
    if (!tempoDeckReady(id, snapshot))
        return inform(tr("Carga una pista en el deck para ajustar Sync."));
    if (d.sync || d.shift)
    {
        rearm(id == Deck::a ? "a.pitch" : "b.pitch");
        session.cancelPhase();
        d.sync = d.phaseSynced = false;
        d.phaseTicket = 0;
        d.pitch = .5F;
        return apply(id);
    }
    const auto target = state(otherId).effectiveTempo();
    if (!tempoDeckReady(otherId, snapshot) || !std::isfinite(d.tempo) || d.tempo <= 0 ||
        !std::isfinite(target) || target <= 0)
        return inform(tr("Sync necesita BPM en ambos decks. Marca el tempo con Tap."));
    const auto offset = static_cast<double>(d.bend) + static_cast<double>(d.jogBend);
    const auto choice = tempo::nearest({d.tempo, d.effectiveTempo(), offset, d.range}, target);
    if (!choice)
        return inform(tr("El tempo de referencia supera el rango de pitch disponible."));
    session.cancelPhase();
    state(otherId).sync = false;
    d.pitch = choice->pitch;
    d.range = choice->range;
    d.syncRatio = choice->ratio;
    rearm(id == Deck::a ? "a.pitch" : "b.pitch");
    d.sync = true;
    d.phaseSynced = false;
    d.phaseTicket = 0;
    apply(id);
    for (std::size_t i = 0; i < decks.size(); ++i)
        if (decks[i].reverseHeld || snapshot.decks[i].reversing)
            return inform(tr("Solo BPM · Suelta la reversa antes de alinear."));
    const auto grid = phaseReferences(decks, static_cast<std::size_t>(id), snapshot);
    if (!grid)
        return inform(tr("Solo BPM · Para alinear, revisa las rejillas y desactiva los loops."));
    if (d.sync)
        d.phaseTicket = session.syncPhase(id, *grid);
    if (!d.phaseTicket)
        inform(tr("Solo BPM · Alinea con ambos decks en reproducción estable."));
}

void LiveControls::updatePhase(const audio::Snapshot &snapshot)
{
    for (std::size_t i = 0; i < decks.size(); ++i)
    {
        auto &d = decks[i];
        d.phaseSynced = false;
        if (!d.sync || !d.phaseTicket || d.phaseTicket != snapshot.phaseTicket || !snapshot.aligned)
            continue;
        const auto grid = phaseReferences(decks, i, snapshot);
        if (!grid)
            continue;
        const auto error =
            audio::phaseErrorSeconds(*grid, static_cast<Deck>(i), snapshot, d.speed());
        d.phaseSynced = error && std::abs(*error) <= .010;
    }
}
} // namespace dj::app
