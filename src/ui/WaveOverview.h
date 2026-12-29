#pragma once

#include "domain/BeatGrid.h"
#include "ui/CabinetStyle.h"
#include "ui/WaveDrawing.h"

#include <memory>

namespace dj::app
{
struct TrackInfo;
struct DeckControls;
class LiveControls;
} // namespace dj::app

namespace dj::ui
{
class WaveOverview final : public juce::Slider
{
  public:
    explicit WaveOverview(audio::Deck deck, app::LiveControls *controls = nullptr);
    ~WaveOverview() override;
    void show(const app::TrackInfo &, const app::DeckControls &, double positionSeconds,
              double durationSeconds, int zoomSeconds);
    void setAccent(juce::Colour);
    void setGrid(const grid::BeatGrid &);
    void setWaveOptions(bool bands, bool savedLoops);
    void paint(juce::Graphics &) override;
    void resized() override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }
    void valueChanged() override { repaint(); }
    auto keyPressed(const juce::KeyPress &) -> bool override;
    void mouseDown(const juce::MouseEvent &) override;
    void mouseDrag(const juce::MouseEvent &) override;
    void mouseUp(const juce::MouseEvent &) override;
    void mouseMove(const juce::MouseEvent &) override;

  private:
    void rebuild();
    void updateMarkContext(const app::TrackInfo &, const app::DeckControls &);
    void describeMarks();
    void openTransitionMenu(double seconds, juce::Rectangle<int> anchor);
    void closeTransitionMenu();
    [[nodiscard]] auto timeAt(float x) const -> double;

    audio::Deck deck;
    app::LiveControls *live;
    juce::Colour ink;
    std::shared_ptr<const wave::Waveform> waveform;
    waveDrawing::Markers marks;
    grid::BeatGrid beatGrid;
    juce::Image cache;
    double position{}, duration{}, window{};
    std::uint64_t markGeneration{};
    bool drawBands{}, drawSavedLoops{true}, markGesture{}, markIdentified{}, markReady{};
    juce::String trackName;
    SafePointer<juce::Component> menuWindow;
};
} // namespace dj::ui
