#pragma once

#include "PluginLoader.h"
#include "audio/engine/PluginExchange.h"

#include <thread>

namespace dj::plugins
{
class PluginRunner final
{
  public:
    explicit PluginRunner(audio::PluginExchange &shared) : link(shared) {}
    ~PluginRunner();
    auto load(const juce::PluginDescription &description, juce::String &error) -> bool;
    auto start(bool deckB) -> bool;
    void stop();
    void unload();
    auto active() const -> bool { return activation && link.token.load() == activation; }
    auto instance() const -> juce::AudioPluginInstance * { return effect.get(); }
    auto sampleRate() const -> unsigned { return rate; }
    auto failed() const -> bool { return fault.load(); }

  private:
    void run(unsigned token) noexcept;
    void render(audio::PluginPacket &block);

    audio::PluginExchange &link;
    std::unique_ptr<juce::AudioPluginInstance> effect;
    juce::MidiBuffer midi;
    std::thread worker;
    std::atomic<bool> fault{};
    unsigned rate{}, activation{};
};
} // namespace dj::plugins
