#pragma once

#include "domain/Catalog.h"
#include "infrastructure/catalog/Sqlite.h"

#include <array>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace dj::io
{
struct NamedLoop
{
    std::string name;
    double start{}, end{};
    auto operator==(const NamedLoop &) const -> bool = default;
};

struct TrackMarks
{
    static constexpr std::size_t kCueCount = 8, kNamedLoopCount = 4;
    static constexpr unsigned kCueMask = (1U << kCueCount) - 1U;
    static constexpr unsigned kTransitionMask = 1U << 13;
    static constexpr auto namedLoopBit(std::size_t slot) noexcept -> unsigned
    {
        return slot < kNamedLoopCount ? 1U << (kCueCount + 1 + slot) : 0U;
    }
    std::array<std::optional<double>, kCueCount> cues{};
    std::optional<std::pair<double, double>> loop{};
    std::array<std::optional<NamedLoop>, kNamedLoopCount> named{};
    std::optional<double> entry{}, exit{};
    unsigned importedCues{};
    auto operator==(const TrackMarks &) const -> bool = default;
};

// Owned by the marks worker. Positions are seconds in the source track.
class TrackMemory final
{
  public:
    explicit TrackMemory(const std::filesystem::path &database);
    [[nodiscard]] auto read(const library::Track &track, double duration) -> TrackMarks;
    void save(const library::Track &track, double duration, const TrackMarks &marks);
    // The caller must verify the file identity transition. SQLite errors propagate.
    [[nodiscard]] auto rekey(const library::Track &legacy, const library::Track &current) -> bool;

  private:
    friend class MarkQueue;
    static auto openMemory(const std::filesystem::path &) -> library::sql::Connection;
    auto edit(const library::Track &, double duration, const TrackMarks &, unsigned dirty)
        -> TrackMarks;
    auto readMarks(const library::Track &, double duration) -> TrackMarks;
    auto readSuppressedCues(const library::Track &) -> unsigned;
    void writeMarks(const library::Track &, const TrackMarks &, unsigned suppressedCues);
    library::sql::Connection db;
};
// One producer (controls), one consumer (SQLite). Each accepted request
// reserves a reply slot. Zero dirty bits means read only, bits 0..7 select
// cue edits, bit 8 selects the last interval, bits 9..12 select named loops
// and bit 13 replaces both transition marks together.
class MarkQueue final
{
  public:
    struct Result
    {
        std::uint64_t ticket{};
        TrackMarks marks;
        bool success{};
    };
    explicit MarkQueue(std::filesystem::path path);
    ~MarkQueue();
    auto submit(std::shared_ptr<const library::Track>, double duration, TrackMarks marks = {},
                unsigned dirty = 0) -> std::uint64_t;
    auto poll() -> std::optional<Result>;

  private:
    struct Request
    {
        std::shared_ptr<const library::Track> source;
        double duration{};
        TrackMarks marks;
        unsigned dirty{};
    };
    void run();
    std::filesystem::path file;
    std::mutex mutex;
    std::condition_variable ready;
    std::array<Request, 64> jobs{};
    std::array<Result, 64> results{};
    std::uint64_t sent{}, finished{}, taken{};
    bool closing{};
    std::thread worker;
};
} // namespace dj::io
