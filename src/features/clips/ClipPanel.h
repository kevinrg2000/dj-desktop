#pragma once

#include "audio/engine/Capture.h"
#include "features/clips/ClipTimeline.h"
#include "features/clips/PianoEditor.h"

namespace dj::app
{
class ClipStudio;
class Session;
struct ViewState;
} // namespace dj::app

namespace dj::ui
{
class ClipPanel final : public juce::Component,
                        public juce::DragAndDropContainer,
                        private juce::ListBoxModel
{
  public:
    ClipPanel(app::ClipStudio &, app::Session &);
    ~ClipPanel() override;
    void update(const app::ViewState &);
    void setDeckColours(app::DeckColours);
    void triggerMark();
    void triggerCapture();
    std::function<void()> onCollapse;

  private:
    void visibilityChanged() override;
    void configureStudio();
    void configurePatterns();
    void refreshPatterns();
    void refreshOutput();
    void configurePlayback();
    void refreshPlayback();
    void refreshPlaybackRange();
    void togglePlayback();
    void reviewPlaybackRange();
    void clearPlaybackRange();
    auto playbackRoute() const -> audio::PreviewRoute;
    auto playbackRange() const -> std::optional<clips::BarRange>;
    void chooseBlock(int index);
    void changeBlock(int delta);
    void repeatPattern();
    void patternForm(int mode);
    void layoutStudio(juce::Rectangle<int>, bool compact);
    void layoutOutput(juce::Rectangle<int>, bool compact);
    void configurePiano();
    void showPiano(bool);
    void refreshPianoVisibility();
    void paint(juce::Graphics &) override;
    void resized() override;
    void layoutHeader(juce::Rectangle<int>, bool compact);
    void layoutCapture(juce::Rectangle<int>, bool compact);
    void layoutTools(juce::Rectangle<int>);
    auto keyPressed(const juce::KeyPress &) -> bool override;
    auto getNumRows() -> int override;
    auto getNameForRow(int row) -> juce::String override;
    auto getTooltipForRow(int row) -> juce::String override;
    auto getDragSourceDescription(const juce::SparseSet<int> &rows) -> juce::var override;
    void paintListBoxItem(int row, juce::Graphics &, int width, int height, bool selected) override;
    void selectedRowsChanged(int row) override;
    auto refreshComponentForRow(int, bool, juce::Component *) -> juce::Component * override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent &) override;
    void returnKeyPressed(int row) override;
    void deleteKeyPressed(int row) override;
    void configureBank();
    void refreshBank(bool switched);
    void layoutBank(juce::Rectangle<int>, bool compact, int buttonHeight);
    void remapBankSelection(const juce::SparseSet<int> &);
    void refreshPitch(int row);
    void confirmBankRemoval();
    void showBankNameMenu(int row, const juce::MouseEvent &);
    void renameBankClip(int row);
    auto bankRows(const juce::SparseSet<int> &) const -> std::vector<int>;

    void configureControls();
    void configureProject();
    void configureDecks();
    void configureCapture();
    void configureEditor();
    void wire(juce::TextButton &, const juce::String &id, const juce::String &text,
              std::function<void()>);
    void caption(juce::Label &, const juce::String &text, bool prominent = false);
    static constexpr std::array kCaptureBars{1, 2, 4, 8};
    static constexpr std::array kSnapSteps{16, 4, 2, 1};
    void refreshProject();
    void refreshEditor();
    void refreshCapture();
    [[nodiscard]] auto captureCaption(audio::CaptureState, bool ready) const -> juce::String;
    void refreshCaptureTiming(const audio::CaptureStatus &, const juce::String &duration);
    void captureSelectionChanged();
    void refreshDecks(const app::ViewState &);
    void showNotice(const juce::String &, bool error = false);
    void showDragNotice(const juce::String &, bool error);
    void refreshNotice();
    void createProject();
    void eject(audio::Deck);
    void sendMix(audio::Deck deck);
    void refreshDestinations();
    void trimClip();
    void help();
    void addSelected();
    [[nodiscard]] auto sourceIndex() const -> int;
    [[nodiscard]] auto captureBars() const -> int;
    [[nodiscard]] auto useGridCapture() const -> bool;

    app::ClipStudio &studio;
    app::Session &session;
    CabinLookAndFeel look;
    app::DeckColours deckColours;
    ClipTimeline timeline;
    PianoEditor piano;
    CabinButton openPiano;
    int pianoEntryBar{};
    class BankList final : public juce::ListBox
    {
      public:
        using juce::ListBox::ListBox;
        std::function<void(int)> onRename;

      private:
        auto keyPressed(const juce::KeyPress &) -> bool override;
        void paintOverChildren(juce::Graphics &graphics) override
        {
            if (hasKeyboardFocus(true))
                style::drawFocus(graphics, getLocalBounds().toFloat());
        }
        void focusGained(FocusChangeType) override { repaint(); }
        void focusLost(FocusChangeType) override { repaint(); }
        void focusOfChildComponentChanged(FocusChangeType) override { repaint(); }
    } bank;
    static constexpr int kManualCapture = 1, kGridCapture = 2;
    FocusedComboBox projects, source, lengths, startMode, snap;
    juce::Label heading, sourceLabel, tempo, captureInfo, next, bankTitle, bankEmpty, snapLabel,
        cursorValue, summary, hint, notice;
    CabinButton newProject, helpButton, mark, capture, add, undo, redo, back, forward, split, trim,
        remove, duplicate, collapse;
    FocusedComboBox patterns, visibleBar, scope, previewDestination;
    CabinButton previewRangeButton, samplerSend;
    juce::Label publicNotice;
    std::optional<clips::BarRange> requestedRange, availableRange;
    bool playableRange{};
    std::uint64_t playbackContext{};
    int playbackPattern{-1};
    CabinButton makeSound, hearSound, listen, saveWav, newPattern, variation, repeat, shorten,
        prevBlock, nextBlock, unlink;
    std::array<CabinButton, 2> take;
    CabinButton deleteBank;
    class PitchToggle final : public juce::ToggleButton
    {
        auto keyPressed(const juce::KeyPress &) -> bool override;
        void paintButton(juce::Graphics &, bool hovered, bool pressed) override;
    } preservePitch;
    struct PatternBlock final : juce::TextButton
    {
        std::function<void()> onRemove;
        auto keyPressed(const juce::KeyPress &) -> bool override;
        clips::Pattern pattern;
        bool current{};
        void paintButton(juce::Graphics &, bool, bool) override;
    };
    std::array<PatternBlock, 4> blocks;
    juce::Label duration, route;
    int blockIndex{}, pendingBlock{-1};
    int pendingBankRow{-1}, pendingBankSize{-1};
    bool refreshingBank{}, hasAudio{};
    std::vector<std::string> bankIds;
    std::uint64_t bankCaptureVersion{};
    // Keep JUCE accessibility, but paint the sample position without timer interpolation.
    class CaptureProgress final : public juce::ProgressBar
    {
      public:
        explicit CaptureProgress(double &fraction) : juce::ProgressBar(fraction), position(fraction)
        {
        }

      private:
        const double &position;
        void paint(juce::Graphics &g) override
        {
            getLookAndFeel().drawProgressBar(g, *this, getWidth(), getHeight(), position, {});
        }
    };
    double progress{};
    CaptureProgress progressBar;
    audio::CaptureState capturePhase{};
    std::array<CabinButton, 2> play, empty, send;
    std::array<bool, 2> playing{};
    std::array<bool, 3> liveSource{}, loadedSource{};
    bool connected{}, localError{}, dragError{};
    int activeProject{-2};
    std::uint64_t version{};
    juce::String monitorName, localNotice, studioNotice, dragNotice, selectionNotice;
    juce::String captureNotice, captureNoticeBaseline;
};
} // namespace dj::ui
