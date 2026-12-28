#pragma once
#include "app/DeckLayout.h"
#include "ui/ConsoleKnob.h"

#include <array>

namespace dj::ui
{
class EffectBar final : public juce::Component
{
  public:
    explicit EffectBar(app::LiveControls &);
    ~EffectBar() override;
    void resized() override;
    void visibilityChanged() override;
    void paint(juce::Graphics &) override;
    void show();
    void setLayout(app::DeckLayout);
    void setMixerWidth(int);
    std::function<void(app::DeckLayout)> onLayout;

  private:
    class HoldButton final : public juce::TextButton
    {
      public:
        auto held() const -> bool { return isDown() || keyboardHeld; }
        auto keyPressed(const juce::KeyPress &) -> bool override;
        auto keyStateChanged(bool down) -> bool override;
        void focusLost(FocusChangeType) override;
        void release();

      private:
        void setKeyboardHeld(bool held);
        bool keyboardHeld{};
    };

    struct DeckEffects
    {
        juce::Label section, wetLabel;
        FocusedComboBox choice, beats;
        ConsoleKnob wet;
        HoldButton hold;
        CabinButton latch;
        int shownEffect{}, shownBeats{};
        bool holding{};
    };
    void configureEq();
    void configureViews();
    void configureDeck(std::size_t);
    void configureParameters(std::size_t, const juce::String &, const juce::String &);
    void configureSwitches(std::size_t, const juce::String &, const juce::String &);
    void showDeck(std::size_t);
    static void layoutDeck(DeckEffects &, juce::Rectangle<int>);
    void layoutCentre(juce::Rectangle<int>);
    auto centreWidth() const -> int;

    app::LiveControls &live;
    std::array<DeckEffects, 2> decks;
    std::array<CabinButton, 3> layouts;
    FocusedComboBox eq;
    app::DeckLayout selected{app::DeckLayout::full};
    bool shownAdaptive{};
    int mixerWidth{};
};
} // namespace dj::ui
