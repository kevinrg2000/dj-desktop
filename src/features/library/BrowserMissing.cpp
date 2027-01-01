#include "features/library/TrackBrowser.h"

#include "app/Text.h"
#include "features/library/BrowserDialog.h"

#include <utility>

namespace dj::ui
{
void TrackBrowser::reviewMissing()
{
    if (selectionPending() || !removeMissing.isVisible() || !removeMissing.isEnabled() ||
        missingReview || missingRemoval || libraryModel.importing || analysisBusy() ||
        libraryModel.sources.missing <= 0)
        return;
    cancelLoadConfirmation();
    missingEpoch = selectionEpoch;
    missingReview = libraryModel.reviewMissing();
    libraryModel.notice =
        missingReview ? tr("Comprobando ausencias…") : tr("Biblioteca ocupada. Intenta de nuevo.");
    updateFooter();
}

void TrackBrowser::confirmMissing(std::uint64_t ticket, library::Id count)
{
    const auto body =
        tr("Referencias ausentes en toda la biblioteca: ") + juce::String(count) +
        tr(". Se quitarán con sus análisis y entradas en listas, cola, historial y sesión "
           "guardada. Los archivos y decks se conservan. Si falta un disco, cancela y conéctalo.");
    const SafePointer<TrackBrowser> safe{this};
    browserDialog::confirm(
        *this, tr("Borrar ausentes"), body, tr("Borrar ausentes"),
        [safe, ticket, epoch = missingEpoch, origin = source, row = table.selectionKey()]
        {
            if (!safe || epoch != safe->selectionEpoch || safe->source != origin ||
                safe->table.selectionKey() != row || safe->selectionPending() ||
                !safe->removeMissing.isVisible() || !safe->removeMissing.isEnabled() ||
                safe->libraryModel.importing || safe->analysisBusy())
                return;
            safe->cancelLoadConfirmation();
            safe->missingRemoval = safe->libraryModel.removeMissing(ticket);
            safe->libraryModel.notice =
                safe->missingRemoval ? tr("Retirando referencias…")
                                     : tr("No se pudo iniciar. Vuelve a comprobar las ausencias.");
            safe->updateFooter();
        });
}

void TrackBrowser::updateMissing()
{
    if (!missingRemoval && !missingReview)
        return;
    const auto review = libraryModel.receipt(library::CatalogAction::missingReview);
    const auto removal = libraryModel.receipt(library::CatalogAction::missingRemoval);
    if (!libraryModel.ready)
    {
        missingReview = missingRemoval = 0;
        return;
    }
    if (missingReview && review.ticket == missingReview)
    {
        const auto ticket = std::exchange(missingReview, 0);
        libraryModel.notice.clear();
        if (missingEpoch != selectionEpoch || selectionPending())
            return;
        if (!review.saved)
            libraryModel.notice = tr("No se pudieron comprobar las ausencias.");
        else if (!review.value)
        {
            if (source.kind != Origin::temporary)
                requireNewSelection = true;
            libraryModel.notice = tr("No hay ausencias confirmadas.");
            libraryModel.refresh();
        }
        else if (removeMissing.isVisible() && !libraryModel.importing && !analysisBusy())
            confirmMissing(ticket, review.value);
    }
    if (!missingRemoval || removal.ticket != missingRemoval)
        return;
    missingRemoval = 0;
    if (!removal.saved)
    {
        libraryModel.notice = tr("No se pudieron retirar las referencias. Intenta de nuevo.");
        return;
    }
    // A queued row index can refer to a different track after the catalogue shrinks.
    // Keep only selections that survive by identity, including subsequent refreshes.
    if (source.kind != Origin::temporary)
    {
        ++selectionEpoch;
        cancelLoadConfirmation();
        requireNewSelection = true;
        pendingRow = -1;
    }
    libraryModel.notice = tr("Referencias retiradas: ") + juce::String(removal.value);
    if (removal.value < review.value)
        libraryModel.refresh();
}
} // namespace dj::ui
