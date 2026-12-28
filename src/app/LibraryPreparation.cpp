#include "app/Library.h"

#include "infrastructure/catalog/Catalog.h"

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
