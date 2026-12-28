#include "app/Library.h"

#include "app/Text.h"
#include "infrastructure/catalog/Catalog.h"

#include <cmath>
#include <utility>

namespace dj::library
{
void Library::startHistory()
{
    if (historyId || historyOpening || historyWriting || !ready)
        return;
    historyOrigin = juce::Time::getCurrentTime().toMilliseconds();
    historyOpening = submitAction(CatalogAction::historyStart, [time = historyOrigin](Catalog &db)
                                  { return db.startHistory(time); });
    if (!historyOpening)
        historyError();
}

void Library::stopHistory()
{
    if (!historyId && !historyOpening)
        return;
    sessionForHistory().setHistorySession(0);
    if (historyId)
    {
        drainHistory(nullptr);
        if (historyId)
            writeHistory(true);
    }
    clearHistoryState();
}

void Library::clearHistoryState()
{
    historyOpening = 0;
    historyId = 0;
    historyLast = {};
    historyLoads = {};
    historyPending.clear();
}

auto Library::eraseHistory(Id session) -> std::uint64_t
{
    if (!session)
        return 0;
    if (session == historyId)
        stopHistory();
    return submitAction(CatalogAction::historyErase,
                        [session](Catalog &db)
                        {
                            db.eraseHistory(session);
                            return session;
                        });
}

void Library::historyError()
{
    if (historyId || historyOpening)
        sessionForHistory().setHistorySession(0);
    clearHistoryState();
    notice = tr("Historial detenido. Revisa el espacio disponible.");
}

void Library::updateHistory(const app::ViewState &view)
{
    if (historyOpening)
    {
        const auto opened = receipt(CatalogAction::historyStart);
        if (!ready || opened.ticket == historyOpening)
        {
            historyOpening = 0;
            if (!opened.saved || opened.value <= 0)
                historyError();
            else
            {
                historyId = opened.value;
                sessionForHistory().setHistorySession(static_cast<std::uint64_t>(historyId));
            }
        }
    }
    if (historyWriting)
    {
        const auto written = receipt(CatalogAction::historyWrite);
        if (!ready || written.failure > historyFailure)
        {
            historyFailure = written.failure;
            historyError();
        }
        if (!ready || written.ticket == historyWriting)
            historyWriting = 0;
    }
    drainHistory(&view);
    if (historyId)
        writeHistory();
}

void Library::drainHistory(const app::ViewState *view)
{
    auto &session = sessionForHistory();
    if (historyId && view && view->engine.historySession == static_cast<std::uint64_t>(historyId) &&
        session.historyOverflowed())
        historyError();
    audio::HistoryEvent event;
    while (session.popHistory(event))
    {
        if (!historyId || event.session != static_cast<std::uint64_t>(historyId))
            continue;
        const auto deck = static_cast<std::size_t>(event.deck);
        if (deck >= historyLoads.size() || event.loadGeneration <= historyLast[deck])
            continue;
        const auto &prior = historyLoads[deck];
        const auto *current = view ? &view->tracks[deck] : nullptr;
        const auto matched = current && current->generation == event.loadGeneration
                                 ? current->source
                             : prior.generation == event.loadGeneration ? prior.track
                                                                        : nullptr;
        if (!std::isfinite(event.firstSeconds) || event.firstSeconds < 0 ||
            event.firstSeconds > 1.e9 || historyPending.size() >= 64)
            return historyError();
        historyLast[deck] = event.loadGeneration;
        if (matched && !matched->identity.empty())
            historyPending.push_back({historyOrigin + std::llround(event.firstSeconds * 1000.),
                                      static_cast<int>(deck), matched});
    }
    if (historyId && view)
        for (std::size_t deck = 0; deck < historyLoads.size(); ++deck)
            if (view->tracks[deck].source && !view->tracks[deck].loading)
                historyLoads[deck] = {view->tracks[deck].generation, view->tracks[deck].source};
}

void Library::writeHistory(bool flush)
{
    if ((!flush && historyWriting) || historyPending.empty())
        return;
    historyWriting = submitAction(
        CatalogAction::historyWrite,
        [session = historyId, candidates = std::exchange(historyPending, {})](Catalog &db) -> Id
        {
            for (const auto &item : candidates)
                if (const auto saved = db.find(item.track->path);
                    saved && saved->status == Status::available && sameSource(*saved, *item.track))
                    db.appendHistory(session, {saved->id, saved->revision}, item.deck,
                                     item.playedAt);
            return session;
        });
    if (!historyWriting)
        historyError();
}
} // namespace dj::library
