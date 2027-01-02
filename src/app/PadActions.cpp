#include "LiveControls.h"
#include "Text.h"

#include <algorithm>

namespace dj::app
{
auto DeckControls::activePad(std::size_t index) const -> bool
{
    if (index >= pads.size() || mode == PadMode::roll)
        return false;
    return pads[index] || (mode == PadMode::hot && marks[index]) ||
           (mode == PadMode::sampler && (samples[index] || assigned[index].isNotEmpty())) ||
           (mode == PadMode::automatic && sound.loop && loopPadBeats() == kLoopPads[index]);
}
auto DeckControls::rollExceedsLoop(unsigned slot) const -> bool
{
    return sound.loop && audio::rollBeats(slot) > loopBeats + 1.e-8;
}

void LiveControls::releasePads(Deck id)
{
    auto &d = state(id);
    if (d.previousLevel)
        session.setLevel(id, *d.previousLevel);
    d.previousLevel.reset();
    d.heldCuts = 0;
    if (d.mode == PadMode::sampler)
        for (std::size_t i = 0; i < d.pads.size(); ++i)
            if (d.pads[i])
                session.sample(id, static_cast<unsigned>(i), 0., 0., true);
    if (d.mode == PadMode::roll)
        stopHeldRolls(id);
    d.pads.fill(false);
}

void LiveControls::stopHeldRolls(Deck id)
{
    // Keep the physical contacts until release, including during a pause.
    state(id).heldRolls = 0;
    session.stopRoll(id);
}

void LiveControls::releaseRolls()
{
    for (const auto id : {Deck::a, Deck::b})
        if (state(id).mode == PadMode::roll)
            stopHeldRolls(id);
}

void LiveControls::releaseInterruptedPads(Deck id, const audio::DeckSnapshot &track, bool connected)
{
    auto &d = state(id);
    if (d.mode == PadMode::roll)
    {
        if (!connected &&
            (track.rollSlot || std::ranges::any_of(d.pads, [](bool held) { return held; })))
            releasePads(id);
        else if ((d.heldRolls || track.rollSlot) &&
                 (!d.trackReady || track.state != audio::State::playing || !track.playRequested))
            stopHeldRolls(id);
    }
    if (!connected)
    {
        d.audition = false;
        if (d.previousLevel || ((d.mode == PadMode::sampler || d.mode == PadMode::jump) &&
                                std::ranges::any_of(d.pads, [](bool held) { return held; })))
            releasePads(id);
    }
}

void LiveControls::release()
{
    pickups.clear();
    waitingId.clear();
    pickupMessage.clear();
    for (const auto id : {Deck::a, Deck::b})
    {
        auto &d = state(id);
        if (d.audition)
            gesture(id, "cue", false);
        releasePads(id);
        d.buttonContacts.fill(0);
        d.held = d.shift = d.paddleUp = d.paddleDown = false;
        releaseReverse(id);
        cancelTouch(id);
        d.jogDrive = 0;
        d.bend = d.jogBend = 0;
        d.bendStartedMs = 0.;
        d.bendButtons = {};
        apply(id);
    }
}

auto LiveControls::startRoll(Deck id, unsigned slot, bool oneShot) -> bool
{
    const auto &d = state(id);
    const auto snapshot = session.snapshot();
    const auto &track = snapshot.decks[static_cast<std::size_t>(id)];
    if (!snapshot.connected || !tempoDeckReady(id, snapshot) || d.audition ||
        track.state != audio::State::playing || !track.playRequested)
        return false;
    auto timing = d.performanceGrid();
    if (!timing.bpm100)
    {
        inform(tr("Falta el BPM. Usa Rejilla o Tap."));
        return false;
    }
    if (d.rollExceedsLoop(slot))
    {
        inform(tr("Supera el loop activo."));
        return false;
    }
    if (d.sound.loop && d.fixedLoopFallback)
        timing.beatFrames.reset();
    if (session.startRoll(id, d.generation, slot, timing, oneShot))
        return true;
    inform(tr("No se pudo repetir el fragmento. Vuelve a intentarlo."));
    return false;
}

void LiveControls::triggerRoll(Deck id, unsigned slot)
{
    const auto &d = state(id);
    if (d.mode == PadMode::roll && slot < d.pads.size() && !d.heldRolls)
        startRoll(id, slot, true);
}

void LiveControls::rollPad(Deck id, unsigned slot, bool down)
{
    auto &d = state(id);
    if (std::exchange(d.pads[slot], down) == down)
        return;

    if (down)
    {
        if (startRoll(id, slot))
            d.rollOrder[d.heldRolls++] = slot;
        else
            stopHeldRolls(id);
        return;
    }

    const auto end = d.rollOrder.begin() + static_cast<std::ptrdiff_t>(d.heldRolls);
    const auto found = std::find(d.rollOrder.begin(), end, slot);
    if (found == end)
        return;
    const bool wasActive = found + 1 == end;
    std::move(found + 1, end, found);
    --d.heldRolls;
    if (wasActive && (!d.heldRolls || !startRoll(id, d.rollOrder[d.heldRolls - 1])))
        stopHeldRolls(id);
}

// The most recently held cut wins. Moving the fader during a cut changes
// the level restored on release, including when the mode or device changes.
void LiveControls::cut(Deck id, std::size_t index, bool down)
{
    auto &d = state(id);
    const auto saved = d.cutOrder.begin() + static_cast<std::ptrdiff_t>(d.heldCuts);
    const auto found = std::find(d.cutOrder.begin(), saved, index);
    if (found != saved)
    {
        std::move(found + 1, saved, found);
        --d.heldCuts;
    }
    if (down)
    {
        if (!d.previousLevel)
            d.previousLevel = levels[static_cast<std::size_t>(id)];
        d.cutOrder[d.heldCuts++] = index;
    }
    if (d.heldCuts)
        session.setLevel(id, DeckControls::kCutPads[d.cutOrder[d.heldCuts - 1]]);
    else if (d.previousLevel)
    {
        session.setLevel(id, *d.previousLevel);
        d.previousLevel.reset();
    }
}

void LiveControls::shortcut(Deck id, std::size_t index)
{
    if (index == 1)
    {
        if (previous)
            previous(id);
        return;
    }
    const auto current = transport(id);
    if (current.state == audio::State::empty)
        return;
    if (index == 0)
    {
        session.seek(id, state(id).cue);
        session.play(id);
    }
    else
        session.seek(id, current.positionSeconds + (index == 2 ? -5. : 5.));
}

void LiveControls::updateSamples(Deck id)
{
    auto &d = state(id);
    const auto &shelf = session.pads();
    const auto bank = shelf.selected(id);
    for (unsigned slot = 0; slot < d.assigned.size(); ++slot)
    {
        const auto &info = shelf.state(id, slot);
        if (d.sampleBank == bank && d.padRevision[slot] == info.revision)
            continue;
        d.samples[slot] = info.position;
        d.padRevision[slot] = info.revision;
        d.assigned[slot] =
            info.name.isEmpty()
                ? String{}
                : info.name + " · " + String(info.seconds, 2).replaceCharacter('.', ',') + " s";
    }
    d.sampleBank = bank;
}

void LiveControls::chooseBank(Deck id, unsigned bank)
{
    if (static_cast<std::size_t>(id) >= decks.size() || bank >= PadShelf::kBanks)
        return;
    auto &shelf = session.pads();
    if (bank != shelf.selected(id))
    {
        const auto &d = state(id);
        if (std::ranges::any_of(d.pads, [](bool held) { return held; }) ||
            std::ranges::any_of(session.snapshot().decks[static_cast<std::size_t>(id)].sampleActive,
                                [](bool on) { return on; }))
            return inform(tr("Suelta los pads de") + (id == Deck::a ? " A " : " B ") +
                          tr("antes de cambiar de banco."));
        if (!shelf.select(id, bank))
            return inform(tr("Espera a que se libere el Sampler y vuelve a intentarlo."));
    }
    press(id, "sampler");
    updateSamples(id);
}

void LiveControls::pad(Deck id, std::size_t index, bool down)
{
    auto &d = state(id);
    if (index >= d.pads.size())
        return;
    const auto wasHeld = d.mode != PadMode::roll && std::exchange(d.pads[index], down);
    if (!down)
    {
        if (d.mode == PadMode::roll)
            return rollPad(id, static_cast<unsigned>(index), false);
        if (wasHeld && d.mode == PadMode::sampler)
            session.sample(id, static_cast<unsigned>(index), 0., 0., true);
        if (d.previousLevel)
            cut(id, index, false);
        return;
    }
    if (d.mode == PadMode::sampler)
    {
        const auto slot = static_cast<unsigned>(index);
        auto &shelf = session.pads();
        if (shelf.blocked(id) || shelf.state(id, slot).unavailable)
            return inform(tr("Muestra no disponible."));
        if (shelf.state(id, slot).name.isNotEmpty())
        {
            if (!wasHeld && !(d.shift ? shelf.clear(id, slot) : shelf.play(id, slot, true)))
                inform(tr("Espera a que se libere el pad del Sampler."));
            return;
        }
        const auto current = transport(id);
        if (current.state == audio::State::empty)
            return;
        const auto point = shelf.state(id, slot).position.value_or(current.positionSeconds);
        if (!shelf.mark(id, slot, d.shift ? std::nullopt : std::optional{point}))
            return inform(tr("Espera a que termine el guardado del Sampler."));
        updateSamples(id);
    }
    if (d.shift && index >= 4 && (d.mode == PadMode::automatic || d.mode == PadMode::cuts))
        return shortcut(id, index - 4);
    const auto t = transport(id);
    if (t.state == audio::State::empty)
        return;
    switch (d.mode)
    {
    case PadMode::roll:
        return rollPad(id, static_cast<unsigned>(index), true);
    case PadMode::jump:
    {
        if (wasHeld || !tempoDeckReady(id, session.snapshot()))
            return;
        auto timing = d.performanceGrid();
        if (!timing.bpm100)
            return inform(tr("Falta el BPM. Usa Rejilla o Tap."));
        if (d.sound.loop && d.fixedLoopFallback)
            timing.beatFrames.reset();
        if (!session.beatJump(id, d.generation, DeckControls::kJumpPads[index], timing))
            inform(tr("No se pudo saltar. Vuelve a intentarlo."));
        return;
    }
    case PadMode::hot:
        if (!tempoDeckReady(id, session.snapshot()))
            return;
        if (!d.shift && d.marks[index])
            return recallHotCue(id, *d.marks[index], t.durationSeconds);
        if (d.shift)
            d.marks[index].reset();
        else
            d.marks[index] = t.positionSeconds;
        saveMarks(id, index);
        return;
    case PadMode::automatic:
        return loop(id, "loop", DeckControls::kLoopPads[index]);
    case PadMode::cuts:
        return cut(id, index, true);
    case PadMode::sampler:
    {
        auto &mark = d.samples[index];
        if (d.shift)
        {
            session.sample(id, static_cast<unsigned>(index), 0, 0, true);
            mark.reset();
            return;
        }
        if (!mark)
            return;
        const auto length = std::min(t.durationSeconds - *mark, d.tempo > 0 ? 60. / d.tempo : 1.);
        if (length > 0)
            session.sample(id, static_cast<unsigned>(index), *mark, length, true);
        return;
    }
    }
}
} // namespace dj::app
