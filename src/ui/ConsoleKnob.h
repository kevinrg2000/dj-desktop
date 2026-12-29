#pragma once
#include "app/LiveControls.h"
#include "ui/CabinetStyle.h"

namespace dj::ui
{
class ConsoleKnob final : public juce::Slider
{
  public:
    enum class Presentation
    {
        beside,
        stacked,
        horizontal
    };
    ConsoleKnob();
    void setPresentation(Presentation);
    void setAccent(juce::Colour);
    void connect(app::LiveControls &controller, const juce::String &id, const juce::String &name,
                 float home, juce::Colour colour);
    void show(float value);
    auto getTooltip() -> juce::String override;
    void paint(juce::Graphics &g) override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }

  private:
    void drawDial(juce::Graphics &, juce::Rectangle<float>) const;
    void drawHorizontal(juce::Graphics &, juce::Rectangle<int>) const;
    app::LiveControls *controls{};
    juce::String action, caption;
    std::optional<float> physical;
    juce::Colour ink;
    Presentation presentation{Presentation::beside};
    bool bipolar{};
    bool dragging{};
};
} // namespace dj::ui
