#pragma once
#include <juce_core/juce_core.h>

namespace dj
{
inline auto tr(const char *text) -> juce::String
{
    return juce::translate(juce::String::fromUTF8(text));
}
[[nodiscard]] auto keyText(int key) -> juce::String;
[[nodiscard]] auto gainText(double gainDb) -> juce::String;
[[nodiscard]] auto frequencyText(double rate) -> juce::String;
[[nodiscard]] auto channelPair(int firstChannel) -> juce::String;
} // namespace dj
