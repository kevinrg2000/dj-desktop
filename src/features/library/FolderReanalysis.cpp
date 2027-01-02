#include "features/library/FolderAnalysis.h"
#include "infrastructure/MediaInfo.h"

#include <limits>
#include <unordered_set>
#include <utility>

namespace dj::library
{
auto FolderAnalysis::reanalyzeSelection(std::vector<Track> tracks) -> bool
{
    if (individualRunning || selectionRunning() || order.empty() ||
        tracks.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        return false;

    std::unordered_map<std::string, Id> ids;
    std::unordered_set<std::string> identities;
    std::vector<Track> items;
    for (auto &track : tracks)
    {
        if (track.id || track.path.empty() || ids.contains(track.path) ||
            (!track.identity.empty() && !identities.insert(track.identity).second))
            continue;
        ids.emplace(track.path, -2 - static_cast<Id>(items.size()));
        items.push_back(std::move(track));
    }
    if (items.empty())
        return false;
    selectionIds = std::move(ids);
    selectionItems = std::move(items);
    selectionUsesFile = preferFile.load();
    selection = {};
    selection.id = ++nextSelectionId;
    selection.state = ReanalysisState::running;
    selection.total = static_cast<int>(selectionItems.size());
    selection.selection = true;
    return true;
}

void FolderAnalysis::cancelSelection()
{
    if (!selectionRunning())
        return;
    if (selection.current)
    {
        // Only the selection owns an outstanding request when current is set.
        const std::scoped_lock lock(mutex);
        ++generation;
        request.reset();
        result.reset();
        waiting = false;
    }
    selection.current = 0;
    selection.state = ReanalysisState::cancelled;
    selectionItems.clear();
}

auto FolderAnalysis::temporaryId(const juce::File &file) const -> Id
{
    const auto it = selectionIds.find(file.getFullPathName().toStdString());
    return it == selectionIds.end() ? 0 : it->second;
}

void FolderAnalysis::finishSelectionItem(ReanalysisRowState state)
{
    selection.rows.push_back({selection.current, state});
    selection.skipped += static_cast<int>(state == ReanalysisRowState::skipped);
    selection.errors += static_cast<int>(state == ReanalysisRowState::failed);
    selection.current = 0;
    if (++selection.processed == selection.total)
    {
        selection.state = ReanalysisState::completed;
        selectionItems.clear();
    }
}

auto FolderAnalysis::nextSelectionJob() -> std::optional<Job>
{
    const auto &track = selectionItems[static_cast<std::size_t>(selection.processed)];
    selection.current = selectionIds.at(track.path);
    const auto row = rows.find(track.path);
    if (track.status == Status::protectedContent || row == rows.end() || row->second.id ||
        row->second.status == Status::protectedContent || !sameSource(track, row->second))
    {
        finishSelectionItem(ReanalysisRowState::skipped);
        return {};
    }
    return Job{track, Purpose::selection, selectionUsesFile};
}

void FolderAnalysis::recordSelection(Track track)
{
    waiting = false;
    const auto &expected = selectionItems[static_cast<std::size_t>(selection.processed)];
    const auto stamp = inspect(expected.path, false);
    if (stamp.status != Status::available || !sameSource(expected, stamp))
        return finishSelectionItem(ReanalysisRowState::skipped);
    if (track.status == Status::protectedContent)
    {
        if (sameSource(expected, track))
            replaceMeasured(std::move(track));
        return finishSelectionItem(ReanalysisRowState::skipped);
    }
    if (failedAnalysis(track))
        return finishSelectionItem(ReanalysisRowState::failed);
    if (!sameSource(expected, track))
        return finishSelectionItem(ReanalysisRowState::skipped);

    selection.incomplete += static_cast<int>(incompleteAnalysis(track));
    replaceMeasured(std::move(track));
    finishSelectionItem(ReanalysisRowState::verified);
}

} // namespace dj::library
