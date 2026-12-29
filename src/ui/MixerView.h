#pragma once

#include "ui/ConsoleKnob.h"

#include <array>

namespace dj::app
{
class Session;
}

namespace dj::ui
{
class MixerView final : public juce::Component
{
  public:
    explicit MixerView(app::LiveControls &controls);
    void show(const audio::Snapshot &snapshot);
    void setDeckColours(app::DeckColours);
    void paint(juce::Graphics &) override;
    void resized() override;

  private:
    struct Channel
    {
        Channel(app::LiveControls &controls, audio::Deck deck);
        void layout(juce::Rectangle<int> area);
        void show(float confirmedLevel);
        void setAccent(juce::Colour, juce::Colour text);
        juce::Label label, level;
        CabinSlider fader;
        bool dragging{};
    };

    void layoutCrossfader(juce::Rectangle<int> area);
    void drawMeters(juce::Graphics &) const;
    app::LiveControls &live;
    std::array<ConsoleKnob, 3> master;
    std::array<std::array<ConsoleKnob, 5>, 2> eq;
    std::array<CabinButton, 2> pfl;
    app::DeckColours deckColours;
    std::array<float, 4> peaks{};
    juce::Rectangle<int> meterArea;

    Channel channelA, channelB;
    juce::Label endpointA, endpointB;
    class Crossfader final : public CabinSlider
    {
      public:
        using CabinSlider::CabinSlider;
        void mouseDown(const juce::MouseEvent &) override;
        void mouseUp(const juce::MouseEvent &) override;
        void mouseDrag(const juce::MouseEvent &) override;
        void mouseDoubleClick(const juce::MouseEvent &) override;
        auto keyPressed(const juce::KeyPress &) -> bool override;
        std::function<void()> onMenu;

      private:
        bool menuGesture{};
    };
    void selectCurve();
    void describeCurve(audio::CrossfaderCurve);
    Crossfader crossfader;
    audio::CrossfaderCurve curve{audio::CrossfaderCurve::linear};
    juce::Rectangle<int> crossBounds;
    int headingBottom{};
    bool draggingCrossfader{};
};
} // namespace dj::ui
