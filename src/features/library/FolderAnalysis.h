#pragma once
#include "domain/Catalog.h"

#include <atomic>
#include <condition_variable>
#include <juce_core/juce_core.h>
#include <map>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace dj::library
{
// The browser owns the rows. The worker owns decoding and releases PCM before
// publishing metadata. Only one request and one reply can be outstanding.
class FolderAnalysis final
{
  public:
    FolderAnalysis();
    void setAnalysisSource(bool useFile) { preferFile.store(useFile); }
    ~FolderAnalysis();
    void start(const std::vector<juce::File> &files);
    void cancel();
    void append(std::vector<Track>);
    void collect(const std::vector<std::string> &folders, const std::vector<std::string> &files,
                 std::unordered_map<std::string, Track> &) const;
    auto reanalyze(const juce::File &, const Track *expected = nullptr) -> bool;
    auto singlePath() const -> juce::File { return individualPath; }
    auto singleRunning() const -> bool { return individualRunning; }
    auto singleFailed() const -> bool { return individualFailed; }
    auto update(const std::vector<Track> &catalog, bool suspended) -> bool;
    auto find(const juce::File &) const -> const Track *;
    auto total() const -> int { return static_cast<int>(order.size()); }
    auto finished() const -> int { return completed; }
    auto protectedCount() const -> int { return protectedFiles; }
    auto errors() const -> int { return failed; }
    auto incomplete() const -> int { return missing; }

  private:
    void run(std::stop_token);
    struct Job
    {
        Track track;
        bool forced{};
        bool useFile{};
    };
    auto analyze(Track, std::uint64_t, bool force, bool useFile) const -> Track;
    void record(Track);
    void recordSingle(Track);
    std::map<std::string, Track> rows;
    std::vector<std::string> order;
    int completed{}, failed{}, missing{}, protectedFiles{};
    bool waiting{}, batchUsesFile{true};
    juce::File individualPath;
    std::optional<Job> individualPending;
    bool individualRunning{}, individualFailed{};
    std::atomic<bool> preferFile{true};
    std::atomic<std::uint64_t> generation{};
    std::mutex mutex;
    std::condition_variable_any wake;
    std::optional<Job> request, result;
    std::jthread worker;
};
} // namespace dj::library
