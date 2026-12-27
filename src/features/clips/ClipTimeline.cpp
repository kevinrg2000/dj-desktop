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
    refreshSelection();
}

auto ClipTimeline::laneRect(int laneIndex) const -> juce::Rectangle<int>
{
    const auto height = std::max(0, getHeight() - kRuler);
    const auto top = height * laneIndex / kLanes;
    const auto bottom = height * (laneIndex + 1) / kLanes;
    return {kGutter, kRuler + top, std::max(0, getWidth() - kGutter - 3), bottom - top};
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
        lanes[i].setBounds(4, y, 24, height);
        levels[i].setBounds(32, y, 44, height);
        mutes[i].setBounds(80, y, 27, height);
    }
    hitLevel.setBounds(4, 2, kGutter - 8, kRuler - 4);
}

auto ClipTimeline::trackEnd() const -> int { return studio.project().bars * clips::kBar; }
auto ClipTimeline::viewStart() const -> int { return bar > 0 ? (bar - 1) * clips::kBar : 0; }
auto ClipTimeline::viewEnd() const -> int { return bar > 0 ? bar * clips::kBar : trackEnd(); }

auto ClipTimeline::xAt(int tick) const -> float
{
    return static_cast<float>(kGutter) +
           static_cast<float>((tick - viewStart()) * laneRect(0).getWidth()) /
               static_cast<float>(viewEnd() - viewStart());
}

auto ClipTimeline::tickAt(int x) const -> int
{
    return viewStart() + std::clamp((x - kGutter) * (viewEnd() - viewStart()) /
                                        std::max(1, laneRect(0).getWidth()),
                                    0, viewEnd() - viewStart());
}

auto ClipTimeline::quantize(int tick) const -> int
{
    return std::clamp((tick + step / 2) / step * step, 0, trackEnd());
}

auto ClipTimeline::selected() const -> int
{
    const auto &parts = studio.project().parts;
    const auto found = std::ranges::find_if(parts,
                                            [this](const clips::Part &part)
                                            {
                                                return part.lane == currentLane &&
                                                       cursor >= part.start &&
                                                       cursor < part.start + part.length;
                                            });
    return found == parts.end() ? -1 : static_cast<int>(found - parts.begin());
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
    setDescription(description);
    refreshMixControls();
    if (onSelection)
        onSelection();
    repaint();
}

void ClipTimeline::updateProject(bool changedProject)
{
    const auto previousPattern = pattern;
    pattern = studio.project().patternId;
    const auto differentPattern = previousPattern != pattern;
    if (drag && (changedProject || drag->version != studio.version()))
        cancelDrag(issue(Placement::changed), true);
    if (stroke && (changedProject || differentPattern || stroke->version != studio.version()))
        cancelStroke();
    if (changedProject || differentPattern)
    {
        currentLane = cursor = 0;
        pendingSelection.reset();
        if (bar > 0)
            updateVisibleBar(1);
    }
    updateVisibleBar(std::min(bar, studio.project().bars));
    cursor = std::clamp(cursor, viewStart(), viewEnd());
    if (pendingSelection && !studio.busy())
    {
        const auto part = *pendingSelection;
        pendingSelection.reset();
        if (std::ranges::find(studio.project().parts, part) != studio.project().parts.end())
            return setCursor(part.start, part.lane);
    }
    refreshSelection();
}

void ClipTimeline::setSnap(int tickStep)
{
    cancelStroke();
    step = std::clamp(tickStep, 1, clips::kBar);
    refreshSelection();
}

void ClipTimeline::setTool(int mode)
{
    cancelDrag();
    cancelStroke();
    tool = static_cast<Tool>(std::clamp(mode, 0, 2));
    refreshSelection();
    if (isShowing())
        grabKeyboardFocus();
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
    cancelDrag();
    cancelStroke();
    updateVisibleBar(std::clamp(oneBased, 0, studio.project().bars));
    if (cursor < viewStart() || (cursor >= viewEnd() && cursor < trackEnd()))
        cursor = viewStart();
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
    cancelStroke();
    if (drag && drag->replace >= 0)
        cancelDrag(tr("Movimiento cancelado."));
    repaint();
}

void ClipTimeline::visibilityChanged()
{
    if (isVisible())
        return;
    cancelDrag();
    cancelStroke();
}

void ClipTimeline::commit(const clips::Part &part, int replace)
{
    const auto result = placement(part, replace);
    if (result != Placement::available)
    {
        if (onNotice)
            onNotice(issue(result), true);
        return;
    }
    if (studio.place(part, replace))
        pendingSelection = part;
}

void ClipTimeline::addClip(int clip)
{
    if (juce::isPositiveAndBelow(clip, static_cast<int>(studio.project().clips.size())))
        commit({clip, currentLane, quantize(cursor), 0,
                studio.project().clips[static_cast<std::size_t>(clip)].ticks()},
               -1);
}

void ClipTimeline::duplicateSelected()
{
    const auto index = selected();
    if (index < 0 || studio.busy() || drag || stroke)
        return;
    auto copy = studio.project().parts[static_cast<std::size_t>(index)];
    copy.start += copy.length;
    commit(copy, -1);
}

void ClipTimeline::cutSelected(int from, int to)
{
    const auto i = selected();
    if (i >= 0 && !studio.busy() && studio.cut(i, from, to))
        setCursor(to, currentLane);
}

void ClipTimeline::undo()
{
    cancelStroke();
    if (!studio.busy())
        studio.undo();
}
void ClipTimeline::redo()
{
    cancelStroke();
    if (!studio.busy())
        studio.redo();
}

void ClipTimeline::moveSelected(int direction, int laneDelta)
{
    const auto i = selected();
    if (i < 0)
        return setCursor(quantize(cursor + direction * step), currentLane + laneDelta);
    auto part = studio.project().parts[static_cast<std::size_t>(i)];
    part.start += direction * step;
    part.lane = std::clamp(part.lane + laneDelta, 0, kLanes - 1);
    commit(part, i);
}

} // namespace dj::ui
