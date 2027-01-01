#include "infrastructure/catalog/Catalog.h"
#include "infrastructure/MediaInfo.h"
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

auto Catalog::sources() -> Sources
{
    sql::Transaction snapshot(db.get(), false);
    Sources result;
    sql::Statement totals(db.get(), "SELECT count(*),sum(status NOT IN (0,1)),sum(favorite),"
                                    "sum(status=? AND protected_content=0) FROM tracks");
    totals.bind(1, static_cast<Id>(Status::missing));
    if (totals.step())
    {
        result.total = static_cast<int>(totals.integer(0));
        result.issues = static_cast<int>(totals.integer(1));
        result.favorites = static_cast<int>(totals.integer(2));
        result.missing = static_cast<int>(totals.integer(3));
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

auto Catalog::missingTracks() -> std::vector<Track>
{
    sql::Statement select(db.get(), "SELECT id,revision,path,identity,size,modified FROM tracks "
                                    "WHERE status=? AND protected_content=0 ORDER BY id");
    select.bind(1, static_cast<Id>(Status::missing));
    std::vector<Track> tracks;
    while (select.step())
    {
        Track track;
        track.id = select.integer(0);
        track.revision = select.integer(1);
        track.path = select.text(2);
        track.identity = select.text(3);
        track.size = select.integer(4);
        track.modified = select.integer(5);
        track.status = Status::missing;
        tracks.push_back(std::move(track));
    }
    return tracks;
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

auto Catalog::removeMissing(const std::vector<Track> &confirmed) -> int
{
    if (confirmed.empty())
        return 0;
    sql::Transaction write(db.get());
    sql::Statement removeTrack(db.get(), "DELETE FROM tracks WHERE id=? AND revision=? AND "
                                         "path=? AND identity=? AND size=? AND modified=? AND "
                                         "status=? AND protected_content=0");
    sql::Statement removeIndex(db.get(), "DELETE FROM track_search WHERE rowid=?");
    int removed{};
    for (const auto &track : confirmed)
    {
        if (inspect(track.path, false).status != Status::missing)
            continue;
        removeTrack.bind(1, track.id);
        removeTrack.bind(2, track.revision);
        removeTrack.bind(3, track.path);
        removeTrack.bind(4, track.identity);
        removeTrack.bind(5, track.size);
        removeTrack.bind(6, track.modified);
        removeTrack.bind(7, static_cast<Id>(Status::missing));
        removeTrack.finish();
        const auto matched = sqlite3_changes(db.get()) == 1;
        removeTrack.reset();
        if (!matched)
            continue;
        removeIndex.bind(1, track.id);
        removeIndex.finish();
        removeIndex.reset();
        ++removed;
    }
    write.commit();
    return removed;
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
