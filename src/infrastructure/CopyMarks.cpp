#include "infrastructure/CopyMarks.h"

#include "infrastructure/PrivateDirectory.h"
#include "infrastructure/TrackMemory.h"
#include "infrastructure/catalog/CatalogSearch.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>

namespace dj::io
{
namespace
{
namespace fs = std::filesystem;
namespace sql = library::sql;

constexpr std::int64_t kMarksApplication = 0x444a544d;
constexpr std::int64_t kFirstSupportedMarksVersion = 3;
constexpr std::int64_t kTransitionVersion = 4;
constexpr std::int64_t kMarksVersion = 5;
constexpr int kMaxSqlValueBytes = 64 * 1024;
constexpr auto kFirstCue = 3;
constexpr auto kLoopStart = kFirstCue + static_cast<int>(TrackMarks::kCueCount);
constexpr auto kTransitionEntry = kLoopStart + 2;
constexpr auto kTransitionExit = kTransitionEntry + 1;
constexpr auto kSuppressedCues = kTransitionExit + 1;

struct Column
{
    std::string_view name;
    std::string_view type;
    int primaryKey{};
    bool mandatory{};
    std::string_view defaultValue{};
};

constexpr Column kIdentity{"identity", "TEXT", 1, true};
constexpr Column kSize{"size", "INTEGER", 2, true};
constexpr Column kModified{"modified", "INTEGER", 3, true};
constexpr std::array kTrackColumns{
    kIdentity,
    kSize,
    kModified,
    Column{"cue0", "REAL"},
    Column{"cue1", "REAL"},
    Column{"cue2", "REAL"},
    Column{"cue3", "REAL"},
    Column{"cue4", "REAL"},
    Column{"cue5", "REAL"},
    Column{"cue6", "REAL"},
    Column{"cue7", "REAL"},
    Column{"loop_start", "REAL"},
    Column{"loop_end", "REAL"},
    Column{"transition_entry", "REAL"},
    Column{"transition_exit", "REAL"},
    Column{"suppressed_cues", "INTEGER", 0, true, "0"},
};
constexpr std::array kNamedColumns{
    kIdentity,
    kSize,
    kModified,
    Column{"slot", "INTEGER", 4, true},
    Column{"name", "TEXT", 0, true},
    Column{"start", "REAL", 0, true},
    Column{"end", "REAL", 0, true},
};

[[noreturn]] void invalidFormat()
{
    throw std::runtime_error("El archivo de marcas no tiene un formato compatible con la copia.");
}

[[noreturn]] void invalidMarks()
{
    throw std::runtime_error("El archivo contiene marcas o loops dañados.");
}

void verifyColumns(sqlite3 *db, std::string_view table, std::span<const Column> expected)
{
    // Earlier versions appended cue4 through cue7, so compare by name.
    sql::Statement columns(db, "SELECT name,type,\"notnull\",dflt_value,pk,hidden "
                               "FROM pragma_table_xinfo(?1,'main')");
    columns.bind(1, table);
    std::size_t count = 0;
    while (columns.step())
    {
        const auto name = columns.text(0);
        const auto spec = std::ranges::find(expected, name, &Column::name);
        if (spec == expected.end() || columns.text(1) != spec->type ||
            columns.integer(2) != spec->mandatory ||
            (spec->defaultValue.empty() ? !columns.isNull(3)
                                        : columns.text(3) != spec->defaultValue) ||
            columns.integer(4) != spec->primaryKey || columns.integer(5) != 0)
            invalidFormat();
        ++count;
    }
    if (count != expected.size())
        invalidFormat();
}

auto verifyDatabase(sqlite3 *db) -> std::int64_t
{
    sql::Statement version(db, "SELECT application_id,user_version FROM pragma_application_id(),"
                               "pragma_user_version()");
    if (!version.step() || version.integer(0) != kMarksApplication)
        invalidFormat();
    const auto schema = version.integer(1);
    if (schema < kFirstSupportedMarksVersion || schema > kMarksVersion)
        invalidFormat();

    sql::Statement encoding(db, "PRAGMA encoding");
    if (!encoding.step() || encoding.text(0) != "UTF-8")
        invalidFormat();

    sql::Statement objects(db,
                           "SELECT count(*),count(*) FILTER(WHERE type='table' AND rootpage>0 "
                           "AND name IN ('track_marks','named_loops')) FROM main.sqlite_schema");
    if (!objects.step() || objects.integer(0) != 2 || objects.integer(1) != 2)
        invalidFormat();

    sql::Statement tables(
        db, "SELECT count(*) FROM pragma_table_list WHERE schema='main' AND wr=1 AND strict=1 "
            "AND type='table' AND name IN ('track_marks','named_loops')");
    if (!tables.step() || tables.integer(0) != 2)
        invalidFormat();

    const auto expected = std::span<const Column>{kTrackColumns};
    const auto columns = schema == kMarksVersion        ? expected.size()
                         : schema == kTransitionVersion ? kSuppressedCues
                                                        : kTransitionEntry;
    verifyColumns(db, "track_marks", expected.first(columns));
    verifyColumns(db, "named_loops", kNamedColumns);

    sql::Statement integrity(db, "PRAGMA quick_check(1)");
    if (!integrity.step() || integrity.text(0) != "ok")
        invalidMarks();
    return schema;
}

auto typeAt(const sql::Statement &row, int column) -> int
{
    return sqlite3_column_type(row.native(), column);
}

void bindIdentity(const sql::Statement &row, sql::Statement &insert)
{
    if (typeAt(row, 0) != SQLITE_TEXT || typeAt(row, 1) != SQLITE_INTEGER ||
        typeAt(row, 2) != SQLITE_INTEGER)
        invalidMarks();
    const auto identity = row.text(0);
    const auto size = row.integer(1);
    if (identity.empty() || identity.find('\0') != std::string::npos || size < 0)
        invalidMarks();
    static_cast<void>(library::search::key(identity));
    insert.bind(1, identity);
    insert.bind(2, size);
    insert.bind(3, row.integer(2));
}

auto position(const sql::Statement &row, int column) -> double
{
    const auto type = typeAt(row, column);
    if (type != SQLITE_INTEGER && type != SQLITE_FLOAT)
        invalidMarks();
    const auto value = row.real(column);
    if (!std::isfinite(value) || value < 0)
        invalidMarks();
    return value;
}

void bindLoop(const sql::Statement &row, sql::Statement &insert, int first)
{
    const auto start = position(row, first);
    const auto end = position(row, first + 1);
    if (start >= end)
        invalidMarks();
    insert.bind(first + 1, start);
    insert.bind(first + 2, end);
}

void bindTransition(const sql::Statement &row, sql::Statement &insert)
{
    const auto entry = row.isNull(kTransitionEntry)
                           ? std::nullopt
                           : std::optional{position(row, kTransitionEntry)};
    const auto exit =
        row.isNull(kTransitionExit) ? std::nullopt : std::optional{position(row, kTransitionExit)};
    if (entry && exit && *entry >= *exit)
        invalidMarks();
    if (entry)
        insert.bind(kTransitionEntry + 1, *entry);
    if (exit)
        insert.bind(kTransitionExit + 1, *exit);
}

void copyTrackRows(sqlite3 *source, sqlite3 *destination, std::int64_t schema)
{
    const auto *transition =
        schema >= kTransitionVersion ? "transition_entry,transition_exit," : "NULL,NULL,";
    const auto *suppressed = schema == kMarksVersion ? "suppressed_cues" : "0";
    sql::Statement rows(source, std::string("SELECT identity,size,modified,cue0,cue1,cue2,cue3,"
                                            "cue4,cue5,cue6,cue7,loop_start,loop_end,") +
                                    transition + suppressed + " FROM main.track_marks");
    sql::Statement insert(destination,
                          "INSERT INTO track_marks"
                          "(identity,size,modified,cue0,cue1,cue2,cue3,cue4,cue5,"
                          "cue6,cue7,loop_start,loop_end,transition_entry,transition_exit,"
                          "suppressed_cues) "
                          "VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15,?16)");
    while (rows.step())
    {
        bindIdentity(rows, insert);
        for (int cue = kFirstCue; cue < kLoopStart; ++cue)
        {
            if (!rows.isNull(cue))
                insert.bind(cue + 1, position(rows, cue));
        }
        if (!rows.isNull(kLoopStart) || !rows.isNull(kLoopStart + 1))
            bindLoop(rows, insert, kLoopStart);
        bindTransition(rows, insert);
        const auto mask = rows.integer(kSuppressedCues);
        if (typeAt(rows, kSuppressedCues) != SQLITE_INTEGER || mask < 0 ||
            mask > TrackMarks::kCueMask)
            invalidMarks();
        insert.bind(kSuppressedCues + 1, mask);
        insert.finish();
        insert.reset();
    }
}

void copyNamedRows(sqlite3 *source, sqlite3 *destination)
{
    sql::Statement rows(source, "SELECT identity,size,modified,slot,name,start,end "
                                "FROM main.named_loops");
    sql::Statement insert(destination,
                          "INSERT INTO named_loops(identity,size,modified,slot,name,start,end) "
                          "VALUES(?1,?2,?3,?4,?5,?6,?7)");
    while (rows.step())
    {
        bindIdentity(rows, insert);
        if (typeAt(rows, 3) != SQLITE_INTEGER || typeAt(rows, 4) != SQLITE_TEXT)
            invalidMarks();
        const auto slot = rows.integer(3);
        const auto name = rows.text(4);
        if (slot < 0 || slot >= static_cast<std::int64_t>(TrackMarks::kNamedLoopCount) ||
            name.size() > 120 || name.find_first_not_of(' ') == std::string::npos ||
            std::ranges::any_of(name, [](unsigned char c) { return c < 32 || c == 127; }))
            invalidMarks();
        static_cast<void>(library::search::key(name));
        insert.bind(4, slot);
        insert.bind(5, name);
        bindLoop(rows, insert, 5);
        insert.finish();
        insert.reset();
    }
}

struct FileStamp
{
    std::uintmax_t size{};
    fs::file_time_type modified;
    auto operator==(const FileStamp &) const -> bool = default;
};

auto fileStamp(const fs::path &path) -> std::optional<FileStamp>
{
    const auto status = fs::symlink_status(path);
    if (status.type() == fs::file_type::not_found)
        return std::nullopt;
    if (!fs::is_regular_file(status) || fs::hard_link_count(path) != 1)
        throw std::runtime_error("Las marcas requieren archivos normales sin enlaces.");
    return FileStamp{fs::file_size(path), fs::last_write_time(path)};
}

auto withSuffix(fs::path path, const char *suffix) -> fs::path
{
    path += suffix;
    return path;
}

struct InputFiles
{
    fs::path main, wal, shm, journal;

    explicit InputFiles(const fs::path &path)
        : main(path), wal(withSuffix(path, "-wal")), shm(withSuffix(path, "-shm")),
          journal(withSuffix(path, "-journal"))
    {
    }

    auto stamp() const -> std::array<std::optional<FileStamp>, 4>
    {
        return {fileStamp(main), fileStamp(wal), fileStamp(shm), fileStamp(journal)};
    }
};

void verifyWalHeader(const fs::path &main)
{
    // Write and read version bytes in a SQLite header both equal 2 for WAL.
    std::ifstream file(main, std::ios::binary);
    std::array<char, 2> versions{};
    file.seekg(18);
    if (!file.read(versions.data(), static_cast<std::streamsize>(versions.size())) ||
        versions != std::array<char, 2>{2, 2})
        invalidFormat();
}

class PrivateSource
{
  public:
    explicit PrivateSource(const fs::path &parent) : directory(parent / ".marks-source")
    {
        if (!privateDirectory(directory))
            throw std::runtime_error("El espacio temporal de las marcas ya está ocupado.");
    }

    ~PrivateSource()
    {
        std::error_code ignored;
        fs::remove_all(directory, ignored);
    }

    PrivateSource(const PrivateSource &) = delete;
    auto operator=(const PrivateSource &) -> PrivateSource & = delete;

    auto snapshot(const fs::path &source) const -> fs::path
    {
        const InputFiles original{source};
        const auto before = original.stamp();
        if (!before[0])
            throw std::runtime_error("Elige un archivo de marcas válido.");
        if (before[3] || (before[2] && !before[1]))
            throw std::runtime_error("Las marcas tienen una operación pendiente. Cierra DJ Desktop "
                                     "e inténtalo de nuevo.");

        // Opening a WAL database read-only can still create or modify shared-memory files.
        // Let SQLite rebuild its shared-memory index using only the private copies.
        const InputFiles local{directory / "source.sqlite3"};
        fs::copy_file(original.main, local.main);
        if (before[1])
        {
            verifyWalHeader(local.main);
            fs::copy_file(original.wal, local.wal);
        }
        if (before != original.stamp())
            throw std::runtime_error("Las marcas cambiaron durante la copia. Inténtalo de nuevo.");
        return local.main;
    }

    void remove() const { fs::remove_all(directory); }

  private:
    fs::path directory;
};
void rebuild(const fs::path &snapshotFile, const fs::path &newFile)
{
    const auto input = sql::openReadOnly(snapshotFile);
    sqlite3_limit(input.get(), SQLITE_LIMIT_LENGTH, kMaxSqlValueBytes);
    sql::Transaction snapshot(input.get(), false);
    const auto schema = verifyDatabase(input.get());

    static_cast<void>(TrackMemory{newFile});
    const auto output = sql::open(newFile);
    sql::execute(output.get(), "PRAGMA synchronous=FULL");
    sql::Transaction write(output.get());
    copyTrackRows(input.get(), output.get(), schema);
    copyNamedRows(input.get(), output.get());
    verifyDatabase(output.get());
    snapshot.commit();
    write.commit();
}
} // namespace

void copyMarks(const fs::path &source, const fs::path &newFile)
{
    if (fs::symlink_status(newFile).type() != fs::file_type::not_found)
        throw std::runtime_error("La ubicación temporal de las marcas ya está ocupada.");
    const PrivateSource privateSource(newFile.parent_path());
    rebuild(privateSource.snapshot(source), newFile);
    privateSource.remove();
}
} // namespace dj::io
