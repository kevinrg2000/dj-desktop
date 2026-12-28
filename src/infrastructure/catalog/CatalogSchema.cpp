#include "infrastructure/catalog/CatalogSearch.h"
#include "infrastructure/catalog/Sqlite.h"

#include <array>
#include <stdexcept>

#ifndef _WIN32
#include <cerrno>
#include <sys/stat.h>
#endif

namespace dj::library::sql
{
namespace
{
constexpr std::int64_t kApplicationId = 0x444a4442;
constexpr std::array kMigrations{
    R"SQL(
        PRAGMA application_id=1145717826;
        CREATE TABLE tracks(
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            path TEXT NOT NULL UNIQUE,
            identity TEXT NOT NULL,
            filename TEXT NOT NULL,
            folder TEXT NOT NULL,
            size INTEGER NOT NULL CHECK(size>=0),
            modified INTEGER NOT NULL,
            revision INTEGER NOT NULL DEFAULT 1 CHECK(revision>0),
            status INTEGER NOT NULL CHECK(status BETWEEN 0 AND 5),
            added_at INTEGER NOT NULL DEFAULT (unixepoch())
        ) STRICT;
        CREATE UNIQUE INDEX tracks_identity ON tracks(identity) WHERE identity<>'';
        CREATE INDEX tracks_folder ON tracks(folder);
        PRAGMA user_version=1;
    )SQL",
    R"SQL(
        ALTER TABLE tracks ADD COLUMN title TEXT NOT NULL DEFAULT '';
        ALTER TABLE tracks ADD COLUMN artist TEXT NOT NULL DEFAULT '';
        ALTER TABLE tracks ADD COLUMN album TEXT NOT NULL DEFAULT '';
        ALTER TABLE tracks ADD COLUMN genre TEXT NOT NULL DEFAULT '';
        ALTER TABLE tracks ADD COLUMN seconds REAL NOT NULL DEFAULT 0 CHECK(seconds>=0);
        ALTER TABLE tracks ADD COLUMN rate REAL NOT NULL DEFAULT 0 CHECK(rate>=0);
        ALTER TABLE tracks ADD COLUMN favorite INTEGER NOT NULL DEFAULT 0 CHECK(favorite IN (0,1));
        ALTER TABLE tracks ADD COLUMN title_key TEXT NOT NULL DEFAULT '';
        ALTER TABLE tracks ADD COLUMN artist_key TEXT NOT NULL DEFAULT '';
        CREATE VIRTUAL TABLE track_search USING fts5(name, title, artist, album, genre,
            tokenize='unicode61 remove_diacritics 2', prefix='2 3');
        INSERT INTO track_search(track_search,rank) VALUES('secure-delete',1);
        PRAGMA user_version=2;
    )SQL",
    R"SQL(
        CREATE TABLE playlists(
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            name TEXT NOT NULL,
            name_key TEXT NOT NULL UNIQUE
        ) STRICT;
        CREATE TABLE playlist_items(
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            playlist INTEGER NOT NULL REFERENCES playlists(id) ON DELETE CASCADE,
            track INTEGER NOT NULL REFERENCES tracks(id) ON DELETE CASCADE,
            position INTEGER NOT NULL CHECK(position>=0),
            UNIQUE(playlist,position)
        ) STRICT;
        CREATE INDEX items_track ON playlist_items(track);
        PRAGMA user_version=3;
    )SQL",
    R"SQL(
        CREATE TABLE saved_decks(
            deck INTEGER PRIMARY KEY CHECK(deck IN (0,1)),
            track INTEGER NOT NULL REFERENCES tracks(id) ON DELETE CASCADE,
            revision INTEGER NOT NULL CHECK(revision>0),
            frame INTEGER NOT NULL CHECK(frame>=0),
            rate REAL NOT NULL CHECK(rate>0)
        ) STRICT;
        CREATE INDEX saved_track ON saved_decks(track);
        PRAGMA user_version=4;
    )SQL",
    R"SQL(
        CREATE TABLE beat_grid(
            track INTEGER PRIMARY KEY REFERENCES tracks(id) ON DELETE CASCADE,
            revision INTEGER NOT NULL CHECK(revision>0),
            rate REAL NOT NULL CHECK(rate>0),
            bpm100 INTEGER NOT NULL CHECK(bpm100 BETWEEN 3000 AND 30000),
            first_frame INTEGER CHECK(first_frame>=0)
        ) STRICT;
        PRAGMA user_version=5;
    )SQL",
    R"SQL(
        CREATE TABLE track_analysis(
            track INTEGER PRIMARY KEY REFERENCES tracks(id) ON DELETE CASCADE,
            revision INTEGER NOT NULL CHECK(revision>0),
            version INTEGER NOT NULL CHECK(version>0),
            rate INTEGER NOT NULL CHECK(rate IN (44100,48000)),
            frames INTEGER NOT NULL CHECK(frames BETWEEN 1 AND 24000000),
            bpm100 INTEGER NOT NULL CHECK(bpm100=0 OR bpm100 BETWEEN 6000 AND 20000),
            pulse INTEGER CHECK(pulse IS NULL OR (pulse>=0 AND pulse<frames AND bpm100>0)),
            first_frame INTEGER CHECK(first_frame IS NULL OR
                                      (first_frame>=0 AND first_frame<frames AND bpm100>0)),
            key_index INTEGER NOT NULL CHECK(key_index BETWEEN -1 AND 23),
            gain_db REAL NOT NULL CHECK(gain_db BETWEEN -120 AND 6),
            peak REAL NOT NULL CHECK(peak>=0),
            rms REAL NOT NULL CHECK(rms>=0)
        ) STRICT;
        PRAGMA user_version=6;
    )SQL",
    R"SQL(
        ALTER TABLE track_analysis ADD COLUMN eq_low REAL CHECK(eq_low BETWEEN -2 AND 0);
        ALTER TABLE track_analysis ADD COLUMN eq_mid REAL CHECK(eq_mid BETWEEN -2 AND 0);
        ALTER TABLE track_analysis ADD COLUMN eq_high REAL CHECK(
            (eq_low IS NULL AND eq_mid IS NULL AND eq_high IS NULL) OR
            (eq_low IS NOT NULL AND eq_mid IS NOT NULL AND eq_high IS NOT NULL
             AND eq_high BETWEEN -2 AND 0));
        PRAGMA user_version=7;
    )SQL",
    R"SQL(
        ALTER TABLE tracks ADD COLUMN protected_content INTEGER NOT NULL DEFAULT 0
            CHECK(protected_content=0 OR (protected_content=1 AND status=5));
        PRAGMA user_version=8;
    )SQL",
    R"SQL(
        ALTER TABLE track_analysis ADD COLUMN beat_frames BLOB;
        PRAGMA user_version=9;
    )SQL",
    R"SQL(
        INSERT INTO playlists(name,name_key) VALUES('','') ON CONFLICT(name_key) DO NOTHING;
        PRAGMA user_version=10;
    )SQL",
    R"SQL(
        CREATE TABLE smart_lists(
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            name TEXT NOT NULL,
            name_key TEXT UNIQUE NOT NULL CHECK(length(name_key)>0),
            min_bpm INTEGER CHECK(min_bpm BETWEEN 3000 AND 30000),
            max_bpm INTEGER CHECK(max_bpm BETWEEN 3000 AND 30000),
            tone INTEGER CHECK(tone BETWEEN 0 AND 23),
            genre TEXT NOT NULL,
            favorites INTEGER NOT NULL CHECK(favorites IN(0,1)),
            available INTEGER NOT NULL CHECK(available IN(0,1)),
            CHECK(min_bpm<=max_bpm),
            CHECK(min_bpm IS NOT NULL OR max_bpm IS NOT NULL OR tone IS NOT NULL
                  OR genre<>'' OR favorites=1 OR available=1)
        ) STRICT;
        CREATE TABLE history_sessions(
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            started_at INTEGER NOT NULL CHECK(started_at>0)
        ) STRICT;
        CREATE TABLE history_items(
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            session INTEGER NOT NULL REFERENCES history_sessions(id) ON DELETE CASCADE,
            track INTEGER NOT NULL REFERENCES tracks(id) ON DELETE CASCADE,
            deck INTEGER NOT NULL CHECK(deck IN(0,1)),
            played_at INTEGER NOT NULL CHECK(played_at>0)
        ) STRICT;
        CREATE INDEX history_time ON history_items(session,played_at,id);
        CREATE INDEX history_track ON history_items(track);
        PRAGMA user_version=11;
    )SQL"};
constexpr auto kLatestVersion = static_cast<std::int64_t>(kMigrations.size());

auto scalar(sqlite3 *db, const char *query) -> std::int64_t
{
    Statement statement(db, query);
    if (!statement.step())
        throw std::runtime_error("No se pudo validar la base de la biblioteca.");
    return statement.integer(0);
}

auto version(sqlite3 *db) -> std::int64_t
{
    const auto current = scalar(db, "PRAGMA user_version");
    const auto identity = scalar(db, "PRAGMA application_id");
    if (current < 0 || current > kLatestVersion)
        throw std::runtime_error("Esta versión de la biblioteca no es compatible.");
    if ((current == 0 && identity == 0 && scalar(db, "SELECT count(*) FROM sqlite_schema") == 0) ||
        (current > 0 && identity == kApplicationId))
        return current;
    throw std::runtime_error("La base seleccionada no pertenece a la biblioteca.");
}

void verify(sqlite3 *db)
{
    Statement checkDb(db, "PRAGMA quick_check");
    if (!checkDb.step() || checkDb.text(0) != "ok")
        throw std::runtime_error("La base de la biblioteca está dañada.");
    Statement checkReferences(db, "PRAGMA foreign_key_check");
    if (checkReferences.step())
        throw std::runtime_error("La biblioteca contiene referencias dañadas.");
}

void backfillSearch(sqlite3 *db)
{
    Statement tracks(db, "SELECT id,filename FROM tracks");
    Statement update(db, "UPDATE tracks SET title_key=?2 WHERE id=?1");
    Statement insert(db, "INSERT INTO track_search(rowid,name) VALUES (?1,?2)");
    while (tracks.step())
    {
        const auto sortKey = search::key(tracks.text(1));
        for (auto *statement : {&update, &insert})
        {
            statement->bind(1, tracks.integer(0));
            statement->bind(2, sortKey);
            statement->finish();
            statement->reset();
        }
    }
}

auto privateDirectory(const std::filesystem::path &path) -> bool
{
#ifdef _WIN32
    std::error_code error;
    const auto created = std::filesystem::create_directory(path, error);
    if (!error || error == std::errc::file_exists)
        return created;
#else
    if (::mkdir(path.c_str(), S_IRWXU) == 0)
        return true;
    if (errno == EEXIST)
        return false;
#endif
    throw std::runtime_error("No se pudo crear una carpeta privada para el respaldo.");
}

auto reserveArchive(const std::filesystem::path &path, std::int64_t previous)
    -> std::filesystem::path
{
    constexpr int kMaxNumber = 256;
    auto prefix = path;
    prefix += ".before-v" + std::to_string(previous + 1);
    for (int number = 0; number <= kMaxNumber; ++number)
    {
        auto candidate = prefix;
        if (number != 0)
            candidate += "." + std::to_string(number);
        if (privateDirectory(candidate))
            return candidate;
    }
    throw std::runtime_error(
        "No hay una carpeta libre para conservar el respaldo de la biblioteca.");
}

void copyDatabase(sqlite3 *db, const std::filesystem::path &backupFile,
                  std::int64_t expectedVersion)
{
    auto destination = open(backupFile);
    if (expectedVersion > 0)
    {
#ifndef _WIN32
        using Permissions = std::filesystem::perms;
        std::filesystem::permissions(backupFile,
                                     Permissions::owner_read | Permissions::owner_write);
#endif
        execute(destination.get(), "PRAGMA synchronous=FULL");
    }
    auto *copy = sqlite3_backup_init(destination.get(), "main", db, "main");
    if (copy == nullptr)
        throw std::runtime_error("No se pudo iniciar la copia de la biblioteca.");
    const auto result = sqlite3_backup_step(copy, -1);
    const auto finish = sqlite3_backup_finish(copy);
    if (result != SQLITE_DONE)
        throw std::runtime_error("No se completó la copia del catálogo.");
    check(finish);
    if (expectedVersion > 0)
    {
        Statement mode(destination.get(), "PRAGMA journal_mode=DELETE");
        if (!mode.step() || mode.text(0) != "delete")
            throw std::runtime_error("No se pudo consolidar el catálogo en un solo archivo.");
    }
    verify(destination.get());
    if (expectedVersion > 0 && version(destination.get()) != expectedVersion)
        throw std::runtime_error("La copia no corresponde a la versión del catálogo.");
}

void removePartialCopy(const std::filesystem::path &backupFile)
{
    std::error_code error;
    for (const auto *suffix : {"", "-journal", "-wal", "-shm"})
    {
        auto incomplete = backupFile;
        incomplete += suffix;
        std::filesystem::remove(incomplete, error);
    }
}

auto backup(sqlite3 *db, const std::filesystem::path &path, std::int64_t retainedVersion)
    -> std::filesystem::path
{
    auto backupDir = path;
    backupDir += ".before-migration";
    std::error_code error;
    const auto created = retainedVersion > 0 ? privateDirectory(backupDir)
                                             : std::filesystem::create_directory(backupDir, error);
    if (!created)
        throw std::runtime_error("No se pudo reservar una copia previa a la migración.");
    const auto backupFile = backupDir / "library.sqlite3";
    try
    {
        copyDatabase(db, backupFile, retainedVersion);
    }
    catch (...)
    {
        // The destination connection has closed and this invocation owns the
        // new private staging directory. A verified copy never enters here.
        if (retainedVersion > 0)
        {
            removePartialCopy(backupFile);
            std::filesystem::remove(backupDir, error);
        }
        throw;
    }
    return backupFile;
}

void verifyCatalogShape(sqlite3 *db, std::int64_t schema)
{
    // Prepare all columns the supported readers need. Table names alone are insufficient.
    execute(db, R"SQL(
        SELECT id,path,identity,filename,folder,size,modified,revision,status,added_at,title,artist,
               album,genre,seconds,rate,favorite,title_key,artist_key,protected_content FROM tracks LIMIT 0;
        SELECT name,title,artist,album,genre FROM track_search WHERE track_search MATCH 'probe' LIMIT 1;
        SELECT id,name,name_key FROM playlists LIMIT 0;
        SELECT id,playlist,track,position FROM playlist_items LIMIT 0;
        SELECT deck,track,revision,frame,rate FROM saved_decks LIMIT 0;
        SELECT track,revision,rate,bpm100,first_frame FROM beat_grid LIMIT 0;
        SELECT track,revision,version,rate,frames,bpm100,pulse,first_frame,key_index,
               gain_db,peak,rms,eq_low,eq_mid,eq_high,beat_frames FROM track_analysis LIMIT 0;
    )SQL");
    if (schema >= 10 &&
        scalar(db, "SELECT count(*) FROM playlists WHERE name_key='' AND id>0") != 1)
        throw std::runtime_error("El catálogo no contiene una cola de preparación válida.");
    if (schema >= 11)
        execute(db, R"SQL(
            SELECT id,name,name_key,min_bpm,max_bpm,tone,genre,favorites,available
                FROM smart_lists LIMIT 0;
            SELECT id,started_at FROM history_sessions LIMIT 0;
            SELECT id,session,track,deck,played_at FROM history_items LIMIT 0;
        )SQL");
}

void applyMigrations(sqlite3 *db, std::int64_t previous)
{
    for (auto index = static_cast<std::size_t>(previous); index < kMigrations.size(); ++index)
    {
        execute(db, kMigrations.at(index));
        if (index == 1)
            backfillSearch(db);
    }
    verify(db);
    verifyCatalogShape(db, kLatestVersion);
}
} // namespace

void copyCatalog(const std::filesystem::path &source, const std::filesystem::path &newDirectory)
{
    namespace fs = std::filesystem;
    if (!fs::is_regular_file(fs::symlink_status(source)))
        throw std::runtime_error("Elige el archivo de catálogo original.");
    const auto input = openReadOnly(source);
    Transaction snapshot(input.get(), false);
    const auto schema = version(input.get());
    if (schema < 9 || schema > kLatestVersion)
        throw std::runtime_error("Esta versión del catálogo no es compatible con la copia.");
    verify(input.get());
    constexpr auto requiredTables =
        "SELECT count(*) FROM sqlite_schema WHERE type='table' AND name IN "
        "('tracks','track_search','playlists','playlist_items','saved_decks','beat_grid','track_"
        "analysis')";
    if (scalar(input.get(), requiredTables) != 7)
        throw std::runtime_error("Faltan tablas en el catálogo.");
    verifyCatalogShape(input.get(), schema);
    const auto temporary = newDirectory / "catalog.partial";
    const auto finalPath = newDirectory / "catalog.sqlite3";
    if (!privateDirectory(newDirectory))
        throw std::runtime_error("Elige una carpeta de destino que todavía no exista.");
    std::error_code error;
    try
    {
        copyDatabase(input.get(), temporary, schema);
        snapshot.commit();
        fs::create_hard_link(temporary, finalPath);
    }
    catch (...)
    {
        removePartialCopy(temporary);
        fs::remove(newDirectory, error);
        throw;
    }
    fs::remove(temporary, error);
    if (error)
        throw std::runtime_error("Copia lista. No se pudo retirar el enlace temporal.");
}

void migrate(sqlite3 *db, const std::filesystem::path &path)
{
    execute(db, "PRAGMA foreign_keys=ON; PRAGMA secure_delete=ON");
    if (scalar(db, "PRAGMA foreign_keys") != 1)
        throw std::runtime_error("No se pudieron proteger las referencias de la biblioteca.");
    auto previous = version(db);
    verify(db);
    if (previous == kLatestVersion)
        return;
    // Reserve the writer before creating any backup. A competing writer must
    // leave no stale backup directory that could block the next launch.
    Transaction transaction(db);
    previous = version(db);
    if (previous == kLatestVersion)
        return;
    const bool retain = previous == 9 || previous == 10;
    const auto archive = retain ? reserveArchive(path, previous) : std::filesystem::path{};
    std::filesystem::path saved;
    try
    {
        if (previous > 0)
            saved = backup(open(path).get(), path, retain ? previous : 0);
        applyMigrations(db, previous);
        // The directories are siblings. Linking the closed backup fails if
        // the destination is occupied and leaves the transaction uncommitted.
        if (retain)
            std::filesystem::create_hard_link(saved, archive / saved.filename());
        transaction.commit();
    }
    catch (...)
    {
        // Remove the reservation only if empty. A verified backup stays intact.
        std::error_code ignored;
        if (retain)
            std::filesystem::remove(archive, ignored);
        throw;
    }
    if (saved.empty())
        return;
    auto reopened = open(path);
    verify(reopened.get());
    if (version(reopened.get()) == kLatestVersion)
    {
        std::error_code ignored;
        if (std::filesystem::remove(saved, ignored))
            std::filesystem::remove(saved.parent_path(), ignored);
    }
}
} // namespace dj::library::sql
