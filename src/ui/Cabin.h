#pragma once

#include "app/ClipStudio.h"
#include "app/GridStudio.h"
#include "app/MasterStudio.h"
#include "features/clips/ClipPanel.h"
#include "features/grid/GridPanel.h"
#include "features/library/TrackBrowser.h"
#include "features/midi/MixtrackInput.h"
#include "features/recording/MasterPanel.h"
#include "ui/CabinetStyle.h"
#include "ui/DeckColourPanel.h"
#include "ui/DeckView.h"
#include "ui/EffectBar.h"
#include "ui/MasterTrace.h"
#include "ui/MixerView.h"
#include "ui/WaveDisplay.h"

#include <array>

namespace dj::ui
{
class Cabin final : public juce::Component, public juce::DragAndDropContainer, private juce::Timer
{
  public:
    explicit Cabin(app::Session &session, bool useHardware = false,
                   std::filesystem::path catalog = {});
    ~Cabin() override;

    void releaseRolls() { live.releaseRolls(); }
    void paint(juce::Graphics &) override;
    void resized() override;
    auto keyPressed(const juce::KeyPress &) -> bool override;

  private:
    void timerCallback() override;
    void showClips(bool);
    void showRecording(bool);
    void showGrid(std::optional<audio::Deck>);
    void refreshGrid();
    void refreshLights();
    void configureDeckLayout();
    void showDeckColours();
    void applyDeckColours();
    void configureZoom();
    void describeWaveMode(bool preparing, bool unavailable);
    bool preparingBands{}, unavailableBands{};
    void setWaveZoom(int choice);
    void updateRecording();
    void dispatch(const midi::Action &, float value);
    void layoutHeader(juce::Rectangle<int>);
    void refreshRoute();
    void drawIdentity(juce::Graphics &) const;

    app::Session &session;
    CabinLookAndFeel look;
    app::LiveControls live;
    MasterTrace trace;
    WaveDisplay waves;
    TrackBrowser browser;
    app::GridStudio grid;
    GridPanel gridPanel;
    EffectBar effects;
    DeckView deckA, deckB;
    MixerView mixer;
    juce::Label productName, route, warning, diagnostics;
    CabinButton cabinButton, output, midiButton, clipsButton, recordingButton;
    class DeckLayoutMenu final : public FocusedComboBox
    {
      public:
        auto keyPressed(const juce::KeyPress &) -> bool override;
    };
    DeckLayoutMenu deckLayout;
    app::MasterStudio masterStudio;
    MasterPanel recordingPanel;
    std::filesystem::path clipPath;
    std::unique_ptr<app::ClipStudio> studio;
    std::unique_ptr<ClipPanel> clips;
    bool editing{};
    class WaveZoom final : public FocusedComboBox
    {
      public:
        auto keyPressed(const juce::KeyPress &) -> bool override;
    };
    WaveZoom zoom;
    int waveSeconds{8}, wavePercent{100};
    WaveDisplay::VisibleDecks waveDecks{WaveDisplay::VisibleDecks::both};
    waveDrawing::Channels waveChannels{waveDrawing::Channels::automatic};
    juce::Label midiMessage;
    midi::MixtrackInput input;
    double lastFrame{};
    juce::TooltipWindow tooltips{this, 650};
    juce::Rectangle<int> identityMark, rhythmLights;
    std::array<int, audio::kDeckCount> activeBeats{};
    std::array<waveDrawing::Guide, audio::kDeckCount> guides{};
    int footerTop{};
    DeckColourPanel colourPanel;
};
} // namespace dj::ui
