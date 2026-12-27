#pragma once
#include "ui/ConsoleKnob.h"

#include <array>

namespace dj::ui
{
class EffectBar final : public juce::Component
{
  public:
    explicit EffectBar(app::LiveControls &);
    void resized() override;
    void paint(juce::Graphics &) override;
    void show();

  private:
    class HoldButton final : public juce::TextButton
    {
      public:
        auto held() const -> bool { return isDown() || keyboardHeld; }
        auto keyPressed(const juce::KeyPress &) -> bool override;
        auto keyStateChanged(bool down) -> bool override;
        void focusLost(FocusChangeType) override;

      private:
        void setKeyboardHeld(bool held);
        bool keyboardHeld{};
    };

    app::LiveControls &live;
    std::array<CabinButton, 6> choices;
    std::array<HoldButton, 2> hold;
    std::array<CabinButton, 2> latch;
    std::array<bool, 2> holding{};
    juce::Label section, wetLabel;
    ConsoleKnob wet;
    FocusedComboBox eq, beats;
    bool shownAdaptive{};
};
} // namespace dj::ui
