#pragma once

#include "features/midi/MixtrackLights.h"

#include <array>
#include <atomic>
#include <functional>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace dj::midi
{
// Only the MIDI callback writes packets. All control, mapping and UI work runs on the
// message thread, including poll() and device-list notifications.
class MixtrackInput final : private juce::MidiInputCallback
{
  public:
    explicit MixtrackInput(bool enableHardware = true);
    ~MixtrackInput() override;
    void poll();
    [[nodiscard]] auto receivedMs() const -> double { return dispatchTimeMs; }
    void feedback(const app::LiveControls &, const audio::Snapshot &);
    void showPanel(juce::Component &returnFocus);
    [[nodiscard]] auto connected() const -> bool { return portName.isNotEmpty(); }
    [[nodiscard]] auto status() const -> juce::String;
    std::function<void(const Action &, float)> onAction;
    std::function<void()> onReset;

    [[nodiscard]] auto activity() const -> juce::String { return monitor; }
    [[nodiscard]] auto port() const -> juce::String { return portName; }
    [[nodiscard]] auto profile() const -> juce::String { return profileName; }
    [[nodiscard]] auto actions() const -> const std::vector<Action> & { return bindings.actions(); }
    [[nodiscard]] auto learning() const -> bool { return target != nullptr || guided(); }
    [[nodiscard]] auto preview() const -> juce::String;
    [[nodiscard]] auto canAssign() const -> bool
    {
        return setup ? setup->ready() : capture.has_value();
    }
    [[nodiscard]] auto guided() const -> bool { return setup.has_value(); }
    [[nodiscard]] auto instruction() const -> juce::String;
    void configureBrowse();
    void learn(const juce::String &id, Encoding encoding, bool invert);
    void cancel();
    auto confirm() -> bool;
    auto load(const juce::File &) -> bool;
    auto save(const juce::File &) -> bool;

  private:
    friend struct MidiProbe;
    static constexpr int kCapacity = 256;
    static auto matches(const juce::String &) -> bool;
    static auto uniquePort(const juce::Array<juce::MidiDeviceInfo> &)
        -> std::optional<juce::MidiDeviceInfo>;
    void refresh();
    void disconnect();
    void reset();
    void dispatch(const Packet &);
    void handleIncomingMidiMessage(juce::MidiInput *, const juce::MidiMessage &) override;

    struct Arrival
    {
        Packet packet;
        double timeMs{};
    };
    std::array<Arrival, kCapacity + 1> queue{};
    double dispatchTimeMs{};
    juce::AbstractFifo fifo{kCapacity + 1};
    std::atomic<bool> overflow{};
    MidiBindings bindings;
    juce::String portName, profileName, monitor;
    Action *target{};
    Mapping proposed;
    std::optional<Packet> capture;
    std::optional<BrowseSetup> setup;
    std::unique_ptr<juce::MidiInput> input;
    std::unique_ptr<juce::MidiOutput> output;
    MixtrackLights lights;
    juce::MidiDeviceListConnection devices;
    std::unique_ptr<juce::DialogWindow> panel;
    bool refreshNeeded{};
    bool hardware{};
    double retryAt{};
};
} // namespace dj::midi
