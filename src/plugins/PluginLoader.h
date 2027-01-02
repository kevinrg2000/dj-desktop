#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>

namespace dj::plugins
{
struct PluginLoader
{
    static auto audioUnits() -> juce::Array<juce::PluginDescription>;
    static auto vst3(const juce::File &file) -> juce::Array<juce::PluginDescription>;
    static auto load(const juce::PluginDescription &description, double rate, int block,
                     juce::String &error) -> std::unique_ptr<juce::AudioPluginInstance>;
};
} // namespace dj::plugins
