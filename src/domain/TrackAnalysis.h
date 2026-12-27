#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace dj::library
{
inline constexpr int kEqAnalysisVersion = 4;
inline constexpr int kFirstGapOnlyAnalysisVersion = 5;
inline constexpr int kAnalysisVersion = 9;
struct Analysis
{
    std::int64_t frames{};
    int rate{}, bpm100{};
    std::optional<std::int64_t> pulseFrame{}, firstBeatFrame{};
    int key{-1}; // C..B major 0..11, minor 12..23, unknown -1.
    double gainDb{}, peak{}, rms{};
    std::optional<std::array<double, 3>> eqDb{}; // LOW, MID, HIGH in dB.
    std::vector<std::int64_t> beatFrames{};      // Source frames for a non-uniform grid.
    auto operator==(const Analysis &) const -> bool = default;
};
} // namespace dj::library
