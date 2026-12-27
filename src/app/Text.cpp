#include "Text.h"
#include <array>
#include <cmath>
namespace dj
{
auto keyText(int key) -> juce::String
{
    constexpr std::array names{"Do",  "Do♯", "Re",  "Mi♭", "Mi",  "Fa",
                               "Fa♯", "Sol", "La♭", "La",  "Si♭", "Si"};
    if (key < 0 || key >= 24)
        return tr("Tono —");
    return tr(names[static_cast<std::size_t>(key) % 12]) + (key >= 12 ? tr(" m") : juce::String{});
}

auto gainText(double gainDb) -> juce::String
{
    return (gainDb >= .05 ? "+" : juce::String{}) +
           juce::String(std::abs(gainDb) < .05 ? 0. : gainDb, 1).replaceCharacter('.', ',');
}

auto frequencyText(double rate) -> juce::String
{
    const auto khz = rate / 1000.0;
    return juce::String{khz, std::floor(khz) == khz ? 0 : 3}
               .trimCharactersAtEnd(std::floor(khz) == khz ? "" : "0")
               .replaceCharacter('.', ',') +
           " kHz";
}

auto channelPair(int firstChannel) -> juce::String
{
    return juce::String{firstChannel + 1} + tr("–") + juce::String{firstChannel + 2};
}

} // namespace dj
