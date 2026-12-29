#pragma once

#include "ui/DeckPads.h"
#include "ui/WaveOverview.h"

#include <memory>
#include <optional>

namespace dj::app
{
class Session;
class LiveControls;
struct TrackInfo;
} // namespace dj::app

namespace dj::ui
{
class DeckView final : public juce::Component,
                       public juce::FileDragAndDropTarget,
                       public juce::DragAndDropTarget
{
  public:
    DeckView(app::Session &session, audio::Deck deck, app::LiveControls &controls);
    std::function<void(audio::Deck, const juce::File &, std::uint64_t)> onManualLoad;
    std::function<bool(const juce::DragAndDropTarget::SourceDetails &, bool)> onTrackDrag;
    void show(const audio::DeckSnapshot &, const app::TrackInfo &, bool connected);
    void setGrid(const grid::BeatGrid &next) { seek.setGrid(next); }
    void setWaveOptions(bool bands, bool savedLoops) { seek.setWaveOptions(bands, savedLoops); }
    void setZoom(int seconds) { zoomSeconds = seconds; }
    void setDeckColours(app::DeckColours);
    void setLayout(app::DeckLayout layout) { controls.setLayout(layout); }
    void paint(juce::Graphics &) override;
    void resized() override;
    void focusGained(FocusChangeType) override;
    void focusLost(FocusChangeType) override;
    auto keyPressed(const juce::KeyPress &) -> bool override;

  private:
    class TempoLabel final : public juce::Label
    {
      public:
        explicit TempoLabel(DeckView &owner) : view(owner) {}
        auto keyPressed(const juce::KeyPress &) -> bool override;
        void mouseDoubleClick(const juce::MouseEvent &) override;
        void paintOverChildren(juce::Graphics &) override;
        void focusGained(FocusChangeType) override { repaint(); }
        void focusLost(FocusChangeType) override { repaint(); }

      private:
        DeckView &view;
    };

    class TempoEditor final : public juce::TextEditor
    {
      public:
        explicit TempoEditor(DeckView &owner) : view(owner) {}
        auto keyPressed(const juce::KeyPress &) -> bool override;
        void focusLost(FocusChangeType) override;

      private:
        DeckView &view;
    };

    class TransportButton final : public juce::TextButton
    {
      public:
        using juce::TextButton::TextButton;

        // Dispatch before another audio snapshot can change the displayed action.
        void triggerClick() override
        {
            if (isEnabled())
                internalClickCallback(juce::ModifierKeys::getCurrentModifiers());
        }

        auto keyPressed(const juce::KeyPress &key) -> bool override
        {
            if (key.getKeyCode() == juce::KeyPress::spaceKey && isEnabled())
            {
                triggerClick();
                return true;
            }
            return juce::TextButton::keyPressed(key);
        }
    };

    auto isInterestedInFileDrag(const juce::StringArray &files) -> bool override;
    void fileDragEnter(const juce::StringArray &, int, int) override;
    void fileDragExit(const juce::StringArray &) override;
    void filesDropped(const juce::StringArray &files, int, int) override;
    auto isInterestedInDragSource(const SourceDetails &) -> bool override;
    void itemDragEnter(const SourceDetails &) override;
    void itemDragExit(const SourceDetails &) override;
    void itemDropped(const SourceDetails &) override;
    [[nodiscard]] auto isCurrentTrackDrag(const SourceDetails &) const -> bool;
    void loadOrCancel();
    void updateControls(const audio::DeckSnapshot &, const app::TrackInfo &, bool connected);
    void showTrackPosition(const audio::DeckSnapshot &, const app::TrackInfo &);
    void layoutTrackHeader(juce::Rectangle<int> area);
    void configureTempo();
    void updateTempo(bool connected);
    auto openTempoEditor() -> bool;
    void closeTempoEditor(bool restoreFocus);
    void confirmTempo();
    void stepTempoDraft(int cents);
    void loadManual(const juce::File &file);
    [[nodiscard]] auto canSeek(std::uint64_t generation) const -> bool;
    [[nodiscard]] auto canReplaceNow() const -> bool;

    app::Session &session;
    app::LiveControls &live;
    const audio::Deck deck;
    juce::Colour accent{style::deckColour(deck)};
    const juce::String letter{style::deckLetter(deck)};
    juce::Label deckLetterLabel, trackTitle, trackDetail, tempoUnit;
    TempoLabel tempo{*this};
    TempoEditor tempoEditor{*this};
    DeckSurfaceLookAndFeel surfaceStyle{accent};
    CabinButton load, start;
    TransportButton play;
    WaveOverview seek;
    std::unique_ptr<juce::FileChooser> picker;
    DeckPads controls;
    std::optional<SourceDetails> trackDrag;
    std::uint64_t trackDragGeneration{};
    int zoomSeconds{8};
    double positionBeforeDrag{};
    std::uint64_t shownGeneration{}, dragGeneration{};
    std::uint64_t tempoEditGeneration{};
    bool hasTrack{};
    bool draggingFile{};
    bool choosingFile{};
    bool draggingSeek{};
    bool loading{};
    bool transportPauses{};
    bool tempoEditable{};
};

} // namespace dj::ui
