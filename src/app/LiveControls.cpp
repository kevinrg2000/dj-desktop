#include "LiveControls.h"
#include "Text.h"

#include <algorithm>
#include <cmath>

namespace dj::app
{
namespace
{
auto centred(float value) -> float { return std::abs(value - 0.5F) < 0.005F ? 0.5F : value; }

void resetTrackControls(Session &session, audio::Deck id, DeckControls &deck,
                        std::uint64_t generation)
{
    if (deck.previousLevel)
        session.setLevel(id, *deck.previousLevel);
    session.protectPlatter(id, false);
    if (deck.mode == PadMode::roll)
        session.stopRoll(id);
    for (unsigned slot = 0; slot < deck.pads.size(); ++slot)
    {
        if (deck.mode == PadMode::sampler && deck.pads[slot])
            session.sample(id, slot, 0, 0, true);
        session.pads().mark(id, slot, false);
    }
    const auto sound = deck.sound;
    const auto pfl = deck.pfl;
    const auto scratch = deck.scratch;
    deck = {};
    deck.pfl = pfl;
    deck.scratch = scratch;
    deck.generation = generation;
    deck.sound = sound;
    deck.sound.loop = false;
    deck.sound.loopStart = deck.sound.loopEnd = 0;
}

void noteManualTrackControl(Session &session, audio::Deck id, DeckControls &deck)
{
    if (!session.noteDeckEdit(id))
        return;
    const auto generation = session.loadGeneration(id);
    if (deck.generation != generation)
        resetTrackControls(session, id, deck, generation);
}

auto speedAdjustment(const DeckControls &deck) -> double
{
    const auto extent = LiveControls::kRanges[static_cast<std::size_t>(deck.range)];
    return std::clamp((deck.pitch * 2 - 1) * extent + static_cast<double>(deck.bend) +
                          static_cast<double>(deck.jogBend),
                      -.6, .6);
}
} // namespace

auto DeckControls::speed() const -> float { return static_cast<float>(1 + speedAdjustment(*this)); }
auto DeckControls::effectiveTempo() const -> double
{
    return std::fma(tempo, speedAdjustment(*this), tempo);
}

void LiveControls::inform(const String &message)
{
    notice = message;
    noticeAt = juce::Time::getMillisecondCounterHiRes();
}
void LiveControls::apply(Deck id)
{
    auto &d = state(id);
    for (std::size_t i = 0; i < decks.size(); ++i)
    {
        auto &side = decks[i];
        const auto target = decks[1U - i].effectiveTempo() * side.syncRatio;
        if (side.sync && (target <= 0. || !std::isfinite(target) || side.tempo <= 0. ||
                          std::abs(side.effectiveTempo() - target) > .001))
        {
            session.cancelPhase();
            side.sync = false;
        }
        if (!side.sync)
        {
            side.phaseSynced = false;
            side.phaseTicket = 0;
            side.syncRatio = 1.;
        }
    }
    if (d.sound.loop && d.tempo > 0)
    {
        const auto beats = d.loopLengthBeats();
        // Snap arithmetic noise, without quantising manual or truncated intervals.
        const auto fraction = std::round(beats * 32.) / 32.;
        const auto actual = std::abs(fraction - beats) < 1.e-8 ? fraction : beats;
        if (d.loopBeats != actual)
            d.clippedPadBeats.reset();
        d.loopBeats = actual;
    }
    else
        d.clippedPadBeats.reset();
    d.sound.speed = d.speed();
    d.sound.fx = d.held || d.locked || d.paddleUp || d.paddleDown;
    d.sound.bpm =
        d.tempo > 0 ? std::clamp(static_cast<float>(d.effectiveTempo()), 30.F, 300.F) : 120.F;
    if (!session.performance(id, d.sound))
    {
        d.sound.loop = false;
        inform(tr("Ajuste rechazado. Revisa el intervalo de la pista."));
    }
}
void LiveControls::applyMonitor() { session.monitor(decks[0].pfl, decks[1].pfl, cueMix, cueGain); }
void LiveControls::update(const ViewState &view)
{
    pollMarks();
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (now - noticeAt > 3000)
        notice.clear();
    if (now - pickupAt > 3500)
        pickupMessage.clear();
    if (monitor && !view.monitorAvailable)
    {
        decks[0].pfl = decks[1].pfl = false;
        applyMonitor();
    }
    monitor = view.monitorAvailable;
    for (std::size_t i = 0; i < decks.size(); ++i)
    {
        auto &d = decks[i];
        const auto &t = view.tracks[i];
        const auto id = static_cast<Deck>(i);
        if (d.generation != t.generation)
        {
            rearm(i == 0 ? "a.pitch" : "b.pitch");
            decks[0].sync = decks[1].sync = false;
            resetTrackControls(session, id, d, t.generation);
            apply(id);
        }
        for (unsigned slot = 0; slot < d.assigned.size(); ++slot)
        {
            const auto &assignment = session.pads().state(id, slot);
            const auto &name = assignment.name;
            if (d.padRevision[slot] != assignment.revision)
            {
                d.padRevision[slot] = assignment.revision;
                if (name.isNotEmpty() || d.assigned[slot].isNotEmpty())
                {
                    d.samples[slot].reset();
                    d.assigned[slot] =
                        name.isEmpty()
                            ? juce::String{}
                            : name + " · " +
                                  juce::String(assignment.seconds, 2).replaceCharacter('.', ',') +
                                  " s";
                }
            }
        }
        const auto &deck = view.engine.decks[i];
        const auto wasReady = d.trackReady;
        d.trackReady = d.generation && deck.loadGeneration == d.generation && !t.loading &&
                       t.error.isEmpty() && deck.state != audio::State::empty;
        if (!wasReady && d.trackReady)
            restoreMarks(id, t, deck.durationSeconds);
        if (!d.detectedReady && t.waveform && d.trackReady)
        {
            d.useWaveform(t);
            apply(id);
        }
        if (d.vinylHeld && (!view.engine.connected || !validTouch(id)))
            cancelTouch(id);
        if (!deck.commandPending && !deck.spinning)
        {
            if (d.spinLaunched || wheelClock() - d.releaseMs > 75.)
                d.followingWheel = false;
            d.spinLaunched = false;
        }
        releaseInterruptedPads(id, deck, view.engine.connected);
    }
    updatePhase(view.engine);
    updatePlatters();
}
void LiveControls::dispatch(const String &id, float value)
{
    if (!std::isfinite(value))
        return;
    rearm(id);
    routeAction(id, value);
}
void LiveControls::routeAction(const String &id, float value)
{
    if (id.startsWith("a.") || id.startsWith("b."))
        channel(id.startsWith("a.") ? Deck::a : Deck::b, id.substring(2), value);
    else
        global(id, value);
}
void LiveControls::global(const String &id, float value)
{
    const auto absolute = std::clamp(value, 0.F, 1.F);
    if (id == "browse" && browse)
        return browse(static_cast<int>(std::clamp(value, -64.F, 64.F)) *
                      (decks[0].shift || decks[1].shift ? 5 : 1));
    if (id == "browsePress" && value > 0 && pressBrowse)
        return pressBrowse();
    if (id == "cross")
        return session.setCrossfader(cross = centred(absolute));
    if (id == "master")
        return session.master(master = absolute);
    if (id == "cueMix" || id == "cueGain")
    {
        (id == "cueMix" ? cueMix : cueGain) = absolute;
        return applyMonitor();
    }
    constexpr std::array effects{"hpf", "lpf", "flanger", "echo", "reverb", "phaser"};
    const auto it =
        std::find_if(effects.begin(), effects.end(), [&](const char *key) { return id == key; });
    for (const auto deck : {Deck::a, Deck::b})
    {
        auto &s = state(deck).sound;
        if (id == "wet")
            s.wet = absolute;
        else if (id == "beats")
            s.beats = std::clamp(s.beats * std::exp2(std::clamp(value, -7.F, 7.F)), 0.0625F, 8.F);
        else if (it != effects.end() && value > 0)
            s.effect = static_cast<audio::Effect>(it - effects.begin());
        else
            return;
        apply(deck);
    }
}
void LiveControls::channel(Deck id, const String &name, float value)
{
    auto &d = state(id);
    const auto absolute = std::clamp(value, 0.F, 1.F);
    const auto bipolar = centred(absolute) * 2 - 1;
    if (name == "level")
    {
        levels[static_cast<std::size_t>(id)] = absolute;
        if (d.previousLevel)
            d.previousLevel = absolute;
        else
            session.setLevel(id, absolute);
        return;
    }
    if (name == "jog")
        return jog(id, value);
    if (name == "high")
        d.sound.high = bipolar;
    else if (name == "low")
        d.sound.low = bipolar;
    else if (name == "mid")
        d.sound.mid = bipolar;
    else if (name == "gain")
        d.sound.gain = 1 + bipolar;
    else if (name == "filter")
        d.sound.filter = bipolar;
    else if (name == "pitch")
        return manualPitch(id, centred(absolute));
    else
        return gesture(id, name, value > 0);
    apply(id);
}

void LiveControls::manualPitch(Deck id, double position)
{
    auto &d = state(id);
    if (position != d.pitch || d.sync)
    {
        noteManualTrackControl(session, id, d);
        session.cancelPhase();
        for (auto &channel : decks)
        {
            channel.phaseSynced = false;
            channel.phaseTicket = 0;
        }
    }
    d.pitch = position;
    d.sync = false;
    apply(id);
}

void LiveControls::gesture(Deck id, const String &name, bool down)
{
    auto &d = state(id);
    if (name == "shift")
    {
        if (down)
        {
            clearJog(id);
            d.followingWheel = false;
            if (d.spinLaunched)
                cancelTouch(id);
        }
        d.shift = down;
        return;
    }
    if (name == "touch")
        return touch(id, down);
    if (name == "touchCancel")
        return cancelTouch(id);
    if (down && (name == "play" || name == "brake"))
        cancelTouch(id);
    if (name.startsWith("pad") && name.length() == 4 && name[3] >= '1' && name[3] <= '8')
        return pad(id, static_cast<std::size_t>(name[3] - '1'), down);
    if (name == "fxHold")
    {
        d.held = down;
        return apply(id);
    }
    if (name == "bendPlus" || name == "bendMinus")
        return bendTempo(id, name == "bendPlus", down);
    if (name == "cue")
    {
        if (down && !d.shift && d.mode == PadMode::roll && transport(id).playRequested)
            stopHeldRolls(id);
        return cue(id, down);
    }
    if (!down)
        return;
    constexpr std::array shortcuts{"stutter", "previous", "back5", "forward5"};
    const auto action =
        std::ranges::find_if(shortcuts, [&](const char *key) { return name == key; });
    if (action != shortcuts.end())
        return shortcut(id, static_cast<std::size_t>(action - shortcuts.begin()));
    press(id, name);
}

void LiveControls::press(Deck id, const String &name)
{
    auto &d = state(id);
    if (name == "load" && load)
        return load(id);
    if (name == "play" || name == "brake")
    {
        if (d.audition)
        {
            if (name == "brake")
                return cue(id, false);
            d.audition = false;
            return;
        }
        if (name == "brake" || transport(id).playRequested)
        {
            if (d.mode == PadMode::roll)
                stopHeldRolls(id);
            session.pause(id);
        }
        else if (name == "play")
            session.play(id);
        return;
    }
    if (name == "loop" || name == "half" || name == "double")
        return loop(id, name);
    if (name == "tap")
        return tap(id);
    if (name == "keyLock")
    {
        d.sound.keyLock = !d.sound.keyLock;
        return apply(id);
    }
    if (name == "range")
    {
        rearm(id == Deck::a ? "a.pitch" : "b.pitch");
        session.cancelPhase();
        d.sync = false;
        d.range = (d.range + 1) % static_cast<int>(kRanges.size());
        return apply(id);
    }
    if (name == "sync")
        return match(id);
    if (name == "scratch")
    {
        d.scratch = !d.scratch;
        if (!d.scratch)
            return cancelTouch(id);
        // A touch can arrive before the mode button in the same MIDI batch.
        return beginVinylHold(id);
    }
    constexpr std::array modes{"hot", "auto", "cuts", "sampler", "jump", "roll"};
    const auto mode = std::ranges::find_if(modes, [&](const char *key) { return name == key; });
    if (mode != modes.end())
    {
        const auto requested = static_cast<PadMode>(mode - modes.begin());
        if (requested != d.mode)
        {
            noteManualTrackControl(session, id, d);
            releasePads(id);
            d.mode = requested;
            if ((requested == PadMode::jump || requested == PadMode::roll) && d.trackReady &&
                !d.performanceGrid().bpm100)
                inform(tr("Falta el BPM. Usa Rejilla o Tap."));
        }
        return;
    }
    if (name == "fxLock")
    {
        d.locked = !d.locked;
        apply(id);
    }
    if (name == "pfl")
    {
        if (!monitor)
            return inform(tr("En Salida, elige audífonos USB o la preescucha 3–4."));
        d.pfl = !d.pfl;
        applyMonitor();
    }
}
} // namespace dj::app
