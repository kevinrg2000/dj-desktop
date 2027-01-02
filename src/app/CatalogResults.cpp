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
auto occurrence(const Track &track) -> Id { return track.item ? track.item : track.id; }

auto available(const Track &track) -> bool
{
    const auto stamp = inspect(track.path, false);
    return stamp.status == Status::available && sameSource(track, stamp);
}
} // namespace

auto CatalogWorker::suggestPage(Catalog &db, Query &query, const Selection &search) -> bool
{
    SuggestionResult next{.ticket = search.ticket,
                          .deck = search.deck,
                          .referenceBpm = search.reference.bpm,
                          .referenceEnergy = search.reference.energy};
    try
    {
        auto ranked = db.suggestions(
            query, search.reference, [&] { return selectionVersion != search.ticket; }, available);
        if (!ranked || selectionVersion != search.ticket)
            return false;
        next.count = ranked->size();
        std::ranges::transform(*ranked, next.choices.begin(),
                               [](const Suggestion &item) { return occurrence(item.track); });
        const auto &previous = cache.suggestion;
        if (next.count && search.advance && previous.match && previous.choices == next.choices)
            next.index =
                (previous.index + (previous.ticket != search.ticket ? 1U : 0U)) % next.count;
        if (next.count)
        {
            next.match = std::move(ranked->at(next.index));
            query.anchor = occurrence(next.match->track);
        }
        cache.page = db.page(query);
    }
    catch (const std::runtime_error &)
    {
        next.failed = true;
        next.match.reset();
    }
    cache.suggestion = std::move(next);
    return true;
}

auto CatalogWorker::suggest(audio::Deck deck, SuggestionReference reference, bool advance)
    -> std::uint64_t
{
    const std::scoped_lock lock(mutex);
    if (closing || busy || request.folderPreview || reference.bpm <= 0. ||
        !std::isfinite(reference.bpm))
        return 0;
    const auto ticket = ++selectionVersion;
    selection = Selection{ticket, deck, std::move(reference), advance};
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

auto CatalogWorker::submitAction(CatalogAction kind, std::uint64_t ticket,
                                 std::function<Id(Catalog &)> action) -> bool
{
    return submit(
        [this, kind, ticket, action = std::move(action)](Catalog &db) -> std::string
        {
            auto &receipt = cache.actions[static_cast<std::size_t>(kind)];
            receipt = {.ticket = ticket, .failure = receipt.failure};
            try
            {
                receipt.value = action(db);
                receipt.saved = true;
            }
            catch (const std::runtime_error &)
            {
                receipt.failure = ticket;
                // The consumer handles failure using the same ticket as its draft.
            }
            return {};
        });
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
    analysisActive = cache.analyzing || cursor.has_value();
    const auto token = requestId;
    if (request.tone && *request.tone != -1 && !validKey(*request.tone))
    {
        request.tone.reset();
        request.offset = 0;
        if (message.empty())
            message = "La tonalidad seleccionada no es válida.";
    }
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
        if (!suggestPage(db, queryCopy, *search))
            return;
    }
    else
    {
        if (cache.suggestion.ticket != version)
            cache.suggestion = {};
        cache.page = deferLoose ? Page{} : db.page(queryCopy);
    }
    auto &recommendation = cache.suggestion;
    if (recommendation.match && (!stillCurrent(recommendation.match->track, cache.page) ||
                                 (changed && !search && !available(recommendation.match->track))))
    {
        recommendation.match.reset();
        recommendation.invalidated = true;
    }
    projectReanalysis();
    for (std::size_t i = 0; i < lookup.size(); ++i)
        cache.matches[i] = lookup[i].empty() ? std::nullopt : db.find(lookup[i]);
    cache.importing = job.has_value();
    cache.ready = true;
    auto prepared = cache;
    lock.lock();
    if (targetedTicket && cache.reanalysis.id == targetedTicket &&
        cache.reanalysis.state != ReanalysisState::running)
        targetedTicket = 0;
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
