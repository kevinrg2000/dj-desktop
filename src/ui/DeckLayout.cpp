#include "ui/DeckPads.h"

#include <algorithm>

namespace dj::ui
{
namespace
{
struct Columns
{
    int pitch, bank;
};

auto widths(app::DeckLayout layout, int width) -> Columns
{
    switch (layout)
    {
    case app::DeckLayout::basic:
        return {std::clamp(width * 15 / 100, 48, 84), std::clamp(width * 28 / 100, 102, 180)};
    case app::DeckLayout::pads:
        return {std::clamp(width * 13 / 100, 45, 78), std::clamp(width * 52 / 100, 136, 430)};
    case app::DeckLayout::full:
        return {std::clamp(width / 6, 60, 84), std::clamp(width * 40 / 100, 136, 300)};
    }
    return {};
}

template <typename Button, std::size_t count>
void placeRow(juce::Rectangle<int> area, const std::array<Button *, count> &buttons)
{
    constexpr int kGap{4};
    const auto width = std::max(0, area.getWidth() - kGap * static_cast<int>(count - 1));
    for (std::size_t i = 0; i < count; ++i)
    {
        const auto before = width * static_cast<int>(i) / static_cast<int>(count);
        const auto after = width * static_cast<int>(i + 1) / static_cast<int>(count);
        buttons[i]->setBounds(area.removeFromLeft(after - before));
        area.removeFromLeft(kGap);
    }
}

void showInLayout(juce::Component &component, bool visible)
{
    component.setVisible(visible);
    if (!visible)
        component.setBounds({});
}
} // namespace

void DeckPads::setLayout(app::DeckLayout next)
{
    if (layout == next)
        return;
    layout = next;

    const auto hasPads = layout != app::DeckLayout::basic;
    const auto hasExtraTempo = layout == app::DeckLayout::full;
    const juce::Component::SafePointer<juce::Component> focused(
        juce::Component::getCurrentlyFocusedComponent());
    const auto focusInDeck = focused && isParentOf(focused);
    for (auto *control : std::array<juce::Component *, 7>{&scratch, &start, &bendDown, &bendUp,
                                                          &mode, &shift, &shortcuts})
        showInLayout(*control, hasPads);
    for (auto &pad : pads)
        showInLayout(pad, hasPads);
    showInLayout(tap, hasExtraTempo);
    showInLayout(keyLock, hasExtraTempo);

    resized();
    repaint();
    if (focusInDeck && (!focused || !focused->isShowing()) && isShowing())
        pitch.grabKeyboardFocus();
}

void DeckPads::resized()
{
    auto area = getLocalBounds();
    if (area.isEmpty())
        return;

    const auto columns = widths(layout, area.getWidth());
    const auto left = deck == audio::Deck::a;
    auto pitchArea =
        left ? area.removeFromLeft(columns.pitch) : area.removeFromRight(columns.pitch);
    auto padsArea = left ? area.removeFromRight(columns.bank) : area.removeFromLeft(columns.bank);
    layoutPitch(pitchArea);
    bankDivider = left ? padsArea.removeFromLeft(1) : padsArea.removeFromRight(1);
    if (left)
        padsArea.removeFromLeft(5);
    else
        padsArea.removeFromRight(5);
    if (layout == app::DeckLayout::basic)
        layoutBasicLoop(padsArea);
    else
        layoutPads(padsArea);
    layoutWheel(area.reduced(4, 0));
    layoutFinePitch();
}

void DeckPads::layoutPitch(juce::Rectangle<int> area)
{
    const auto row = std::clamp(area.getHeight() / 8, 22, 34);
    tempoHeading = area.removeFromTop(14);
    pitchValue.setBounds(area.removeFromTop(15));
    if (layout == app::DeckLayout::full)
    {
        keyLock.setBounds(area.removeFromBottom(row));
        area.removeFromBottom(3);
        tap.setBounds(area.removeFromBottom(row));
        area.removeFromBottom(3);
    }
    if (layout != app::DeckLayout::basic)
    {
        placeRow(area.removeFromBottom(row), std::array{&bendDown, &bendUp});
        area.removeFromBottom(3);
    }
    range.setBounds(area.removeFromBottom(row));
    pitch.setBounds(area);
}

void DeckPads::layoutWheel(juce::Rectangle<int> area)
{
    const auto row = std::clamp(area.getHeight() / 9, 22, 33);
    if (layout != app::DeckLayout::basic)
    {
        placeRow(area.removeFromTop(row), std::array<juce::TextButton *, 2>{&scratch, &start});
        area.removeFromTop(3);
    }
    auto transport = area.removeFromBottom(row + 4);
    auto platter = area.withTrimmedBottom(3);
    const auto maximum = layout == app::DeckLayout::basic ? 296 : 244;
    const auto size = std::min({platter.getHeight(), platter.getWidth(), maximum});
    jog.place(platter.withSizeKeepingCentre(size, size));
    const auto width = std::max(0, transport.getWidth() - 8);
    cue.setBounds(transport.removeFromLeft(width * 31 / 100));
    transport.removeFromLeft(4);
    sync.setBounds(transport.removeFromRight(width * 33 / 100));
    play.setBounds(transport.withTrimmedRight(4));
}

void DeckPads::layoutBasicLoop(juce::Rectangle<int> area)
{
    padsHeading = {};
    const auto height = std::clamp(area.getHeight() * 52 / 100, 68, 130);
    area = area.withSizeKeepingCentre(area.getWidth(), std::min(height, area.getHeight()));
    loopHeading = area.removeFromTop(14);
    const auto gap = 4;
    const auto row = std::max(0, area.getHeight() - gap);
    loop.setBounds(area.removeFromTop(row * 55 / 100));
    area.removeFromTop(gap);
    placeRow(area, std::array{&half, &twice});
}

void DeckPads::layoutPads(juce::Rectangle<int> area)
{
    constexpr int kGap{4};
    const auto compact = layout == app::DeckLayout::pads;
    const auto shortRow = compact ? std::clamp(area.getHeight() / 9, 22, 32)
                                  : std::clamp(area.getHeight() / 6, 24, 42);
    loopHeading = area.removeFromTop(14);
    auto row = area.removeFromTop(shortRow);
    const auto edge = row.getWidth() / 5;
    half.setBounds(row.removeFromLeft(edge));
    twice.setBounds(row.removeFromRight(edge));
    loop.setBounds(row.reduced(2, 0));
    area.removeFromTop(compact ? 4 : std::clamp(area.getHeight() / 14, 6, 12));
    padsHeading = area.removeFromTop(21);
    shortcuts.setBounds(padsHeading.removeFromRight(58).reduced(0, 1));
    padsHeading.removeFromRight(kGap);
    row = area.removeFromTop(shortRow);
    shift.setBounds(row.removeFromRight(row.getWidth() / 3));
    mode.setBounds(row.withTrimmedRight(kGap));
    area.removeFromTop(kGap);
    placeRow(area.removeFromTop(std::max(0, area.getHeight() - kGap) / 2),
             std::array{&pads[0], &pads[1], &pads[2], &pads[3]});
    area.removeFromTop(kGap);
    placeRow(area, std::array{&pads[4], &pads[5], &pads[6], &pads[7]});
}

} // namespace dj::ui
