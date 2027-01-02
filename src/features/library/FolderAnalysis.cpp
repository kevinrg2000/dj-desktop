#include "features/library/FolderAnalysis.h"
#include "infrastructure/DeckLoader.h"
#include "infrastructure/MediaInfo.h"

#include <algorithm>
#include <new>
#include <utility>

namespace dj::library
{
auto FolderAnalysis::failedAnalysis(const Track &track) -> bool
{
    return !track.analysis || track.status != Status::available;
}

auto FolderAnalysis::incompleteAnalysis(const Track &track) -> bool
{
    return !failedAnalysis(track) &&
           (track.analysis->key < 0 || (!track.grid && !track.analysis->bpm100));
}

FolderAnalysis::FolderAnalysis() : worker([this](std::stop_token stop) { run(stop); }) {}

FolderAnalysis::~FolderAnalysis()
{
    const std::scoped_lock lock(mutex);
    ++generation;
    request.reset();
    worker.request_stop();
}

void FolderAnalysis::cancel()
{
    {
        const std::scoped_lock lock(mutex);
        ++generation;
        request.reset();
        result.reset();
    }
    rows.clear();
    order.clear();
    completed = failed = missing = protectedFiles = 0;
    waiting = false;
    individualPath = juce::File{};
    individualPending.reset();
    individualRunning = individualFailed = false;
    selectionItems.clear();
    selectionIds.clear();
    selection = {};
}

void FolderAnalysis::start(const std::vector<juce::File> &files)
{
    cancel();
    batchUsesFile = preferFile.load();
    for (const auto &file : files)
    {
        auto path = file.getFullPathName().toStdString();
        const auto [row, inserted] = rows.try_emplace(path);
        if (!inserted)
            continue;
        row->second.path = path;
        order.push_back(std::move(path));
    }
}

void FolderAnalysis::append(std::vector<Track> batch)
{
    if (order.empty() && !batch.empty())
        batchUsesFile = preferFile.load();
    for (auto &track : batch)
    {
        const auto [it, inserted] = rows.try_emplace(track.path, std::move(track));
        if (inserted)
            order.push_back(it->first);
    }
}

void FolderAnalysis::collect(const std::vector<std::string> &folders,
                             const std::vector<std::string> &files,
                             std::unordered_map<std::string, Track> &cache) const
{
    const auto keep = [&cache](const auto &entry)
    {
        const auto &track = entry.second;
        if (!track.id && track.status == Status::available && track.analysis)
            cache.try_emplace(entry.first, track);
    };
    for (const auto &path : files)
        if (const auto it = rows.find(path); it != rows.end())
            keep(*it);
    for (auto prefix : folders)
    {
        constexpr auto separator = static_cast<char>(std::filesystem::path::preferred_separator);
        if (!prefix.ends_with(separator))
            prefix.push_back(separator);
        for (auto it = rows.lower_bound(prefix); it != rows.end() && it->first.starts_with(prefix);
             ++it)
            keep(*it);
    }
}

auto FolderAnalysis::find(const juce::File &file) const -> const Track *
{
    const auto it = rows.find(file.getFullPathName().toStdString());
    return it == rows.end() ? nullptr : &it->second;
}

auto FolderAnalysis::reanalyze(const juce::File &file, const Track *expected) -> bool
{
    if (individualRunning || selectionRunning() || order.empty() ||
        !file.hasFileExtension("wav;mp3;m4a;flac") ||
        (!find(file) &&
         file.getParentDirectory() !=
             juce::File(juce::String::fromUTF8(order.front().c_str())).getParentDirectory()))
        return false;
    const auto *prior = find(file);
    if ((prior && (prior->id || prior->status == Status::protectedContent)) ||
        (expected && expected->status == Status::protectedContent))
        return false;
    auto stamp = inspect(file.getFullPathName().toStdString(), false);
    if (stamp.status != Status::available || (expected && !sameSource(*expected, stamp)) ||
        (prior && !prior->identity.empty() && !sameSource(*prior, stamp)))
        return false;

    individualPath = file;
    individualPending = Job{std::move(stamp), Purpose::single, preferFile.load()};
    individualRunning = true;
    individualFailed = false;
    return true;
}

void FolderAnalysis::record(Track track)
{
    if (track.status == Status::protectedContent)
        ++protectedFiles;
    else
        failed += static_cast<int>(failedAnalysis(track));
    missing += static_cast<int>(incompleteAnalysis(track));
    rows.at(track.path) = std::move(track);
    ++completed;
    waiting = false;
}

void FolderAnalysis::recordSingle(Track track)
{
    const auto stamp = inspect(track.path, false);
    const bool protectedContent = track.status == Status::protectedContent;
    individualFailed = (!protectedContent && failedAnalysis(track)) ||
                       stamp.status != Status::available || !sameSource(track, stamp);
    individualRunning = false;
    waiting = false;
    if (!individualFailed)
        replaceMeasured(std::move(track));
}

void FolderAnalysis::replaceMeasured(Track track)
{
    const auto boundary = order.begin() + completed;
    if (std::find(order.begin(), boundary, track.path) != boundary)
    {
        const auto &old = rows.at(track.path);
        const auto isError = [](const Track &item)
        { return item.status != Status::protectedContent && failedAnalysis(item); };
        protectedFiles += static_cast<int>(track.status == Status::protectedContent) -
                          static_cast<int>(old.status == Status::protectedContent);
        failed += static_cast<int>(isError(track)) - static_cast<int>(isError(old));
        missing +=
            static_cast<int>(incompleteAnalysis(track)) - static_cast<int>(incompleteAnalysis(old));
    }
    const auto path = track.path;
    rows.insert_or_assign(path, std::move(track));
}

auto FolderAnalysis::update(const std::vector<Track> &catalog, bool suspended) -> bool
{
    if (completed == total() && !individualRunning && !selectionRunning())
        return false;
    std::optional<Job> finished;
    {
        const std::scoped_lock lock(mutex);
        finished = std::exchange(result, {});
    }
    if (finished)
        switch (finished->purpose)
        {
        case Purpose::folder:
            record(std::move(finished->track));
            break;
        case Purpose::single:
            recordSingle(std::move(finished->track));
            break;
        case Purpose::selection:
            recordSelection(std::move(finished->track));
            break;
        }

    if (waiting || suspended)
        return finished.has_value();
    const std::scoped_lock lock(mutex);
    if (individualPending)
        request = std::exchange(individualPending, {});
    else if (selectionRunning())
    {
        request = nextSelectionJob();
        if (!request)
            return true;
    }
    else if (completed < total())
    {
        const auto &path = order[static_cast<std::size_t>(completed)];
        const auto stored = std::ranges::lower_bound(catalog, path, {}, &Track::path);
        request = Job{stored != catalog.end() && stored->path == path ? *stored : rows.at(path),
                      Purpose::folder, batchUsesFile};
    }
    if (request)
    {
        waiting = true;
        wake.notify_one();
    }
    return finished.has_value() || (waiting && selection.current != 0);
}

auto FolderAnalysis::analyze(Track item, std::uint64_t ticket, bool force, bool useFile) const
    -> Track
{
    const auto cancelled = [this, ticket] { return ticket != generation; };
    auto stamp = inspect(item.path, false);
    if (stamp.status != Status::available)
        return stamp;
    if ((item.id || force) && !sameSource(item, stamp))
    {
        stamp.status = Status::changed;
        return stamp;
    }
    if (item.status == Status::protectedContent && sameSource(item, stamp))
        return item;
    if (!force && currentAnalysis(item) && sameSource(item, stamp))
        return item;
    const auto &path = stamp.path;
    const auto decoded =
        io::prepareFile(std::u8string(path.begin(), path.end()), stamp, cancelled, false, useFile);
    if (decoded.error == io::ReadError::protectedContent)
    {
        stamp.status = Status::protectedContent;
        return stamp;
    }
    if (!decoded.source || !decoded.source->analysis)
    {
        stamp.status = Status::incompatible;
        return stamp;
    }
    auto prepared = *decoded.source;
    prepared.fileTags.reset();
    prepared.analysisVersion = kAnalysisVersion;
    prepared.rate = prepared.analysis->rate;
    prepared.seconds = static_cast<double>(prepared.analysis->frames) / prepared.rate;
    if (item.id && sameSource(item, prepared))
    {
        item.analysis = !force && item.analysisVersion >= kFirstGapOnlyAnalysisVersion
                            ? io::mergeAnalysis(item, *prepared.analysis)
                            : prepared.analysis;
        item.analysisVersion = kAnalysisVersion;
        item.damagedGrid = false;
        item.status = Status::available;
        return item;
    }
    return prepared;
}

void FolderAnalysis::run(std::stop_token stop)
{
    std::unique_lock lock(mutex);
    while (wake.wait(lock, stop, [this] { return request.has_value(); }))
    {
        const auto ticket = generation.load();
        auto item = std::move(*request);
        request.reset();
        lock.unlock();
        Track measured;
        try
        {
            measured = analyze(item.track, ticket, item.purpose != Purpose::folder, item.useFile);
        }
        catch (const std::bad_alloc &)
        {
            measured.path = std::move(item.track.path);
            measured.status = Status::incompatible;
        }
        catch (const std::filesystem::filesystem_error &)
        {
            measured.path = std::move(item.track.path);
            measured.status = Status::denied;
        }
        lock.lock();
        if (!stop.stop_requested() && ticket == generation)
        {
            item.track = std::move(measured);
            result = std::move(item);
        }
    }
}
} // namespace dj::library
