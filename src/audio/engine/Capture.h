#pragma once

#include "Mixer.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>

namespace dj::audio
{
struct Snapshot;
struct Track;
struct DeckSnapshot;

enum class CaptureSource
{
    a,
    b,
    master
};

// Positions in the selected track's source frames. Both boundaries are
// projected onto the output clock from the same acknowledged transport.
struct GridCapture
{
    CaptureSource source{};
    std::uint64_t generation{}, revision{}, epoch{};
    double startFrame{}, endFrame{};
};

enum class CaptureState
{
    idle,
    waiting,
    recording,
    complete,
    cancelled,
    failed
};

struct CaptureStatus
{
    CaptureState state{};
    double rate{};
    std::uint64_t clock{}, start{}, end{}, epoch{};
};

namespace detail
{
struct CaptureRequest
{
    CaptureSource source;
    std::uint64_t anchor;
    int bpm100, bars;
};

struct CaptureRange
{
    std::uint64_t start{}, end{};
};

// A single SPSC slot. Control owns allocation and disposal. Audio borrows
// both planes from arm's release until it publishes a terminal phase.
class Capture
{
    enum class Phase
    {
        idle,
        armed,
        stopping,
        complete,
        cancelled,
        failed
    };
    static_assert(std::atomic<Phase>::is_always_lock_free);

  public:
    void configure(double rate, std::uint64_t clock) noexcept;
    auto arm(CaptureRequest request, const Snapshot &snapshot) noexcept -> bool;
    auto armGrid(const GridCapture &request, const Snapshot &snapshot) noexcept -> bool;
    auto status(std::uint64_t clock) const noexcept -> CaptureStatus;
    void cancel() noexcept;
    void replacing(std::size_t deck) noexcept;
    auto take() noexcept -> std::unique_ptr<Track>;

    // Audio thread. Check continuity after each block. On the final block,
    // validate before the last required frame so EOF exactly at end succeeds.
    auto busy() const noexcept -> bool
    {
        const auto current = phase.load(std::memory_order_acquire);
        return current == Phase::armed || current == Phase::stopping;
    }
    void interrupt() noexcept;
    auto begin(std::uint64_t clock, int frames) noexcept -> bool;
    auto followsDeck() const noexcept -> bool { return revision.has_value(); }
    auto checkFrame() const noexcept -> int { return check; }
    void validate(const DeckSnapshot &a, const DeckSnapshot &b) noexcept;
    void write(int i, Stereo a, Stereo b, Stereo master) noexcept
    {
        if (i < first || i > last)
            return;
        const auto sample = source == CaptureSource::master ? master
                            : source == CaptureSource::a    ? a
                                                            : b;
        const auto index = offset + static_cast<std::size_t>(i - first);
        left[index] = sample.left;
        right[index] = sample.right;
    }
    void finish() noexcept;

  private:
    auto reserve(CaptureSource input, const Snapshot &snapshot, CaptureRange range,
                 std::optional<std::uint64_t> transport) noexcept -> bool;

    std::atomic<Phase> phase{};
    std::unique_ptr<Track> buffer;
    double rate{};
    std::uint64_t epoch{}, routeStart{};
    CaptureSource source{};
    std::uint64_t start{}, end{}, generationA{}, generationB{};
    std::optional<std::uint64_t> revision;
    std::span<float> left, right;
    // Audio-owned while armed.
    std::uint64_t written{};
    std::size_t offset{};
    int first{}, last{}, check{};
    bool valid{};
};
} // namespace detail
} // namespace dj::audio
