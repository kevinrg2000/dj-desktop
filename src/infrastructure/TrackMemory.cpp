#include "infrastructure/TrackMemory.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace dj::io
{
namespace
{
namespace sql = library::sql;

constexpr std::int64_t kApplicationId = 0x444a544d;
constexpr std::int64_t kSchemaVersion = 2;
constexpr auto kLoopBit = 1U << TrackMarks::kCueCount;
constexpr auto kEditMask = (kLoopBit << 1U) - 1U;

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
    if (application == kApplicationId && (version == 1 || version == kSchemaVersion))
        return version;
    if (application != 0 || version != 0)
        throw std::runtime_error("Formato de marcas incompatible.");
    return 0;
}

void createSchema(sqlite3 *db)
{
    if (schemaVersion(db) == kSchemaVersion)
        return;
    sql::Transaction write(db);
    const auto version = schemaVersion(db);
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
            PRAGMA user_version=2;
        )SQL");
    }
    else if (version == 1)
        sql::execute(db, R"SQL(
            ALTER TABLE track_marks ADD COLUMN cue4 REAL;
            ALTER TABLE track_marks ADD COLUMN cue5 REAL;
            ALTER TABLE track_marks ADD COLUMN cue6 REAL;
            ALTER TABLE track_marks ADD COLUMN cue7 REAL;
            PRAGMA user_version=2;
        )SQL");
    write.commit();
}

auto openMemory(const std::filesystem::path &database) -> sql::Connection
{
    if (database.empty())
        throw std::invalid_argument("Falta la ubicación del archivo de marcas.");
    if (database.has_parent_path())
        std::filesystem::create_directories(database.parent_path());
    auto connection = sql::open(database);
    createSchema(connection.get());
    return connection;
}

auto validSource(const library::Track &track, double duration) -> bool
{
    return !track.identity.empty() && track.size >= 0 && std::isfinite(track.rate) &&
           track.rate > 0. && std::isfinite(duration) && duration > 0. &&
           std::isfinite(duration * track.rate);
}

auto validMarks(const TrackMarks &marks, double rate, double duration) -> bool
{
    const auto inRange = [duration](double value)
    { return std::isfinite(value) && value >= 0. && value <= duration; };
    if (!std::ranges::all_of(marks.cues, [&](const auto &cue) { return !cue || inRange(*cue); }))
        return false;
    if (!marks.loop)
        return true;
    const auto [start, end] = *marks.loop;
    // Match the engine's conversion from source seconds to frame indices.
    return inRange(start) && inRange(end) && std::round(end * rate) > std::round(start * rate);
}

void bindSource(sql::Statement &statement, const library::Track &track)
{
    statement.bind(1, track.identity);
    statement.bind(2, track.size);
    statement.bind(3, track.modified);
}

void bindPosition(sql::Statement &statement, int index, std::optional<double> value)
{
    if (value)
        statement.bind(index, *value);
    else
        statement.bind(index, nullptr);
}

auto position(const sql::Statement &statement, int index) -> std::optional<double>
{
    const auto type = sqlite3_column_type(statement.native(), index);
    if (type == SQLITE_NULL)
        return {};
    if (type != SQLITE_FLOAT && type != SQLITE_INTEGER)
        throw std::runtime_error("Una posición guardada no es numérica.");
    return statement.real(index);
}
} // namespace

TrackMemory::TrackMemory(const std::filesystem::path &database) : db(openMemory(database)) {}

auto TrackMemory::read(const library::Track &track, double duration) -> TrackMarks
{
    if (!validSource(track, duration))
        return {};
    sql::Statement row(db.get(),
                       "SELECT cue0,cue1,cue2,cue3,cue4,cue5,cue6,cue7,loop_start,loop_end "
                       "FROM track_marks WHERE identity=?1 AND size=?2 AND modified=?3");
    bindSource(row, track);
    if (!row.step())
        return {};

    TrackMarks marks;
    for (std::size_t i = 0; i < marks.cues.size(); ++i)
        marks.cues[i] = position(row, static_cast<int>(i));
    constexpr auto kLoopColumn = static_cast<int>(TrackMarks::kCueCount);
    const auto start = position(row, kLoopColumn);
    const auto end = position(row, kLoopColumn + 1);
    if (start && end)
        marks.loop.emplace(*start, *end);
    if (start.has_value() != end.has_value() || !validMarks(marks, track.rate, duration))
        throw std::runtime_error("Las marcas guardadas no coinciden con la pista.");
    return marks;
}

void TrackMemory::save(const library::Track &track, double duration, const TrackMarks &marks)
{
    if (!validSource(track, duration) || !validMarks(marks, track.rate, duration))
        throw std::invalid_argument("Comprueba la pista y las posiciones de las marcas.");
    if (marks == TrackMarks{})
    {
        sql::Statement remove(
            db.get(), "DELETE FROM track_marks WHERE identity=?1 AND size=?2 AND modified=?3");
        bindSource(remove, track);
        remove.finish();
        return;
    }

    sql::Statement update(db.get(), R"SQL(
        INSERT INTO track_marks(identity,size,modified,cue0,cue1,cue2,cue3,
                                cue4,cue5,cue6,cue7,loop_start,loop_end)
        VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13)
        ON CONFLICT(identity,size,modified) DO UPDATE SET
            cue0=excluded.cue0,cue1=excluded.cue1,cue2=excluded.cue2,cue3=excluded.cue3,
            cue4=excluded.cue4,cue5=excluded.cue5,cue6=excluded.cue6,cue7=excluded.cue7,
            loop_start=excluded.loop_start,loop_end=excluded.loop_end
    )SQL");
    bindSource(update, track);
    constexpr auto kFirstCueParameter = 4;
    constexpr auto kLoopParameter = kFirstCueParameter + static_cast<int>(TrackMarks::kCueCount);
    for (std::size_t i = 0; i < marks.cues.size(); ++i)
        bindPosition(update, static_cast<int>(i) + kFirstCueParameter, marks.cues[i]);
    bindPosition(update, kLoopParameter,
                 marks.loop ? std::optional{marks.loop->first} : std::nullopt);
    bindPosition(update, kLoopParameter + 1,
                 marks.loop ? std::optional{marks.loop->second} : std::nullopt);
    update.finish();
}

MarkQueue::MarkQueue(std::filesystem::path path) : file(std::move(path)), worker([this] { run(); })
{
}

MarkQueue::~MarkQueue()
{
    {
        const std::scoped_lock lock(mutex);
        closing = true;
    }
    ready.notify_one();
    worker.join();
}

auto MarkQueue::submit(std::shared_ptr<const library::Track> source, double duration,
                       TrackMarks marks, unsigned dirty) -> std::uint64_t
{
    const std::scoped_lock lock(mutex);
    if (!source || (dirty & ~kEditMask) != 0 || sent - taken == jobs.size() || closing)
        return 0;
    jobs[sent % jobs.size()] = {std::move(source), duration, marks, dirty};
    ready.notify_one();
    return ++sent;
}
auto MarkQueue::poll() -> std::optional<Result>
{
    const std::scoped_lock lock(mutex);
    if (taken == finished)
        return {};
    return results[taken++ % results.size()];
}

void MarkQueue::run()
{
    std::optional<TrackMemory> db;
    for (;;)
    {
        std::unique_lock lock(mutex);
        ready.wait(lock, [this] { return closing || sent != finished; });
        if (sent == finished)
            return;
        const auto request = std::move(jobs[finished % jobs.size()]);
        Result result{finished + 1, {}, false};
        lock.unlock();
        try
        {
            if (!db)
                db.emplace(file);
            const auto &track = *request.source;
            auto &marks = result.marks;
            marks = db->read(track, request.duration);
            for (std::size_t i = 0; i < marks.cues.size(); ++i)
                // A press before the first read finishes must not overwrite
                // an existing cue. Explicit Shift deletion still wins.
                if ((request.dirty & (1U << i)) && (!marks.cues[i] || !request.marks.cues[i]))
                    marks.cues[i] = request.marks.cues[i];
            if (request.dirty & kLoopBit)
                marks.loop = request.marks.loop;
            if (request.dirty)
                db->save(track, request.duration, marks);
            result.success = true;
        }
        catch (const std::exception &)
        {
            result.success = false;
        }
        lock.lock();
        results[finished++ % results.size()] = result;
    }
}
} // namespace dj::io
