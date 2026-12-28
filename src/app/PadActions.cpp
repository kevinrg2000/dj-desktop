#include "LiveControls.h"
#include "Text.h"

#include <algorithm>

namespace dj::app
{
auto DeckControls::activePad(std::size_t index) const -> bool
{
    if (index >= pads.size())
        return false;
    return pads[index] || (mode == PadMode::hot && marks[index]) ||
           (mode == PadMode::sampler && samples[index]) ||
           (mode == PadMode::automatic && sound.loop && loopPadBeats() == kLoopPads[index]);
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
    d.pads.fill(false);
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

void LiveControls::pad(Deck id, std::size_t index, bool down)
{
    auto &d = state(id);
    if (index >= d.pads.size())
        return;
    const auto wasHeld = std::exchange(d.pads[index], down);
    if (!down)
    {
        if (wasHeld && d.mode == PadMode::sampler)
            session.sample(id, static_cast<unsigned>(index), 0., 0., true);
        if (d.previousLevel)
            cut(id, index, false);
        return;
    }
    if (d.shift && index >= 4 && (d.mode == PadMode::automatic || d.mode == PadMode::cuts))
        return shortcut(id, index - 4);
    const auto t = transport(id);
    if (t.state == audio::State::empty)
        return;
    switch (d.mode)
    {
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
            return session.seek(id, *d.marks[index]);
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
            mark = t.positionSeconds;
        const auto length = std::min(t.durationSeconds - *mark, d.tempo > 0 ? 60. / d.tempo : 1.);
        if (length > 0)
            session.sample(id, static_cast<unsigned>(index), *mark, length, true);
        return;
    }
    }
}
} // namespace dj::app
