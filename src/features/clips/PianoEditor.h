#pragma once

#include "features/clips/PianoScore.h"

namespace dj::ui
{
class PianoEditor final : public juce::Component
{
  public:
    explicit PianoEditor(app::ClipStudio &);
    void open(int lane, int bar, int tick, std::optional<clips::Part>, int bankIndex);
    void refresh();
    void focusScore();
    void cancel() { score.cancel(); }
    void refreshPlayhead() { score.refreshPlayhead(); }
    [[nodiscard]] auto selected() const -> std::optional<clips::Part> { return score.selected(); }
    [[nodiscard]] auto bar() const -> int { return score.bar(); }
    [[nodiscard]] auto lane() const -> int { return score.lane(); }
    [[nodiscard]] auto help() const -> juce::String;

    std::function<void()> onClose;
    std::function<void(const juce::String &, bool)> onNotice, onPreview;

  private:
    void resized() override;
    void paint(juce::Graphics &) override;
    void configureHeader();
    void configureSidebar();
    void configureScore();
    void refreshSidebar();
    void refreshTake();
    void refreshScoreControls();
    void chooseLane(int);
    void renameLane();
    void reveal(int row, bool centred);
    void refreshCombo(juce::ComboBox &, int count);
    void visibilityChanged() override;
    auto keyPressed(const juce::KeyPress &) -> bool override;

    app::ClipStudio &studio;
    PianoScore score;
    juce::Viewport viewport;
    CabinButton overview, undo, redo, centre, remove, saveName;
    std::array<CabinButton, clips::kLanes> lanes;
    FocusedComboBox bars, take, root, duration;
    juce::TextEditor laneName;
    juce::Label heading, lanesLabel, bankLabel, takeLabel, rootLabel, nameLabel, referenceLabel,
        readout, durationLabel;
    juce::Rectangle<int> ruler;
    std::array<std::string, clips::kLanes> takeIds;
    std::string projectId, displayedName;
};
} // namespace dj::ui
