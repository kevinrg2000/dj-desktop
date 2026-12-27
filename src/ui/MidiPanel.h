#pragma once

#include "features/midi/MixtrackInput.h"
#include "ui/CabinetStyle.h"

namespace dj::ui
{
class MidiPanel final : public juce::Component, private juce::Timer
{
  public:
    explicit MidiPanel(midi::MixtrackInput &input);
    ~MidiPanel() override;
    void resized() override;
    void paint(juce::Graphics &) override;
    void paintOverChildren(juce::Graphics &) override;
    void focusInitialControl();

  private:
    void timerCallback() override;
    void setupControls();
    void beginLearning();
    void updateGuide();
    void selectGroup();
    void selectAction();
    void chooseProfile(bool saving);
    void applyProfile(const juce::File &, bool saving);
    [[nodiscard]] auto selected() const -> const midi::Action &;

    midi::MixtrackInput &source;
    CabinLookAndFeel look;
    juce::Label heading, port, message, profile, destination, mapping, preview;
    FocusedComboBox group, action, mode;
    juce::ToggleButton invert;
    CabinButton guide, learn, cancel, assign, load, save;
    juce::TooltipWindow tooltips{this, 500};
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String feedback;
};
} // namespace dj::ui
