#include "features/library/TrackBrowser.h"

#include "app/Text.h"

#include <algorithm>
#include <optional>

namespace dj::ui
{
namespace
{
auto durationText(double value) -> juce::String
{
    if (!(value > 0.0))
        return {};
    const auto seconds = static_cast<int>(std::min(value, 360000.0));
    return juce::String(seconds / 60) + ":" + juce::String(seconds % 60).paddedLeft('0', 2);
}

using library::Sort;

auto tempo(const library::Track &track) -> int
{
    if (track.grid)
        return track.grid->bpm100;
    return track.analysis ? track.analysis->bpm100 : 0;
}

auto numericValue(const library::Track &track, Sort order) -> std::optional<double>
{
    if (order == Sort::bpm && tempo(track) > 0)
        return tempo(track);
    if (order == Sort::duration && track.seconds > 0.)
        return track.seconds;
    if (order == Sort::key && track.analysis && track.analysis->key >= 0)
        return track.analysis->key;
    if (order == Sort::gain && track.analysis)
        return track.analysis->gainDb;
    return {};
}

auto label(const BrowserRow &row, Sort order) -> const juce::String &
{
    switch (order)
    {
    case Sort::artist:
        return row.artist;
    case Sort::album:
        return row.album;
    case Sort::genre:
        return row.genre;
    case Sort::format:
        return row.format;
    case Sort::folder:
        return row.folder;
    case Sort::status:
        return row.status;
    default:
        return row.title;
    }
}

void describeAnalysis(BrowserRow &row, const library::Track &track)
{
    if (row.warning)
    {
        row.bpm = row.keyName = row.gain = tr("Error");
        return;
    }
    row.measured = track.status == library::Status::available && library::currentAnalysis(track);
    const auto bpm = tempo(track);
    row.bpm = bpm > 0          ? juce::String(bpm / 100., 2).replaceCharacter('.', ',')
              : track.analysis ? tr("—")
                               : tr("…");
    if (track.analysis)
    {
        row.keyName = track.analysis->key < 0 ? tr("—") : keyText(track.analysis->key);
        row.gain = gainText(track.analysis->gainDb);
    }
    else
        row.keyName = row.gain = tr("…");
}
} // namespace

auto protectedFileText() -> juce::String { return tr("Archivo protegido (DRM)"); }

auto TrackBrowser::makeRow(const juce::File &file, const library::Track *track,
                           std::int64_t key) const -> BrowserRow
{
    BrowserRow row;
    row.key = key;
    row.decks = deckMarkers(file);
    row.title = file.getFileName();
    row.format = file.getFileExtension().substring(1).toUpperCase();
    row.folder = file.getParentDirectory().getFileName();
    row.status = tr("Temporal");
    if (source.kind == Origin::temporary &&
        !folderAnalysis.singlePath().getFullPathName().isEmpty() &&
        file == folderAnalysis.singlePath() && (!track || !track->id))
        row.trackId = -1; // One in-memory reanalysis, never a catalog key.
    if (!track)
    {
        row.bpm = row.keyName = row.gain = tr("—");
        return row;
    }
    if (track->id)
    {
        row.trackId = track->id;
        row.trackRevision = track->revision;
    }
    if (source.kind != Origin::temporary)
    {
        if (!track->title.empty())
            row.title = juce::String::fromUTF8(track->title.c_str());
    }
    row.artist = juce::String::fromUTF8(track->artist.c_str());
    row.album = juce::String::fromUTF8(track->album.c_str());
    row.genre = juce::String::fromUTF8(track->genre.c_str());
    row.favorite = track->favorite;
    row.duration = durationText(track->seconds);
    if (track->status == library::Status::protectedContent)
    {
        row.protectedContent = true;
        row.bpm = row.status = tr("DRM");
        row.keyName = row.gain = tr("—");
        return row;
    }
    row.warning =
        track->status != library::Status::available && track->status != library::Status::pending;
    row.sortValue = numericValue(*track, query.sort);
    describeAnalysis(row, *track);
    return row;
}

void TrackBrowser::sortFolderRows(std::vector<BrowserRow> &rows)
{
    const auto order = query.sort;
    const auto descending = query.descending;
    const bool numeric =
        order == Sort::duration || order == Sort::bpm || order == Sort::key || order == Sort::gain;
    std::ranges::sort(rows,
                      [=](const BrowserRow &a, const BrowserRow &b)
                      {
                          if (numeric)
                          {
                              if (a.sortValue.has_value() != b.sortValue.has_value())
                                  return a.sortValue.has_value();
                              if (a.sortValue != b.sortValue)
                                  return descending ? a.sortValue > b.sortValue
                                                    : a.sortValue < b.sortValue;
                          }
                          else
                          {
                              const auto &first = label(a, order);
                              const auto &second = label(b, order);
                              if (first.isEmpty() != second.isEmpty())
                                  return second.isEmpty();
                              const auto direction = first.compareNatural(second, true);
                              if (direction != 0)
                                  return descending ? direction > 0 : direction < 0;
                          }
                          return a.key < b.key;
                      });
}

void TrackBrowser::updatePage(const app::ViewState &view)
{
    const auto wasReady = libraryModel.ready;
    const auto wasSearching = libraryModel.searching;
    const auto updated = libraryModel.update(view);
    if (updated)
    {
        updatePreparation();
        updateMissing();
        rebuildSources();
    }
    if (source.kind == Origin::temporary)
    {
        bool found = false;
        if (discovering)
        {
            if (auto next = libraryModel.takePreview())
            {
                discovering = !next->done;
                skippedEntries = next->skipped;
                folderAnalysis.append(std::move(next->tracks));
                found = true;
            }
        }
        const auto suspended = libraryModel.searching || analysisBusy() || libraryModel.importing;
        if (!scanning &&
            (folderAnalysis.update(libraryModel.page.rows, suspended) || updated || found))
            rebuildFolder(true);
        return;
    }
    if (!updated)
        return;
    if (!wasReady && libraryModel.ready && source.kind != Origin::temporary)
        return searchPage(false);
    if (libraryModel.searching || (source.kind == Origin::history && !query.history))
        return;
    query.offset = libraryModel.page.offset;
    applyQueueReceipt();
    if (!wasSearching && !libraryModel.suggestion.ticket && followSelection())
        return;
    const auto lastOffset = std::max(0, libraryModel.page.total - 1) / 100 * 100;
    if (query.offset > lastOffset)
    {
        query.offset = lastOffset;
        return searchPage(false);
    }
    rebuildList();
}

auto TrackBrowser::followSelection() -> bool
{
    // A background result can move a song onto another page. Ask the worker
    // for its new page once, never implicitly load the replacement at that row.
    const auto key = table.selectionKey();
    if (key <= 0 || ordering || movingItem || pendingRow >= 0 || libraryModel.page.total <= 100 ||
        std::ranges::any_of(libraryModel.page.rows,
                            [key](const auto &t) { return (t.item ? t.item : t.id) == key; }))
        return false;
    ordering = true;
    searchPage(false);
    return true;
}

void TrackBrowser::sortRows(library::Sort order, bool descending)
{
    if (source.kind == Origin::history)
        return;
    leaveSources();
    drag.token.clear();
    const auto manual = query.playlist != 0 && order == Sort::added;
    query.playlistSort = query.playlist != 0 && !manual;
    query.sort = manual ? Sort::bpm : order;
    query.descending = descending;
    if (source.kind == Origin::temporary)
    {
        table.setSort(query.sort, query.descending);
        return rebuildFolder(true);
    }
    ordering = table.selectionKey() > 0;
    searchPage();
}
void TrackBrowser::page(int delta)
{
    if (source.kind == Origin::temporary || libraryModel.searching)
        return;
    const auto nextOffset = query.offset + delta * 100;
    if (nextOffset >= 0 && nextOffset < libraryModel.page.total)
    {
        pendingRow = 0;
        query.offset = nextOffset;
        searchPage(false);
    }
}

void TrackBrowser::movePlaylist(int delta)
{
    const auto *track = selectedTrack();
    const auto target = query.offset + table.selected() + delta;
    if (libraryModel.queueEditing() || !track || !track->item ||
        (query.playlistSort || query.descending) || !query.text.empty() || !query.genre.empty() ||
        query.available || query.tone || target < 0 || target >= libraryModel.page.total)
        return;
    movingItem = track->item;
    moveOrigin = query.offset;
    pendingRow = -1;
    libraryModel.move(movingItem, delta);
    query.offset = target / 100 * 100;
    searchPage(false);
}

auto TrackBrowser::resolveMove() -> int
{
    if (libraryModel.searching)
        return -1;
    const auto &rows = libraryModel.page.rows;
    const auto found = std::ranges::find(rows, movingItem, &library::Track::item);
    if (found != rows.end())
    {
        movingItem = 0;
        return static_cast<int>(found - rows.begin());
    }
    if (query.offset != moveOrigin)
    {
        query.offset = moveOrigin;
        searchPage(false);
    }
    else
        movingItem = 0;
    return -1;
}

} // namespace dj::ui
