#include "app/CatalogWorker.h"
#include "infrastructure/MediaInfo.h"
#include "infrastructure/catalog/Catalog.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace dj::library
{
namespace
{
// Analysis and grid edits can change a row without changing the active query.
auto stillCurrent(const Track &selected, const Page &page) -> bool
{
    return std::ranges::any_of(page.rows,
                               [&](const Track &row)
                               {
                                   return row.id == selected.id && row.item == selected.item &&
                                          row.revision == selected.revision &&
                                          row.status == Status::available &&
                                          row.analysis == selected.analysis &&
                                          trackTempo(row) == trackTempo(selected);
                               });
}
} // namespace

auto CatalogWorker::suggest(audio::Deck deck, SuggestionReference reference) -> std::uint64_t
{
    const std::scoped_lock lock(mutex);
    if (closing || busy || request.folderPreview || reference.bpm <= 0. ||
        !std::isfinite(reference.bpm))
        return 0;
    const auto ticket = ++selectionVersion;
    selection = Selection{ticket, deck, std::move(reference)};
    notifyChange();
    return ticket;
}

void CatalogWorker::cancelSuggestion(int offset)
{
    const std::scoped_lock lock(mutex);
    ++selectionVersion;
    selection.reset();
    request.offset = offset;
    request.anchor = 0;
    notifyChange();
}

void CatalogWorker::query(Query value)
{
    const std::scoped_lock lock(mutex);
    ++selectionVersion;
    selection.reset();
    if (closing)
    {
        if (!result)
        {
            result.emplace();
            result->message = "Biblioteca no disponible. Puedes explorar carpetas sin guardar.";
        }
        return;
    }
    request = std::move(value);
    notifyChange();
}

auto CatalogWorker::take() -> std::optional<CatalogResult>
{
    const std::scoped_lock lock(mutex);
    if (publishedId != requestId && !closing)
        return {};
    return std::exchange(result, std::nullopt);
}

void CatalogWorker::publish(Catalog &db, bool changed)
{
    std::unique_lock lock(mutex);
    const auto token = requestId;
    // The preview worker already supplies individual records in bounded batches.
    // Refresh the loose-file lookup after bulk work, not at every progress tick.
    const auto deferLoose =
        request.folderPreview && request.folder.empty() && (job || cache.analyzing || cursor);
    auto queryCopy = deferLoose ? Query{} : request;
    const auto search = selection;
    const auto version = selectionVersion.load();
    const auto lookup = paths;
    dirty = false;
    lock.unlock();
    if (changed || !cache.ready)
        cache.sources = db.sources();
    if (search)
    {
        auto best = db.suggest(
            queryCopy, search->reference, [&] { return selectionVersion != version; },
            [](const Track &candidate)
            {
                const auto stamp = inspect(candidate.path, false);
                return stamp.status == Status::available && sameSource(candidate, stamp);
            });
        if (selectionVersion != version)
            return;
        if (best)
            queryCopy.anchor = best->track.item ? best->track.item : best->track.id;
        cache.suggestion = {search->ticket, search->deck, search->reference.bpm, std::move(best)};
    }
    else if (cache.suggestion.ticket != version)
        cache.suggestion = {};
    cache.page = deferLoose ? Page{} : db.page(queryCopy);
    auto &match = cache.suggestion.match;
    if (match && !stillCurrent(match->track, cache.page))
        match.reset();
    projectReanalysis();
    for (std::size_t i = 0; i < lookup.size(); ++i)
        cache.matches[i] = lookup[i].empty() ? std::nullopt : db.find(lookup[i]);
    cache.importing = job.has_value();
    cache.ready = true;
    auto prepared = cache;
    lock.lock();
    if (singleTicket && cache.reanalysis.id == singleTicket &&
        cache.reanalysis.state != ReanalysisState::running)
        singleTicket = 0;
    if (token != requestId)
        return;
    selection.reset();
    request.anchor = 0;
    request.offset = cache.page.offset;
    busy = job.has_value() || incoming.has_value();
    if (message.empty() && result)
        message = std::move(result->message);
    publishedId = token;
    result = std::move(prepared);
    result->importing = busy;
    result->message = std::exchange(message, {});
}

} // namespace dj::library
