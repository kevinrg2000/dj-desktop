#include "infrastructure/catalog/Catalog.h"
#include "infrastructure/catalog/CatalogQuery.h"
#include "infrastructure/catalog/CatalogSearch.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace dj::library
{
namespace
{
constexpr int kPageSize = 100;
constexpr int kMaxAdd = 4096;
constexpr std::size_t kPathBytes = 16384;
constexpr std::size_t kFieldBytes = 4096;

auto utf8Path(const std::filesystem::path &path) -> std::string
{
    const auto bytes = path.u8string();
    return {bytes.begin(), bytes.end()};
}

auto pathParts(const Track &track) -> std::pair<std::string, std::string>
{
    const auto &path = track.path;
    if (path.empty() || path.size() > kPathBytes || path.find('\0') != std::string::npos ||
        track.identity.size() > kFieldBytes)
        throw std::runtime_error("La referencia de la pista no es válida.");
    const std::filesystem::path native(std::u8string(path.begin(), path.end()));
    if (!native.is_absolute() || native.filename().empty())
        throw std::runtime_error("Selecciona un archivo local.");
    return {utf8Path(native.filename()), utf8Path(native.parent_path())};
}

void bindTrack(sql::Statement &statement, const Track &track)
{
    const auto [filename, folder] = pathParts(track);
    const bool protectedContent = track.status == Status::protectedContent;
    const auto number = static_cast<Id>(protectedContent ? Status::incompatible : track.status);
    if (track.size < 0 || !std::isfinite(track.seconds) || track.seconds < 0 ||
        !std::isfinite(track.rate) || track.rate < 0 || number < 0 || number > 5)
        throw std::runtime_error("La información de la pista no es válida.");
    const std::array<std::string_view, 4> fields{track.title, track.artist, track.album,
                                                 track.genre};
    for (auto field : fields)
        if (field.size() > kFieldBytes || field.find('\0') != std::string_view::npos)
            throw std::runtime_error("La información de la pista excede el límite.");
    statement.bind(1, track.path);
    statement.bind(2, track.identity);
    statement.bind(3, filename);
    statement.bind(4, folder);
    statement.bind(5, track.size);
    statement.bind(6, track.modified);
    statement.bind(7, number);
    statement.bind(8, track.title);
    statement.bind(9, track.artist);
    statement.bind(10, track.album);
    statement.bind(11, track.genre);
    statement.bind(12, track.seconds);
    statement.bind(13, track.rate);
    statement.bind(14, search::key(track.title.empty() ? filename : track.title));
    statement.bind(15, search::key(track.artist));
    statement.bind(16, static_cast<Id>(protectedContent));
}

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
        "CASE WHEN lower(substr(t.filename,-4)) IN ('.wav','.mp3','.m4a') "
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
        clause += " AND t.id IN (SELECT rowid FROM track_search WHERE track_search MATCH ?)";
    return clause;
}

auto bindFilter(sql::Statement &statement, const Query &query,
                const std::optional<std::string> &matches) -> int
{
    int parameter = 1;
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

void recheckReference(sql::Statement &recheck, const Track &track)
{
    recheck.bind(1, track.path);
    recheck.bind(2, track.identity);
    recheck.bind(3, track.size);
    recheck.bind(4, track.modified);
    recheck.bind(5, track.rate);
    const bool protectedContent = track.status == Status::protectedContent;
    recheck.bind(6, static_cast<Id>(protectedContent ? Status::incompatible : track.status));
    recheck.bind(7, static_cast<Id>(Status::changed));
    recheck.bind(8, static_cast<Id>(protectedContent));
    recheck.finish();
    recheck.reset();
}

void ensureChanged(sqlite3 *db)
{
    if (sqlite3_changes(db) != 1)
        throw std::runtime_error("La pista cambió. Vuelve a seleccionarla.");
}
} // namespace

Catalog::Catalog(const std::filesystem::path &path) : db(sql::open(path))
{
    sql::migrate(db.get(), path);
    search::registerNaturalOrder(db.get());
}

auto Catalog::readTrack(sql::Statement &row) -> Track
{
    Track track;
    track.id = row.integer(0);
    track.revision = row.integer(1);
    track.path = row.text(2);
    track.identity = row.text(3);
    track.title = row.text(4);
    track.artist = row.text(5);
    track.album = row.text(6);
    track.genre = row.text(7);
    track.size = row.integer(8);
    track.modified = row.integer(9);
    track.seconds = row.real(10);
    track.rate = row.real(11);
    track.status = static_cast<Status>(row.integer(12));
    track.favorite = row.integer(13) != 0;
    track.analysis = readAnalysis(row);
    if (track.analysis)
    {
        track.analysisVersion = static_cast<int>(row.integer(kAnalysisVersionColumn));
        track.damagedGrid = !row.isNull(kBeatFramesColumn) && track.analysis->beatFrames.empty();
    }
    return track;
}

auto Catalog::page(const Query &query) -> Page
{
    if (query.folderPreview && query.folder.empty() && query.smartList == 0 && query.history == 0)
    {
        Page selected;
        sql::Transaction snapshot(db.get(), false);
        for (const auto &path : query.previewPaths)
            if (auto row = find(path))
                selected.rows.push_back(std::move(*row));
        snapshot.commit();
        std::ranges::sort(selected.rows, {}, &Track::path);
        selected.total = static_cast<int>(selected.rows.size());
        return selected;
    }
    auto matches = search::expression(db.get(), query.text);
    Page result;
    result.offset = std::max(0, query.offset);
    if (matches && matches->empty())
        return result;
    sql::Transaction snapshot(db.get(), false);
    const auto constraints = filter(query, matches.has_value());
    const auto from = std::string(" FROM tracks t") + kGridJoin + analysisJoin() + constraints;
    const auto countFrom = query.smartList > 0 ? from : " FROM tracks t" + constraints;
    sql::Statement count(db.get(), "SELECT count(*)" + countFrom);
    bindFilter(count, query, matches);
    if (count.step())
        result.total = static_cast<int>(count.integer(0));
    const auto item = query.history > 0 ? ",h.id" : query.playlist > 0 ? ",i.id" : ",0";
    const auto occurrence = query.history > 0 ? ",h.played_at,h.deck" : "";
    const bool preview = query.folderPreview && !query.folder.empty() && query.playlist == 0 &&
                         query.smartList == 0 && query.history == 0;
    const auto order = preview ? " ORDER BY t.path" : orderBy(query);
    if (query.anchor > 0 && result.total > kPageSize && !preview)
        result.offset = anchorOffset(db.get(), query, from, order, matches);
    sql::Statement select(db.get(), std::string("SELECT ") + kTrackColumns + item +
                                        ",g.bpm100,g.first_frame" + occurrence + from + order +
                                        " LIMIT ? OFFSET ?");
    const auto parameter = bindFilter(select, query, matches);
    select.bind(parameter, static_cast<Id>(preview ? 4096 : kPageSize));
    select.bind(parameter + 1, static_cast<Id>(result.offset));
    while (select.step())
    {
        auto track = readTrack(select);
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

auto Catalog::sources() -> Sources
{
    sql::Transaction snapshot(db.get(), false);
    Sources result;
    sql::Statement totals(db.get(),
                          "SELECT count(*),sum(status NOT IN (0,1)),sum(favorite) FROM tracks");
    if (totals.step())
    {
        result.total = static_cast<int>(totals.integer(0));
        result.issues = static_cast<int>(totals.integer(1));
        result.favorites = static_cast<int>(totals.integer(2));
    }
    sql::Statement select(db.get(), "SELECT DISTINCT folder FROM tracks ORDER BY folder");
    while (select.step())
        result.folders.push_back(select.text(0));
    sql::Statement genres(
        db.get(),
        "SELECT DISTINCT genre FROM tracks WHERE genre<>'' ORDER BY genre COLLATE NOCASE, genre");
    while (genres.step())
        result.genres.push_back(genres.text(0));
    result.lists = playlists();
    result.upNext = upNext();
    result.saved = memory();
    result.smartLists = smartLists();
    result.history = historySessions();
    snapshot.commit();
    return result;
}

auto Catalog::batch(Id after, int limit, bool forAnalysis) -> std::vector<Track>
{
    sql::Statement select(
        db.get(), std::string("SELECT ") + kTrackColumns +
                      ",g.bpm100,g.first_frame FROM tracks t LEFT JOIN beat_grid g "
                      "ON g.track=t.id AND g.revision=t.revision AND g.rate=t.rate" +
                      analysisJoin() + " WHERE t.id>?" +
                      (forAnalysis ? " AND t.protected_content=0" : "") + " ORDER BY t.id LIMIT ?");
    select.bind(1, after);
    select.bind(2, static_cast<Id>(std::clamp(limit, 0, kPageSize)));
    std::vector<Track> result;
    while (select.step())
    {
        auto track = readTrack(select);
        readGrid(select, track, kTrackColumnCount);
        result.push_back(std::move(track));
    }
    return result;
}

void Catalog::index(Id id, const Track &track)
{
    sql::Statement insert(db.get(), "INSERT INTO track_search(rowid,name,title,artist,album,genre) "
                                    "VALUES (?,?,?,?,?,?)");
    insert.bind(1, id);
    insert.bind(2, search::key(pathParts(track).first));
    insert.bind(3, search::key(track.title));
    insert.bind(4, search::key(track.artist));
    insert.bind(5, search::key(track.album));
    insert.bind(6, search::key(track.genre));
    insert.finish();
}

auto Catalog::add(const std::vector<Track> &tracks, const std::function<bool()> &cancelled) -> int
{
    if (tracks.size() > kMaxAdd)
        throw std::runtime_error("La importación excede el límite del lote.");
    sql::Transaction write(db.get());
    sql::Statement insert(db.get(), R"SQL(
        INSERT INTO tracks(path,identity,filename,folder,size,modified,status,title,artist,album,
                           genre,seconds,rate,title_key,artist_key,protected_content)
        VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?) ON CONFLICT DO NOTHING RETURNING id
    )SQL");
    sql::Statement recover(db.get(), R"SQL(
        UPDATE tracks SET status=?7,title=?8,artist=?9,album=?10,genre=?11,seconds=?12,
            rate=?13,title_key=?14,artist_key=?15,protected_content=?16
        WHERE path=?1 AND identity=?2 AND identity<>'' AND size=?5 AND modified=?6
          AND protected_content=0 AND rate=0 AND ?13>0 AND ?7=1
        RETURNING id
    )SQL");
    sql::Statement recheck(db.get(), R"SQL(
        UPDATE tracks SET
            status=CASE WHEN identity<>'' AND identity=?2 AND size=?3 AND modified=?4
                             AND (rate=?5 OR ?8=1) THEN ?6 WHEN ?2<>'' THEN ?7 ELSE ?6 END,
            protected_content=CASE WHEN identity<>'' AND identity=?2 AND size=?3 AND modified=?4
                                   THEN ?8 ELSE 0 END WHERE path=?1
    )SQL");
    int added{};
    for (const auto &track : tracks)
    {
        if (cancelled && cancelled())
            return -1;
        bindTrack(insert, track);
        if (insert.step())
        {
            const auto id = insert.integer(0);
            insert.finish();
            index(id, track);
            ++added;
        }
        else
        {
            bindTrack(recover, track);
            const bool recovered = recover.step();
            const auto recoveredId = recovered ? recover.integer(0) : Id{};
            if (recovered)
                recover.finish();
            recover.reset();
            if (recovered)
            {
                sql::Statement removeIndex(db.get(), "DELETE FROM track_search WHERE rowid=?");
                removeIndex.bind(1, recoveredId);
                removeIndex.finish();
                index(recoveredId, track);
            }
            else
                recheckReference(recheck, track);
        }
        insert.reset();
    }
    if (cancelled && cancelled())
        return -1;
    write.commit();
    return added;
}

void Catalog::status(Id id, Id revision, Status status)
{
    sql::Statement update(
        db.get(), "UPDATE tracks SET status=?,protected_content=? WHERE id=? AND revision=?");
    const bool protectedContent = status == Status::protectedContent;
    update.bind(1, static_cast<Id>(protectedContent ? Status::incompatible : status));
    update.bind(2, static_cast<Id>(protectedContent));
    update.bind(3, id);
    update.bind(4, revision);
    update.finish();
}

void Catalog::relink(Id id, Id revision, const Track &replacement)
{
    sql::Transaction write(db.get());
    sql::Statement collision(db.get(), "SELECT 1 FROM tracks WHERE id<>?1 AND "
                                       "(path=?2 OR (identity<>'' AND identity=?3)) LIMIT 1");
    collision.bind(1, id);
    collision.bind(2, replacement.path);
    collision.bind(3, replacement.identity);
    if (collision.step())
        throw std::runtime_error("La ubicación ya pertenece a otra pista.");
    sql::Statement update(db.get(), R"SQL(
        UPDATE tracks SET path=?1,identity=?2,filename=?3,folder=?4,size=?5,modified=?6,
            status=?7,title=?8,artist=?9,album=?10,genre=?11,seconds=?12,rate=?13,
            title_key=?14,artist_key=?15,protected_content=?16,
            revision=revision+CASE WHEN identity<>'' AND identity=?2 AND size=?5 AND modified=?6
                                   THEN 0 ELSE 1 END
        WHERE id=?17 AND revision=?18
    )SQL");
    bindTrack(update, replacement);
    update.bind(17, id);
    update.bind(18, revision);
    update.finish();
    ensureChanged(db.get());
    discardObsoleteGrid(id);
    discardObsoleteAnalysis(id);
    sql::Statement removeIndex(db.get(), "DELETE FROM track_search WHERE rowid=?");
    removeIndex.bind(1, id);
    removeIndex.finish();
    index(id, replacement);
    write.commit();
}

void Catalog::favorite(Id id, bool selected)
{
    sql::Statement update(db.get(), "UPDATE tracks SET favorite=? WHERE id=?");
    update.bind(1, static_cast<Id>(selected));
    update.bind(2, id);
    update.finish();
    ensureChanged(db.get());
}

void Catalog::remove(Id id)
{
    sql::Transaction write(db.get());
    sql::Statement removeIndex(db.get(), "DELETE FROM track_search WHERE rowid=?");
    removeIndex.bind(1, id);
    removeIndex.finish();
    sql::Statement removeTrack(db.get(), "DELETE FROM tracks WHERE id=?");
    removeTrack.bind(1, id);
    removeTrack.finish();
    ensureChanged(db.get());
    write.commit();
}

void Catalog::clear()
{
    sql::Transaction write(db.get());
    sql::execute(db.get(), "DELETE FROM track_search; DELETE FROM playlists WHERE name_key<>''; "
                           "DELETE FROM tracks; DELETE FROM history_sessions; "
                           "DELETE FROM smart_lists;");
    write.commit();
}
} // namespace dj::library
