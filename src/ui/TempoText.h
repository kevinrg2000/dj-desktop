#pragma once

#include "domain/BeatGrid.h"

#include <juce_core/juce_core.h>

#include <optional>

namespace dj::ui
{
inline auto parseBpm(const juce::String &text) -> std::optional<int>
{
    const auto raw = text.trim();
    const auto point = raw.indexOfAnyOf(",.");
    const auto whole = point < 0 ? raw : raw.substring(0, point);
    const auto fraction = point < 0 ? juce::String{} : raw.substring(point + 1);
    if (whole.length() < 2 || whole.length() > 3 || !whole.containsOnly("0123456789"))
        return {};
    if (point >= 0 &&
        (fraction.isEmpty() || fraction.length() > 2 || !fraction.containsOnly("0123456789")))
        return {};

    const auto cents =
        whole.getIntValue() * 100 + fraction.getIntValue() * (fraction.length() == 1 ? 10 : 1);
    if (cents < grid::kMinBpm100 || cents > grid::kMaxBpm100)
        return {};
    return cents;
}

inline auto tempoText(int cents) -> juce::String
{
    return cents > 0
               ? juce::String(static_cast<double>(cents) / 100.0, 2).replaceCharacter('.', ',')
               : juce::String{};
}
} // namespace dj::ui
