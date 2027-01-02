#include "PluginRunner.h"

#include <cmath>

namespace dj::plugins
{
PluginRunner::~PluginRunner() { unload(); }

void PluginRunner::stop()
{
    link.token.store(0);
    if (worker.joinable())
        worker.join();
    activation = 0;
}

void PluginRunner::unload()
{
    stop();
    if (effect)
        effect->releaseResources();
    effect.reset();
    rate = 0;
}

auto PluginRunner::load(const juce::PluginDescription &description, juce::String &error) -> bool
{
    unload();
    fault.store(false);
    rate = link.rate.load();
    effect = PluginLoader::load(description, rate, audio::kPluginBlock, error);
    if (!effect)
        return false;
    effect->setRateAndBufferSizeDetails(rate, audio::kPluginBlock);
    effect->prepareToPlay(rate, audio::kPluginBlock);
    // Apple's Delay, MatrixReverb and Reverb2 define dry/wet as AU parameter 0.
    // Our parallel path already carries the undelayed direct signal.
    const auto &id = description.fileOrIdentifier;
    if (id == "AudioUnit:Effects/aufx,dely,appl" || id == "AudioUnit:Effects/aufx,mrev,appl" ||
        id == "AudioUnit:Effects/aufx,rvb2,appl")
    {
        for (int i = 0; i < effect->getParameters().size(); ++i)
            if (auto *param = effect->getHostedParameter(i);
                param && param->getParameterID() == "0")
                param->setValueNotifyingHost(1.F);
    }
    return true;
}

auto PluginRunner::start(bool deckB) -> bool
{
    stop();
    if (!effect || rate != link.rate.load() || fault.load())
        return false;
    link.misses.store(0);
    activation = ((link.serial.fetch_add(1) % 0x7fffffffU) + 1U) * 2U + (deckB ? 1U : 0U);
    link.token.store(activation);
    worker = std::thread([this, id = activation] { run(id); });
    return true;
}

void PluginRunner::render(audio::PluginPacket &block)
{
    float *channels[]{block.left.data(), block.right.data()};
    juce::AudioBuffer<float> buffer(channels, 2, audio::kPluginBlock);
    midi.clear();
    const juce::ScopedLock lock(effect->getCallbackLock());
    if (effect->isSuspended())
        buffer.clear();
    else
        effect->processBlock(buffer, midi);
}

void PluginRunner::run(unsigned token) noexcept
{
    const juce::ScopedNoDenormals guard;
    audio::PluginPacket block;
    std::uint64_t epoch{}, expected{};
    try
    {
        while (link.token.load() == token && link.rate.load() == rate && !link.quit.load())
        {
            if (!link.input.pop(block))
            {
                std::this_thread::sleep_for(std::chrono::microseconds(300));
                continue;
            }
            if (block.activation != token)
                continue;
            if (block.epoch != epoch || block.frame != expected)
                effect->reset();
            epoch = block.epoch;
            expected = block.frame + audio::kPluginBlock;
            render(block);
            for (unsigned i = 0; i < audio::kPluginBlock; ++i)
                if (!std::isfinite(block.left[i]) || !std::isfinite(block.right[i]))
                {
                    fault.store(true);
                    link.token.store(0);
                    return;
                }
            if (!link.output.push(block))
                link.misses.fetch_add(1);
        }
    }
    catch (...)
    {
        fault.store(true);
    }
    link.token.store(0);
}
} // namespace dj::plugins
