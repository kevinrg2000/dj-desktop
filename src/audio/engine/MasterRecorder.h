#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace dj::audio
{
enum class MasterState
{
    idle,
    starting,
    recording,
    stopping,
    stopped,
    cancelled,
    disconnected,
    overflow,
    discontinuity
};

struct MasterStatus
{
    MasterState state{};
    std::uint64_t session{}, frames{};
    double rate{};
};

struct MasterBlock
{
    static constexpr std::size_t kMaxFrames = 4096;
    std::uint64_t session{}, firstFrame{};
    std::size_t frames{};
    std::array<float, kMaxFrames> left{}, right{};
};

namespace detail
{
class MasterQueue;
}

class MasterRecorder final
{
  public:
    MasterRecorder();
    ~MasterRecorder();
    MasterRecorder(const MasterRecorder &) = delete;
    auto operator=(const MasterRecorder &) -> MasterRecorder & = delete;

    // Control only. Open the writer first. Session IDs strictly increase.
    auto start(std::uint64_t session, double rate) noexcept -> bool;
    auto stop(std::uint64_t session) noexcept -> bool;
    auto cancel(std::uint64_t session) noexcept -> bool;
    // After the worker has drained the terminal session and joined.
    auto release(std::uint64_t session) noexcept -> bool;

    // Control or worker. Frames count complete blocks accepted by audio.
    [[nodiscard]] auto status() const noexcept -> MasterStatus;
    // Single worker. After observing a terminal state, drain until false.
    auto pop(MasterBlock &block) noexcept -> bool;

  private:
    friend class Engine;
    void configure(double rate) noexcept;
    void interrupt() noexcept;
    auto beginBlock() noexcept -> bool;
    void commitBlock(std::uint64_t clock, const float *left, const float *right,
                     int frames) noexcept;
    auto request(std::uint64_t session, MasterState result) noexcept -> bool;

    std::atomic<MasterState> phase{};
    std::unique_ptr<detail::MasterQueue> queue;
    std::uint64_t id{};
    double routeRate{}, sessionRate{};
    MasterState ending{};
};
} // namespace dj::audio
