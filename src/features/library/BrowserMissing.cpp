#include "features/library/TrackBrowser.h"

#include "app/Text.h"
#include "features/library/BrowserDialog.h"

#include <utility>

namespace dj::ui
{
void TrackBrowser::reviewMissing()
{
    if (source.kind != Origin::issues || missingReview || missingRemoval)
        return;
    cancelLoadConfirmation();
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
        [safe, ticket]
        {
            if (!safe || safe->source.kind != Origin::issues)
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
        if (!review.saved)
            libraryModel.notice = tr("No se pudieron comprobar las ausencias.");
        else if (!review.value)
        {
            if (source.kind == Origin::issues)
                requireNewSelection = true;
            libraryModel.notice = tr("No hay ausencias confirmadas.");
            libraryModel.refresh();
        }
        else if (source.kind == Origin::issues && removeMissing.isVisible())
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
    // A returned file can disappear from Issues one publication after the removal.
    // Keep selection by identity until the user chooses another row or query.
    if (source.kind == Origin::issues)
    {
        cancelLoadConfirmation();
        requireNewSelection = true;
        pendingRow = -1;
    }
    libraryModel.notice = tr("Referencias retiradas: ") + juce::String(removal.value);
    if (removal.value < review.value)
        libraryModel.refresh();
}
} // namespace dj::ui
