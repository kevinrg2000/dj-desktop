#include "features/library/TrackBrowser.h"

#include "app/Text.h"
#include "features/library/BrowserDialog.h"

#include <algorithm>
#include <utility>

namespace dj::ui
{
namespace
{
auto sessionTime(library::Id started) -> juce::String
{
    const juce::Time time(started);
    const auto now = juce::Time::getCurrentTime();
    const auto day = time.getYear() == now.getYear() && time.getDayOfYear() == now.getDayOfYear()
                         ? tr("Hoy, ")
                         : time.formatted("%d/%m/%Y, ");
    return day + time.formatted("%H:%M");
}
} // namespace

auto TrackBrowser::historyTitle(bool includeLabel) const -> juce::String
{
    const auto &sessions = libraryModel.sources.history;
    const auto found = std::ranges::find(sessions, historySelection, &library::HistorySession::id);
    if (found == sessions.end())
        return tr("Historial");
    const auto when = sessionTime(found->startedAt);
    return includeLabel ? tr("Historial · ") + when : when;
}

void TrackBrowser::chooseHistory(library::Id id)
{
    historySelection = id;
    if (source.kind != Origin::history)
        return;
    query.history = id;
    restoreToneRow = 0;
    toneReturn.reset();
    drag.token.clear();
    table.show({}, false);
    searchPage();
}

void TrackBrowser::updatePreparation()
{
    const auto &sessions = libraryModel.sources.history;
    const auto active = libraryModel.activeHistory();
    if (active && active != seenHistorySession)
        chooseHistory(active);
    seenHistorySession = active;
    if (std::ranges::find(sessions, historySelection, &library::HistorySession::id) ==
        sessions.end())
    {
        const auto latest = sessions.empty() ? library::Id{} : sessions.front().id;
        if (latest != historySelection)
            chooseHistory(latest);
    }

    if (historyErase)
    {
        const auto erased = libraryModel.receipt(library::CatalogAction::historyErase);
        if (!libraryModel.ready || erased.ticket == historyErase)
        {
            historyErase = 0;
            libraryModel.notice = erased.saved ? tr("Historial borrado.")
                                               : tr("No se pudo borrar el historial. Reintenta.");
        }
    }
    if (!smartErase)
        return;
    const auto erased = libraryModel.receipt(library::CatalogAction::smartErase);
    if (libraryModel.ready && erased.ticket != smartErase)
        return;
    smartErase = 0;
    if (!erased.saved)
        libraryModel.notice = tr("No se pudo borrar la lista. Reintenta.");
    else if (source.kind == Origin::smart && source.id == erased.value)
    {
        source = {};
        query.smartList = 0;
        libraryModel.notice = tr("Lista borrada. La biblioteca se conserva.");
        table.show({}, false);
        searchPage();
    }
}

void TrackBrowser::toggleHistory()
{
    if (libraryModel.activeHistory())
        libraryModel.stopHistory();
    else if (!libraryModel.startingHistory())
        libraryModel.startHistory();
    updateFooter();
}

void TrackBrowser::historyMenu()
{
    const auto &sessions = libraryModel.sources.history;
    juce::PopupMenu menu;
    std::vector<library::Id> ids;
    for (const auto &session : sessions)
    {
        ids.push_back(session.id);
        menu.addItem(static_cast<int>(ids.size()),
                     sessionTime(session.startedAt) + " · " + juce::String(session.count), true,
                     session.id == historySelection);
    }
    menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(historySelect),
                       [safe = SafePointer<TrackBrowser>{this}, ids = std::move(ids)](int choice)
                       {
                           if (!safe || safe->source.kind != Origin::history ||
                               !juce::isPositiveAndBelow(choice - 1, static_cast<int>(ids.size())))
                               return;
                           const auto id = ids[static_cast<std::size_t>(choice - 1)];
                           if (std::ranges::find(safe->libraryModel.sources.history, id,
                                                 &library::HistorySession::id) !=
                               safe->libraryModel.sources.history.end())
                               safe->chooseHistory(id);
                       });
}

void TrackBrowser::confirmHistoryRemoval()
{
    const auto &sessions = libraryModel.sources.history;
    const auto found = std::ranges::find(sessions, historySelection, &library::HistorySession::id);
    if (source.kind != Origin::history || found == sessions.end() || historyErase)
        return;
    const auto id = found->id;
    browserDialog::confirm(
        *this, tr("Borrar este historial"),
        sessionTime(found->startedAt) + " · " + juce::String(found->count) + tr(" entradas"),
        tr("Borrar historial"),
        [safe = SafePointer<TrackBrowser>{this}, id]
        {
            if (!safe || safe->source.kind != Origin::history || safe->historySelection != id)
                return;
            safe->historyErase = safe->libraryModel.eraseHistory(id);
            if (!safe->historyErase)
                safe->libraryModel.notice = tr("No se pudo borrar el historial. Reintenta.");
        });
}
} // namespace dj::ui
