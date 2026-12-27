#include "features/clips/ClipTimeline.h"

#include "app/ClipStudio.h"
#include "app/Text.h"

#include <utility>

namespace dj::ui
{
namespace
{
auto bankPrefix(std::uint64_t version) -> juce::String
{
    return "clips-bank:" + juce::String{version} + ":";
}
} // namespace

auto clipBankDrag(std::uint64_t version, int clip) -> juce::String
{
    return bankPrefix(version) + juce::String{clip};
}

auto ClipTimeline::keyPressed(const juce::KeyPress &key) -> bool
{
    if (key.isKeyCode(juce::KeyPress::escapeKey) && (drag || stroke))
    {
        cancelStroke();
        cancelDrag(tr("Movimiento cancelado."));
        return true;
    }
    const auto code = key.getKeyCode();
    if (code == juce::KeyPress::returnKey && (tool != Tool::select || bankSelection >= 0))
    {
        if (tool == Tool::select)
            addClip(bankSelection);
        else if (cursor < trackEnd())
        {
            beginStroke();
            if (stroke)
                applyBrush({cursor, currentLane});
            finishStroke();
        }
        return true;
    }
    const auto movingCursor = key.getModifiers().isShiftDown() || tool != Tool::select;
    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
    {
        const auto direction = code == juce::KeyPress::leftKey ? -1 : 1;
        if (movingCursor)
            moveCursor(direction);
        else
            moveSelected(direction, 0);
    }
    else if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey)
    {
        const auto direction = code == juce::KeyPress::upKey ? -1 : 1;
        if (movingCursor)
            setCursor(cursor, currentLane + direction);
        else
            moveSelected(0, direction);
    }
    else if (code == juce::KeyPress::homeKey || code == juce::KeyPress::endKey)
        setCursor(code == juce::KeyPress::homeKey ? 0 : trackEnd(), currentLane);
    else if ((code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey) &&
             selected() >= 0)
    {
        const auto part = studio.project().parts[static_cast<std::size_t>(selected())];
        cutSelected(part.start, part.start + part.length);
    }
    else
        return false;
    return true;
}

void ClipTimeline::mouseDown(const juce::MouseEvent &event)
{
    if (event.x < kGutter || event.x >= laneRect(0).getRight())
        return;
    if (isShowing())
        grabKeyboardFocus();
    const auto row = laneAt(event.y);
    const auto rawTick = tickAt(event.x);
    if (event.mods.isPopupMenu() && row >= 0)
    {
        setCursor(rawTick, row);
        if (const auto part = selected(); part >= 0)
            editLevel(row, part);
        return;
    }
    if (!event.mods.isLeftButtonDown())
        return;
    if (tool != Tool::select && row >= 0)
    {
        setCursor(rawTick, row);
        if (tool == Tool::paint && selected() < 0 && !studio.wave(bankSelection))
        {
            if (onNotice)
                onNotice(tr("Elige una toma del banco para pintar."), true);
            return;
        }
        beginStroke();
        extendStroke(event.position.toInt());
        return;
    }
    const auto targetLane = row < 0 ? currentLane : row;
    setCursor(rawTick, targetLane);
    const auto i = selected();
    if (i < 0 || row < 0 || studio.busy())
        return setCursor(quantize(rawTick), targetLane);
    const auto part = studio.project().parts[static_cast<std::size_t>(i)];
    const auto last = std::max(part.start, (part.start + part.length - 1) / step * step);
    setCursor(std::clamp(quantize(rawTick), part.start, last), targetLane);
    drag = Drag{part, part, i, rawTick - part.start, studio.version()};
}

auto ClipTimeline::placement(clips::Part part, int replace) const -> Placement
{
    if (studio.busy())
        return Placement::busy;
    if (part.start < 0 || part.start > trackEnd() - part.length)
        return Placement::outside;
    if (!studio.wave(part.clip))
        return Placement::unavailable;
    return clips::fits(studio.project(), part, replace) ? Placement::available
                                                        : Placement::occupied;
}

auto ClipTimeline::issue(Placement result) -> juce::String
{
    switch (result)
    {
    case Placement::available:
        return {};
    case Placement::outside:
        return tr("Fuera de la duración del patrón.");
    case Placement::occupied:
        return tr("Ese espacio está ocupado. Prueba otro carril.");
    case Placement::unavailable:
        return tr("La toma no está disponible.");
    case Placement::changed:
        return tr("El montaje cambió. Vuelve a seleccionar el clip.");
    case Placement::busy:
        return tr("Espera a que termine la operación anterior.");
    }
    return {};
}

void ClipTimeline::preview(juce::Point<int> pointer)
{
    if (!drag)
        return;
    if (drag->version != studio.version())
        return cancelDrag(issue(Placement::changed), true);
    auto target = drag->source;
    const auto rawStart = tickAt(pointer.x) - drag->grab;
    target.start = quantize(rawStart);
    const auto row = laneAt(pointer.y);
    target.lane = row < 0 ? drag->source.lane : row;
    const auto outside = row < 0 || !laneRect(target.lane).contains(pointer) || rawStart < 0 ||
                         rawStart > trackEnd() - target.length;
    const auto result = outside ? Placement::outside : placement(target, drag->replace);
    drag->target = target;
    drag->result = result;
    drag->previewed = true;
    if (onPreview)
        onPreview(result == Placement::available
                      ? tr("Destino · carril ") + juce::String{target.lane + 1} + tr(" · ") +
                            clipPosition(target.start)
                      : issue(result),
                  result != Placement::available);
    repaint();
}

void ClipTimeline::cancelDrag(const juce::String &message, bool error)
{
    if (!std::exchange(drag, std::nullopt))
        return;
    if (onPreview)
        onPreview({}, false);
    if (message.isNotEmpty() && onNotice)
        onNotice(message, error);
    repaint();
}

void ClipTimeline::finishDrag()
{
    if (!drag)
        return;
    const auto decision = *drag;
    cancelDrag();
    if (!decision.previewed || decision.version != studio.version())
        return;
    if (decision.result != Placement::available)
    {
        if (onNotice)
            onNotice(issue(decision.result), true);
    }
    else if (decision.replace < 0 || decision.target != decision.source)
        commit(decision.target, decision.replace);
}

void ClipTimeline::mouseDrag(const juce::MouseEvent &event)
{
    if (!event.mouseWasDraggedSinceMouseDown())
        return;
    if (stroke)
        extendStroke(event.position.toInt());
    else
        preview(event.position.toInt());
}

void ClipTimeline::mouseUp(const juce::MouseEvent &event)
{
    if (stroke)
    {
        if (event.mouseWasDraggedSinceMouseDown())
            extendStroke(event.position.toInt());
        return finishStroke();
    }
    if (event.mouseWasDraggedSinceMouseDown())
        preview(event.position.toInt());
    finishDrag();
}

auto ClipTimeline::bankClip(const SourceDetails &details) const -> int
{
    const auto text = details.description.toString();
    const auto prefix = bankPrefix(studio.version());
    if (!text.startsWith(prefix))
        return -1;
    const auto suffix = text.substring(prefix.length());
    const auto index = suffix.getIntValue();
    return suffix == juce::String{index} && studio.wave(index) ? index : -1;
}

auto ClipTimeline::isInterestedInDragSource(const SourceDetails &event) -> bool
{
    return !studio.busy() && bankClip(event) >= 0;
}

void ClipTimeline::itemDragMove(const SourceDetails &event)
{
    const auto index = bankClip(event);
    if (index < 0 || studio.busy())
        return;
    if (!drag)
    {
        const auto length = studio.project().clips[static_cast<std::size_t>(index)].ticks();
        const clips::Part sample{index, 0, 0, 0, length};
        drag = Drag{sample, sample, -1, 0, studio.version()};
    }
    preview(event.localPosition);
}

void ClipTimeline::itemDragExit(const SourceDetails &) { cancelDrag(); }

void ClipTimeline::itemDropped(const SourceDetails &event)
{
    if (!isInterestedInDragSource(event))
        return cancelDrag(issue(Placement::changed), true);
    itemDragMove(event);
    finishDrag();
}
} // namespace dj::ui
