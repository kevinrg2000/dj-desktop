#include "features/clips/ClipTimeline.h"

#include "app/ClipStudio.h"
#include "app/Text.h"

#include <algorithm>

namespace dj::ui
{
auto ClipTimeline::trimZone(const clips::Part &part, TrimEdge edge) const -> juce::Rectangle<float>
{
    const bool left = edge == TrimEdge::left;
    if (left ? part.start < viewStart() : part.start + part.length > viewEnd())
        return {};
    auto bounds = partBounds(part);
    const auto width = std::min(6.F, bounds.getWidth() / 3.F);
    return left ? bounds.removeFromLeft(width) : bounds.removeFromRight(width);
}

auto ClipTimeline::trimEdgeAt(int index, juce::Point<int> point, juce::ModifierKeys modifiers) const
    -> std::optional<TrimEdge>
{
    if (index < 0 || chosen.size() > 1 || modifiers.isCommandDown() || modifiers.isAltDown() ||
        modifiers.isShiftDown() || modifiers.isPopupMenu() || !studio.ready() || studio.busy())
        return {};
    const auto &part = studio.project().parts[static_cast<std::size_t>(index)];
    if (!studio.wave(part.clip))
        return {};
    for (const auto edge : {TrimEdge::left, TrimEdge::right})
        if (trimZone(part, edge).contains(point.toFloat()))
            return edge;
    return {};
}

void ClipTimeline::setTrimHover(int index, std::optional<TrimEdge> edge)
{
    if (trim)
        return;
    setMouseCursor(edge ? juce::MouseCursor::LeftRightResizeCursor
                        : juce::MouseCursor::NormalCursor);
    if (index != trimHover)
    {
        trimHover = index;
        repaint();
    }
}

void ClipTimeline::beginTrim(TrimEdge edge)
{
    const auto index = press->part;
    const auto &project = studio.project();
    const auto &part = project.parts[static_cast<std::size_t>(index)];
    const auto end = part.start + part.length;
    const auto length = project.clips[static_cast<std::size_t>(part.clip)].ticks();
    auto first = std::max(0, part.start - part.offset);
    auto last = std::min(trackEnd(), part.start + length - part.offset);
    for (const auto &other : project.parts)
    {
        if (other.lane != part.lane)
            continue;
        if (other.start + other.length <= part.start)
            first = std::max(first, other.start + other.length);
        if (other.start >= end)
            last = std::min(last, other.start);
    }
    trim = edge == TrimEdge::left ? Trim{part, part, edge, index, first, end - 1}
                                  : Trim{part, part, edge, index, part.start + 1, last};
    setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
}

void ClipTimeline::previewTrim(int x)
{
    auto &edit = *trim;
    const bool left = edit.edge == TrimEdge::left;
    const auto original = left ? edit.original.start : edit.original.start + edit.original.length;
    const auto scale = static_cast<float>(viewEnd() - viewStart()) /
                       static_cast<float>(std::max(1, laneRect(0).getWidth()));
    const auto moved = static_cast<float>(x - press->origin.x) * scale;
    const auto proposed =
        std::clamp(static_cast<float>(original) + moved, static_cast<float>(edit.minimum),
                   static_cast<float>(edit.maximum));
    const auto low = (edit.minimum + step - 1) / step * step;
    const auto high = edit.maximum / step * step;
    const auto snapped =
        low <= high
            ? std::clamp(juce::roundToInt(proposed / static_cast<float>(step)) * step, low, high)
            : original;
    const auto delta = (snapped > original && moved > 0) || (snapped < original && moved < 0)
                           ? snapped - original
                           : 0;
    edit.target = edit.original;
    if (left)
    {
        edit.target.start += delta;
        edit.target.offset += delta;
    }
    edit.target.length += left ? -delta : delta;
    if (onPreview)
        onPreview(tr("Duración ") + juce::String(edit.target.length) +
                      (edit.target.length == 1 ? tr(" paso") : tr(" pasos")),
                  false);
    repaint();
}

void ClipTimeline::finishTrim()
{
    if (trim->target == trim->original)
        return;
    if (studio.place(trim->target, trim->index))
        pendingSelection = std::vector{trim->target};
    else if (onNotice)
        onNotice(studio.notice(), true);
}

void ClipTimeline::paintTrimHandles(juce::Graphics &g, const clips::Part &part, bool active)
{
    for (const auto edge : {TrimEdge::left, TrimEdge::right})
    {
        const auto zone = trimZone(part, edge);
        if (zone.isEmpty())
            continue;
        const auto focused = active && trim->edge == edge;
        const auto height = std::min(zone.getHeight(), 12.F);
        const auto handle = zone.withSizeKeepingCentre(zone.getWidth(), height);
        g.setColour(style::kWell);
        g.fillRoundedRectangle(handle, 1.F);
        g.setColour(focused ? style::kFocus : style::kText);
        const auto ink = handle.withSizeKeepingCentre(
            std::min(zone.getWidth(), focused ? 3.F : 2.F), height - std::min(height * .25F, 2.F));
        g.fillRoundedRectangle(ink, 1.F);
    }
}
} // namespace dj::ui
