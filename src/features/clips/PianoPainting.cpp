#include "features/clips/PianoEditor.h"

#include "app/ClipStudio.h"
#include "app/Text.h"

#include <cmath>

namespace dj::ui
{
namespace
{
auto accidental(int midi) -> bool
{
    const auto pitch = midi % 12;
    return pitch == 1 || pitch == 3 || pitch == 6 || pitch == 8 || pitch == 10;
}
void left(juce::Component &control, juce::Rectangle<int> &row, int width)
{
    control.setBounds(row.removeFromLeft(width));
    row.removeFromLeft(6);
}

void right(juce::Component &control, juce::Rectangle<int> &row, int width)
{
    control.setBounds(row.removeFromRight(width));
    row.removeFromRight(6);
}
} // namespace

auto PianoScore::stepWidth(int width) const -> float
{
    return static_cast<float>(width - kKeysWidth) / clips::kBar;
}

auto PianoScore::xAt(int position, int width) const -> float
{
    return static_cast<float>(kKeysWidth) +
           static_cast<float>(position - (bar() - 1) * clips::kBar) * stepWidth(width);
}

auto PianoScore::tickAt(int x) const -> int
{
    return (bar() - 1) * clips::kBar +
           std::clamp((x - kKeysWidth) * clips::kBar / std::max(1, getWidth() - kKeysWidth), 0,
                      clips::kBar - 1);
}

auto PianoScore::noteAt(int y) const -> int { return std::clamp(high - y / kRowHeight, low, high); }

auto PianoScore::partBounds(const clips::Part &part) const -> juce::Rectangle<float>
{
    const auto x = xAt(part.start, getWidth());
    return {x, static_cast<float>((high - pitch(part)) * kRowHeight),
            static_cast<float>(part.length) * stepWidth(getWidth()),
            static_cast<float>(kRowHeight)};
}

void PianoScore::paintRuler(juce::Graphics &g, juce::Rectangle<int> area) const
{
    g.setColour(style::kWell);
    g.fillRect(area);
    auto keys = area.removeFromLeft(kKeysWidth);
    g.setFont(style::font(12.F, true));
    g.setColour(style::kText);
    g.drawText("4/4", keys, juce::Justification::centred);
    if (area.isEmpty())
        return;
    for (int step = 0; step < clips::kBar; ++step)
    {
        const bool beat = step % 4 == 0;
        g.setFont(style::numberFont(beat ? 14.F : 11.F));
        g.setColour(beat ? style::kText : style::kSecondary);
        const int start = area.getX() + step * area.getWidth() / clips::kBar;
        const int finish = area.getX() + (step + 1) * area.getWidth() / clips::kBar;
        g.drawText(juce::String(step + 1), start, area.getY(), finish - start, area.getHeight(),
                   juce::Justification::centred);
    }
}

void PianoScore::paintKey(juce::Graphics &g, int pitch) const
{
    const bool root = pitch == reference();
    const bool sharp = accidental(pitch);
    const int y = (high - pitch) * kRowHeight;
    const auto ink = root ? style::kLoopActive : sharp ? style::kWell : style::kText;
    g.setColour(ink);
    g.fillRect(0, y, kKeysWidth - (sharp && !root ? 8 : 0), kRowHeight - 1);
    g.setColour(sharp && !root ? style::kText : style::kWell);
    g.setFont(style::font(13.F, root));
    g.drawText(pianoNoteName(pitch), 8, y, kKeysWidth - 16, kRowHeight,
               juce::Justification::centredLeft);
    if (root)
    {
        g.setFont(style::font(11.F));
        g.drawText(tr("Ref."), 8, y, kKeysWidth - 16, kRowHeight,
                   juce::Justification::centredRight);
    }
    g.setColour(root ? style::kLoopActive.withAlpha(.13F) : sharp ? style::kDeck : style::kPanel);
    g.fillRect(kKeysWidth, y, getWidth() - kKeysWidth, kRowHeight - 1);
}

void PianoScore::paintPart(juce::Graphics &g, const clips::Part &part, bool picked,
                           bool invalid) const
{
    if (!clips::validNote(pitch(part)) || pitch(part) < low || pitch(part) > high)
        return;
    const auto bounds = partBounds(part).reduced(2.F, 3.F);
    const auto ink = invalid                  ? style::kDanger
                     : studio.wave(part.clip) ? style::kLoopActive
                                              : style::kSecondary;
    g.setColour(ink);
    g.fillRoundedRectangle(bounds, 3.F);
    if (picked)
        style::drawFocus(g, bounds.expanded(1.F));
    g.setColour(style::kWell);
    g.setFont(style::font(12.F, true));
    g.drawText(pianoNoteName(pitch(part)), bounds.reduced(4.F, 0.F), juce::Justification::centred,
               false);
    g.drawVerticalLine(juce::roundToInt(bounds.getRight()) - 4, bounds.getY() + 4.F,
                       bounds.getBottom() - 4.F);
}

void PianoScore::paint(juce::Graphics &g)
{
    g.fillAll(style::kWell);
    if (getWidth() <= kKeysWidth)
        return;
    const auto dirty = g.getClipBounds();
    for (int row = dirty.getY() / kRowHeight;
         row <= (dirty.getBottom() - 1) / kRowHeight && row <= high - low; ++row)
        paintKey(g, high - row);
    const auto firstTick = (bar() - 1) * clips::kBar;
    g.saveState();
    g.reduceClipRegion({kKeysWidth, 0, getWidth() - kKeysWidth, getHeight()});
    for (int i = 0; i < clips::kBar; ++i)
    {
        g.setColour(i % 4 == 0 ? style::kRail : style::kRule);
        g.drawVerticalLine(juce::roundToInt(xAt(firstTick + i, getWidth())), 0.F,
                           static_cast<float>(getHeight()));
    }
    for (const auto &part : studio.project().parts)
        if (part.lane == currentLane && part.start < firstTick + clips::kBar &&
            part.start + part.length > firstTick &&
            (!gesture || !gesture->moved || part != gesture->original ||
             gesture->mode == GestureMode::copy))
            paintPart(g, part, part == selection, false);
    if (gesture && (gesture->moved || gesture->mode == GestureMode::insert) &&
        gesture->draft.clip >= 0)
    {
        const auto replace = gesture->mode == GestureMode::copy ? -1 : gesture->index;
        paintPart(g, gesture->draft, false, error(gesture->draft, replace).isNotEmpty());
    }
    if (hasKeyboardFocus(false))
    {
        const juce::Rectangle<float> cell{xAt(tick, getWidth()),
                                          static_cast<float>((high - note) * kRowHeight),
                                          stepWidth(getWidth()), static_cast<float>(kRowHeight)};
        style::drawFocus(g, cell.reduced(2.F));
    }
    g.setColour(style::kFocus.withAlpha(.75F));
    g.drawVerticalLine(juce::roundToInt(xAt(playhead, getWidth())), 0.F,
                       static_cast<float>(getHeight()));
    g.restoreState();
}
void PianoEditor::resized()
{
    auto area = getLocalBounds();
    auto side = area.removeFromLeft(std::clamp(getWidth() / 5, 174, 310));
    area.removeFromLeft(12);
    const int h = getHeight() < 342 ? 24 : 28;
    lanesLabel.setBounds(side.removeFromTop(h));
    for (auto &lane : lanes)
        lane.setBounds(side.removeFromTop(h).reduced(0, 1));
    nameLabel.setBounds(side.removeFromTop(18));
    auto rename = side.removeFromTop(h);
    right(saveName, rename, 64);
    laneName.setBounds(rename);
    bankLabel.setBounds(side.removeFromTop(h));
    takeLabel.setBounds(side.removeFromTop(16));
    take.setBounds(side.removeFromTop(h));
    rootLabel.setBounds(side.removeFromTop(16));
    root.setBounds(side.removeFromTop(h));
    referenceLabel.setBounds(side.removeFromTop(18));
    auto header = area.removeFromTop(h + 6).reduced(0, 2);
    left(overview, header, 94);
    right(redo, header, 71);
    right(undo, header, 77);
    right(bars, header, 104);
    heading.setBounds(header);
    auto footer = area.removeFromBottom(h + 8).reduced(0, 3);
    right(remove, footer, 94);
    right(duration, footer, 60);
    right(durationLabel, footer, 55);
    right(centre, footer, 125);
    readout.setBounds(footer);
    ruler = area.removeFromTop(25);
    viewport.setBounds(area);
    score.setSize(std::max(0, viewport.getWidth() - viewport.getScrollBarThickness()),
                  score.getHeight());
    ruler.setWidth(score.getWidth());
}

void PianoEditor::reveal(int row, bool centred)
{
    if (score.getHeight() <= 0 || viewport.getHeight() <= 0)
        return;
    const auto top = row * PianoScore::kRowHeight;
    const auto y = viewport.getViewPositionY();
    const auto height = viewport.getMaximumVisibleHeight();
    if (centred)
        viewport.setViewPosition(0, top - (height - PianoScore::kRowHeight) / 2);
    else if (top < y || top + PianoScore::kRowHeight > y + height)
        viewport.setViewPosition(0,
                                 std::max(top + PianoScore::kRowHeight - height, std::min(top, y)));
}

void PianoEditor::paint(juce::Graphics &g) { score.paintRuler(g, ruler); }

} // namespace dj::ui
