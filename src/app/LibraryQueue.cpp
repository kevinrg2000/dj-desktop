#include "app/Library.h"

#include "app/Text.h"
#include "infrastructure/MediaInfo.h"
#include "infrastructure/catalog/Catalog.h"

#include <array>
#include <stdexcept>
#include <utility>

namespace dj::library
{
auto Library::commitQueue(std::function<int(Catalog &)> change) -> std::uint64_t
{
    if (queueEditing())
        return 0;
    const auto ticket = ++nextQueueTicket;
    if (!ready || !worker().submitQueue(ticket, std::move(change)))
    {
        receiveQueue({.ticket = ticket});
        return 0;
    }
    queueTicket = ticket;
    return ticket;
}

void Library::receiveQueue(const QueueReceipt &receipt)
{
    queueTicket = 0;
    queueReceipt = receipt;
    queueMessage = !receipt.saved ? tr("No se pudo guardar la cola. Vuelve a intentarlo.")
                   : receipt.position > 0
                       ? tr("Añadida a la cola · posición ") + juce::String(receipt.position)
                       : tr("Quitada de la cola.");
    notice = queueMessage;
}

auto Library::enqueue(const Track &track) -> std::uint64_t
{
    return commitQueue(
        [track](Catalog &db)
        {
            const auto current = inspect(track.path, false);
            if (current.status != Status::available || !sameSource(track, current))
                throw std::runtime_error("The source is no longer available.");
            db.enqueue(std::array{TrackRef{track.id, track.revision}});
            return db.sources().upNext.count;
        });
}

auto Library::dropFromQueue(Id item) -> std::uint64_t
{
    return commitQueue(
        [item](Catalog &db)
        {
            db.drop(item);
            return 0;
        });
}
} // namespace dj::library
