#pragma once
#include "audio/engine/Engine.h"
#include <atomic>
#include <cstddef>
#include <filesystem>
#include <future>
#include <string>
#include <system_error>
#include <vector>

namespace dj::io
{
class MasterWriter;
}

namespace dj::recording
{
enum class Stage
{
    idle,
    opening,
    starting,
    recording,
    closing,
    saved,
    cancelled,
    interrupted,
    fault
};
struct Result
{
    Stage stage{Stage::idle};
    // Accepted frames in flight. Final result includes only durably confirmed frames.
    std::uint64_t frames{};
    unsigned rate{};
    audio::MasterState reason{};
    std::uint64_t partFrameLimit{};
    std::size_t publishedCount{}; // Paths are transferred only at completion.
    std::vector<std::filesystem::path> published;
    std::string id;
    std::error_code error;
};
// One owner for the lifetime of the engine. On shutdown request stop, close
// the output and call finishAfterDisconnect before releasing the engine.
class MasterRun final
{
  public:
    explicit MasterRun(audio::Engine &target) : engine(target) {}
    ~MasterRun();
    MasterRun(const MasterRun &) = delete;
    auto operator=(const MasterRun &) -> MasterRun & = delete;
    static constexpr std::uint64_t kHeaderBytes = 56;
    static constexpr std::uint64_t kFrameBytes = 2 * sizeof(float);
    static constexpr auto requiredBytes(unsigned hz) -> std::uint64_t
    {
        // One minute of stereo Float32 plus the first WAV header.
        return 60ULL * hz * kFrameBytes + kHeaderBytes;
    }
    auto begin(std::filesystem::path folder, std::uint64_t maxBytes = 2147483647,
               std::string requestedId = {}) -> bool;
    void stop();
    void reset();
    void poll();
    void finishAfterDisconnect();
    auto result() const -> const Result & { return value; }
    auto busy() const -> bool { return worker.valid(); }
    auto written() const -> std::uint64_t { return submitted.load(); }

  private:
    enum class Gate
    {
        opening,
        ready,
        active,
        abort
    };
    auto drain(io::MasterWriter &sink) -> Stage;
    auto consume(const std::filesystem::path &, std::uint64_t, const std::string &) -> Result;
    void updateGate();
    void collect();
    audio::Engine &engine;
    audio::MasterRecorder &recorder{engine.recorder()};
    Result value;
    std::string preparedId;
    std::atomic<Gate> gate{Gate::opening};
    std::atomic<bool> failed{};
    std::atomic<std::uint64_t> submitted{};
    std::atomic<std::size_t> parts{};
    std::uint64_t session{}, epoch{};
    unsigned rate{};
    bool armed{}, closing{};
    std::future<Result> worker;
};
} // namespace dj::recording
