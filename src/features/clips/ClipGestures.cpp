#include "features/clips/ClipTimeline.h"

#include "app/ClipStudio.h"
#include "app/Text.h"

#include <algorithm>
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
    return clipBankDrag(version, std::span(&clip, 1));
}

auto clipBankDrag(std::uint64_t version, std::span<const int> clips) -> juce::String
{
    juce::StringArray indices;
    for (const auto clip : clips)
        indices.add(juce::String(clip));
    return bankPrefix(version) + indices.joinIntoString(",");
}

auto ClipTimeline::keyPressed(const juce::KeyPress &key) -> bool
{
    const auto code = key.getKeyCode();
    const auto mods = key.getModifiers();
    if (key.isKeyCode(juce::KeyPress::escapeKey))
    {
        if (press || drag || stroke)
            cancelGesture();
        else if (!chosen.empty())
        {
            chosen.clear();
            selectionAnchor.reset();
            refreshSelection();
        }
        else
            return false;
    }
    else if (mods.isCommandDown() && (code == 'a' || code == 'A'))
    {
        chosen = studio.project().parts;
        selectionAnchor = chosen.empty() ? std::nullopt : std::optional{chosen.front()};
        refreshSelection();
    }
    else if (mods.isCommandDown() && (code == 'd' || code == 'D'))
        duplicateSelected();
    else if (code == juce::KeyPress::returnKey && !bankSelection.empty())
        addClips(bankSelection);
    else if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey)
    {
        const auto direction = code == juce::KeyPress::leftKey ? -1 : 1;
        if (mods.isShiftDown())
            moveCursor(direction);
        else
            moveSelected(direction, 0);
    }
    else if (code == juce::KeyPress::upKey || code == juce::KeyPress::downKey)
    {
        const auto direction = code == juce::KeyPress::upKey ? -1 : 1;
        if (mods.isShiftDown())
            setCursor(cursor, currentLane + direction);
        else
            moveSelected(0, direction);
    }
    else if (code == juce::KeyPress::homeKey || code == juce::KeyPress::endKey)
        setCursor(code == juce::KeyPress::homeKey ? 0 : trackEnd(), currentLane);
    else if (code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)
        deleteSelected();
    else
        return false;
    return true;
}

void ClipTimeline::setHint(bool over)
{
    if (over != std::exchange(overPart, over) && onSelection)
        onSelection();
}

void ClipTimeline::mouseMove(const juce::MouseEvent &event)
{
    const auto point = event.position.toInt();
    const auto index = partAt(point);
    setTrimHover(index, trimEdgeAt(index, point, event.mods));
    setHint(index >= 0);
}
void ClipTimeline::mouseExit(const juce::MouseEvent &)
{
    if (!trim)
        setTrimHover(-1, {});
    setHint(!chosen.empty());
}

void ClipTimeline::mouseDown(const juce::MouseEvent &event)
{
    if (event.x < gutter() || event.x >= laneRect(0).getRight())
        return;
    if (isShowing())
        grabKeyboardFocus();
    const auto point = event.position.toInt();
    if (event.mods.isPopupMenu())
    {
        if (const auto part = partAt(point); part >= 0)
        {
            selectAt(point, {});
            editLevel(currentLane, part);
        }
    }
    else if (event.mods.isLeftButtonDown())
        press = Press{point, event.mods, studio.version(), partAt(point)};
}

void ClipTimeline::cancelGesture()
{
    press.reset();
    if (std::exchange(trim, std::nullopt) && onPreview)
        onPreview({}, false);
    setTrimHover(-1, {});
    framing = false;
    selectionFrame = {};
    cancelStroke();
    cancelDrag();
    repaint();
}

void ClipTimeline::beginGesture()
{
    auto &start = *press;
    start.started = true;
    if (start.modifiers.isAltDown())
        beginStroke(true);
    else if (start.part < 0 && start.modifiers.isCommandDown())
        beginStroke(false);
    else if (start.part < 0)
        framing = true;
    else if (const auto edge = trimEdgeAt(start.part, start.origin, start.modifiers))
        beginTrim(*edge);
    else if (studio.ready() && !studio.busy())
    {
        auto indices = selectedIndices();
        if (std::ranges::find(indices, start.part) == indices.end())
            indices = {start.part};
        const auto &part = studio.project().parts[static_cast<std::size_t>(start.part)];
        drag = Drag{.indices = std::move(indices),
                    .version = start.version,
                    .reference = start.part,
                    .grab = tickAt(start.origin.x) - part.start,
                    .copy = start.modifiers.isCommandDown()};
    }
    if (stroke)
        extendStroke(start.origin);
}

void ClipTimeline::selectArea(juce::Point<int> pointer)
{
    if (!press->modifiers.isShiftDown())
        chosen.clear();
    for (const auto &part : studio.project().parts)
        if (partBounds(part).intersects(selectionFrame.toFloat()) &&
            std::ranges::find(chosen, part) == chosen.end())
            chosen.push_back(part);
    const auto anchor = partAt(pointer);
    if (anchor >= 0)
        selectionAnchor = studio.project().parts[static_cast<std::size_t>(anchor)];
    else
        selectionAnchor = chosen.empty() ? std::nullopt : std::optional{chosen.front()};
    refreshSelection();
}

void ClipTimeline::mouseDrag(const juce::MouseEvent &event)
{
    if (!press || !event.mouseWasDraggedSinceMouseDown())
        return;
    if (press->version != studio.version())
        return cancelGesture();
    if (!press->started)
        beginGesture();
    const auto point = event.position.toInt();
    if (stroke)
        extendStroke(point);
    else if (trim)
        previewTrim(point.x);
    else if (drag)
        preview(point);
    else if (framing)
    {
        selectionFrame = juce::Rectangle<int>(press->origin, point);
        selectionFrame.setSize(std::max(1, selectionFrame.getWidth()),
                               std::max(1, selectionFrame.getHeight()));
        repaint();
    }
}

void ClipTimeline::mouseUp(const juce::MouseEvent &event)
{
    if (!press || press->version != studio.version())
        return cancelGesture();
    const auto point = event.position.toInt();
    if (event.mouseWasDraggedSinceMouseDown())
        mouseDrag(event);
    if (!press || press->version != studio.version())
        return cancelGesture();
    if (!press->started)
        selectAt(point, press->modifiers);
    else if (stroke)
        finishStroke();
    else if (trim)
        finishTrim();
    else if (drag)
        finishDrag();
    else if (framing)
        selectArea(point);
    cancelGesture();
    mouseMove(event);
}

auto ClipTimeline::collision(const Drag &proposal) const -> std::optional<clips::Part>
{
    const auto &parts = studio.project().parts;
    for (const auto &target : proposal.targets)
        for (std::size_t index = 0; index < parts.size(); ++index)
        {
            const auto &other = parts[index];
            if (target.lane != other.lane || target.start >= other.start + other.length ||
                other.start >= target.start + target.length)
                continue;
            if (proposal.copy || std::ranges::find(proposal.indices, static_cast<int>(index)) ==
                                     proposal.indices.end())
                return clips::Part{.lane = target.lane,
                                   .start = std::max(target.start, other.start)};
        }
    return {};
}

auto ClipTimeline::placement(const Drag &proposal) const -> Placement
{
    if (studio.busy())
        return Placement::busy;
    if (proposal.targets.empty())
        return Placement::unavailable;
    for (const auto &target : proposal.targets)
    {
        if (target.lane < 0 || target.lane >= kLanes || target.start < 0 ||
            target.start > trackEnd() - target.length)
            return Placement::outside;
        if (!studio.wave(target.clip))
            return Placement::unavailable;
    }
    return collision(proposal) ? Placement::occupied : Placement::available;
}

auto ClipTimeline::issue(Placement result) -> juce::String
{
    switch (result)
    {
    case Placement::available:
        return {};
    case Placement::outside:
        return tr("El grupo no cabe en el patrón");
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

void ClipTimeline::bankTargets(Drag &proposal) const
{
    proposal.targets.clear();
    auto start = proposal.start;
    const auto &clips = studio.project().clips;
    for (const auto index : proposal.bank)
    {
        if (!juce::isPositiveAndBelow(index, static_cast<int>(clips.size())))
        {
            proposal.targets.clear();
            return;
        }
        const auto length = clips[static_cast<std::size_t>(index)].ticks();
        proposal.targets.push_back({index, proposal.lane, start, 0, length});
        start += length;
    }
}

void ClipTimeline::preview(juce::Point<int> pointer)
{
    if (!drag)
        return;
    auto &proposal = *drag;
    if (proposal.version != studio.version())
        return cancelDrag(issue(Placement::changed), true);
    const auto row = laneAt(pointer.y);
    proposal.start = quantize(tickAt(pointer.x));
    proposal.lane = row;
    if (proposal.reference < 0)
        bankTargets(proposal);
    else
        groupTargets(proposal, pointer);
    const auto outside = row < 0 || !laneRect(row).contains(pointer);
    proposal.result = outside ? Placement::outside : placement(proposal);
    proposal.message =
        proposal.result == Placement::available ? dragStatus(proposal) : issue(proposal.result);
    if (proposal.result == Placement::outside && !proposal.bank.empty())
        proposal.message = tr("Coloca el cursor antes o amplía el patrón.");
    if (proposal.result == Placement::occupied)
        if (const auto hit = collision(proposal))
            proposal.message = tr("Ocupado · carril ") + juce::String(hit->lane + 1) + " · " +
                               clipPosition(hit->start);
    if (onPreview)
        onPreview(proposal.message, proposal.result != Placement::available);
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
    auto decision = std::move(*drag);
    cancelDrag();
    if (decision.version != studio.version())
        return;
    if (decision.result != Placement::available)
    {
        if (onNotice)
            onNotice(decision.message, true);
        return;
    }
    if (decision.reference >= 0)
        return editGroup(decision.indices, decision.tickDelta, decision.laneDelta, decision.copy);
    auto draft = studio.project();
    if (clips::insertClips(draft, decision.bank, decision.start, decision.lane))
        commitDraft(std::move(draft), std::move(decision.targets));
}

auto ClipTimeline::bankClips(const SourceDetails &details) const -> std::vector<int>
{
    const auto text = details.description.toString();
    const auto prefix = bankPrefix(studio.version());
    if (!text.startsWith(prefix) || text.length() > prefix.length() + clips::kMaxBankSize * 4)
        return {};
    const auto tokens = juce::StringArray::fromTokens(text.substring(prefix.length()), ",", {});
    std::vector<int> indices;
    for (const auto &token : tokens)
    {
        const auto index = token.getIntValue();
        if (token != juce::String{index} || !studio.wave(index) ||
            (!indices.empty() && index <= indices.back()))
            return {};
        indices.push_back(index);
    }
    return indices;
}

auto ClipTimeline::isInterestedInDragSource(const SourceDetails &event) -> bool
{
    return !studio.busy() && !bankClips(event).empty();
}

void ClipTimeline::itemDragMove(const SourceDetails &event)
{
    auto indices = bankClips(event);
    if (indices.empty() || studio.busy())
        return cancelDrag();
    if (!drag || drag->reference >= 0 || drag->bank != indices)
        drag = Drag{.bank = std::move(indices), .version = studio.version()};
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
