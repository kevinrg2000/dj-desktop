#pragma once

#include "MasterRecorder.h"

#include <algorithm>
#include <limits>
#include <span>

namespace dj::audio::detail
{
// One audio producer, one writer. Publish the descriptor after both planes.
// The producer cannot reuse either resource before the writer copies it.
class MasterQueue
{
    struct Entry
    {
        std::uint64_t session{}, clock{};
        std::size_t frames{};
    };

  public:
    static constexpr std::size_t kFrames = 262144;
    static constexpr std::size_t kEntries = 2048;

    [[nodiscard]] auto frames() const noexcept -> std::uint64_t
    {
        return accepted.load(std::memory_order_acquire);
    }

    [[nodiscard]] auto empty() const noexcept -> bool
    {
        return consumed.load(std::memory_order_acquire) ==
               published.load(std::memory_order_acquire);
    }

    auto push(std::uint64_t session, std::uint64_t clock, std::span<const float> left,
              std::span<const float> right) noexcept -> MasterState
    {
        const auto count = left.size();
        const auto total = accepted.load(std::memory_order_relaxed);
        const auto index = published.load(std::memory_order_relaxed);
        constexpr auto kMax = std::numeric_limits<std::uint64_t>::max();
        if (count == 0 || count != right.size() || (index && clock != nextClock) ||
            count > kMax - clock || count > kMax - total)
            return MasterState::discontinuity;
        if (count > MasterBlock::kMaxFrames ||
            index - consumed.load(std::memory_order_acquire) >= kEntries ||
            total - drained.load(std::memory_order_acquire) > kFrames - count)
            return MasterState::overflow;

        const auto pos = total % kFrames;
        store(l, pos, left);
        store(r, pos, right);
        entries[index % kEntries] = {session, clock, count};
        nextClock = clock + count;
        accepted.store(total + count, std::memory_order_release);
        published.store(index + 1, std::memory_order_release);
        return MasterState::recording;
    }

    auto pop(MasterBlock &block) noexcept -> bool
    {
        const auto index = consumed.load(std::memory_order_relaxed);
        if (index == published.load(std::memory_order_acquire))
            return false;
        const auto entry = entries[index % kEntries];
        const auto total = drained.load(std::memory_order_relaxed);
        const auto pos = total % kFrames;
        block.session = entry.session;
        block.firstFrame = entry.clock;
        block.frames = entry.frames;
        read(l, pos, std::span(block.left).first(entry.frames));
        read(r, pos, std::span(block.right).first(entry.frames));
        drained.store(total + entry.frames, std::memory_order_release);
        consumed.store(index + 1, std::memory_order_release);
        return true;
    }

  private:
    using Plane = std::array<float, kFrames>;
    static void store(Plane &plane, std::size_t pos, std::span<const float> input) noexcept
    {
        const auto head = std::min(kFrames - pos, input.size());
        std::ranges::copy(input.first(head), std::span(plane).subspan(pos).begin());
        std::ranges::copy(input.subspan(head), plane.begin());
    }
    static void read(const Plane &plane, std::size_t pos, std::span<float> output) noexcept
    {
        const auto head = std::min(kFrames - pos, output.size());
        std::ranges::copy(std::span(plane).subspan(pos, head), output.begin());
        std::ranges::copy(std::span(plane).first(output.size() - head),
                          output.subspan(head).begin());
    }
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    Plane l{}, r{};
    std::array<Entry, kEntries> entries{};
    alignas(64) std::atomic<std::uint64_t> accepted{}, published{};
    std::uint64_t nextClock{};
    alignas(64) std::atomic<std::uint64_t> drained{}, consumed{};
};
} // namespace dj::audio::detail
