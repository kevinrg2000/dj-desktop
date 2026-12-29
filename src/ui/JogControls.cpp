#include "ui/DeckPads.h"

#include "ui/ControlIcon.h"

#include <algorithm>

namespace dj::ui
{
namespace
{
auto isTransport(const juce::String &id) -> bool { return id == "play" || id == "pause"; }

auto buttonFill(juce::Colour colour, bool hovered, bool pressed) -> juce::Colour
{
    return pressed ? colour.darker(0.16F) : hovered ? colour.brighter(0.18F) : colour;
}

} // namespace

DeckSurfaceLookAndFeel::DeckSurfaceLookAndFeel(juce::Colour deckAccent)
{
    setColour(juce::PopupMenu::backgroundColourId, style::kPanel);
    setColour(juce::PopupMenu::textColourId, style::kText);
    setAccent(deckAccent);
}

void DeckSurfaceLookAndFeel::setAccent(juce::Colour colour)
{
    accent = colour;
    setColour(juce::PopupMenu::highlightedBackgroundColourId, accent);
    setColour(juce::PopupMenu::highlightedTextColourId, style::textOnDeckColour(accent));
}

void DeckSurfaceLookAndFeel::drawButtonBackground(juce::Graphics &graphics, juce::Button &button,
                                                  const juce::Colour &colour, bool hovered,
                                                  bool pressed)
{
    const auto bounds = button.getLocalBounds().toFloat().reduced(0.5F);
    const auto enabled = button.isEnabled();
    const auto active = button.getToggleState() || isTransport(button.getComponentID());
    const auto fill = buttonFill(colour, hovered, pressed);
    const auto border = active && button.getComponentID() == "loop" ? style::kLoopActive
                        : active                                    ? accent
                        : hovered                                   ? style::kText
                                                                    : style::kRail;
    graphics.setColour(fill.withMultipliedAlpha(enabled ? 1.0F : 0.48F));
    graphics.fillRoundedRectangle(bounds, 4.0F);
    graphics.setColour(border.withMultipliedAlpha(enabled ? 0.86F : 0.45F));
    graphics.drawRoundedRectangle(bounds, 4.0F, 1.0F);
    if (enabled && button.hasKeyboardFocus(false))
        style::drawFocus(graphics, button.getLocalBounds().toFloat());
}

void DeckSurfaceLookAndFeel::drawButtonText(juce::Graphics &graphics, juce::TextButton &button,
                                            bool hovered, bool pressed)
{
    const auto id = button.getComponentID();
    const auto on = button.getToggleState();
    const auto ink = (hovered || pressed)
                         ? style::textOnDeckColour(
                               buttonFill(button.findColour(on ? juce::TextButton::buttonOnColourId
                                                               : juce::TextButton::buttonColourId),
                                          hovered, pressed))
                         : button.findColour(on ? juce::TextButton::textColourOnId
                                                : juce::TextButton::textColourOffId);
    graphics.setColour(ink.withMultipliedAlpha(button.isEnabled() ? 1.0F : 0.54F));
    if (isTransport(id))
    {
        const auto centre = button.getLocalBounds().toFloat().getCentre();
        drawControlIcon(graphics, id, centre.x - 9.F, centre.y - 9.F);
        return;
    }
    const auto numberedPad = id.startsWith("pad") && id.length() == 4;
    const auto narrow = numberedPad && button.getWidth() < 42;
    const auto font =
        narrow ? 12.0F : std::clamp(static_cast<float>(button.getHeight()) * 0.45F, 12.0F, 16.0F);
    const auto &caption = button.getButtonText();
    const auto text = narrow && (caption.endsWith(" beat") || caption.endsWith(" beats"))
                          ? caption.upToFirstOccurrenceOf(" ", false, false)
                          : caption;
    graphics.setFont(style::font(numberedPad && text.length() == 1 ? font + 2.0F : font, true));
    graphics.drawFittedText(text, button.getLocalBounds().reduced(2, 0),
                            juce::Justification::centred, 1, 0.74F);
}

auto DeckSurfaceLookAndFeel::getComboBoxFont(juce::ComboBox &box) -> juce::Font
{
    auto font = juce::LookAndFeel_V4::getComboBoxFont(box);
    if (box.getComponentID() == "mode" && box.getWidth() < 100)
        font.setHeight(12.F);
    return font;
}

void DeckSurfaceLookAndFeel::drawLinearSlider(juce::Graphics &graphics, int x, int y, int width,
                                              int height, float position, float, float,
                                              juce::Slider::SliderStyle, juce::Slider &slider)
{
    const auto area = juce::Rectangle<int>{x, y, width, height}.toFloat();
    const auto centre = area.getCentreX();
    const auto capWidth = std::min(36.0F, area.getWidth() - 4.0F);
    const auto cap = juce::Rectangle<float>{capWidth, 16.0F}.withCentre({centre, position});

    constexpr int kTicks{20};
    for (int i = 0; i <= kTicks; ++i)
    {
        const auto tickY = area.getY() + area.getHeight() * static_cast<float>(i) / kTicks;
        const auto half = capWidth * (i % 5 == 0 ? 0.51F : 0.31F);
        graphics.setColour(i == kTicks / 2 ? style::kSecondary : style::kRule);
        graphics.drawHorizontalLine(juce::roundToInt(tickY), centre - half, centre + half);
    }
    graphics.setColour(style::kWell);
    graphics.fillRect(area.withSizeKeepingCentre(7.0F, area.getHeight()));
    graphics.setColour(style::kRule);
    graphics.fillRect(area.withSizeKeepingCentre(1.0F, area.getHeight()));
    graphics.setColour(style::kPanel.interpolatedWith(style::kRail, 0.5F));
    graphics.fillRect(cap);
    graphics.setColour(style::kRail);
    graphics.drawRect(cap, 1.0F);
    graphics.setColour(accent);
    graphics.fillRect(cap.withSizeKeepingCentre(capWidth - 2.0F, 2.0F));
    if (slider.hasKeyboardFocus(false) && slider.isEnabled())
        style::drawFocus(graphics, slider.getLocalBounds().toFloat());
}

} // namespace dj::ui
