#pragma once
#include "domain/DeckColours.h"

namespace dj::app
{
struct WaveOptions
{
    bool bands{}, savedLoops{true};
    auto operator==(const WaveOptions &) const -> bool = default;
};

using appearance::DeckColours;
using appearance::kDeckColourCount;

enum class DeckLayout
{
    basic,
    pads,
    full
};
} // namespace dj::app
