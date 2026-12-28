#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

#include <memory>
#include <utility>

namespace dj::audio::test
{
// Every test owns its device list. Creating a capabilities probe must not
// disturb the callback belonging to an already running device.
struct Hardware
{
    juce::StringArray names{"USB", "Desk"};
    juce::StringArray usbChannels{"1", "2", "3", "4"};
    juce::StringArray phoneChannels{"L", "R"};
    juce::BigInteger requestedMask;
    juce::Array<double> usbRates{44100.0, 48000.0};
    juce::Array<int> usbBuffers{128, 256};
    juce::AudioIODeviceCallback *callback{};
    bool refuseOpen{};
    bool wrongPair{};
    bool refuseStart{};
    double defaultRate{48000.0};
    int defaultFrames{128};
    double requestedRate{-1.0};
    int requestedFrames{-1};
    int opens{};
    int stops{};
};

class TestDevice final : public juce::AudioIODevice
{
  public:
    TestDevice(const juce::String &id, Hardware &hardware) : AudioIODevice(id, "Test"), hw(hardware)
    {
    }

    auto getOutputChannelNames() -> juce::StringArray override
    {
        if (getName() == "Phones")
            return hw.phoneChannels;
        return getName() == "USB" ? hw.usbChannels : juce::StringArray{"L", "R"};
    }
    auto getInputChannelNames() -> juce::StringArray override { return {}; }
    auto getAvailableSampleRates() -> juce::Array<double> override
    {
        if (getName() == "USB")
            return hw.usbRates;
        return {getName() == "Phones" ? hw.defaultRate : 48000.0};
    }
    auto getAvailableBufferSizes() -> juce::Array<int> override
    {
        if (getName() == "USB")
            return hw.usbBuffers;
        return {getName() == "Phones" ? hw.defaultFrames : 128};
    }
    auto getDefaultBufferSize() -> int override { return hw.defaultFrames; }
    auto open(const juce::BigInteger &inputs, const juce::BigInteger &outputs, double sampleRate,
              int bufferSize) -> juce::String override
    {
        ++hw.opens;
        hw.requestedRate = sampleRate;
        hw.requestedFrames = bufferSize;
        if (!inputs.isZero() || hw.refuseOpen)
            return "Refused";
        hw.requestedMask = mask = outputs;
        if (hw.wrongPair)
        {
            mask.clear();
            mask.setRange(0, 2, true);
        }
        rate = sampleRate > 0 ? sampleRate : hw.defaultRate;
        frames = bufferSize > 0 ? bufferSize : hw.defaultFrames;
        opened = true;
        return {};
    }

    void close() override
    {
        stop();
        opened = false;
    }
    auto isOpen() -> bool override { return opened; }
    void start(juce::AudioIODeviceCallback *listener) override
    {
        if (!opened || hw.refuseStart)
            return;
        playing = true;
        hw.callback = listener;
        listener->audioDeviceAboutToStart(this);
    }
    void stop() override
    {
        if (playing)
        {
            ++hw.stops;
            playing = false;
            std::exchange(hw.callback, nullptr)->audioDeviceStopped();
        }
    }
    auto isPlaying() -> bool override { return playing; }
    auto getLastError() -> juce::String override { return {}; }
    auto getCurrentBufferSizeSamples() -> int override { return frames; }
    auto getCurrentSampleRate() -> double override { return rate; }
    auto getCurrentBitDepth() -> int override { return 24; }
    auto getActiveOutputChannels() const -> juce::BigInteger override { return mask; }
    auto getActiveInputChannels() const -> juce::BigInteger override { return {}; }
    auto getOutputLatencyInSamples() -> int override { return 0; }
    auto getInputLatencyInSamples() -> int override { return 0; }

  private:
    Hardware &hw;
    juce::BigInteger mask;
    double rate{};
    int frames{};
    bool opened{}, playing{};
};

class TestBackend final : public juce::AudioIODeviceType
{
  public:
    TestBackend() : AudioIODeviceType("Test") {}
    Hardware hw;
    Hardware phones;
    void changed() { callDeviceChangeListeners(); }
    void scanForDevices() override {}
    auto getDeviceNames(bool input) const -> juce::StringArray override
    {
        return input ? juce::StringArray{} : hw.names;
    }
    auto getDefaultDeviceIndex(bool) const -> int override { return hw.names.indexOf("Desk"); }
    auto getIndexOfDevice(juce::AudioIODevice *device, bool) const -> int override
    {
        return device ? hw.names.indexOf(device->getName()) : -1;
    }
    auto hasSeparateInputsAndOutputs() const -> bool override { return true; }
    auto createDevice(const juce::String &output, const juce::String &input)
        -> juce::AudioIODevice * override
    {
        if (!hw.names.contains(output) || input.isNotEmpty())
            return nullptr;
        return std::make_unique<TestDevice>(output, output == "Phones" ? phones : hw).release();
    }
};
} // namespace dj::audio::test
