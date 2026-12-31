#include "infrastructure/ClipSchema.h"

#include <stdexcept>

namespace dj::clips
{
namespace
{
namespace fs = std::filesystem;
namespace sql = library::sql;
constexpr std::int64_t kApplicationId = 0x444a434c;
constexpr std::int64_t kVersion = 7;
constexpr auto kDatabase = "clips.sqlite3";
constexpr auto kProjects = R"SQL(
    PRAGMA application_id=1145717580;
    CREATE TABLE projects(
        id TEXT PRIMARY KEY NOT NULL,
        name TEXT NOT NULL,
        bpm INTEGER NOT NULL CHECK(bpm BETWEEN 6000 AND 20000),
        revision INTEGER NOT NULL UNIQUE CHECK(revision > 0)
    ) STRICT;
)SQL";
constexpr auto kRecordings = R"SQL(
    CREATE TABLE recordings(
        project TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
        ordinal INTEGER NOT NULL CHECK(ordinal BETWEEN 0 AND 255),
        id TEXT NOT NULL,
        name TEXT NOT NULL,
        source INTEGER NOT NULL CHECK(source BETWEEN 0 AND 3),
        bars INTEGER NOT NULL CHECK(bars IN(1,2,4,8)),
        rate INTEGER NOT NULL CHECK(rate IN(44100,48000)),
        frames INTEGER NOT NULL CHECK(frames BETWEEN 1 AND 1536000),
        steps INTEGER NOT NULL CHECK(steps BETWEEN 0 AND 128),
        CHECK((steps=0 AND source<>3) OR
              (steps>0 AND bars=1 AND
               (source IN(0,1) OR (source=3 AND steps IN(1,2,4,8,16))))),
        PRIMARY KEY(project,ordinal),
        UNIQUE(project,id)
    ) STRICT;
)SQL";
constexpr auto kPatterns = R"SQL(
    CREATE TABLE patterns(
        project TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
        id INTEGER NOT NULL CHECK(id>=0),
        ordinal INTEGER NOT NULL CHECK(ordinal BETWEEN -1 AND 14),
        title TEXT NOT NULL,
        bars INTEGER NOT NULL CHECK(bars BETWEEN 1 AND 8),
        level_a INTEGER NOT NULL CHECK(level_a BETWEEN 0 AND 100),
        level_b INTEGER NOT NULL CHECK(level_b BETWEEN 0 AND 100),
        level_c INTEGER NOT NULL CHECK(level_c BETWEEN 0 AND 100),
        level_d INTEGER NOT NULL CHECK(level_d BETWEEN 0 AND 100),
        muted INTEGER NOT NULL CHECK(muted BETWEEN 0 AND 15),
        PRIMARY KEY(project,id),
        UNIQUE(project,ordinal)
    ) STRICT;
    CREATE TABLE sequences(
        project TEXT NOT NULL,
        ordinal INTEGER NOT NULL CHECK(ordinal BETWEEN 0 AND 3),
        pattern INTEGER NOT NULL,
        PRIMARY KEY(project,ordinal),
        FOREIGN KEY(project,pattern) REFERENCES patterns(project,id) ON DELETE CASCADE
    ) STRICT;
    CREATE INDEX sequences_pattern ON sequences(project,pattern);
)SQL";
constexpr auto kParts = R"SQL(
    CREATE TABLE parts(
        project TEXT NOT NULL,
        pattern INTEGER NOT NULL,
        ordinal INTEGER NOT NULL CHECK(ordinal BETWEEN 0 AND 511),
        clip INTEGER NOT NULL,
        lane INTEGER NOT NULL CHECK(lane BETWEEN 0 AND 3),
        position INTEGER NOT NULL CHECK(position BETWEEN 0 AND 127),
        offset INTEGER NOT NULL CHECK(offset BETWEEN 0 AND 127),
        duration INTEGER NOT NULL CHECK(duration BETWEEN 1 AND 128),
        gain INTEGER NOT NULL CHECK(gain BETWEEN 0 AND 100),
        PRIMARY KEY(project,pattern,ordinal),
        FOREIGN KEY(project,pattern) REFERENCES patterns(project,id) ON DELETE CASCADE,
        FOREIGN KEY(project,clip) REFERENCES recordings(project,ordinal) ON DELETE CASCADE
    ) STRICT;
)SQL";

auto scalar(sqlite3 *db, const char *query) -> std::int64_t
{
    sql::Statement statement(db, query);
    if (!statement.step())
        throw std::runtime_error("No se pudo validar el almacén de Compases.");
    return statement.integer(0);
}

void privatePermissions(const fs::path &directory)
{
#ifndef _WIN32
    fs::permissions(directory, fs::perms::owner_all);
#else
    static_cast<void>(directory);
#endif
}

void protect(const fs::path &directory)
{
    const auto created = fs::create_directories(directory);
    if (!fs::is_directory(fs::symlink_status(directory)))
        throw std::runtime_error("Elige un almacenamiento local sin enlaces para Compases.");
    if (created)
        privatePermissions(directory);
}

auto makeBackupDirectory(const fs::path &folder, std::int64_t version) -> fs::path
{
    const auto prefix = "respaldo-v" + std::to_string(version) + "-";
    for (int index = 1; index <= 256; ++index)
    {
        auto candidate = folder / (prefix + std::to_string(index));
        if (fs::create_directory(candidate))
            return candidate;
    }
    throw std::runtime_error("No hay una ubicación libre para respaldar Compases.");
}

class MigrationBackup
{
  public:
    MigrationBackup(const fs::path &folder, std::int64_t version)
        : directory(makeBackupDirectory(folder, version))
    {
    }
    ~MigrationBackup()
    {
        if (!keep)
        {
            std::error_code ignored;
            fs::remove_all(directory, ignored);
        }
    }
    MigrationBackup(const MigrationBackup &) = delete;
    auto operator=(const MigrationBackup &) -> MigrationBackup & = delete;

    void copy(const fs::path &original)
    {
        privatePermissions(directory);
        // A separate connection reads the pre-migration snapshot under the caller's write lock.
        const auto source = sql::open(original);
        const auto destination = sql::open(directory / kDatabase);
        sql::execute(destination.get(), "PRAGMA synchronous=FULL");
        auto *job = sqlite3_backup_init(destination.get(), "main", source.get(), "main");
        if (!job)
            throw std::runtime_error("No se pudo respaldar la base de Compases.");
        const auto copied = sqlite3_backup_step(job, -1);
        const auto finished = sqlite3_backup_finish(job);
        if (copied != SQLITE_DONE || finished != SQLITE_OK)
            throw std::runtime_error(
                "No se completó el respaldo. Comprueba el espacio de Compases.");
    }
    void retain() noexcept { keep = true; }

  private:
    fs::path directory;
    bool keep{};
};

void migrateRecordings(sqlite3 *db, std::int64_t version)
{
    sql::execute(db, "ALTER TABLE recordings RENAME TO recordings_legacy");
    sql::execute(db, kRecordings);
    if (version == 1)
        sql::execute(db, R"SQL(
            INSERT INTO recordings(project,ordinal,id,name,source,bars,rate,frames,steps)
                SELECT project,ordinal,id,name,source,bars,rate,frames,0 FROM recordings_legacy;
        )SQL");
    else
        sql::execute(db, R"SQL(
            INSERT INTO recordings(project,ordinal,id,name,source,bars,rate,frames,steps)
                SELECT project,ordinal,id,name,source,bars,rate,frames,steps FROM recordings_legacy;
        )SQL");
}

void migrateLegacyParts(sqlite3 *db)
{
    sql::execute(db, kPatterns);
    sql::execute(db, kParts);
    sql::execute(db, R"SQL(
        INSERT INTO patterns(project,id,ordinal,title,bars,level_a,level_b,level_c,level_d,muted)
            SELECT id,0,-1,'Base',8,100,100,100,100,0 FROM projects;
        INSERT INTO parts(project,pattern,ordinal,clip,lane,position,offset,duration,gain)
            SELECT project,0,ordinal,clip,lane,position,offset,duration,100 FROM parts_legacy;
        INSERT INTO sequences(project,ordinal,pattern) SELECT id,0,0 FROM projects;
    )SQL");
}

void migrate(sqlite3 *db, std::int64_t version)
{
    sql::execute(db, "ALTER TABLE parts RENAME TO parts_legacy");
    migrateRecordings(db, version);
    if (version < 3)
        migrateLegacyParts(db);
    else
    {
        sql::execute(db, kParts);
        sql::execute(db, R"SQL(
            INSERT INTO parts(project,pattern,ordinal,clip,lane,position,offset,duration,gain)
                SELECT project,pattern,ordinal,clip,lane,position,offset,duration,gain
                FROM parts_legacy;
        )SQL");
    }
    sql::execute(db, "DROP TABLE parts_legacy; DROP TABLE recordings_legacy");
}

void addSyncedColumn(sqlite3 *db)
{
    sql::execute(db, R"SQL(
        ALTER TABLE recordings ADD COLUMN synced INTEGER NOT NULL DEFAULT 0
            CHECK(synced=0 OR
                  (synced=1 AND source IN(0,1) AND steps=0
                   AND frames BETWEEN bars*16 AND rate*32));
    )SQL");
}

void addPreservePitchColumn(sqlite3 *db)
{
    sql::execute(db, R"SQL(
        ALTER TABLE recordings ADD COLUMN preserve_pitch INTEGER NOT NULL DEFAULT 0
            CHECK(preserve_pitch=0 OR (preserve_pitch=1 AND synced=1));
    )SQL");
}

void addPianoColumns(sqlite3 *db)
{
    sql::execute(db, R"SQL(
        ALTER TABLE projects ADD COLUMN lane_a TEXT NOT NULL DEFAULT 'Carril 1';
        ALTER TABLE projects ADD COLUMN lane_b TEXT NOT NULL DEFAULT 'Carril 2';
        ALTER TABLE projects ADD COLUMN lane_c TEXT NOT NULL DEFAULT 'Carril 3';
        ALTER TABLE projects ADD COLUMN lane_d TEXT NOT NULL DEFAULT 'Carril 4';
        ALTER TABLE recordings ADD COLUMN root_note INTEGER NOT NULL DEFAULT 60
            CHECK(root_note BETWEEN 0 AND 127);
        ALTER TABLE parts ADD COLUMN semitones INTEGER NOT NULL DEFAULT 0
            CHECK(semitones BETWEEN -12 AND 12);
        CREATE INDEX IF NOT EXISTS parts_recording ON parts(project,clip);
        PRAGMA user_version=7;
    )SQL");
}

void createSchema(sqlite3 *db)
{
    sql::execute(db, kProjects);
    sql::execute(db, kRecordings);
    sql::execute(db, kPatterns);
    sql::execute(db, kParts);
    addSyncedColumn(db);
    addPreservePitchColumn(db);
    addPianoColumns(db);
}

void verifyStore(sqlite3 *db)
{
    sql::Statement verify(db, "PRAGMA quick_check");
    if (!verify.step() || verify.text(0) != "ok" ||
        scalar(db, "SELECT count(*) FROM pragma_foreign_key_check") != 0)
        throw std::runtime_error("El almacén de Compases está dañado.");
}
} // namespace

auto openClipDatabase(const fs::path &folder, void (*validateProjects)(sqlite3 *))
    -> sql::Connection
try
{
    protect(folder);
    protect(folder / "files");
    const auto path = folder / kDatabase;
    auto db = sql::open(path);
    sqlite3_limit(db.get(), SQLITE_LIMIT_LENGTH, 1024 * 1024);
    sql::execute(db.get(), "PRAGMA foreign_keys=ON; PRAGMA synchronous=FULL");
    sql::Transaction transaction(db.get());
    const auto version = scalar(db.get(), "PRAGMA user_version");
    const auto id = scalar(db.get(), "PRAGMA application_id");
    if (id == kApplicationId && version >= 1 && version < kVersion)
    {
        verifyStore(db.get());
        MigrationBackup backup(folder, version);
        backup.copy(path);
        if (version < 4)
            migrate(db.get(), version);
        if (version < 5)
            addSyncedColumn(db.get());
        if (version < 6)
            addPreservePitchColumn(db.get());
        addPianoColumns(db.get());
        verifyStore(db.get());
        // SQL constraints alone cannot detect overlapping clips or invalid source offsets.
        validateProjects(db.get());
        transaction.commit();
        backup.retain();
        return db;
    }
    if (id == 0 && version == 0 && scalar(db.get(), "SELECT count(*) FROM sqlite_schema") == 0)
        createSchema(db.get());
    else if (id != kApplicationId || version != kVersion)
        throw std::runtime_error("Esta base no pertenece a una versión compatible de Compases.");
    verifyStore(db.get());
    transaction.commit();
    return db;
}
catch (const fs::filesystem_error &)
{
    throw std::runtime_error("Comprueba el acceso y el espacio de Compases.");
}
} // namespace dj::clips
