#pragma once
#include "CueBridge.h"
#include <juce_audio_devices/juce_audio_devices.h>

namespace dj::audio
{
class Engine;

// One permanent bridge lets the master keep running when the USB endpoint changes.
class HeadphoneOutput final : private juce::AudioIODeviceCallback
{
  public:
    ~HeadphoneOutput() override;
    auto open(juce::AudioIODeviceType &, const juce::String &name, int first, double rate,
              int frames) -> bool;
    void close();
    auto healthy() const -> bool;
    void silence() noexcept { bridge.stop(); }
    void render(Engine &, float *left, float *right, int frames) noexcept;
    auto losses() const noexcept -> unsigned { return bridge.losses(); }

  private:
    void audioDeviceAboutToStart(juce::AudioIODevice *) override;
    void audioDeviceStopped() noexcept override;
    void audioDeviceError(const juce::String &) noexcept override;
    void
    audioDeviceIOCallbackWithContext(const float *const *, int, float *const *, int, int,
                                     const juce::AudioIODeviceCallbackContext &) noexcept override;

    CueBridge bridge;
    std::array<float, CueBridge::kMaxBlock> cueLeft{}, cueRight{};
    std::unique_ptr<juce::AudioIODevice> device;
    std::atomic<bool> starting{}, failed{};
    std::array<juce::String, 2> pair;
    int firstChannel{};
    double rate{};
    int frames{};
};
} // namespace dj::audio
