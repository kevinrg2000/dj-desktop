#include "HeadphoneOutput.h"
#include "audio/engine/Engine.h"

namespace dj::audio
{
namespace
{
auto stereoPair(int first) -> juce::BigInteger
{
    juce::BigInteger mask;
    mask.setRange(first, 2, true);
    return mask;
}
} // namespace

HeadphoneOutput::~HeadphoneOutput() { close(); }

auto HeadphoneOutput::open(juce::AudioIODeviceType &type, const juce::String &name, int first,
                           double masterRate, int masterFrames) -> bool
{
    // Never run two clients for different pairs of the same endpoint.
    if (device && device->getName() == name)
        close();
    std::unique_ptr<juce::AudioIODevice> next(type.createDevice(name, {}));
    if (!next || next->getName() != name || first < 0 || first % 2 != 0)
        return false;

    const auto before = next->getOutputChannelNames();
    if (first > before.size() - 2)
        return false;
    const auto mask = stereoPair(first);
    // Use the endpoint's own clock and current block size, never force the master rate.
    const auto nativeRate = next->getCurrentSampleRate();
    const auto nativeFrames = next->getCurrentBufferSizeSamples();
    if (next->open({}, mask, nativeRate > 0 ? nativeRate : 0., std::max(0, nativeFrames))
            .isNotEmpty())
        return false;
    const auto names = next->getOutputChannelNames();
    if (first > names.size() - 2 || next->getActiveOutputChannels() != mask ||
        before[first] != names[first] || before[first + 1] != names[first + 1])
    {
        next->close();
        return false;
    }

    close();
    device = std::move(next);
    firstChannel = first;
    pair = {names[first], names[first + 1]};
    rate = device->getCurrentSampleRate();
    frames = device->getCurrentBufferSizeSamples();
    if (bridge.start(masterRate, masterFrames, rate, frames))
    {
        failed.store(false);
        starting.store(true);
        device->start(this);
        if (healthy())
            return true;
    }
    close();
    return false;
}

void HeadphoneOutput::close()
{
    silence();
    if (device)
    {
        device->stop();
        device->close();
        device.reset();
    }
}

auto HeadphoneOutput::healthy() const -> bool
{
    if (!device || failed.load() || !bridge.token() || !device->isPlaying() || !device->isOpen())
        return false;
    const auto names = device->getOutputChannelNames();
    return firstChannel <= names.size() - 2 && names[firstChannel] == pair[0] &&
           names[firstChannel + 1] == pair[1] &&
           device->getActiveOutputChannels() == stereoPair(firstChannel) &&
           device->getCurrentSampleRate() == rate &&
           device->getCurrentBufferSizeSamples() == frames;
}

void HeadphoneOutput::render(Engine &engine, float *left, float *right, int count) noexcept
{
    const auto ticket = bridge.token();
    if (!ticket || count > CueBridge::kMaxBlock)
    {
        if (ticket)
            audioDeviceStopped();
        return engine.render(left, right, count);
    }
    engine.render(left, right, count, cueLeft.data(), cueRight.data());
    bridge.push(ticket, cueLeft.data(), cueRight.data(), count);
}

void HeadphoneOutput::audioDeviceAboutToStart(juce::AudioIODevice *)
{
    if (!starting.exchange(false))
        audioDeviceStopped();
}

void HeadphoneOutput::audioDeviceStopped() noexcept
{
    failed.store(true);
    silence();
}

void HeadphoneOutput::audioDeviceError(const juce::String &) noexcept { audioDeviceStopped(); }

void HeadphoneOutput::audioDeviceIOCallbackWithContext(
    const float *const *, int, float *const *out, int channels, int count,
    const juce::AudioIODeviceCallbackContext &) noexcept
{
    if (count <= 0)
        return;
    // JUCE supplies compact pointers for the two channels selected by the mask.
    if (out && channels == 2 && out[0] && out[1] && count <= CueBridge::kMaxBlock)
    {
        bridge.pull(out[0], out[1], count);
        if (bridge.token())
            return;
    }
    else
        audioDeviceStopped();
    if (out)
        for (int i = 0; i < channels; ++i)
            if (out[i])
                std::fill_n(out[i], count, 0.F);
}
} // namespace dj::audio
