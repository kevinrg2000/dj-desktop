#include "LiveControls.h"
#include "Text.h"
#include "domain/BeatGrid.h"

#include <algorithm>
#include <cmath>

namespace dj::app
{
void DeckControls::useWaveform(const TrackInfo &t)
{
    detectedReady = true;
    detected = t.waveform->bpm;
    sourceRate = t.sampleRate;
    if (!t.waveform->beatFrames.empty() && detected >= 30. && detected <= 300.)
    {
        measuredGrid = {static_cast<int>(std::lround(detected * 100.)),
                        t.waveform->firstBeatFrame,
                        {t.waveform, &t.waveform->beatFrames}};
    }
    const auto anchor =
        t.waveform->firstBeatFrame ? t.waveform->firstBeatFrame : t.waveform->pulseFrame;
    if (anchor && t.sampleRate > 0 && t.waveform->beatFrames.empty())
        detectedAnchor = static_cast<double>(*anchor) / t.sampleRate;
    tempo = gridTempo.value_or(detected);
}

auto LiveControls::tempoDeckReady(Deck id, const audio::Snapshot &snapshot) const -> bool
{
    const auto i = static_cast<std::size_t>(id);
    const auto &d = decks[i];
    const auto &deck = snapshot.decks[i];
    return d.trackReady && d.generation == session.loadGeneration(id) &&
           d.generation == deck.loadGeneration && deck.state != audio::State::empty;
}

void LiveControls::startReverse(Deck id)
{
    auto &d = state(id);
    const auto snapshot = session.snapshot();
    const auto &deck = snapshot.decks[static_cast<std::size_t>(id)];
    if (!snapshot.connected || !tempoDeckReady(id, snapshot) || !deck.playRequested || d.touch ||
        d.audition || !session.reverse(id, true))
        return;
    d.reverseHeld = true;
    invalidatePhase();
}

void LiveControls::releaseReverse(Deck id)
{
    if (std::exchange(state(id).reverseHeld, false))
        session.reverse(id, false);
}

void LiveControls::tap(Deck id)
{
    if (!tempoDeckReady(id, session.snapshot()))
        return inform(tr("Carga una pista en el deck para marcar el tempo."));
    auto &d = state(id);
    const auto previousTempo = d.tempo;
    const auto wasTapped = d.tappedTempo;
    const auto now = tapClock ? tapClock() : juce::Time::getMillisecondCounterHiRes();
    const auto delta = d.lastTap ? now - *d.lastTap : 0;
    if (d.shift || delta < 200 || delta > 2000)
    {
        d.intervals = 0;
        d.tapSum = 0;
        if (d.shift)
        {
            d.tappedTempo = false;
            d.tempo = d.gridTempo.value_or(d.detected);
        }
        else
            inform(tr("Tap BPM · Pulsa al ritmo al menos cuatro veces."));
    }
    else
    {
        if (d.intervals == 8)
        {
            d.tapSum *= 0.875;
            --d.intervals;
        }
        d.tapSum += delta;
        ++d.intervals;
        if (d.intervals >= 3)
        {
            d.tappedTempo = true;
            d.tempo = 60000.0 * d.intervals / d.tapSum;
        }
    }
    if (d.shift)
        d.lastTap.reset();
    else
        d.lastTap = now;
    if (d.tempo != previousTempo || wasTapped != d.tappedTempo)
    {
        session.invalidateCaptureGrid(id);
        invalidatePhase();
    }
    apply(id);
}
auto LiveControls::setTargetBpm(Deck id, std::uint64_t generation, int bpm100) -> bool
{
    if (id != Deck::a && id != Deck::b)
        return false;
    auto &d = state(id);
    if (!generation || generation != d.generation || !tempoDeckReady(id, session.snapshot()) ||
        !std::isfinite(d.tempo) || d.tempo <= 0.)
    {
        inform(tr("Comprueba la pista y marca su tempo con Tap o Rejilla."));
        return false;
    }
    if (d.bend != 0 || d.jogBend != 0 || d.touch || d.followingWheel)
    {
        inform(tr("Suelta el plato y el bend antes de ajustar los BPM."));
        return false;
    }
    const auto match = tempo::position({d.tempo, d.effectiveTempo(), 0., d.range}, bpm100 / 100.);
    if (bpm100 < grid::kMinBpm100 || bpm100 > grid::kMaxBpm100 || !match)
    {
        const auto low = std::max(30., std::ceil(d.tempo * 50. - 1.e-9) / 100.);
        const auto high = std::min(300., std::floor(d.tempo * 150. + 1.e-9) / 100.);
        inform(tr("Escribe un tempo entre ") + juce::String(low, 2) + tr(" y ") +
               juce::String(high, 2) + tr(" BPM."));
        return false;
    }
    session.cancelPhase();
    for (auto &side : decks)
        if (!side.following && !side.followPending)
            side.sync = false;
    d.range = match->range;
    movePitch(id, match->pitch);
    return true;
}

void LiveControls::nudgePitch(Deck id, int steps)
{
    if (steps == 0)
        return;
    constexpr double kFineSpeedStep = 0.0001;
    const auto &d = state(id);
    const auto extent = kRanges[static_cast<std::size_t>(d.range)];
    movePitch(id, d.pitch + steps * kFineSpeedStep / (2.0 * extent));
}

auto DeckControls::finePitchDistance() const -> double
{
    const auto span = 2.0 * LiveControls::kRanges[static_cast<std::size_t>(range)];
    // One hundredth of a BPM, or 0.01 percentage points before tempo detection.
    return (std::isfinite(tempo) && tempo > 0. ? .01 / tempo : .0001) / span;
}

void LiveControls::stepPitch(Deck id, int steps)
{
    const auto &d = state(id);
    movePitch(id, d.pitch + steps * d.finePitchDistance());
}

void LiveControls::centerPitch(Deck id) { movePitch(id, .5); }

void LiveControls::movePitch(Deck id, double position)
{
    if (!std::isfinite(position) || (id != Deck::a && id != Deck::b))
        return;
    rearm(id == Deck::a ? "a.pitch" : "b.pitch");
    manualPitch(id, std::clamp(position, 0.0, 1.0));
}
void LiveControls::gridTempo(Deck id, std::optional<double> bpm, std::optional<double> anchor)
{
    auto &d = state(id);
    d.tappedTempo = false;
    d.gridTempo = bpm;
    d.gridAnchor = anchor;
    invalidatePhase();
    d.tempo = bpm.value_or(d.detected);
    d.lastTap.reset();
    d.intervals = 0;
    d.tapSum = 0;
    apply(id);
}

void LiveControls::cue(Deck id, bool down)
{
    auto &d = state(id);
    if (down && d.shift)
    {
        if (!d.audition && tempoDeckReady(id, session.snapshot()))
            d.cue = 0.;
        return;
    }
    if (down)
        cancelTouch(id);
    const auto deck = transport(id);
    if (!down && d.audition)
    {
        session.returnToCue(id, d.cue);
        d.audition = false;
    }
    else if (down && deck.playRequested)
    {
        session.returnToCue(id, d.cue);
    }
    else if (down && deck.state != audio::State::empty)
    {
        if (std::abs(deck.positionSeconds - d.cue) > .03)
            d.cue = deck.positionSeconds;
        else if (session.snapshot().connected)
        {
            d.audition = true;
            session.play(id);
        }
    }
}
} // namespace dj::app
