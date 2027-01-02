#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace dj::audio
{
inline constexpr unsigned kPluginBlock = 256;
inline constexpr unsigned kPluginDelay = 2048;
struct PluginPacket
{
    std::uint64_t epoch{}, frame{};
    unsigned activation{};
    std::array<float, kPluginBlock> left{}, right{};
};

// Shared, fixed-size stereo mailboxes. Each index belongs to exactly one writer.
// The parent never depends on a valid index, length or pointer supplied by a plugin.
class PluginQueue
{
  public:
    auto push(const PluginPacket &packet) noexcept -> bool
    {
        const auto pos = written.load(std::memory_order_relaxed);
        if (pos - read.load(std::memory_order_acquire) >= slots.size())
            return false;
        slots[pos % slots.size()] = packet;
        written.store(pos + 1, std::memory_order_release);
        return true;
    }

    auto pop(PluginPacket &packet) noexcept -> bool
    {
        const auto pos = read.load(std::memory_order_relaxed);
        if (pos == written.load(std::memory_order_acquire))
            return false;
        packet = slots[pos % slots.size()];
        read.store(pos + 1, std::memory_order_release);
        return true;
    }

  private:
    std::array<PluginPacket, 16> slots{};
    alignas(64) std::atomic<unsigned> written{};
    alignas(64) std::atomic<unsigned> read{};
};

static_assert(std::atomic<unsigned>::is_always_lock_free);

struct PluginExchange
{
    // Zero is bypass. Each activation uses a new token whose low bit selects A/B.
    std::atomic<unsigned> serial{}, token{}, percent{20}, rate{}, misses{}, quit{};
    PluginQueue input, output;
};
} // namespace dj::audio
