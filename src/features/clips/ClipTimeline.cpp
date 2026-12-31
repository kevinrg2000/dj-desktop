#include "features/clips/ClipTimeline.h"

#include "app/ClipStudio.h"
#include "app/Text.h"

#include <algorithm>

namespace dj::ui
{
auto clipPosition(int tick) -> juce::String
{
    if (tick == clips::kEnd)
        return tr("Fin");
    return juce::String{tick / clips::kBar + 1} + "." + juce::String{(tick % clips::kBar) / 4 + 1} +
           "." + juce::String{tick % 4 + 1};
}

ClipTimeline::ClipTimeline(app::ClipStudio &model)
    : studio(model), pattern(model.project().patternId)
{
    remapSelection();
    setComponentID("clips-timeline");
    setTitle(tr("Rejilla de compases"));
    setWantsKeyboardFocus(true);
    for (std::size_t i = 0; i < lanes.size(); ++i)
    {
        auto &button = lanes[i];
        button.setComponentID("clips-lane-" + juce::String{static_cast<int>(i + 1)});
        style::describeButton(button,
                              tr("Seleccionar carril ") + juce::String{static_cast<int>(i + 1)});
        button.setColour(juce::TextButton::buttonOnColourId, style::kText);
        button.setColour(juce::TextButton::textColourOnId, style::kWell);
        button.onClick = [this, i] { setCursor(cursor, static_cast<int>(i)); };
        addAndMakeVisible(button);
        const auto suffix = juce::String{static_cast<int>(i + 1)};
        auto &level = levels[i];
        level.setComponentID("clips-lane-level-" + suffix);
        style::describeButton(level, tr("Nivel del carril ") + suffix);
        level.onClick = [this, i] { editLevel(static_cast<int>(i)); };
        addAndMakeVisible(level);
        auto &mute = mutes[i];
        mute.setComponentID("clips-lane-mute-" + suffix);
        style::describeButton(mute, tr("Silenciar carril ") + suffix);
        mute.onClick = [this, i] { setMuted(static_cast<int>(i)); };
        addAndMakeVisible(mute);
    }
    hitLevel.setComponentID("clips-hit-level");
    style::describeButton(hitLevel, tr("Intensidad del clip seleccionado"));
    hitLevel.onClick = [this]
    {
        if (const auto part = selected(); part >= 0)
            editLevel(currentLane, part);
    };
    addChildComponent(hitLevel);
    updateLaneNames();
    refreshSelection();
}

auto ClipTimeline::laneRect(int laneIndex) const -> juce::Rectangle<int>
{
    const auto height = std::max(0, getHeight() - kRuler);
    const auto top = height * laneIndex / kLanes;
    const auto bottom = height * (laneIndex + 1) / kLanes;
    return {gutter(), kRuler + top, std::max(0, getWidth() - gutter() - 3), bottom - top};
}

auto ClipTimeline::laneAt(int y) const -> int
{
    for (auto i = 0; i < kLanes; ++i)
        if (y >= laneRect(i).getY() && y < laneRect(i).getBottom())
            return i;
    return -1;
}

void ClipTimeline::resized()
{
    for (std::size_t i = 0; i < lanes.size(); ++i)
    {
        const auto lane = laneRect(static_cast<int>(i));
        const auto height = std::clamp(lane.getHeight() - 4, 0, 30);
        const auto y = lane.getCentreY() - height / 2;
        lanes[i].setBounds(4, y, laneButtonWidth, height);
        levels[i].setBounds(laneButtonWidth + 8, y, 44, height);
        mutes[i].setBounds(laneButtonWidth + 56, y, 27, height);
    }
    hitLevel.setBounds(4, 2, gutter() - 8, kRuler - 4);
}

auto ClipTimeline::trackEnd() const -> int { return studio.project().bars * clips::kBar; }
auto ClipTimeline::viewStart() const -> int { return bar > 0 ? (bar - 1) * clips::kBar : 0; }
auto ClipTimeline::viewEnd() const -> int { return bar > 0 ? bar * clips::kBar : trackEnd(); }

auto ClipTimeline::xAt(int tick) const -> float
{
    return static_cast<float>(gutter()) +
           static_cast<float>((tick - viewStart()) * laneRect(0).getWidth()) /
               static_cast<float>(viewEnd() - viewStart());
}

auto ClipTimeline::tickAt(int x) const -> int
{
    return viewStart() + std::clamp((x - gutter()) * (viewEnd() - viewStart()) /
                                        std::max(1, laneRect(0).getWidth()),
                                    0, viewEnd() - viewStart());
}

auto ClipTimeline::quantize(int tick) const -> int
{
    return std::clamp((tick + step / 2) / step * step, 0, trackEnd());
}

void ClipTimeline::updateLaneNames()
{
    int width = kLaneButtonWidth;
    for (std::size_t i = 0; i < lanes.size(); ++i)
    {
        const auto name = clipText(studio.project().laneNames[i]);
        const auto number = juce::String(static_cast<int>(i + 1));
        const auto display = name == "Carril " + number ? number : name;
        lanes[i].setButtonText(display);
        lanes[i].setTitle(tr("Seleccionar carril ") + name);
        lanes[i].setTooltip(name);
        if (display != number)
            width = std::max(
                width,
                juce::GlyphArrangement::getStringWidthInt(style::font(13.F, true), display) + 16);
    }
    width = std::min(width, 126);
    if (width != laneButtonWidth)
    {
        laneButtonWidth = width;
        resized();
    }
}

void ClipTimeline::refreshSelection()
{
    for (std::size_t i = 0; i < lanes.size(); ++i)
        lanes[i].setToggleState(static_cast<int>(i) == currentLane, juce::dontSendNotification);
    const auto i = selected();
    const auto &project = studio.project();
    auto description =
        tr("Carril ") + juce::String{currentLane + 1} + tr(" · ") + clipPosition(cursor);
    if (i >= 0)
        description +=
            tr(" · ") + clipText(project
                                     .clips[static_cast<std::size_t>(
                                         project.parts[static_cast<std::size_t>(i)].clip)]
                                     .name);
    if (selectionCount() > 1)
        description += tr(" · ") + selectionStatus();
    setDescription(description);
    refreshMixControls();
    if (onSelection)
        onSelection();
    repaint();
}

void ClipTimeline::updateProject(bool changedProject)
{
    updateLaneNames();
    const auto previousPattern = pattern;
    pattern = studio.project().patternId;
    const auto differentPattern = previousPattern != pattern;
    if (changedProject || differentPattern || (press && press->version != studio.version()) ||
        (drag && drag->version != studio.version()) ||
        (stroke && stroke->version != studio.version()))
        cancelGesture();
    if (changedProject || differentPattern)
    {
        currentLane = cursor = 0;
        pendingSelection.reset();
        chosen.clear();
        selectionAnchor.reset();
        if (bar > 0)
            updateVisibleBar(1);
    }
    remapSelection();
    updateVisibleBar(std::min(bar, studio.project().bars));
    cursor = std::clamp(cursor, viewStart(), viewEnd());
    const auto present = [this](const clips::Part &part)
    { return std::ranges::find(studio.project().parts, part) != studio.project().parts.end(); };
    if (pendingSelection && !studio.busy())
    {
        auto pending = std::move(*pendingSelection);
        pendingSelection.reset();
        if (!pending.empty() && std::ranges::all_of(pending, present))
        {
            chosen = std::move(pending);
            const auto &anchor = chosen.front();
            selectionAnchor = anchor;
            currentLane = anchor.lane;
            cursor = std::clamp(anchor.start, viewStart(), viewEnd());
        }
    }
    const auto &parts = studio.project().parts;
    std::vector<clips::Part> surviving;
    for (const auto &prior : chosen)
    {
        const auto found = std::ranges::find_if(parts,
                                                [prior](clips::Part part)
                                                {
                                                    part.gain = prior.gain;
                                                    return part == prior;
                                                });
        if (found != parts.end())
            surviving.push_back(*found);
    }
    chosen = std::move(surviving);
    if (selectionAnchor)
    {
        const auto match = std::ranges::find_if(
            chosen, [this](const auto &part)
            { return part.lane == selectionAnchor->lane && part.start == selectionAnchor->start; });
        if (match != chosen.end())
            selectionAnchor = *match;
        else if (!chosen.empty())
            selectionAnchor = chosen.front();
        else
            selectionAnchor.reset();
    }
    refreshSelection();
}

void ClipTimeline::setSnap(int tickStep)
{
    cancelGesture();
    step = std::clamp(tickStep, 1, clips::kBar);
    refreshSelection();
}

void ClipTimeline::updateVisibleBar(int oneBased)
{
    if (bar == oneBased)
        return;
    bar = oneBased;
    if (onBarChanged)
        onBarChanged(bar);
}

void ClipTimeline::setBar(int oneBased)
{
    cancelGesture();
    updateVisibleBar(std::clamp(oneBased, 0, studio.project().bars));
    if (cursor < viewStart() || (cursor >= viewEnd() && cursor < trackEnd()))
        cursor = viewStart();
    refreshSelection();
}

void ClipTimeline::returnFromPiano(int lane, std::optional<int> changedBar,
                                   std::optional<clips::Part> part)
{
    int position = cursor;
    if (part && selectionCount() < 2 && (chosen.empty() || chosen.front() != *part))
    {
        chosen = {*part};
        selectionAnchor = *part;
        position = part->start;
    }
    currentLane = lane;
    if (changedBar)
        updateVisibleBar(*changedBar);
    cursor = std::clamp(position, viewStart(), viewEnd());
    refreshSelection();
}

void ClipTimeline::refreshPlayhead()
{
    const auto tick = studio.previewTick();
    if (tick != playhead)
    {
        playhead = tick;
        repaint();
    }
}

void ClipTimeline::setCursor(int value, int laneIndex)
{
    cursor = std::clamp(value, 0, trackEnd());
    currentLane = std::clamp(laneIndex, 0, kLanes - 1);
    if (bar > 0)
        updateVisibleBar(std::min(cursor / clips::kBar + 1, studio.project().bars));
    refreshSelection();
}

void ClipTimeline::moveCursor(int steps)
{
    setCursor(quantize(cursor + steps * step), currentLane);
}

void ClipTimeline::focusGained(FocusChangeType) { repaint(); }
void ClipTimeline::focusLost(FocusChangeType)
{
    cancelGesture();
    repaint();
}

void ClipTimeline::visibilityChanged()
{
    if (!isVisible())
        cancelGesture();
}

void ClipTimeline::cutSelected(int from, int to)
{
    const auto i = selected();
    if (i < 0 || studio.busy())
        return;
    auto draft = studio.project();
    if (!clips::cut(draft, i, from, to))
        return;
    const auto remaining = std::ranges::find_if(
        draft.parts, [&](const clips::Part &part)
        { return part.lane == currentLane && to >= part.start && to < part.start + part.length; });
    std::vector<clips::Part> next;
    if (remaining != draft.parts.end())
        next.push_back(*remaining);
    if (studio.cut(i, from, to))
    {
        pendingSelection = std::move(next);
        setCursor(to, currentLane);
    }
}

void ClipTimeline::undo()
{
    cancelGesture();
    if (!studio.busy())
        studio.undo();
}
void ClipTimeline::redo()
{
    cancelGesture();
    if (!studio.busy())
        studio.redo();
}

} // namespace dj::ui
