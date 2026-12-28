#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>

namespace dj::audio
{
// Per-route callback cost. Only the audio thread writes while running. The
// control thread reads once per second and resets only with the stream stopped.
class CallbackTiming
{
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);

  public:
    static constexpr unsigned kOverflowUs = 8192;

    struct Summary
    {
        std::uint64_t count{};
        unsigned p95Us{}, p99Us{};
    };

    void reset() noexcept
    {
        for (auto &bucket : buckets)
            bucket.store(0, std::memory_order_relaxed);
    }

    void record(std::chrono::steady_clock::duration elapsed) noexcept
    {
        const auto micros = std::chrono::ceil<std::chrono::microseconds>(elapsed).count();
        const auto index = std::clamp<std::int64_t>(micros, 0, kOverflowUs);
        auto &bucket = buckets[static_cast<std::size_t>(index)];
        bucket.store(bucket.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    }

    [[nodiscard]] auto summary() const noexcept -> Summary
    {
        std::array<std::uint64_t, kOverflowUs + 1> cumulative{};
        Summary result;
        for (std::size_t i = 0; i < cumulative.size(); ++i)
        {
            result.count += buckets[i].load(std::memory_order_relaxed);
            cumulative[i] = result.count;
        }
        const auto percentile = [&](unsigned p)
        {
            const auto rank = (result.count * p + 99) / 100;
            const auto position = std::lower_bound(cumulative.begin(), cumulative.end(), rank);
            return static_cast<unsigned>(position - cumulative.begin());
        };
        result.p95Us = percentile(95);
        result.p99Us = percentile(99);
        return result;
    }

  private:
    std::array<std::atomic<std::uint64_t>, kOverflowUs + 1> buckets{};
};
} // namespace dj::audio
