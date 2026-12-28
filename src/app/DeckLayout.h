#pragma once

namespace dj::app
{
struct WaveOptions
{
    bool bands{}, savedLoops{true};
    auto operator==(const WaveOptions &) const -> bool = default;
};

enum class DeckLayout
{
    basic,
    pads,
    full
};
} // namespace dj::app
