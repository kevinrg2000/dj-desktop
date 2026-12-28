#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

namespace dj::audio
{
struct ScopePoint
{
    float minimum{}, maximum{};
    std::uint64_t sequence{}; // One-based window index since reset, including dropped windows.
};

namespace detail
{
// One audio producer, one control-thread reader. At 200 points/s a stalled
// display can retain 320 ms before new points are dropped.
class MasterScope
{
  public:
    // Both endpoints must be quiescent when changing device.
    void reset(double rate) noexcept
    {
        sampleRate = std::max(rate, kPointsPerSecond);
        phase = 0;
        sequence = 0;
        pending = kEmpty;
        written.store(0, std::memory_order_relaxed);
        consumed.store(0, std::memory_order_relaxed);
    }

    void capture(float left, float right) noexcept
    {
        pending.minimum = std::min(pending.minimum, std::min(left, right));
        pending.maximum = std::max(pending.maximum, std::max(left, right));
        // Preserve fractional frames, e.g. alternating 221 and 220 at 44.1 kHz.
        phase += kPointsPerSecond;
        if (phase < sampleRate)
            return;
        phase -= sampleRate;
        pending.sequence = ++sequence;
        const auto end = written.load(std::memory_order_relaxed);
        if (end - consumed.load(std::memory_order_acquire) < points.size())
        {
            points[end % points.size()] = pending;
            written.store(end + 1, std::memory_order_release);
        }
        pending = kEmpty;
    }

    auto read(std::span<ScopePoint> destination) noexcept -> std::size_t
    {
        const auto begin = consumed.load(std::memory_order_relaxed);
        const auto available = written.load(std::memory_order_acquire) - begin;
        const auto count = std::min(available, destination.size());
        for (std::size_t i = 0; i < count; ++i)
            destination[i] = points[(begin + i) % points.size()];
        consumed.store(begin + count, std::memory_order_release);
        return count;
    }

  private:
    static_assert(std::atomic<std::size_t>::is_always_lock_free);
    static constexpr double kPointsPerSecond = 200;
    static constexpr ScopePoint kEmpty{1, -1}; // Input is already clipped to [-1, 1].
    std::array<ScopePoint, 64> points{};
    std::atomic<std::size_t> written{}, consumed{};
    std::uint64_t sequence{};
    double sampleRate{48000}, phase{};
    ScopePoint pending{kEmpty};
};
} // namespace detail
} // namespace dj::audio
