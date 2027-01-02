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
                     const audio::Snapshot &snapshot, double ratio)
    -> std::optional<audio::PhaseGrid>
{
    audio::PhaseGrid grid{};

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
auto pitchAdjustment(const DeckControls &deck) -> double
{
    const auto index = static_cast<std::size_t>(deck.range);
    if (index >= LiveControls::kRanges.size() || !std::isfinite(deck.pitch))
        return 0.;
    return (deck.pitch * 2 - 1) * LiveControls::kRanges[index];
}

auto speedAdjustment(const DeckControls &deck) -> double
{
    return std::clamp(pitchAdjustment(deck) + static_cast<double>(deck.bend) +
                          static_cast<double>(deck.jogBend),
                      -.6, .6);
}
} // namespace

auto DeckControls::nominalSpeed() const -> double
{
    return 1. + std::clamp(pitchAdjustment(*this), -.6, .6);
}

auto DeckControls::speed() const -> float { return static_cast<float>(1 + speedAdjustment(*this)); }
auto DeckControls::effectiveTempo() const -> double
{
    return std::fma(tempo, speedAdjustment(*this), tempo);
}

auto LiveControls::followBlocker(Deck id) const -> juce::String
{
    if (id != Deck::a && id != Deck::b)
        return tr("Elige el deck A o B.");
    if (follower)
        return tr("Desactiva primero el seguimiento actual.");
    const auto view = session.snapshot();
    if (!view.connected)
        return tr("Conecta una salida de audio.");
    const auto capture = session.captureStatus().state;
    if (capture == audio::CaptureState::waiting || capture == audio::CaptureState::recording)
        return tr("Espera a que termine la captura de Compases.");
    for (std::size_t i = 0; i < decks.size(); ++i)
    {
        const auto &d = decks[i];
        const auto &voice = view.decks[i];
        if (!tempoDeckReady(static_cast<Deck>(i), view))
            return tr("Carga una pista en ambos decks.");
        if (!std::isfinite(d.tempo) || d.tempo <= 0.)
            return tr("Faltan BPM. Usa Rejilla o Tap.");
        if (voice.state != audio::State::playing || !voice.playRequested)
            return tr("Reproduce ambos decks.");
        if (voice.confirmedLoop || d.sound.loop || d.heldRolls || voice.rollSlot)
            return tr("Desactiva Loop o Roll.");
        if (voice.commandPending || voice.spinning || voice.reversing || d.touch || d.reverseHeld ||
            d.audition || d.bend != 0.F || d.jogBend != 0.F)
            return tr("Espera a que ambos decks estén estables.");
    }
    const auto i = static_cast<std::size_t>(id);
    const auto &d = decks[i];
    if (!tempo::nearest({d.tempo, d.effectiveTempo(), 0., d.range}, decks[1U - i].effectiveTempo()))
        return tr("El tempo de referencia supera el rango de pitch disponible.");
    return {};
}

void LiveControls::toggleFollow(Deck id)
{
    if (follower == id)
        return stopFollowing();
    const auto reject = [this](const juce::String &reason)
    {
        inform(reason);
        juce::AccessibilityHandler::postAnnouncement(
            reason, juce::AccessibilityHandler::AnnouncementPriority::medium);
    };
    if (const auto blocker = followBlocker(id); blocker.isNotEmpty())
        return reject(blocker);
    const auto i = static_cast<std::size_t>(id);
    auto &d = decks[i];
    auto &other = decks[1U - i];
    const auto choice =
        tempo::nearest({d.tempo, d.effectiveTempo(), 0., d.range}, other.effectiveTempo());
    if (!choice)
        return;
    const auto view = session.snapshot();
    const auto grid = phaseReferences(decks, i, view, choice->ratio);
    followTicket = session.startFollow(id, grid);
    if (!followTicket)
        return reject(tr("No se pudo iniciar el seguimiento. Revisa ambos decks."));
    session.cancelPhase();
    follower = id;
    other.sync = false;
    d.followPending = d.sync = true;
    d.phaseSynced = false;
    d.phaseTicket = 0;
    d.pitch = choice->pitch;
    d.range = choice->range;
    d.syncRatio = choice->ratio;
    rearm(id == Deck::a ? "a.pitch" : "b.pitch");
    apply(id);
    if (grid)
        d.phaseTicket = session.syncPhase(id, *grid);
}

void LiveControls::stopFollowing()
{
    if (!follower)
        return;
    auto &d = state(*follower);
    rearm(*follower == Deck::a ? "a.pitch" : "b.pitch");
    session.cancelFollow();
    session.cancelPhase();
    d.sync = d.phaseSynced = d.followPending = d.following = d.correcting = false;
    d.syncRatio = 1.;
    d.phaseTicket = 0;
    follower.reset();
}

void LiveControls::followPitch(Deck changed)
{
    if (!follower)
        return;
    auto &d = state(*follower);
    const auto &other = state(changed);
    if (other.sound.loop || other.heldRolls || other.reverseHeld)
        return stopFollowing();
    if (changed == *follower)
        return;
    const auto match = tempo::position({d.tempo, d.effectiveTempo(), 0., d.range},
                                       other.effectiveTempo() * d.syncRatio);
    if (!match)
    {
        stopFollowing();
        return inform(tr("Seguimiento detenido. Tempo fuera de rango."));
    }
    if (d.pitch == match->pitch && d.range == match->range)
        return;
    d.pitch = match->pitch;
    d.range = match->range;
    rearm(*follower == Deck::a ? "a.pitch" : "b.pitch");
    apply(*follower);
}

void LiveControls::updateFollow(const audio::Snapshot &view)
{
    if (!follower)
        return;
    const auto i = static_cast<std::size_t>(*follower);
    auto &d = decks[i];
    if (!view.connected || !d.sync || !decks[0].trackReady || !decks[1].trackReady)
        return stopFollowing();
    if (view.follow.ticket != followTicket)
        return;
    if (!view.follow.active)
        return stopFollowing();
    d.followPending = false;
    d.following = true;
    d.phaseSynced = view.follow.aligned;
    d.correcting = view.follow.correcting;
    session.refreshFollow(followTicket, phaseReferences(decks, i, view, d.syncRatio));
}

void LiveControls::invalidatePhase()
{
    stopFollowing();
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
    if (d.shift)
    {
        if (follower == id)
            stopFollowing();
        else if (d.phaseTicket)
            session.cancelPhase();
        rearm(id == Deck::a ? "a.pitch" : "b.pitch");
        d.sync = d.phaseSynced = false;
        d.phaseTicket = 0;
        d.pitch = .5F;
        return apply(id);
    }
    if (follower == id)
        return;
    const auto target = state(otherId).effectiveTempo();
    if (!tempoDeckReady(otherId, snapshot) || !std::isfinite(d.tempo) || d.tempo <= 0 ||
        !std::isfinite(target) || target <= 0)
        return inform(tr("Sync necesita BPM en ambos decks. Marca el tempo con Tap."));
    const auto offset = static_cast<double>(d.bend) + static_cast<double>(d.jogBend);
    const auto choice = tempo::nearest({d.tempo, d.effectiveTempo(), offset, d.range}, target);
    if (!choice)
        return inform(tr("El tempo de referencia supera el rango de pitch disponible."));
    stopFollowing();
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
    const auto grid = phaseReferences(decks, static_cast<std::size_t>(id), snapshot, d.syncRatio);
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
        if (d.following || d.followPending)
            continue;
        d.phaseSynced = false;
        if (!d.sync || !d.phaseTicket || d.phaseTicket != snapshot.phaseTicket || !snapshot.aligned)
            continue;
        const auto grid = phaseReferences(decks, i, snapshot, d.syncRatio);
        if (!grid)
            continue;
        const auto error = audio::phaseErrorSeconds(*grid, static_cast<Deck>(i), snapshot,
                                                    d.speed(), decks[1U - i].speed());
        d.phaseSynced = error && std::abs(*error) <= .010;
    }
}
} // namespace dj::app
