#pragma once

#include "ui/CabinetStyle.h"
#include "ui/WaveDrawing.h"

#include <array>
#include <functional>
#include <memory>

namespace dj::app
{
class Session;
class LiveControls;
struct ViewState;
struct TrackInfo;
} // namespace dj::app

namespace dj::wave
{
class Waveform;
}

namespace dj::ui
{
class WaveDisplay final : public juce::Component
{
  public:
    enum class VisibleDecks
    {
        both,
        a,
        b
    };

    explicit WaveDisplay(app::Session &session);
    ~WaveDisplay() override;
    void show(const app::ViewState &view);
    [[nodiscard]] auto activeBeats() const -> std::array<int, audio::kDeckCount>;
    [[nodiscard]] auto guides() const -> std::array<waveDrawing::Guide, audio::kDeckCount>;
    void setControls(const app::LiveControls &live) { controls = &live; }
    void setGrid(audio::Deck deck, const grid::BeatGrid &, bool editing, bool canEdit);
    void setZoom(int seconds, int percent);
    void setDeckColours(app::DeckColours);
    void setVisibleDecks(VisibleDecks);
    void setWaveOptions(bool bands, bool savedLoops);
    void setChannels(waveDrawing::Channels);
    void resized() override;

    std::function<void(audio::Deck)> onEdit;

  private:
    class Lane;
    std::unique_ptr<Lane> laneA, laneB;
    const app::LiveControls *controls{};
    VisibleDecks visibleDecks{VisibleDecks::both};
};
} // namespace dj::ui
