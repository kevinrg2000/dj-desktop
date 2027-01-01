#include "app/Library.h"

#include "infrastructure/MediaInfo.h"
#include "infrastructure/catalog/Catalog.h"

#include <algorithm>
#include <utility>

namespace dj::library
{
auto Library::submitAction(CatalogAction kind, std::function<Id(Catalog &)> action) -> std::uint64_t
{
    const auto ticket = ++nextAction;
    return ready && worker().submitAction(kind, ticket, std::move(action)) ? ticket : 0;
}

auto Library::receipt(CatalogAction kind) const -> ActionReceipt
{
    return actions[static_cast<std::size_t>(kind)];
}

auto Library::reviewMissing() -> std::uint64_t
{
    if (analyzing || importing)
        return 0;
    missingReview = std::make_shared<std::vector<Track>>();
    missingReviewTicket = submitAction(
        CatalogAction::missingReview,
        [snapshot = missingReview](Catalog &db) -> Id
        {
            *snapshot = db.missingTracks();
            std::erase_if(*snapshot, [](const Track &row)
                          { return inspect(row.path, false).status != Status::missing; });
            return static_cast<Id>(snapshot->size());
        });
    return missingReviewTicket;
}

auto Library::removeMissing(std::uint64_t reviewTicket) -> std::uint64_t
{
    const auto reviewed = receipt(CatalogAction::missingReview);
    if (!reviewTicket || reviewTicket != missingReviewTicket || reviewed.ticket != reviewTicket ||
        !reviewed.saved || reviewed.value <= 0 || analyzing || importing)
        return 0;
    missingReviewTicket = 0;
    return submitAction(CatalogAction::missingRemoval,
                        [snapshot = std::move(missingReview)](Catalog &db) -> Id
                        { return db.removeMissing(*snapshot); });
}

auto Library::countSmart(SmartRule rule) -> std::uint64_t
{
    return submitAction(CatalogAction::smartCount,
                        [rule = std::move(rule)](Catalog &db) { return db.countSmart(rule); });
}

auto Library::saveSmart(Id id, juce::String name, SmartRule rule) -> std::uint64_t
{
    return submitAction(CatalogAction::smartEdit,
                        [id, name = name.toStdString(), rule = std::move(rule)](Catalog &db)
                        { return db.saveSmart(id, name, rule); });
}

auto Library::eraseSmart(Id id) -> std::uint64_t
{
    return submitAction(CatalogAction::smartErase,
                        [id](Catalog &db) -> Id
                        {
                            db.eraseSmart(id);
                            return id;
                        });
}
} // namespace dj::library
