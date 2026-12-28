#pragma once

#include "audio/engine/Engine.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace dj::ui
{
namespace style
{
inline const juce::Colour kDeck{0xff181b1e};
inline const juce::Colour kWell{0xff101214};
inline const juce::Colour kPanel{0xff202428};
inline const juce::Colour kRule{0xff373c41};
inline const juce::Colour kText{0xfff3f5f6};
inline const juce::Colour kSecondary{0xffb1bbc3};
inline const juce::Colour kScale{0xff87929b};
inline const juce::Colour kRail{0xff6c777e};
inline const juce::Colour kDeckA{0xff76d6ff};
inline const juce::Colour kDeckB{0xffffae70};
inline const juce::Colour kDanger{0xffff938e};
inline const juce::Colour kLoopActive{0xff73edb4};
inline const juce::Colour kFocus{0xfffff4a6};
inline const juce::Colour kWarningBackground{0xff491e21};
inline const juce::Colour kWarningText{0xffffdad8};

inline constexpr int kControlGap{12};
inline constexpr int kButtonHeight{40};
inline constexpr int kPanelHeadingHeight{90};
inline constexpr int kTimerHz{30};

[[nodiscard]] inline auto deckColour(audio::Deck deck) -> juce::Colour
{
    return deck == audio::Deck::a ? kDeckA : kDeckB;
}

[[nodiscard]] inline auto deckLetter(audio::Deck deck) -> juce::String
{
    return deck == audio::Deck::a ? "A" : "B";
}

[[nodiscard]] inline auto font(float height, bool bold = false) -> juce::Font
{
    return juce::Font{juce::FontOptions{height, bold ? juce::Font::bold : juce::Font::plain}};
}

[[nodiscard]] inline auto numberFont(float height) -> juce::Font
{
    return juce::Font{
        juce::FontOptions{juce::Font::getDefaultMonospacedFontName(), height, juce::Font::plain}};
}

[[nodiscard]] inline auto panelInset(int width) -> int { return std::clamp(width / 16, 16, 46); }

inline void describeLabel(juce::Label &label, const juce::Font &typeface, juce::Colour colour,
                          juce::Justification alignment)
{
    label.setFont(typeface);
    label.setColour(juce::Label::textColourId, colour);
    label.setJustificationType(alignment);
    label.setBorderSize({});
    label.setInterceptsMouseClicks(false, false);
}

inline void describeButton(juce::TextButton &button, const juce::String &accessibleTitle,
                           juce::Colour background = kPanel, juce::Colour text = kText)
{
    button.setTitle(accessibleTitle);
    button.setColour(juce::TextButton::buttonColourId, background);
    button.setColour(juce::TextButton::textColourOffId, text);
}

void drawFocus(juce::Graphics &, juce::Rectangle<float> bounds);
} // namespace style

class FocusedComboBox : public juce::ComboBox
{
  public:
    void paintOverChildren(juce::Graphics &) override;
};

class CabinLookAndFeel final : public juce::LookAndFeel_V4
{
  public:
    CabinLookAndFeel();
    void drawTableHeaderColumn(juce::Graphics &, juce::TableHeaderComponent &, const juce::String &,
                               int, int, int, bool, bool, int) override;
    void drawButtonBackground(juce::Graphics &, juce::Button &, const juce::Colour &, bool hovered,
                              bool pressed) override;
    void drawButtonText(juce::Graphics &, juce::TextButton &, bool hovered, bool pressed) override;
    auto getTextButtonFont(juce::TextButton &, int height) -> juce::Font override;
    void drawComboBox(juce::Graphics &, int width, int height, bool down, int buttonX, int buttonY,
                      int buttonWidth, int buttonHeight, juce::ComboBox &) override;
    void positionComboBoxText(juce::ComboBox &, juce::Label &) override;
    auto getSliderThumbRadius(juce::Slider &) -> int override;
    void drawLinearSlider(juce::Graphics &, int x, int y, int width, int height, float position,
                          float minimumPosition, float maximumPosition, juce::Slider::SliderStyle,
                          juce::Slider &) override;
};

class CabinSlider : public juce::Slider
{
  public:
    CabinSlider(const juce::String &title, SliderStyle sliderStyle, juce::Colour accent);
    auto keyPressed(const juce::KeyPress &key) -> bool override;
    void focusGained(FocusChangeType) override;
    void focusLost(FocusChangeType) override;
};

class CabinButton final : public juce::TextButton
{
  public:
    using juce::TextButton::TextButton;
    auto keyPressed(const juce::KeyPress &key) -> bool override;
};
} // namespace dj::ui
