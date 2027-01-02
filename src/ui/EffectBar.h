#pragma once
#include "EffectMemoryPanel.h"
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
    void paintOverChildren(juce::Graphics &) override;
    void show();
    void setDeckColours(app::DeckColours);
    void setMixerWidth(int);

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

    class EffectChoice final : public FocusedComboBox
    {
      public:
        std::function<void()> onMemories;
        auto keyPressed(const juce::KeyPress &) -> bool override;
        void mouseDown(const juce::MouseEvent &) override;
    };

    struct DeckEffects
    {
        juce::Label section, wetLabel;
        EffectChoice choice;
        FocusedComboBox beats;
        ConsoleKnob wet;
        HoldButton hold;
        CabinButton latch;
        int shownEffect{}, shownBeats{};
        bool holding{};
    };
    void configureEq();
    void configureHotCue();
    void configureMemories();
    void showMemories(juce::Component &source);
    auto hasPendingChoice() const -> bool;
    void configureDeck(std::size_t);
    void configureParameters(std::size_t, const juce::String &, const juce::String &);
    void configureSwitches(std::size_t, const juce::String &, const juce::String &);
    void showDeck(std::size_t);
    void showHotCue();
    void layoutCentre(juce::Rectangle<int>);
    static void layoutDeck(DeckEffects &, juce::Rectangle<int>);
    auto centreWidth() const -> int;

    app::LiveControls &live;
    std::array<DeckEffects, 2> decks;
    FocusedComboBox eq;
    CabinButton hotCue, memories;
    EffectMemoryPanel memoryPanel;
    bool shownAdaptive{};
    bool compactHotCue{};
    int mixerWidth{};
};
} // namespace dj::ui
