#pragma once
#include "ui/CabinetStyle.h"

namespace dj::ui
{
class DeckColourPanel final : public juce::Component
{
  public:
    DeckColourPanel();
    void open(app::DeckColours);
    void paint(juce::Graphics &) override;
    void resized() override;
    auto keyPressed(const juce::KeyPress &) -> bool override;
    std::function<bool(app::DeckColours)> save;
    std::function<void()> onClose;

  private:
    class Swatch final : public juce::Button
    {
      public:
        Swatch() : Button(juce::String{}) {}
        void paintButton(juce::Graphics &, bool, bool) override;
        void focusGained(FocusChangeType) override { repaint(); }
        void focusLost(FocusChangeType) override { repaint(); }
        juce::Colour ink;
    };
    void select(int row, int index);
    void preview(app::DeckColours);
    void close();
    std::array<std::array<Swatch, app::kDeckColourCount>, 2> choices;
    app::DeckColours pair;
    juce::Rectangle<int> card;
    juce::Label hint;
    juce::TextButton reset, cancel, apply;
};
} // namespace dj::ui
