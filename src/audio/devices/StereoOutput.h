#pragma once

#include "CallbackTiming.h"
#include "HeadphoneOutput.h"
#include "audio/engine/Engine.h"
#include <juce_audio_devices/juce_audio_devices.h>

namespace dj::audio
{
struct OutputSettings
{
    juce::String name;
    double rate{};
    int frames{};
    int firstChannel{};
    bool monitor{};
    juce::String headphones{};
    int headphoneFirstChannel{};
    [[nodiscard]] auto hasMonitor() const -> bool { return monitor || headphones.isNotEmpty(); }
    [[nodiscard]] auto sameMaster(const OutputSettings &other) const -> bool
    {
        return name == other.name && rate == other.rate && frames == other.frames &&
               firstChannel == other.firstChannel && monitor == other.monitor;
    }
    auto operator==(const OutputSettings &) const -> bool = default;
};

struct OutputCapabilities
{
    juce::StringArray channels;
    juce::Array<double> rates;
    juce::Array<int> buffers;
};

class StereoOutput final : private juce::AudioIODeviceCallback,
                           private juce::AudioIODeviceType::Listener
{
  public:
    explicit StereoOutput(Engine &engine);
    // Supplying an explicit backend leaves the route closed until open().
    StereoOutput(Engine &engine, std::unique_ptr<juce::AudioIODeviceType> backend);
    static auto nativeBackend() -> std::unique_ptr<juce::AudioIODeviceType>;
    ~StereoOutput() override;
    auto devices() -> juce::StringArray;
    auto capabilities(const juce::String &name) -> OutputCapabilities;
    auto revision() const -> unsigned { return devicesRevision.load(); }
    auto open(OutputSettings requested) -> juce::String;
    auto openMasterOnly(OutputSettings requested) -> juce::String;
    void close();
    void poll();
    auto settings() const -> OutputSettings { return active; }
    // The panel edits the user's choices, including zero for automatic negotiation.
    auto selection() const -> OutputSettings
    {
        auto result = active;
        result.rate = selectedRate;
        result.frames = selectedFrames;
        return result;
    }
    auto callbackTiming() const noexcept -> CallbackTiming::Summary { return timing.summary(); }
    auto xruns() const -> int { return device ? device->getXRunCount() : -1; }
    auto diagnostics() const -> juce::String { return stats; }
    auto error() const -> juce::String { return message; }

  private:
    void
    audioDeviceIOCallbackWithContext(const float *const *, int, float *const *, int, int,
                                     const juce::AudioIODeviceCallbackContext &) noexcept override;
    void audioDeviceAboutToStart(juce::AudioIODevice *) override;
    void audioDeviceStopped() noexcept override;
    void audioDeviceError(const juce::String &) noexcept override;
    void report();
    auto changeHeadphones(const OutputSettings &) -> juce::String;
    auto start(const OutputSettings &requested, const juce::BigInteger &stereo) -> bool;
    auto validate(OutputSettings &requested) -> juce::String;
    void audioDeviceListChanged() override { ++devicesRevision; }
    std::atomic<unsigned> devicesRevision{};
    unsigned seenRevision{};

    Engine &engine;
    std::unique_ptr<juce::AudioIODeviceType> type;
    std::unique_ptr<juce::AudioIODevice> device;
    HeadphoneOutput phones;
    OutputSettings active;
    double selectedRate{};
    int selectedFrames{};
    std::array<juce::String, 4> activePair;
    juce::String stats, message;
    std::atomic<bool> armed{}, failed{};
    CallbackTiming timing;
    juce::uint32 lastUpdate{};
};
} // namespace dj::audio
