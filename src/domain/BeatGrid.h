#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace dj::grid
{
inline constexpr int kMinBpm100 = 3000, kMaxBpm100 = 30000;
struct BeatGrid
{
    int bpm100{};
    std::optional<std::int64_t> firstFrame{};
    // Automatic only. The alias keeps the immutable source waveform alive.
    std::shared_ptr<const std::vector<std::int64_t>> beatFrames{};
    auto operator==(const BeatGrid &) const -> bool = default;
};

struct FrameWindow
{
    std::int64_t begin{}, end{};
};

struct BeatMark
{
    std::int64_t frame{}, index{};
    [[nodiscard]] auto beatInBar() const -> int;
};

// The caller clips the half-open window to the source track. Marks are sorted
// by frame and output is limited to the available buffer.
[[nodiscard]] auto marksIn(const BeatGrid &, int sampleRate, FrameWindow, std::span<BeatMark>)
    -> std::size_t;
// A measured beat remains active until its successor, including long intervals.
[[nodiscard]] auto beatAtFrame(const BeatGrid &, std::int64_t frame) -> std::optional<BeatMark>;
} // namespace dj::grid
