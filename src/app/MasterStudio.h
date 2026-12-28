#pragma once
#include "app/MasterRun.h"
#include <chrono>
#include <juce_core/juce_core.h>
#include <optional>
namespace dj::app
{
class Session;
struct RecoveryChoice
{
    std::filesystem::path journal;
    juce::String label;
    std::uint64_t frames{};
    unsigned rate{};
    auto operator==(const RecoveryChoice &) const -> bool = default;
};

class MasterStudio final
{
  public:
    explicit MasterStudio(Session &target) : session(target) {}
    ~MasterStudio();
    void update();
    void selectFolder(const juce::File &);
    void start();
    void stop();
    void reset();
    void recover(const RecoveryChoice &);
    auto result() const -> const recording::Result &;
    auto folder() const -> juce::File { return destination; }
    auto plannedName() const -> juce::String;
    auto rate() const -> unsigned;
    auto freeBytes() const -> std::optional<std::uintmax_t> { return space; }
    auto busy() const -> bool { return recording() || job.valid(); }
    auto recording() const -> bool;
    auto canStart() const -> bool;
    auto lowSpace() const -> bool;
    auto recoveries() const -> const std::vector<RecoveryChoice> & { return choices; }
    auto notice() const -> juce::String { return message; }

  private:
    struct Inspection
    {
        std::vector<RecoveryChoice> files;
        std::optional<std::uintmax_t> available;
        juce::String detail;
    };
    using Clock = std::chrono::steady_clock;
    static auto inspect(const std::filesystem::path &, const std::atomic<bool> &) -> Inspection;
    static auto restore(const RecoveryChoice &, std::vector<RecoveryChoice>) -> Inspection;
    void scan();
    void collect();
    void refreshSpace();
    Session &session;
    juce::File destination;
    std::vector<RecoveryChoice> choices;
    std::optional<std::uintmax_t> space;
    juce::String message;
    juce::String nextId{juce::Uuid{}.toString()};
    juce::String refreshId;
    bool wasActive{};
    Clock::time_point nextRefresh{};
    std::atomic<bool> cancel{};
    std::future<Inspection> job;
    std::future<std::uintmax_t> refresh;
};
} // namespace dj::app
