#pragma once
#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <juce_core/juce_core.h>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

namespace dj::library
{
class FolderScan
{
  public:
    static auto excluded(const juce::File &file) -> bool
    {
        return file.getFileName().startsWithChar('.') || file.isHidden() || file.isSymbolicLink();
    }

    static auto safeDirectory(juce::File path) -> bool
    {
        if (path == juce::File{} || !path.isDirectory())
            return false;
        for (;;)
        {
            if (path.isSymbolicLink())
                return false;
            const auto parent = path.getParentDirectory();
            if (path == parent)
                return true;
            path = parent;
        }
    }

    struct Result
    {
        std::vector<juce::File> tracks, folders;
        bool limited{}, unavailable{};
    };

  private:
    std::mutex mutex;
    std::condition_variable_any ready;
    struct Request
    {
        juce::File folder, preferred;
    };
    std::optional<Request> next;
    std::optional<Result> result;
    std::uint64_t generation{};
    std::jthread worker{[this](std::stop_token stop) { run(stop); }};

  public:
    void request(const juce::File &folder, const juce::File &preferred = {})
    {
        {
            const std::scoped_lock lock(mutex);
            next = Request{folder, preferred};
            result.reset();
            ++generation;
        }
        ready.notify_one();
    }

    void cancel()
    {
        const std::scoped_lock lock(mutex);
        ++generation;
        next.reset();
        result.reset();
    }

    auto take() -> std::optional<Result>
    {
        const std::scoped_lock lock(mutex);
        return std::exchange(result, std::nullopt);
    }

  private:
    auto index(const Request &request, std::uint64_t ticket, std::stop_token stop) -> Result
    {
        constexpr auto kMaxCandidates = 4096U;
        constexpr auto kMaxEntries = 16384U;
        const auto &folder = request.folder;
        Result found;
        found.unavailable = !safeDirectory(folder);
        if (found.unavailable)
            return found;

        const auto &item = request.preferred;
        if (item != juce::File{} && item.getParentDirectory() == folder && !excluded(item))
        {
            if (item.isDirectory())
                found.folders.push_back(item);
            else if (item.hasFileExtension("wav;mp3;m4a;flac") && item.existsAsFile())
                found.tracks.push_back(item);
        }
        unsigned visited{};
        const auto flags = juce::File::findFilesAndDirectories | juce::File::ignoreHiddenFiles;
        for (const auto &entry : juce::RangedDirectoryIterator(folder, false, "*", flags,
                                                               juce::File::FollowSymlinks::no))
        {
            {
                const std::scoped_lock lock(mutex);
                if (stop.stop_requested() || ticket != generation)
                    return {};
            }
            if (++visited > kMaxEntries ||
                found.tracks.size() + found.folders.size() >= kMaxCandidates)
            {
                found.limited = true;
                break;
            }
            const auto &file = entry.getFile();
            if (file == item || file.getFileName().startsWithChar('.') || file.isSymbolicLink())
                continue;
            if (file.isDirectory())
                found.folders.push_back(file);
            else if (file.hasFileExtension("wav;mp3;m4a;flac") && file.existsAsFile())
                found.tracks.push_back(file);
        }
        const auto naturalOrder = [](const auto &a, const auto &b)
        { return a.getFileName().compareNatural(b.getFileName(), true) < 0; };
        std::ranges::sort(found.folders, naturalOrder);
        std::ranges::sort(found.tracks, naturalOrder);
        return found;
    }

    void run(std::stop_token stop)
    {
        std::unique_lock lock(mutex);
        while (ready.wait(lock, stop, [this] { return next.has_value(); }))
        {
            const auto ticket = generation;
            const auto folder = std::move(*next);
            next.reset();
            lock.unlock();
            Result found;
            try
            {
                found = index(folder, ticket, stop);
            }
            catch (const std::bad_alloc &)
            {
                found.unavailable = true;
            }
            lock.lock();
            if (generation == ticket && !stop.stop_requested())
                result = std::move(found);
        }
    }
};

} // namespace dj::library
