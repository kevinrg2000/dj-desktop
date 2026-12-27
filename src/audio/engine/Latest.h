#pragma once

#include <array>
#include <atomic>

namespace dj::audio::detail
{
// Each SPSC endpoint owns one buffer. Only the middle buffer changes hands.
// Skipping intermediate updates never exposes half-written parameters.
template <typename T> class Latest
{
  public:
    void publish(const T &value) noexcept
    {
        buffers[back] = value;
        back = middle.exchange(back | kDirty, std::memory_order_acq_rel) & ~kDirty;
    }

    auto read() noexcept -> const T &
    {
        if ((middle.load(std::memory_order_acquire) & kDirty) != 0)
            front = middle.exchange(front, std::memory_order_acq_rel) & ~kDirty;
        return buffers[front];
    }

  private:
    static constexpr auto kDirty = 4U;
    std::array<T, 3> buffers{};
    std::atomic<unsigned> middle{1};
    unsigned front{0};
    unsigned back{2};
};
} // namespace dj::audio::detail
