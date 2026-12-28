#pragma once

#include <atomic>
#include <cstdint>
#include <memory>

namespace dj::audio
{
// The master produces one block per render. Only the headphone callback reads it.
// Storage outlives both callbacks, including when only the headphones are reopened.
class CueBridge final
{
  public:
    static constexpr int kMaxBlock = 4096;

    CueBridge();
    ~CueBridge();

    // Control thread with the consumer stopped. The producer can remain live.
    auto start(double masterRate, int masterFrames, double cueRate, int cueFrames) -> bool;
    void stop() noexcept { route.store(0, std::memory_order_release); }
    auto token() const noexcept -> unsigned { return route.load(std::memory_order_acquire); }

    void push(unsigned ticket, const float *left, const float *right, int frames) noexcept;
    void pull(float *left, float *right, int frames) noexcept;
    auto losses() const noexcept -> unsigned { return dropped.load() + starved.load(); }

  private:
    struct Storage;
    void prepareFilter();
    void prime(unsigned end) noexcept;
    void render(float *left, float *right, int frames, unsigned begin) noexcept;
    std::unique_ptr<Storage> data;
    std::atomic<unsigned> route{}, written{}, read{}, dropped{}, starved{};
    unsigned generation{}, seenDrops{}, target{};
    bool ready{};
    double ratio{}, phase{}, outputRate{}, correction{};
};
} // namespace dj::audio
