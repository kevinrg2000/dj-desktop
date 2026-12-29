#include "ui/WaveDrawing.h"

#include "app/LiveControls.h"
#include "app/Session.h"
#include "app/Text.h"
#include "features/waveform/Waveform.h"
#include "ui/CabinetStyle.h"

#include <algorithm>
#include <cmath>
#include <span>

namespace dj::ui::waveDrawing
{
namespace
{
void drawLoop(juce::Graphics &g, juce::Rectangle<float> area, const Markers &marks, Window view)
{
    const auto end = view.start + view.span;
    if (area.isEmpty() || !std::isfinite(view.start) || !std::isfinite(end) || view.span <= 0. ||
        !std::isfinite(marks.loopStart) || !std::isfinite(marks.loopEnd) || marks.loopStart < 0. ||
        marks.loopEnd <= marks.loopStart || marks.loopStart >= end || marks.loopEnd <= view.start)
        return;

    const auto left = at(area, view, std::max(view.start, marks.loopStart));
    const auto right = at(area, view, std::min(end, marks.loopEnd));
    const juce::Graphics::ScopedSaveState saved{g};
    g.reduceClipRegion(area.toNearestInt());
    g.setColour(style::kLoopActive.withAlpha(.31F));
    g.fillRect(left, area.getY(), right - left, area.getHeight());

    const auto base = area.getBottom() - 4.F;
    const auto stroke = [&](juce::Rectangle<float> line)
    {
        g.setColour(style::kWell.withAlpha(.94F));
        g.fillRect(line.expanded(1.F));
        g.setColour(style::kLoopActive);
        g.fillRect(line);
    };
    if (right - left < 7.F && marks.loopStart >= view.start && marks.loopEnd <= end)
    {
        // Keep subpixel loops visible around the playhead without widening the fill.
        const auto width = std::min(13.F, area.getWidth());
        const auto x = std::clamp(std::floor((left + right - width) * .5F), area.getX(),
                                  area.getX() + (area.getWidth() - width));
        stroke({x, base, width, 2.F});
        stroke({x, base - 5.F, 2.F, 7.F});
        stroke({x + width - 2.F, base - 5.F, 2.F, 7.F});
        return;
    }
    stroke({left, base, right - left, 2.F});
    if (marks.loopStart >= view.start)
        stroke({std::floor(left), area.getY(), 2.F, area.getHeight() - 2.F});
    if (marks.loopEnd <= end)
        stroke({std::ceil(right) - 2.F, area.getY(), 2.F, area.getHeight() - 2.F});
}

constexpr std::size_t kSavedCount = io::TrackMarks::kNamedLoopCount + 1;
constexpr float kBadgeWidth = 11.F, kCaptionHeight = 14.F;

struct Reference
{
    double start{}, end{};
    std::size_t slot{}; // One-based, zero means the last automatic loop.
};

auto validPoint(double point) noexcept -> bool { return std::isfinite(point) && point >= 0.; }

auto visiblePoint(double point, Window view) noexcept -> bool
{
    return validPoint(point) && point >= view.start && point <= view.start + view.span;
}

auto sameInstant(double left, double right, double rate) noexcept -> bool
{
    if (!std::isfinite(rate) || rate <= 0. || rate > 192000.)
        return std::abs(left - right) < 1e-8;
    return std::round(left * rate) == std::round(right * rate);
}

auto sameRange(Reference a, Reference b, double rate) noexcept -> bool
{
    return sameInstant(a.start, b.start, rate) && sameInstant(a.end, b.end, rate);
}

auto references(const Markers &marks) -> std::array<Reference, kSavedCount>
{
    std::array<Reference, kSavedCount> result{};
    for (std::size_t i = 0; i < marks.namedLoops.size(); ++i)
        if (const auto &loop = marks.namedLoops[i])
            result[i] = {loop->start, loop->end, i + 1};
    if (marks.savedLoop)
        result.back() = {marks.savedLoop->first, marks.savedLoop->second, 0};
    return result;
}

auto drawable(Reference item, const Markers &marks) noexcept -> bool
{
    return validPoint(item.start) && validPoint(item.end) && item.end > item.start &&
           !sameRange(item, {marks.loopStart, marks.loopEnd}, marks.sampleRate);
}

void outlined(juce::Graphics &g, const juce::Path &shape, juce::Colour ink, bool dashed = false)
{
    juce::Path strokes;
    if (dashed)
    {
        constexpr std::array pattern{2.F, 2.F};
        juce::PathStrokeType(1.5F).createDashedStroke(strokes, shape, pattern.data(),
                                                      static_cast<int>(pattern.size()));
    }
    else
        juce::PathStrokeType(1.5F).createStrokedPath(strokes, shape);
    g.setColour(style::kWell);
    g.strokePath(strokes, juce::PathStrokeType(1.F));
    g.setColour(ink);
    g.fillPath(strokes);
}

struct Labels
{
    // Four loops and the two transition captions may occupy label space.
    std::array<juce::Rectangle<float>, kSavedCount + 2> placed{};
    std::size_t count{};

    auto intersects(juce::Rectangle<float> area) const -> bool
    {
        return std::any_of(placed.begin(), placed.begin() + static_cast<std::ptrdiff_t>(count),
                           [area](auto label) { return area.intersects(label.expanded(2.F)); });
    }

    void draw(juce::Graphics &g, juce::Rectangle<float> area, const juce::String &text)
    {
        if (count == placed.size() || intersects(area))
            return;
        placed[count++] = area;
        g.setColour(style::kWell);
        g.fillRoundedRectangle(area, 2.F);
        g.setColour(style::kText);
        g.drawText(text, area, juce::Justification::centred, false);
    }
};

struct ReferenceView
{
    juce::Rectangle<float> area;
    Window view;
    const Markers &marks;
    std::optional<float> cursor;
    bool overview{};
};

auto clearOfPrimary(juce::Rectangle<float> box, const ReferenceView &ctx, bool top) -> bool
{
    const auto occupies = [box, &ctx](double point, float right)
    {
        if (!visiblePoint(point, ctx.view))
            return false;
        const auto x = at(ctx.area, ctx.view, point);
        const auto start = std::min(x, ctx.area.getRight() - right);
        return box.getX() < start + right + 2.F && box.getRight() > start - 2.F;
    };
    if (ctx.cursor && box.getX() < *ctx.cursor + 7.F && box.getRight() > *ctx.cursor - 7.F)
        return false;
    if (ctx.marks.loopEnd > ctx.marks.loopStart &&
        (occupies(ctx.marks.loopStart, 5.F) || occupies(ctx.marks.loopEnd, 5.F)))
        return false;
    return std::ranges::none_of(ctx.marks.cues, [&](auto cue)
                                { return cue && occupies(*cue, top ? kBadgeWidth : 1.F); });
}

void drawSavedShape(juce::Graphics &g, const ReferenceView &ctx, Reference item,
                    std::pair<bool, bool> showEnds)
{
    const auto start = std::max(item.start, ctx.view.start);
    const auto end = std::min(item.end, ctx.view.start + ctx.view.span);
    const auto left = at(ctx.area, ctx.view, start);
    const auto right = at(ctx.area, ctx.view, end);
    const auto y = ctx.area.getBottom() - 2.F;
    juce::Path bracket;
    if (right - left < 2.F)
    {
        const auto x =
            std::clamp((left + right) / 2.F, ctx.area.getX() + 1.F, ctx.area.getRight() - 1.F);
        bracket.startNewSubPath(x, y - 5.F);
        bracket.lineTo(x, y);
    }
    else
    {
        bracket.startNewSubPath(left, y - (showEnds.first ? 5.F : 0.F));
        bracket.lineTo(left, y);
        bracket.lineTo(right, y);
        if (showEnds.second)
            bracket.lineTo(right, y - 5.F);
    }
    outlined(g, bracket, style::kSecondary, item.slot == 0 && right - left >= 2.F);
}

void drawSavedLoops(juce::Graphics &g, const ReferenceView &ctx, Labels &labels)
{
    if (!ctx.view.savedLoops)
        return;
    const auto items = references(ctx.marks);
    std::array<Reference, kSavedCount> visible{};
    std::size_t count{};
    for (const auto item : items)
    {
        if (!drawable(item, ctx.marks) || item.end <= ctx.view.start ||
            item.start >= ctx.view.start + ctx.view.span)
            continue;
        const auto drawn = std::span<const Reference>{visible}.first(count);
        const auto same = [&](double a, double b)
        { return sameInstant(a, b, ctx.marks.sampleRate); };
        if (std::ranges::any_of(drawn, [&](auto ref)
                                { return sameRange(ref, item, ctx.marks.sampleRate); }))
            continue;
        const auto newEnd = [&](double point)
        {
            return visiblePoint(point, ctx.view) &&
                   std::ranges::none_of(
                       drawn,
                       [&](auto loop) { return same(point, loop.start) || same(point, loop.end); });
        };
        drawSavedShape(g, ctx, item, {newEnd(item.start), newEnd(item.end)});
        visible[count++] = item;
    }
    if (ctx.overview || ctx.area.getHeight() < 28.F)
        return;
    g.setFont(style::numberFont(11.F));
    for (const auto item : std::span<const Reference>{visible}.first(count))
    {
        const auto x = at(ctx.area, ctx.view, std::max(item.start, ctx.view.start)) + 2.F;
        const juce::Rectangle<float> box{x, ctx.area.getBottom() - 19.F, 14.F, 12.F};
        if (item.slot != 0 && box.getRight() < at(ctx.area, ctx.view, item.end) &&
            ctx.area.contains(box) && clearOfPrimary(box, ctx, false))
            labels.draw(g, box, juce::String(static_cast<int>(item.slot)));
    }
}

auto flagX(const ReferenceView &ctx, double seconds) -> float
{
    return std::clamp(at(ctx.area, ctx.view, seconds), ctx.area.getX() + 1.F,
                      ctx.area.getRight() - 1.F);
}

void drawTransition(juce::Graphics &g, const ReferenceView &ctx, double point, bool entry,
                    Labels &labels)
{
    if (!visiblePoint(point, ctx.view))
        return;
    const auto x = flagX(ctx, point);
    const auto direction = entry ? 1.F : -1.F;
    const auto y = ctx.area.getY() + 1.F;
    juce::Path flag;
    flag.startNewSubPath(x, y + 11.F);
    flag.lineTo(x, y);
    flag.lineTo(x + 6.F * direction, y + 3.F);
    flag.lineTo(x, y + 6.F);
    outlined(g, flag, style::kText);
    if (ctx.overview || ctx.area.getHeight() < 25.F)
        return;
    constexpr float labelWidth = 52.F;
    g.setFont(style::font(12.F));
    const juce::Rectangle<float> box{entry ? x + 8.F : x - labelWidth - 8.F, y, labelWidth,
                                     kCaptionHeight};
    const auto other = entry ? ctx.marks.exit : ctx.marks.entry;
    const auto touchesOther = other && visiblePoint(*other, ctx.view) &&
                              box.expanded(7.F, 0.F).contains(flagX(ctx, *other), y + 1.F);
    if (ctx.area.contains(box) && !touchesOther && clearOfPrimary(box, ctx, true))
        labels.draw(g, box, entry ? tr("Entrada") : tr("Salida"));
}

void drawCues(juce::Graphics &g, const ReferenceView &ctx, juce::Colour ink)
{
    g.setFont(style::numberFont(10.0F));
    const auto &area = ctx.area;
    for (std::size_t i = 0; i < ctx.marks.cues.size(); ++i)
    {
        const auto mark = ctx.marks.cues[i];
        if (!mark || !visiblePoint(*mark, ctx.view) || *mark == ctx.view.start + ctx.view.span)
            continue;
        const auto x = at(area, ctx.view, *mark);
        const auto flagX = std::max(area.getX(), std::min(x, area.getRight() - kBadgeWidth));
        const auto flagHeight = std::min(12.0F, area.getHeight());
        const juce::Rectangle<float> flag{flagX, area.getY(), kBadgeWidth, flagHeight};
        g.setColour(ink);
        g.fillRect(x, area.getY(), 1.0F, area.getHeight());
        g.fillRect(flag);
        g.setColour(style::textOnDeckColour(ink));
        g.drawText(juce::String{static_cast<int>(i + 1)}, flag, juce::Justification::centred);
    }
}

auto referenceTime(double seconds) -> juce::String
{
    const auto hundredths = static_cast<int>(std::round(std::clamp(seconds, 0., 36000.) * 100.));
    return secondsText(hundredths / 100, false) + "," +
           juce::String(hundredths % 100).paddedLeft('0', 2);
}

} // namespace

auto trackMarkers(const app::TrackInfo &track, const app::DeckControls *controls) -> Markers
{
    if (!controls || !track.generation || track.loading || track.generation != controls->generation)
        return {};
    const auto &sound = controls->sound;
    return {controls->marks,
            sound.loop ? sound.loopStart : 0.0,
            sound.loop ? sound.loopEnd : 0.0,
            controls->hasSavedLoop() ? controls->savedLoop : std::nullopt,
            controls->namedLoops,
            controls->entry,
            controls->exit,
            track.waveform ? track.waveform->sampleRate() : 0.};
}

void markers(juce::Graphics &graphics, juce::Rectangle<float> area, const Markers &marks,
             Window view, juce::Colour ink, std::optional<float> cursor, bool overview)
{
    if (area.getWidth() <= 2.F || area.getHeight() < 1.F || !std::isfinite(view.start) ||
        !std::isfinite(view.start + view.span) || view.span <= 0.)
        return;
    const juce::Graphics::ScopedSaveState saved{graphics};
    graphics.reduceClipRegion(area.toNearestInt());
    const ReferenceView ctx{area, view, marks, cursor, overview};
    Labels labels;
    if (area.getHeight() >= 10.F)
        drawSavedLoops(graphics, ctx, labels);
    if (area.getHeight() >= 12.F)
    {
        if (marks.entry)
            drawTransition(graphics, ctx, *marks.entry, true, labels);
        if (marks.exit)
            drawTransition(graphics, ctx, *marks.exit, false, labels);
    }
    drawLoop(graphics, area, marks, view);
    drawCues(graphics, ctx, ink);
}

auto referenceHelp(const Markers &marks, double seconds, double tolerance) -> juce::String
{
    juce::StringArray lines;
    const auto addPoint = [&](auto point, const juce::String &label)
    {
        if (point && validPoint(*point) &&
            (tolerance < 0. || std::abs(seconds - *point) <= tolerance))
            lines.add(label + tr(" · ") + referenceTime(*point));
    };
    addPoint(marks.entry, tr("Entrada"));
    addPoint(marks.exit, tr("Salida"));
    for (const auto item : references(marks))
    {
        if (!drawable(item, marks) || (tolerance >= 0. && (seconds < item.start - tolerance ||
                                                           seconds > item.end + tolerance)))
            continue;
        auto label = tr("Último loop");
        if (item.slot)
            label = tr("Loop ") + juce::String(static_cast<int>(item.slot)) + tr(" · ") +
                    juce::String::fromUTF8(marks.namedLoops[item.slot - 1]->name.c_str());
        lines.add(label + tr(" · ") + referenceTime(item.start) + tr(" – ") +
                  referenceTime(item.end));
    }
    return lines.joinIntoString("\n");
}
} // namespace dj::ui::waveDrawing
