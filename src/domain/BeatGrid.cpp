#include "domain/BeatGrid.h"

#include <algorithm>
#include <limits>

namespace dj::grid
{
namespace
{
constexpr int kBeatsPerBar = 4;
constexpr std::int64_t kCentisecondsPerMinute = 6000;
// Leave room for the search step and rounding before dividing back to frames.
constexpr auto kSafeFrame = std::numeric_limits<std::int64_t>::max() / (2 * kMaxBpm100);

auto roundedOffset(std::int64_t numerator, int bpm100) -> std::int64_t
{
    const auto half = bpm100 / 2;
    return (numerator + (numerator < 0 ? -half : half)) / bpm100;
}

// Decoding validates the complete sequence. Look up only the first four
// positions here so a display refresh never scans a whole track.
auto measuredOrigin(const BeatGrid &grid) -> std::optional<std::int64_t>
{
    if (!grid.beatFrames || grid.bpm100 < kMinBpm100 || grid.bpm100 > kMaxBpm100)
        return {};
    const auto &beats = *grid.beatFrames;
    if (beats.size() < kBeatsPerBar || beats.front() < 0 || beats.back() > kSafeFrame)
        return {};
    if (!grid.firstFrame)
        return 0;
    for (std::size_t i = 0; i < kBeatsPerBar; ++i)
        if (beats[i] == *grid.firstFrame)
            return static_cast<std::int64_t>(i);
    return {};
}

auto measuredMarks(const BeatGrid &grid, FrameWindow window, std::span<BeatMark> output)
    -> std::size_t
{
    const auto origin = measuredOrigin(grid);
    if (!origin)
        return 0;
    const auto &beats = *grid.beatFrames;
    auto next = std::ranges::lower_bound(beats, window.begin);
    std::size_t count{};
    while (next != beats.end() && *next < window.end && count < output.size())
    {
        output[count++] = {*next, next - beats.begin() - *origin};
        ++next;
    }
    return count;
}
} // namespace

auto BeatMark::beatInBar() const -> int
{
    return static_cast<int>((index % kBeatsPerBar + kBeatsPerBar) % kBeatsPerBar) + 1;
}

auto marksIn(const BeatGrid &grid, int sampleRate, FrameWindow window, std::span<BeatMark> output)
    -> std::size_t
{
    if ((sampleRate != 44100 && sampleRate != 48000) || window.begin < 0 ||
        window.end <= window.begin || window.end > kSafeFrame)
        return 0;
    if (grid.beatFrames)
        return measuredMarks(grid, window, output);
    if (grid.bpm100 < kMinBpm100 || grid.bpm100 > kMaxBpm100 || !grid.firstFrame ||
        *grid.firstFrame < 0 || *grid.firstFrame > kSafeFrame)
        return 0;

    const auto anchor = *grid.firstFrame;
    const auto beatNumerator = kCentisecondsPerMinute * sampleRate;
    // Truncation can select the following beat on the negative side.
    auto index = (window.begin - anchor) * grid.bpm100 / beatNumerator - 1;
    std::size_t count = 0;
    while (count < output.size())
    {
        const auto frame = anchor + roundedOffset(index * beatNumerator, grid.bpm100);
        if (frame >= window.end)
            break;
        if (frame >= window.begin)
            output[count++] = {frame, index};
        ++index;
    }
    return count;
}

auto beatAtFrame(const BeatGrid &grid, std::int64_t frame) -> std::optional<BeatMark>
{
    const auto origin = measuredOrigin(grid);
    if (!origin)
        return {};
    const auto &beats = *grid.beatFrames;
    const auto next = std::ranges::upper_bound(beats, frame);
    if (next == beats.begin())
        return {};
    const auto current = next - 1;
    if (next == beats.end() && frame - *current >= *current - *(current - 1))
        return {};
    return BeatMark{*current, current - beats.begin() - *origin};
}
} // namespace dj::grid
