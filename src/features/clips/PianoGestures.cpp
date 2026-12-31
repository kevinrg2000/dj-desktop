#include "features/clips/PianoScore.h"

#include "app/ClipStudio.h"
#include "app/Text.h"

#include <cmath>

namespace dj::ui
{
auto PianoScore::error(clips::Part part, int replace) const -> juce::String
{
    const auto &project = studio.project();
    if (!editable())
        return tr("Espera a que Compases termine el trabajo actual.");
    if (!juce::isPositiveAndBelow(part.clip, static_cast<int>(project.clips.size())))
        return tr("Elige una toma del Banco.");
    if (!studio.wave(part.clip))
        return tr("La toma no está disponible.");
    if (part.semitones < -clips::kOctave || part.semitones > clips::kOctave ||
        !clips::validNote(pitch(part)))
        return tr("Elige una nota dentro de una octava de la referencia.");
    if (part.offset < 0 || part.length < 1 ||
        part.offset + part.length > project.clips[static_cast<std::size_t>(part.clip)].ticks())
        return tr("La duración supera el material disponible de la toma.");
    if (part.start < 0 || part.start + part.length > end())
        return tr("La nota queda fuera del patrón.");
    if (!clips::fits(project, part, replace))
        return tr("Ya hay una nota en ese tramo del carril.");
    return {};
}

void PianoScore::submit(clips::Part part, int replace)
{
    if (const auto reason = error(part, replace); reason.isNotEmpty())
    {
        if (onNotice)
            onNotice(reason, true);
        return;
    }
    if (studio.place(part, replace))
        pending = part;
}

void PianoScore::remove()
{
    cancel();
    if (const auto index = find(selection); editable() && index >= 0)
    {
        auto draft = studio.project();
        if (clips::removeParts(draft, std::span(&index, 1)))
            studio.edit(std::move(draft));
    }
}

void PianoScore::changeDuration(int steps)
{
    cancel();
    if (auto part = selected(); part && steps != part->length)
    {
        part->length = steps;
        submit(*part, find(selection));
    }
}

void PianoScore::cancel()
{
    if (!gesture)
        return;
    gesture.reset();
    if (onPreview)
        onPreview({}, false);
    repaint();
}

void PianoScore::focusLost(FocusChangeType)
{
    cancel();
    repaint();
}

auto PianoScore::pressedMode(const clips::Part &part, const juce::MouseEvent &event) const
    -> GestureMode
{
    const auto width = static_cast<float>(getWidth());
    const auto x = static_cast<float>(event.x);
    const auto zone = std::min(9.F, stepWidth(getWidth()) * .26F);
    if (event.mods.isCommandDown())
        return GestureMode::copy;
    if (event.mods.isAltDown() && std::abs(x - xAt(part.start, getWidth())) < zone)
        return GestureMode::left;
    const auto right = xAt(part.start + part.length, getWidth());
    return right <= width && std::abs(x - right) <= zone ? GestureMode::right : GestureMode::move;
}

void PianoScore::mouseDown(const juce::MouseEvent &event)
{
    if (!event.mods.isLeftButtonDown() || event.x < kKeysWidth)
        return;
    if (isShowing())
        grabKeyboardFocus();
    tick = tickAt(event.x);
    note = noteAt(event.y);
    const auto index = cursorPart(tick, note);
    if (index >= 0)
        select(index);
    else
        selection.reset();
    if (editable())
    {
        const auto part = index >= 0 ? *selection : clips::Part{take, currentLane,       tick, 0, 1,
                                                                100,  note - reference()};
        const auto mode = index < 0 ? GestureMode::insert : pressedMode(part, event);
        gesture = Gesture{part, part, event.getPosition(), studio.version(), index, mode};
    }
    update();
}

void PianoScore::mouseDrag(const juce::MouseEvent &event)
{
    if (!gesture || !event.mouseWasDraggedSinceMouseDown() || stepWidth(getWidth()) <= 0.F)
        return;
    if (gesture->version != studio.version())
        return cancel();
    auto &drag = *gesture;
    drag.moved = true;
    const auto delta = event.getPosition() - drag.origin;
    const auto dx = juce::roundToInt(static_cast<float>(delta.x) / stepWidth(getWidth()));
    const auto dy = juce::roundToInt(static_cast<float>(delta.y) / kRowHeight);
    drag.draft = drag.original;
    auto &part = drag.draft;
    switch (drag.mode)
    {
    case GestureMode::insert:
    case GestureMode::right:
        part.length = std::max(1, part.length + dx);
        break;
    case GestureMode::left:
    {
        const auto shift = std::clamp(dx, -part.offset, part.length - 1);
        part.start += shift;
        part.offset += shift;
        part.length -= shift;
        break;
    }
    case GestureMode::move:
    case GestureMode::copy:
        part.start += dx;
        part.semitones -= dy;
        break;
    }
    const auto reason = error(part, drag.mode == GestureMode::copy ? -1 : drag.index);
    if (onPreview)
        onPreview(reason.isEmpty() ? partCaption(part) : reason, reason.isNotEmpty());
    repaint();
}

void PianoScore::mouseUp(const juce::MouseEvent &event)
{
    if (event.mouseWasDraggedSinceMouseDown())
        mouseDrag(event);
    if (!gesture)
        return;
    const auto finished = *gesture;
    cancel();
    if (finished.version != studio.version())
        return;
    if (finished.mode == GestureMode::insert ||
        (finished.moved && finished.draft != finished.original))
        submit(finished.draft, finished.mode == GestureMode::copy ? -1 : finished.index);
}

void PianoScore::placeAtCursor()
{
    if (const auto index = cursorPart(tick, note); index >= 0)
        select(index);
    else
        submit({take, currentLane, tick, 0, 1, 100, note - reference()});
}

void PianoScore::moveByKey(int dx, int dy, bool length)
{
    if (auto part = selected())
    {
        if (length)
            return changeDuration(part->length + dx);
        part->start += dx;
        part->semitones += dy;
        return submit(*part, find(selection));
    }
    tick = std::clamp(tick + dx, 0, end() - 1);
    note = std::clamp(note + dy, low, high);
    update(true);
}

void PianoScore::duplicate()
{
    if (auto part = selected())
    {
        part->start += part->length;
        submit(*part);
    }
}

auto PianoScore::keyPressed(const juce::KeyPress &key) -> bool
{
    using Key = juce::KeyPress;
    const auto code = key.getKeyCode();
    if (code == Key::escapeKey)
    {
        if (gesture)
        {
            cancel();
            if (onNotice)
                onNotice(tr("Gesto cancelado."), false);
        }
        else
        {
            selection.reset();
            update();
        }
        return true;
    }
    if (gesture)
        return code != Key::tabKey;
    if (key.getModifiers().isCommandDown())
    {
        if (code != 'd' && code != 'D')
            return false;
        duplicate();
        return true;
    }
    const int dx = (code == Key::rightKey) - (code == Key::leftKey);
    const int dy = (code == Key::upKey) - (code == Key::downKey);
    if (dx || dy)
        moveByKey(dx, dy, key.getModifiers().isShiftDown() && dx != 0);
    else if (code == Key::returnKey)
        placeAtCursor();
    else if (code == Key::deleteKey || code == Key::backspaceKey)
        remove();
    else if (code == Key::homeKey || code == Key::endKey)
    {
        setBar(bar());
        tick += code == Key::endKey ? clips::kBar - 1 : 0;
        selection.reset();
        update(true);
    }
    else
        return false;
    return true;
}
} // namespace dj::ui
