#include "EffectMemoryPanel.h"

#include <algorithm>

namespace dj::ui
{
namespace
{
constexpr int kWidth = 480;
constexpr int kHeight = 272;
constexpr int kMargin = 12;
constexpr int kGap = 8;
constexpr int kRowHeight = 36;
constexpr int kRowGap = 4;
} // namespace

void EffectMemoryPanel::place()
{
    auto *root = getParentComponent();
    if (!root || !anchor)
        return;
    const auto limits = root->getLocalBounds();
    const auto target = root->getLocalArea(anchor.getComponent(), anchor->getLocalBounds());
    const auto width = std::min(kWidth, limits.getWidth());
    const auto height = std::min(kHeight, limits.getHeight());
    const auto below = target.getBottom() + kGap;
    const auto y = below + height <= limits.getBottom() ? below : target.getY() - kGap - height;
    setBounds(
        juce::Rectangle<int>{target.getCentreX() - width / 2, y, width, height}.constrainedWithin(
            limits));
}

void EffectMemoryPanel::paint(juce::Graphics &graphics)
{
    const auto box = getLocalBounds().toFloat().reduced(.5F);
    graphics.setColour(style::kPanel);
    graphics.fillRoundedRectangle(box, 6.F);
    graphics.setColour(style::kRail);
    graphics.drawRoundedRectangle(box, 6.F, 1.F);
    graphics.setColour(style::kRule);
    for (const auto y : {70, getHeight() - 40})
        graphics.drawHorizontalLine(y, static_cast<float>(kMargin),
                                    static_cast<float>(getWidth() - kMargin));
}

void EffectMemoryPanel::resized()
{
    auto body = getLocalBounds().reduced(kMargin);
    auto top = body.removeFromTop(27);
    dismiss.setBounds(top.removeFromRight(64));
    heading.setBounds(top);
    current.setBounds(body.removeFromTop(29));
    body.removeFromTop(5);
    status.setBounds(body.removeFromBottom(27));
    auto rowsArea = body;
    for (auto &row : rows)
    {
        auto line = rowsArea.removeFromTop(kRowHeight);
        rowsArea.removeFromTop(kRowGap);
        row.number.setBounds(line.removeFromLeft(24));
        line.removeFromLeft(kGap);
        row.erase.setBounds(line.removeFromRight(62).reduced(0, 3));
        line.removeFromRight(kGap);
        row.save.setBounds(line.removeFromRight(72).reduced(0, 3));
        row.retry.setBounds(row.save.getBounds());
        line.removeFromRight(kGap);
        row.prepare.setBounds(line.removeFromRight(76).reduced(0, 3));
        row.summary.setBounds(line.withTrimmedRight(kGap));
    }
    question.setBounds(body.removeFromTop(34));
    before.setBounds(body.removeFromTop(26));
    after.setBounds(body.removeFromTop(26));
    body.removeFromTop(7);
    auto actions = body.removeFromTop(34);
    confirm.setBounds(actions.removeFromRight(110));
    actions.removeFromRight(kGap);
    cancelButton.setBounds(actions.removeFromRight(82));
}
} // namespace dj::ui
