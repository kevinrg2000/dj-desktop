#include "infrastructure/catalog/Catalog.h"
#include "infrastructure/catalog/CatalogQuery.h"
#include "infrastructure/catalog/CatalogSearch.h"

#include <algorithm>
#include <stdexcept>

namespace dj::library
{
namespace
{
constexpr int kPageSize = 100;
constexpr int kMaxInitialContinuousRows = 4096;
constexpr auto kTone = "coalesce(a.key_index,-1)";

auto orderBy(const Query &query) -> std::string
{
    if (query.history > 0)
        return " ORDER BY h.played_at,h.id";
    if (query.playlist > 0 && !query.playlistSort)
        return query.descending ? " ORDER BY i.position DESC" : " ORDER BY i.position";
    if (query.sort == Sort::added)
        return query.descending ? " ORDER BY t.added_at ASC,t.id ASC"
                                : " ORDER BY t.added_at DESC,t.id DESC";
    constexpr std::array<std::string_view, 12> kSortKeys{
        "t.title_key COLLATE dj_natural",
        "nullif(t.artist_key,'')",
        "nullif(t.seconds,0)",
        {}, // Added date has reversed default ordering.
        catalogQuery::kBpm,
        "nullif(a.key_index,-1)",
        "a.gain_db",
        "nullif(t.album,'') COLLATE NOCASE",
        "nullif(t.genre,'') COLLATE NOCASE",
        "CASE WHEN lower(substr(t.filename,-5)) = '.flac' THEN 'flac' "
        "WHEN lower(substr(t.filename,-4)) IN ('.wav','.mp3','.m4a') "
        "THEN lower(substr(t.filename,-3)) END",
        "t.folder COLLATE NOCASE",
        "CASE WHEN t.protected_content=1 THEN 6 ELSE t.status END"};
    const auto index = static_cast<std::size_t>(query.sort);
    if (index >= kSortKeys.size())
        throw std::runtime_error("El orden de la biblioteca no es válido.");
    const std::string key(kSortKeys[index]);
    return " ORDER BY " + key + (query.descending ? " DESC" : " ASC") +
           " NULLS LAST,t.title_key COLLATE dj_natural,t.identity,t.id" +
           (query.playlist > 0 ? ",i.position" : "");
}

auto filter(const Query &query, bool matchesText) -> std::string
{
    std::string clause;
    if (query.playlist > 0)
        clause += " JOIN playlist_items i ON i.track=t.id";
    if (query.history > 0)
        clause += " JOIN history_items h ON h.track=t.id";
    if (query.smartList > 0)
        clause += " JOIN smart_lists s ON s.id=?";
    clause += " WHERE 1";
    if (query.smartList > 0)
        clause += catalogQuery::smartCondition();
    if (query.history > 0)
        clause += " AND h.session=?";
    if (query.playlist > 0)
        clause += " AND i.playlist=?";
    if (!query.folder.empty())
        clause += " AND t.folder=?";
    if (!query.genre.empty())
        clause += " AND t.genre=?";
    if (query.favorites)
        clause += " AND t.favorite=1";
    if (query.issues)
        clause += " AND t.status NOT IN (0,1)";
    if (query.available)
        clause += " AND t.status=1";
    if (matchesText)
    {
        // In a loose-file batch, drive the join by indexed path. Unary + prevents
        // SQLite from scanning all matching FTS rowids for every requested path.
        const auto byPath = query.folderPreview && query.folder.empty() && !query.playlist &&
                            !query.history && !query.smartList;
        clause += byPath ? " AND +t.id" : " AND t.id";
        clause += " IN (SELECT rowid FROM track_search WHERE track_search MATCH ?)";
    }
    return clause;
}

auto bindFilter(sql::Statement &statement, const Query &query,
                const std::optional<std::string> &matches, bool bindTone = true, int parameter = 1)
    -> int
{
    if (query.smartList > 0)
        statement.bind(parameter++, query.smartList);
    if (query.history > 0)
        statement.bind(parameter++, query.history);
    if (query.playlist > 0)
        statement.bind(parameter++, query.playlist);
    if (!query.folder.empty())
        statement.bind(parameter++, query.folder);
    if (!query.genre.empty())
        statement.bind(parameter++, query.genre);
    if (matches)
        statement.bind(parameter++, *matches);
    if (bindTone && query.tone)
        statement.bind(parameter++, static_cast<Id>(*query.tone));
    return parameter;
}

auto anchorOffset(sqlite3 *db, const Query &query, const std::string &from,
                  const std::string &order, const std::optional<std::string> &matches) -> int
{
    const auto key = query.history > 0 ? "h.id" : query.playlist > 0 ? "i.id" : "t.id";
    sql::Statement position(db, std::string("SELECT page_start FROM (SELECT ") + key +
                                    " AS anchor_id, (row_number() OVER (" + order + ")-1)/" +
                                    std::to_string(kPageSize) + "*" + std::to_string(kPageSize) +
                                    " AS page_start" + from + ") WHERE anchor_id=?");
    position.bind(bindFilter(position, query, matches), query.anchor);
    return position.step() ? static_cast<int>(position.integer(0)) : std::max(0, query.offset);
}

} // namespace

auto Catalog::previewPage(const Query &query) -> Page
{
    Page selected;
    const auto matches = search::expression(db.get(), query.text);
    if (matches && matches->empty())
        return selected;
    sql::Transaction snapshot(db.get(), false);
    // Keep placeholders below SQLite's variable limit and preserve repeated paths.
    constexpr std::size_t kBatch = 256;
    for (std::size_t first = 0; first < query.previewPaths.size(); first += kBatch)
    {
        const auto count = std::min(kBatch, query.previewPaths.size() - first);
        std::string paths = "WITH wanted(path) AS (VALUES (?)";
        for (std::size_t i = 1; i < count; ++i)
            paths += ",(?)";
        sql::Statement select(db.get(),
                              paths + ") SELECT " + kTrackColumns +
                                  ",g.bpm100,g.first_frame FROM wanted w CROSS JOIN tracks t" +
                                  kGridJoin + analysisJoin() + filter(query, matches.has_value()) +
                                  " AND t.path=w.path");
        for (std::size_t i = 0; i < count; ++i)
            select.bind(static_cast<int>(i + 1), query.previewPaths[first + i]);
        bindFilter(select, query, matches, false, static_cast<int>(count + 1));
        while (select.step())
        {
            auto row = readTrack(select);
            readGrid(select, row, kTrackColumnCount);
            const auto key = row.analysis ? row.analysis->key : -1;
            if (query.countTones)
                selected.tones.add(key);
            if (!query.tone || *query.tone == key)
                selected.rows.push_back(std::move(row));
        }
    }
    snapshot.commit();
    std::ranges::sort(selected.rows, {}, &Track::path);
    selected.total = static_cast<int>(selected.rows.size());
    return selected;
}

auto Catalog::page(const Query &query) -> Page
{
    if (query.tone && *query.tone != -1 && !validKey(*query.tone))
        throw std::invalid_argument("La tonalidad seleccionada no es válida.");
    if (query.folderPreview && query.folder.empty() && query.playlist == 0 &&
        query.smartList == 0 && query.history == 0)
        return previewPage(query);
    const bool continuous = query.continuous && !query.folderPreview;
    auto matches = search::expression(db.get(), query.text);
    Page result;
    result.offset = continuous ? 0 : std::max(0, query.offset);
    if (matches && matches->empty())
        return result;
    sql::Transaction snapshot(db.get(), false);
    const auto constraints = filter(query, matches.has_value());
    auto from = std::string(" FROM tracks t") + kGridJoin + analysisJoin() + constraints;
    if (query.countTones)
    {
        sql::Statement counts(db.get(),
                              std::string("SELECT ") + kTone + ",count(*)" + from + " GROUP BY 1");
        bindFilter(counts, query, matches, false);
        while (counts.step())
        {
            const auto tone = static_cast<int>(counts.integer(0));
            const auto count = static_cast<int>(counts.integer(1));
            result.tones.add(tone, count);
            if (!query.tone || *query.tone == tone)
                result.total += count;
        }
    }
    if (query.tone)
        from += std::string(" AND ") + kTone + "=?";
    if (!query.countTones)
    {
        const auto countFrom =
            query.smartList > 0 || query.tone ? from : " FROM tracks t" + constraints;
        sql::Statement count(db.get(), "SELECT count(*)" + countFrom);
        bindFilter(count, query, matches);
        if (count.step())
            result.total = static_cast<int>(count.integer(0));
    }
    const auto item = query.history > 0 ? ",h.id" : query.playlist > 0 ? ",i.id" : ",0";
    const auto occurrence = query.history > 0 ? ",h.played_at,h.deck" : "";
    const bool preview = query.folderPreview && !query.folder.empty() && query.playlist == 0 &&
                         query.smartList == 0 && query.history == 0;
    const auto order = preview ? " ORDER BY t.path" : orderBy(query);
    if (query.anchor > 0 && !preview && !continuous)
        result.offset =
            result.total <= kPageSize ? 0 : anchorOffset(db.get(), query, from, order, matches);
    sql::Statement select(db.get(), std::string("SELECT ") + kTrackColumns + item +
                                        ",g.bpm100,g.first_frame" + occurrence + from + order +
                                        (continuous ? "" : " LIMIT ? OFFSET ?"));
    const auto parameter = bindFilter(select, query, matches);
    if (continuous)
        result.rows.reserve(
            static_cast<std::size_t>(std::clamp(result.total, 0, kMaxInitialContinuousRows)));
    else
    {
        select.bind(parameter, static_cast<Id>(preview ? 4096 : kPageSize));
        select.bind(parameter + 1, static_cast<Id>(result.offset));
    }
    std::optional<sql::Statement> offline;
    while (select.step())
    {
        auto track = readTrack(select);
        if (track.status == Status::missing && !result.offlineDetails.contains(track.id))
        {
            if (!offline)
                offline.emplace(db.get(),
                                std::string("SELECT ") + kTrackColumns +
                                    " FROM tracks t JOIN track_analysis a ON t.id=a.track AND "
                                    "a.revision=t.revision "
                                    "AND a.rate=t.rate WHERE t.id=? AND a.version BETWEEN 1 AND " +
                                    std::to_string(kAnalysisVersion));
            offline->bind(1, track.id);
            if (offline->step())
                if (auto saved = readAnalysis(*offline))
                    result.offlineDetails.emplace(track.id, std::move(*saved));
            offline->reset();
        }
        track.item = select.integer(kTrackColumnCount);
        readGrid(select, track, kTrackColumnCount + 1);
        if (query.history > 0)
        {
            track.playedAt = select.integer(kTrackColumnCount + 3);
            track.playedDeck = static_cast<int>(select.integer(kTrackColumnCount + 4));
        }
        result.rows.push_back(std::move(track));
    }
    snapshot.commit();
    return result;
}
} // namespace dj::library
