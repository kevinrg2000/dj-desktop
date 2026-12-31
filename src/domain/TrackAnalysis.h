#pragma once
#include "domain/FileAnalysis.h"
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace dj::library
{
inline constexpr int kEqAnalysisVersion = 4;
inline constexpr int kFirstGapOnlyAnalysisVersion = 5;
inline constexpr int kAnalysisVersion = 9;
// Comparison from the last completed measurement. The catalog stores the effective
// analysis separately so all sort, filter and grid clients see the same result.
struct AnalysisSources
{
    int ownBpm{}, ownKey{-1}, fileBpm{}, gridBpm{}, fileKey{-1}, fileEnergy{}, cueCount{};
    bool preferFile{}, fileGrid{}, rejectedGrid{};
    std::vector<std::optional<FileCue>> cues{};
    auto operator==(const AnalysisSources &) const -> bool = default;
};

struct Analysis
{
    std::int64_t frames{};
    int rate{}, bpm100{};
    std::optional<std::int64_t> pulseFrame{}, firstBeatFrame{};
    int key{-1}; // C..B major 0..11, minor 12..23, unknown -1.
    double gainDb{}, peak{}, rms{};
    std::optional<std::array<double, 3>> eqDb{}; // LOW, MID, HIGH in dB.
    std::vector<std::int64_t> beatFrames{};      // Source frames for a non-uniform grid.
    std::optional<double> energy{};              // Relative rhythmic activity on [0, 1].
    std::optional<AnalysisSources> sources{};
    auto operator==(const Analysis &) const -> bool = default;
};
[[nodiscard]] inline auto validEnergy(double value) noexcept -> bool
{
    return std::isfinite(value) && value >= 0. && value <= 1.;
}
} // namespace dj::library
