#pragma once
#include "WavReader.h"
#include "domain/Catalog.h"
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>

namespace dj::io
{
auto mergeAnalysis(const library::Track &, const library::Analysis &) -> library::Analysis;
auto prepareFile(const std::filesystem::path &, const std::optional<library::Track> &,
                 const Cancelled &, bool automaticGain, bool preferFile = true) -> DecodeResult;
// One worker per deck. The message thread owns requests and takes completed results.
class DeckLoader final
{
  public:
    explicit DeckLoader(std::function<void()> ready = {});
    ~DeckLoader();
    void request(std::filesystem::path path, std::optional<library::Track> expected = {},
                 bool automaticGain = true, bool preferFile = true);
    void cancel();
    auto take() -> std::optional<DecodeResult>;

  private:
    void run();
    std::mutex mutex;
    std::condition_variable changed;
    struct Request
    {
        std::filesystem::path path;
        std::optional<library::Track> expected;
        bool automaticGain{}, preferFile{true};
    };
    std::optional<Request> pending;
    std::optional<DecodeResult> result;
    std::atomic<std::uint64_t> generation{};
    bool stopping{};
    std::function<void()> onReady;
    std::thread worker;
};
} // namespace dj::io
