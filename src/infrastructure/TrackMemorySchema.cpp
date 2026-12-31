#include "infrastructure/PrivateDirectory.h"
#include "infrastructure/TrackMemory.h"

#include <stdexcept>

namespace dj::io
{
namespace
{
namespace sql = library::sql;
constexpr std::int64_t kApplicationId = 0x444a544d;
constexpr std::int64_t kSchemaVersion = 5;
static_assert(TrackMarks::kCueMask == 255U);

auto integer(sqlite3 *db, const char *query) -> std::int64_t
{
    sql::Statement row(db, query);
    if (!row.step())
        throw std::runtime_error("No se pudo comprobar el formato de las marcas.");
    return row.integer(0);
}

auto schemaVersion(sqlite3 *db) -> std::int64_t
{
    sql::Statement row(db, "SELECT application_id,user_version FROM pragma_application_id(),"
                           "pragma_user_version()");
    if (!row.step())
        throw std::runtime_error("No se pudo comprobar el formato de las marcas.");
    const auto application = row.integer(0);
    const auto version = row.integer(1);
    if (application == kApplicationId && (version >= 1 && version <= kSchemaVersion))
        return version;
    if (application != 0 || version != 0)
        throw std::runtime_error("Formato de marcas incompatible.");
    return 0;
}

auto backupDirectory(const std::filesystem::path &database) -> std::filesystem::path
{
    for (int number = 0; number < 256; ++number)
    {
        auto candidate = database;
        candidate += ".before-v" + std::to_string(kSchemaVersion);
        if (number != 0)
            candidate += "." + std::to_string(number);
        if (privateDirectory(candidate))
            return candidate;
    }
    throw std::runtime_error("No hay espacio para reservar el respaldo de las marcas.");
}

auto backupMemory(const std::filesystem::path &database, std::int64_t version)
    -> std::filesystem::path
{
    namespace fs = std::filesystem;
    const auto directory = backupDirectory(database);
    try
    {
        const auto source = sql::openReadOnly(database);
        const auto copy = sql::open(directory / database.filename());
        sql::execute(copy.get(), "PRAGMA synchronous=FULL");
        auto *job = sqlite3_backup_init(copy.get(), "main", source.get(), "main");
        if (!job)
            throw std::runtime_error("No se pudo iniciar el respaldo de las marcas.");
        const auto step = sqlite3_backup_step(job, -1);
        const auto finish = sqlite3_backup_finish(job);
        if (step != SQLITE_DONE || finish != SQLITE_OK)
            throw std::runtime_error("No se pudo respaldar las marcas.");
        sql::Statement check(copy.get(), "PRAGMA quick_check");
        if (!check.step() || check.text(0) != "ok" || schemaVersion(copy.get()) != version)
            throw std::runtime_error("El respaldo de las marcas no se pudo verificar.");
    }
    catch (...)
    {
        std::error_code ignored;
        fs::remove_all(directory, ignored);
        throw;
    }
    return directory;
}

void upgradeSchema(sqlite3 *db, std::int64_t version)
{
    if (version == 0)
    {
        if (integer(db, "SELECT count(*) FROM sqlite_schema") != 0)
            throw std::runtime_error("El archivo contiene datos de otra aplicación.");
        sql::execute(db, R"SQL(
            CREATE TABLE track_marks(
                identity TEXT NOT NULL CHECK(length(identity)>0),
                size INTEGER NOT NULL CHECK(size>=0),
                modified INTEGER NOT NULL,
                cue0 REAL, cue1 REAL, cue2 REAL, cue3 REAL,
                cue4 REAL, cue5 REAL, cue6 REAL, cue7 REAL,
                loop_start REAL, loop_end REAL,
                PRIMARY KEY(identity,size,modified),
                CHECK((loop_start IS NULL AND loop_end IS NULL) OR
                    (loop_start IS NOT NULL AND loop_end IS NOT NULL AND loop_end>loop_start))
            ) STRICT, WITHOUT ROWID;
            PRAGMA application_id=0x444a544d;
        )SQL");
    }
    else if (version == 1)
        sql::execute(db, R"SQL(
            ALTER TABLE track_marks ADD COLUMN cue4 REAL;
            ALTER TABLE track_marks ADD COLUMN cue5 REAL;
            ALTER TABLE track_marks ADD COLUMN cue6 REAL;
            ALTER TABLE track_marks ADD COLUMN cue7 REAL;
        )SQL");
    if (version < 3)
        sql::execute(db, R"SQL(
        CREATE TABLE named_loops(
            identity TEXT NOT NULL CHECK(length(identity)>0),
            size INTEGER NOT NULL CHECK(size>=0),
            modified INTEGER NOT NULL,
            slot INTEGER NOT NULL CHECK(slot BETWEEN 0 AND 3),
            name TEXT NOT NULL CHECK(length(CAST(name AS BLOB)) BETWEEN 1 AND 120),
            start REAL NOT NULL CHECK(start>=0),
            end REAL NOT NULL CHECK(end>start),
            PRIMARY KEY(identity,size,modified,slot)
        ) STRICT, WITHOUT ROWID;
    )SQL");
    if (version < 4)
        sql::execute(db, R"SQL(
            ALTER TABLE track_marks ADD COLUMN transition_entry REAL CHECK(transition_entry>=0);
            ALTER TABLE track_marks ADD COLUMN transition_exit REAL
                CHECK(transition_exit>=0 AND (transition_entry IS NULL OR transition_exit>transition_entry));
        )SQL");
    sql::execute(db, R"SQL(
        ALTER TABLE track_marks ADD COLUMN suppressed_cues INTEGER NOT NULL DEFAULT 0
            CHECK(suppressed_cues BETWEEN 0 AND 255);
        PRAGMA user_version=5;
    )SQL");
}

void createSchema(sqlite3 *db, const std::filesystem::path &database)
{
    if (schemaVersion(db) == kSchemaVersion)
        return;
    sql::Transaction write(db);
    const auto version = schemaVersion(db);
    if (version == kSchemaVersion)
    {
        write.commit();
        return;
    }
    upgradeSchema(db, version);
    // Read the committed source through a separate connection while holding the write lock.
    const auto backup = version > 0 ? backupMemory(database, version) : std::filesystem::path{};
    try
    {
        write.commit();
    }
    catch (...)
    {
        std::error_code ignored;
        if (!backup.empty())
            std::filesystem::remove_all(backup, ignored);
        throw;
    }
}

} // namespace

auto TrackMemory::openMemory(const std::filesystem::path &database) -> sql::Connection
{
    if (database.empty())
        throw std::invalid_argument("Falta la ubicación del archivo de marcas.");
    if (database.has_parent_path())
        std::filesystem::create_directories(database.parent_path());
    auto connection = sql::open(database);
    sql::execute(connection.get(), "PRAGMA secure_delete=ON; PRAGMA synchronous=FULL");
    createSchema(connection.get(), database);
    return connection;
}

} // namespace dj::io
