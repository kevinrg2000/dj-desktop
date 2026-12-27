#pragma once

#include "audio/devices/StereoOutput.h"
#include "ui/CabinetStyle.h"
#include <functional>
#include <vector>

namespace dj::ui
{
class OutputPanel final : public juce::Component, private juce::Timer
{
  public:
    explicit OutputPanel(audio::StereoOutput &output);
    ~OutputPanel() override;
    void paint(juce::Graphics &) override;
    void resized() override;
    void focusInitialControl();
    std::function<juce::String(const audio::OutputSettings &)> onApplied;

  private:
    struct CuePair
    {
        juce::String name, left, right;
        int first{};
        auto operator==(const CuePair &) const -> bool = default;
    };
    void timerCallback() override;
    void refreshDevices(const audio::OutputSettings &preferred);
    void refreshOptions(const audio::OutputSettings &preferred, bool manualDeviceChoice = false);
    void refreshMonitor(const audio::OutputSettings &preferred, bool keepUnselected);
    void updateRoutes(const audio::OutputSettings &active);
    void updateActions();
    void apply();
    void complete(const audio::OutputSettings &choice);
    void closePanel();
    [[nodiscard]] auto selection() const -> audio::OutputSettings;

    audio::StereoOutput &output;
    CabinLookAndFeel look;
    juce::Label heading, activeRoute, activeCue, deviceLabel, channelLabel, frequencyLabel,
        bufferLabel, cueLabel, warning, help, error;
    FocusedComboBox device, channels, frequencies, buffers, cue;
    CabinButton refresh, disconnect, cancel, confirm;
    audio::OutputCapabilities options;
    juce::StringArray deviceNames;
    std::vector<CuePair> headphonePairs;
    unsigned revision{};
    juce::String optionsDevice, applyError;
    bool disconnectRequested{}, pauses{};
};
} // namespace dj::ui
