#include "ui/CabinetStyle.h"

#include "app/Session.h"
#include "app/Text.h"
#include "ui/ControlIcon.h"

#include <algorithm>

namespace dj::ui
{
namespace
{

void drawVerticalFader(juce::Graphics &graphics, juce::Rectangle<float> area, float position,
                       juce::Colour ink)
{
    const auto x = area.getCentreX();
    const auto bottom = area.getBottom();
    graphics.setColour(style::kRail);
    graphics.fillRoundedRectangle(x - 3.0F, area.getY(), 6.0F, area.getHeight(), 2.0F);
    graphics.setColour(ink);
    graphics.fillRoundedRectangle(x - 3.0F, position, 6.0F, std::max(0.0F, bottom - position),
                                  2.0F);
    const float w = std::min(39.F, area.getWidth() - 2);
    const juce::Rectangle<float> thumb{x - w * .5F, position - 11.0F, w, 22.0F};
    graphics.setColour(style::kPanel);
    graphics.fillRoundedRectangle(thumb, 3.0F);
    graphics.setColour(style::kScale);
    graphics.drawRoundedRectangle(thumb, 3.0F, 1.0F);
    graphics.setColour(ink);
    graphics.fillRect(thumb.withSizeKeepingCentre(w - 5.F, 2.F));
}

void drawHorizontalFader(juce::Graphics &graphics, juce::Rectangle<float> area, float position,
                         juce::Colour ink, bool crossfader)
{
    const auto y = area.getCentreY();
    const auto halfThumb = crossfader ? 12.0F : 4.0F;
    const auto left = area.getX();
    graphics.setColour(style::kRail);
    graphics.fillRoundedRectangle(left, y - 2.5F, area.getWidth(), 5.0F, 2.0F);
    if (!crossfader)
    {
        graphics.setColour(ink);
        graphics.fillRoundedRectangle(left, y - 2.5F, std::max(0.0F, position - left), 5.0F, 2.0F);
    }
    const auto thumbHeight = crossfader ? 41.0F : 23.0F;
    const juce::Rectangle<float> thumb{position - halfThumb, y - thumbHeight * 0.5F,
                                       halfThumb * 2.0F, thumbHeight};
    graphics.setColour(style::kText);
    graphics.fillRoundedRectangle(thumb, 3.0F);
    if (crossfader)
    {
        graphics.setColour(style::kWell);
        graphics.fillRect(thumb.withSizeKeepingCentre(2.0F, 30.0F));
    }
}
} // namespace

void style::drawFocus(juce::Graphics &graphics, juce::Rectangle<float> bounds)
{
    graphics.setColour(kFocus);
    graphics.drawRoundedRectangle(bounds.reduced(1.5F), 6.0F, 3.0F);
}

CabinLookAndFeel::CabinLookAndFeel()
{
    setColour(juce::PopupMenu::backgroundColourId, style::kPanel);
    setColour(juce::PopupMenu::textColourId, style::kText);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, style::kDeckA);
    setColour(juce::PopupMenu::highlightedTextColourId, style::kWell);
    setColour(juce::TooltipWindow::backgroundColourId, style::kPanel);
    setColour(juce::TooltipWindow::textColourId, style::kText);
    setColour(juce::TooltipWindow::outlineColourId, style::kRail);
}

void FocusedComboBox::paintOverChildren(juce::Graphics &graphics)
{
    if (hasKeyboardFocus(true) && isEnabled())
    {
        style::drawFocus(graphics, getLocalBounds().toFloat());
    }
}

void CabinLookAndFeel::drawTableHeaderColumn(juce::Graphics &g, juce::TableHeaderComponent &,
                                             const juce::String &name, int, int width, int height,
                                             bool over, bool down, int flags)
{
    using Header = juce::TableHeaderComponent;
    const bool ascending = (flags & Header::sortedForwards) != 0;
    const bool active = ascending || (flags & Header::sortedBackwards) != 0;
    auto bounds = juce::Rectangle<int>{0, 0, width, height}.reduced(6, 0);
    if (over || down)
    {
        g.setColour(style::kRule);
        g.fillRect(0, 0, width - 1, height - 1);
    }
    g.setColour(active || over ? style::kText : style::kSecondary);
    g.setFont(style::font(height < 25 ? 12.F : 13.F, true));
    if (active || over)
    {
        const auto marker = bounds.removeFromRight(14);
        const auto centre = marker.getCentre().toFloat();
        if (active)
        {
            const float dy = ascending ? 3.F : -3.F;
            juce::Path arrow;
            arrow.addTriangle(centre.x - 5.F, centre.y + dy, centre.x + 5.F, centre.y + dy,
                              centre.x, centre.y - dy);
            g.fillPath(arrow);
        }
        else
            g.drawText(tr("↕"), marker, juce::Justification::centred);
    }
    g.drawText(name, bounds, juce::Justification::centredLeft);
}

void CabinLookAndFeel::drawButtonBackground(juce::Graphics &graphics, juce::Button &button,
                                            const juce::Colour &colour, bool hovered, bool pressed)
{
    const auto area = button.getLocalBounds().toFloat();
    const auto id = button.getComponentID();
    if (id == "cabin-tab" || id == "clips-toggle")
    {
        const bool active = button.getToggleState();
        graphics.setColour(active || hovered ? style::kRule : style::kDeck);
        graphics.fillRect(area);
        if (active)
        {
            graphics.setColour(style::kDeckA);
            graphics.fillRect(area.withTop(area.getBottom() - 3.F));
        }
        if (button.hasKeyboardFocus(false))
            style::drawFocus(graphics, area);
        return;
    }
    const auto inner = area.reduced(1.F, area.getHeight() < 36 ? 1.F : 3.F);
    const auto bounds =
        inner.withSizeKeepingCentre(inner.getWidth(), std::min(48.F, inner.getHeight()));
    const auto fill = pressed ? colour.darker(0.2F) : hovered ? colour.brighter(0.12F) : colour;
    const auto alpha = button.isEnabled() ? 1.0F : 0.5F;
    graphics.setColour(fill.withMultipliedAlpha(alpha));
    graphics.fillRoundedRectangle(bounds, 5.0F);
    graphics.setColour(
        (hovered && button.isEnabled() ? style::kText : style::kRail).withMultipliedAlpha(alpha));
    graphics.drawRoundedRectangle(bounds, 5.0F, 1.0F);
    if (button.hasKeyboardFocus(false) && button.isEnabled())
    {
        style::drawFocus(graphics, button.getLocalBounds().toFloat());
    }
}

auto CabinLookAndFeel::getTextButtonFont(juce::TextButton &, int height) -> juce::Font
{
    return style::font(height >= 50 ? 16.0F : height <= 32 ? 13.F : 14.0F, true);
}

void CabinLookAndFeel::drawButtonText(juce::Graphics &graphics, juce::TextButton &button,
                                      bool hovered, bool pressed)
{
    const auto icon = button.getComponentID();
    if (icon != "clips-toggle" && icon != "recording-toggle" && !icon.startsWith("grid-open-") &&
        (icon.isEmpty() || icon.startsWith("library-") || icon.startsWith("clips-") ||
         icon.startsWith("recording-") || icon.startsWith("grid-")))
    {
        juce::LookAndFeel_V4::drawButtonText(graphics, button, hovered, pressed);
        return;
    }
    constexpr int kIconWidth{18};
    constexpr int kIconGap{5};
    const auto typeface = getTextButtonFont(button, button.getHeight());
    const auto text = button.getButtonText();
    const auto groupWidth =
        juce::GlyphArrangement::getStringWidthInt(typeface, text) + kIconWidth + kIconGap + 2;
    auto group = button.getLocalBounds().reduced(8).withSizeKeepingCentre(
        std::min(groupWidth, button.getWidth() - 16), button.getHeight() - 12);
    const auto iconArea = group.removeFromLeft(kIconWidth);
    group.removeFromLeft(kIconGap);
    const auto textColour =
        button.getToggleState() && button.isColourSpecified(juce::TextButton::textColourOnId)
            ? juce::TextButton::textColourOnId
            : juce::TextButton::textColourOffId;
    graphics.setColour(
        button.findColour(textColour).withMultipliedAlpha(button.isEnabled() ? 1.0F : 0.5F));
    drawControlIcon(graphics, icon, static_cast<float>(iconArea.getX()),
                    static_cast<float>(iconArea.getCentreY() - kIconWidth / 2));
    graphics.setFont(typeface);
    graphics.drawFittedText(text, group, juce::Justification::centredLeft, 1, 0.8F);
}

auto CabinLookAndFeel::getSliderThumbRadius(juce::Slider &slider) -> int
{
    if (slider.isVertical())
    {
        return 13;
    }
    if (slider.getComponentID() == "fx-wet")
        return 11; // ConsoleKnob draws an 18 pt thumb.
    return slider.getComponentID() == "crossfader" ? 12 : 4;
}

void CabinLookAndFeel::drawLinearSlider(juce::Graphics &graphics, int x, int y, int width,
                                        int height, float position, float, float,
                                        juce::Slider::SliderStyle, juce::Slider &slider)
{
    const juce::Graphics::ScopedSaveState saved{graphics};
    const auto area = juce::Rectangle<int>{x, y, width, height}.toFloat();
    if (!slider.isEnabled())
    {
        graphics.beginTransparencyLayer(0.5F);
    }
    const auto ink = slider.findColour(juce::Slider::trackColourId);
    if (slider.isVertical())
    {
        drawVerticalFader(graphics, area, position, ink);
    }
    else
    {
        drawHorizontalFader(graphics, area, position, ink, slider.getComponentID() == "crossfader");
    }
    if (slider.hasKeyboardFocus(false) && slider.isEnabled())
    {
        style::drawFocus(graphics, slider.getLocalBounds().toFloat());
    }
    if (!slider.isEnabled())
    {
        graphics.endTransparencyLayer();
    }
}

CabinSlider::CabinSlider(const juce::String &title, SliderStyle sliderStyle, juce::Colour accent)
    : juce::Slider(sliderStyle, NoTextBox)
{
    setTitle(title);
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(true);
    setScrollWheelEnabled(false);
    setColour(trackColourId, accent);
    setColour(thumbColourId, style::kText);
}

auto CabinSlider::keyPressed(const juce::KeyPress &key) -> bool
{
    const auto code = key.getKeyCode();
    const auto step = getInterval() > 0.0 ? getInterval() : 0.1;
    if (code == juce::KeyPress::leftKey || code == juce::KeyPress::downKey)
    {
        setValue(getValue() - step, juce::sendNotificationSync);
        return true;
    }
    if (code == juce::KeyPress::rightKey || code == juce::KeyPress::upKey)
    {
        setValue(getValue() + step, juce::sendNotificationSync);
        return true;
    }
    return juce::Slider::keyPressed(key);
}

void CabinSlider::focusGained(FocusChangeType) { repaint(); }

void CabinSlider::focusLost(FocusChangeType) { repaint(); }

auto CabinButton::keyPressed(const juce::KeyPress &key) -> bool
{
    if (key.getKeyCode() == juce::KeyPress::spaceKey && isEnabled())
    {
        triggerClick();
        return true;
    }
    return juce::TextButton::keyPressed(key);
}

} // namespace dj::ui
