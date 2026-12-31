#include "features/clips/ClipTimeline.h"

#include "app/ClipStudio.h"
#include "app/Text.h"
#include "ui/WaveDrawing.h"

namespace dj::ui
{
namespace
{
const juce::Colour kDestination{0xff89e0c0};
constexpr int kStepsPerBeat{4};
} // namespace

auto clipColour(int source, app::DeckColours colours) -> juce::Colour
{
    return source == 0 || source == 1 ? style::deckColour(static_cast<audio::Deck>(source), colours)
                                      : kDestination;
}

auto clipInk(int source, app::DeckColours colours) -> juce::Colour
{
    return source == 0 || source == 1 ? style::deckText(static_cast<audio::Deck>(source), colours)
                                      : kDestination;
}

auto clipFill(int source, bool available, app::DeckColours colours) -> juce::Colour
{
    if (!available)
        return style::kPanel;
    if ((source == 0 && colours.a != 0) || (source == 1 && colours.b != 1))
        return style::kWell.interpolatedWith(clipColour(source, colours), .16F);
    return source == 0   ? juce::Colour{0xff153b51}
           : source == 1 ? juce::Colour{0xff513323}
                         : style::kWell.interpolatedWith(kDestination, .2F);
}

auto clipSource(int source) -> juce::String
{
    return source == 0 ? "A" : source == 1 ? "B" : source == 2 ? "M" : "FX";
}

auto clipText(const std::string &text) -> juce::String
{
    return juce::String::fromUTF8(text.c_str());
}

void ClipTimeline::paintGrid(juce::Graphics &g)
{
    g.fillAll(style::kDeck);
    g.setFont(style::numberFont(13));
    g.setColour(style::kSecondary);
    if (!hitLevel.isVisible())
        g.drawText("4/4", 4, 0, gutter() - 6, kRuler, juce::Justification::centred);
    for (int i = 0; i < kLanes; ++i)
    {
        const auto area = laneRect(i);
        if (bar == 0)
        {
            g.setColour(style::kWell);
            g.fillRect(area.reduced(0, 1));
            g.setColour(style::kRule);
            g.drawRect(area, 1);
        }
        else
        {
            for (auto tick = viewStart(); tick < viewEnd(); ++tick)
            {
                const auto start = xAt(tick);
                const auto next = xAt(tick + 1);
                const auto left = tick % kStepsPerBeat == 0 ? 3.5F : 1.5F;
                const auto right = (tick + 1) % kStepsPerBeat == 0 ? 3.5F : 1.5F;
                const auto cell = area.toFloat()
                                      .withX(start + left)
                                      .withWidth(next - start - left - right)
                                      .reduced(0, 2);
                g.setColour(tick % kStepsPerBeat == 0 ? style::kRule : style::kPanel);
                g.fillRoundedRectangle(cell, 2.F);
                g.setColour(style::kRule);
                g.drawRoundedRectangle(cell, 2.F, 1.F);
            }
        }
    }
    const auto spacing = bar > 0 || (stroke && !stroke->erase) ? 1 : std::min(step, kStepsPerBeat);
    for (auto tick = viewStart(); tick <= viewEnd(); tick += spacing)
    {
        const auto x = xAt(tick);
        const auto downbeat = tick % clips::kBar == 0;
        const auto beat = tick % kStepsPerBeat == 0;
        const auto label = bar > 0 ? beat : downbeat;
        g.setColour(downbeat ? style::kRail : beat ? style::kScale : style::kPanel);
        if (!bar)
            g.drawVerticalLine(juce::roundToInt(x), static_cast<float>(label ? 0 : kRuler),
                               static_cast<float>(getHeight()));
        if (label && tick < viewEnd())
        {
            g.setColour(style::kText);
            const auto number =
                bar > 0 ? (tick - viewStart()) / kStepsPerBeat + 1 : tick / clips::kBar + 1;
            const auto w = juce::roundToInt(xAt(tick + 1) - x);
            g.drawText(juce::String{number}, juce::roundToInt(x) + (bar ? 0 : 7), 0, bar ? w : 32,
                       kRuler,
                       bar ? juce::Justification::centred : juce::Justification::centredLeft);
        }
    }
}

auto ClipTimeline::partBounds(clips::Part part) const -> juce::Rectangle<float>
{
    const auto first = xAt(std::max(part.start, viewStart()));
    const auto last = xAt(std::min(part.start + part.length, viewEnd()));
    if (last <= first)
        return {};
    return laneRect(part.lane)
        .toFloat()
        .reduced(0, 2.5F)
        .withX(first)
        .withWidth(last - first)
        .reduced(std::min(.8F, (last - first) * .125F), 0);
}

void ClipTimeline::paintClip(juce::Graphics &g, const clips::Part &part, bool chosen)
{
    const auto &project = studio.project();
    const auto &clip = project.clips[static_cast<std::size_t>(part.clip)];
    auto bounds = partBounds(part);
    if (bounds.getWidth() < 1)
        return;
    const auto *wave = studio.wave(part.clip);
    const auto lane = static_cast<std::size_t>(part.lane);
    const auto muted = project.muted[lane] || project.levels[lane] == 0 || part.gain == 0;
    const bool bright = bar && wave && !muted;
    const auto ink = bright ? style::textOnDeckColour(clipColour(clip.source, deckColours))
                            : (wave ? clipInk(clip.source, deckColours) : style::kScale)
                                  .withMultipliedAlpha(muted ? .5F : 1.F);
    if (bar)
        bounds = bounds.reduced(1.F, 0.F);
    g.setColour(bright ? clipColour(clip.source, deckColours)
                       : clipFill(clip.source, wave != nullptr, deckColours)
                             .withMultipliedAlpha(muted ? .45F : 1.F));
    g.fillRoundedRectangle(bounds, 3.F);
    g.setColour(chosen ? style::kFocus : bright ? clipColour(clip.source, deckColours) : ink);
    g.drawRoundedRectangle(bounds, 3.F, chosen ? 2.F : 1.F);
    if (!bright || bounds.getWidth() > 75)
    {
        const auto labelHeight = std::min(19.F, bounds.getHeight() * .55F);
        const auto label =
            bounds.removeFromTop(labelHeight).reduced(3, 0).getLargestIntegerWithin();
        g.setFont(style::font(13.F, true));
        g.setColour(ink);
        const auto text = label.getWidth() > 45 ? clipText(clip.name) : clipSource(clip.source);
        g.drawFittedText(text, label, juce::Justification::centredLeft, 1, .95F);
    }
    if (wave && bounds.getHeight() > 2 && bounds.getWidth() > 6)
    {
        const auto start = part.offset + std::max(0, viewStart() - part.start);
        const auto end = part.offset + std::min(part.length, viewEnd() - part.start);
        const auto first = static_cast<double>(clips::clipFrame(clip, start, project.bpm100)) /
                           static_cast<double>(clip.rate);
        const auto last = static_cast<double>(clips::clipFrame(clip, end, project.bpm100)) /
                          static_cast<double>(clip.rate);
        g.setColour(ink.withMultipliedAlpha(.8F));
        waveDrawing::peaks(g, *wave, bounds.reduced(3, 1), {first, last - first}, true);
    }
}

void ClipTimeline::paintDestination(juce::Graphics &g, const Drag &previewDrag)
{
    const auto valid = previewDrag.result == Placement::available;
    const auto ink = valid ? kDestination : style::kDanger;
    for (const auto &part : previewDrag.targets)
    {
        if (part.lane < 0 || part.lane >= kLanes)
            continue;
        const auto bounds = partBounds(part);
        if (bounds.isEmpty())
            continue;
        g.setColour(style::kWell.interpolatedWith(ink, .2F).withAlpha(.92F));
        g.fillRoundedRectangle(bounds, 3.F);
        g.setColour(ink);
        if (valid)
            g.drawRoundedRectangle(bounds, 3.F, 1.F);
        else
        {
            juce::Path rounded, dashed;
            rounded.addRoundedRectangle(bounds, 3.F);
            constexpr float dash[]{4.F, 3.F};
            juce::PathStrokeType(1.5F).createDashedStroke(dashed, rounded, dash, 2);
            g.fillPath(dashed);
        }
        g.setFont(style::font(13.F, true));
        g.drawFittedText(
            previewDrag.copy ? "+ " + clipPosition(part.start) : clipPosition(part.start),
            bounds.getLargestIntegerWithin().reduced(2, 0), juce::Justification::centred, 1, .75F);
    }
}

void ClipTimeline::paint(juce::Graphics &g)
{
    paintGrid(g);
    const auto drawingStroke = stroke && stroke->version == studio.version();
    const auto &parts =
        drawingStroke && !stroke->erase ? stroke->draft.parts : studio.project().parts;
    for (std::size_t index = 0; index < parts.size(); ++index)
    {
        const auto &part = parts[index];
        const auto framed = framing && partBounds(part).intersects(selectionFrame.toFloat());
        const auto keep = !framing || (press && press->modifiers.isShiftDown());
        const auto selected = framed || (keep && std::ranges::find(chosen, part) != chosen.end());
        const bool trimming = trim && press && press->version == studio.version() &&
                              trim->index == static_cast<int>(index);
        const auto &painted = trimming ? trim->target : part;
        paintClip(g, painted, selected || trimming);
        if (trimming ||
            (!press && !drag && chosen.size() <= 1 && studio.wave(part.clip) && studio.ready() &&
             !studio.busy() && (selected || trimHover == static_cast<int>(index))))
            paintTrimHandles(g, painted, trimming);
        if (drag && !drag->copy &&
            std::ranges::find(drag->indices, static_cast<int>(index)) != drag->indices.end())
        {
            g.setColour(style::kWell.withAlpha(.42F));
            g.fillRoundedRectangle(partBounds(part), 3.F);
        }
        if (drawingStroke && stroke->erase &&
            std::ranges::find(stroke->draft.parts, part) == stroke->draft.parts.end())
        {
            const auto bounds = partBounds(part);
            if (!bounds.isEmpty())
            {
                g.setColour(style::kDanger);
                g.drawLine(bounds.getX(), bounds.getCentreY(), bounds.getRight(),
                           bounds.getCentreY(), 2.F);
            }
        }
    }
    paintCursor(g, cursor, style::kFocus);
    paintCursor(g, playhead, kDestination);
    if (drag && drag->version == studio.version())
        paintDestination(g, *drag);
    if (framing && !selectionFrame.isEmpty())
    {
        g.setColour(style::kFocus.withAlpha(.12F));
        g.fillRect(selectionFrame);
        g.setColour(style::kFocus);
        g.drawRect(selectionFrame);
    }
    if (hasKeyboardFocus(false))
        style::drawFocus(g, getLocalBounds().toFloat());
}

void ClipTimeline::paintCursor(juce::Graphics &g, int tick, juce::Colour colour)
{
    if (tick < viewStart() || tick > viewEnd())
        return;
    g.setColour(colour);
    g.fillRect(xAt(tick), static_cast<float>(kRuler), 2.F,
               static_cast<float>(std::max(0, getHeight() - kRuler)));
}

} // namespace dj::ui
