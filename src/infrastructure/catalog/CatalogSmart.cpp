#include "infrastructure/catalog/Catalog.h"
#include "infrastructure/catalog/CatalogQuery.h"
#include "infrastructure/catalog/CatalogSearch.h"

namespace dj::library
{
namespace
{
auto bounded(const std::optional<int> &value, int first, int last) -> bool
{
    return !value || (*value >= first && *value <= last);
}

void validate(const SmartRule &rule)
{
    if (!bounded(rule.minBpm100, 3000, 30000) || !bounded(rule.maxBpm100, 3000, 30000) ||
        !bounded(rule.key, 0, 23) ||
        (rule.minBpm100 && rule.maxBpm100 && *rule.minBpm100 > *rule.maxBpm100) ||
        rule.genre.size() > 4096 || rule.genre.find('\0') != std::string::npos)
        throw std::runtime_error("Revisa las condiciones de la lista inteligente.");
    if (!rule.minBpm100 && !rule.maxBpm100 && !rule.key && rule.genre.empty() && !rule.favorites &&
        !rule.available)
        throw std::runtime_error("Elige al menos una condición.");
}

void bindOptional(sql::Statement &statement, int param, const std::optional<int> &value)
{
    if (value)
        statement.bind(param, static_cast<Id>(*value));
    else
        statement.bind(param, nullptr);
}

void bindRule(sql::Statement &statement, int first, const SmartRule &rule)
{
    bindOptional(statement, first, rule.minBpm100);
    bindOptional(statement, first + 1, rule.maxBpm100);
    bindOptional(statement, first + 2, rule.key);
    statement.bind(first + 3, rule.genre);
    statement.bind(first + 4, static_cast<Id>(rule.favorites));
    statement.bind(first + 5, static_cast<Id>(rule.available));
}

auto readOptional(sql::Statement &row, int column) -> std::optional<int>
{
    if (row.isNull(column))
        return {};
    return static_cast<int>(row.integer(column));
}

auto nameKey(const std::string &name) -> std::string
{
    if (name.size() > 512 || name.find_first_of("\r\n") != std::string::npos ||
        name.find('\0') != std::string::npos)
        throw std::runtime_error("El nombre de la lista inteligente no es válido.");
    const auto key = search::key(name);
    if (key.empty())
        throw std::runtime_error("Escribe un nombre para la lista inteligente.");
    return key;
}
} // namespace

auto Catalog::saveSmart(Id list, const std::string &name, const SmartRule &rule) -> Id
{
    validate(rule);
    const auto key = nameKey(name);
    sql::Statement update(
        db.get(),
        list == 0
            ? "INSERT INTO "
              "smart_lists(name,name_key,min_bpm,max_bpm,tone,genre,favorites,available) "
              "VALUES(?1,?2,?3,?4,?5,?6,?7,?8)"
            : "UPDATE smart_lists SET name=?1,name_key=?2,min_bpm=?3,max_bpm=?4,tone=?5,genre=?6,"
              "favorites=?7,available=?8 WHERE id=?9");
    update.bind(1, name);
    update.bind(2, key);
    bindRule(update, 3, rule);
    if (list != 0)
        update.bind(9, list);
    update.finish();
    if (sqlite3_changes(db.get()) != 1)
        throw std::runtime_error("La lista inteligente ya no está disponible.");
    return list == 0 ? sqlite3_last_insert_rowid(db.get()) : list;
}

auto Catalog::countSmart(const SmartRule &rule) -> int
{
    validate(rule);
    sql::Statement count(
        db.get(),
        std::string(
            "WITH s(min_bpm,max_bpm,tone,genre,favorites,available) AS (VALUES(?1,?2,?3,?4,?5,?6)) "
            "SELECT count(*) FROM tracks t") +
            kGridJoin + analysisJoin() + " CROSS JOIN s WHERE 1" + catalogQuery::smartCondition());
    bindRule(count, 1, rule);
    return count.step() ? static_cast<int>(count.integer(0)) : 0;
}

auto Catalog::smartLists() -> std::vector<SmartList>
{
    // Share the analysis and grid projection when multiple rules need it.
    // The one-rule path can count directly without storing intermediate rows.
    const auto hint = [this]
    {
        sql::Statement multiple(db.get(), "SELECT 1 FROM smart_lists LIMIT 1 OFFSET 1");
        return multiple.step() ? "MATERIALIZED" : "NOT MATERIALIZED";
    }();
    sql::Statement rows(
        db.get(), std::string("WITH facts AS ") + hint +
                      " (SELECT t.genre,t.favorite,t.status,t.protected_content,a.key_index," +
                      catalogQuery::kBpm + " AS bpm FROM tracks t" + kGridJoin + analysisJoin() +
                      ") SELECT id,name,min_bpm,max_bpm,tone,genre,favorites,available,"
                      "(SELECT count(*) FROM facts t WHERE 1" +
                      catalogQuery::smartCondition("t.bpm", "t.key_index") +
                      ") FROM smart_lists s ORDER BY name_key COLLATE dj_natural,id");
    std::vector<SmartList> lists;
    while (rows.step())
    {
        SmartRule rule{readOptional(rows, 2), readOptional(rows, 3), readOptional(rows, 4),
                       rows.text(5),          rows.integer(6) != 0,  rows.integer(7) != 0};
        validate(rule);
        const auto count = static_cast<int>(rows.integer(8));
        lists.push_back({rows.integer(0), rows.text(1), std::move(rule), count});
    }
    return lists;
}

void Catalog::eraseSmart(Id list)
{
    sql::Statement erase(db.get(), "DELETE FROM smart_lists WHERE id=?1");
    erase.bind(1, list);
    erase.finish();
    if (sqlite3_changes(db.get()) != 1)
        throw std::runtime_error("La lista inteligente ya no está disponible.");
}
} // namespace dj::library
