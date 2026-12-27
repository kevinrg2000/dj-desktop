#pragma once

#include "domain/BeatGrid.h"
#include "ui/CabinetStyle.h"
#include "ui/WaveDrawing.h"

#include <memory>

namespace dj::app
{
struct TrackInfo;
struct DeckControls;
} // namespace dj::app

namespace dj::ui
{
class WaveOverview final : public juce::Slider
{
  public:
    explicit WaveOverview(audio::Deck deck);
    void show(const app::TrackInfo &, const app::DeckControls &, double positionSeconds,
              double durationSeconds, int zoomSeconds);
    void setGrid(const grid::BeatGrid &);
    void paint(juce::Graphics &) override;
    void resized() override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }
    void valueChanged() override { repaint(); }
    auto keyPressed(const juce::KeyPress &) -> bool override;

  private:
    void rebuild();

    juce::Colour ink;
    std::shared_ptr<const wave::Waveform> waveform;
    waveDrawing::Markers marks;
    grid::BeatGrid beatGrid;
    juce::Image cache;
    double position{}, duration{}, window{};
};
} // namespace dj::ui
