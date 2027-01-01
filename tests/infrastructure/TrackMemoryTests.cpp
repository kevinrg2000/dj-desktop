#include "infrastructure/TrackMemory.h"

#include "domain/FileAnalysis.h"
#include "infrastructure/MediaInfo.h"

#if defined(__APPLE__)
#include <sys/stat.h>
#endif

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

namespace dj::io
{
namespace
{
namespace sql = library::sql;

constexpr auto kDuration = 92.5;

class MemoryFixture
{
  public:
    MemoryFixture()
    {
        const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
        directory = std::filesystem::temp_directory_path() / ("dj-marks-" + std::to_string(unique));
        REQUIRE(std::filesystem::create_directory(directory));
    }

    ~MemoryFixture()
    {
        std::error_code ignored;
        std::filesystem::remove_all(directory, ignored);
    }

    auto path() const -> std::filesystem::path
    {
        return directory / std::filesystem::path{u8"prueba Ñ"} / "track-marks.sqlite3";
    }

  private:
    std::filesystem::path directory;
};

auto track(std::string_view identity = "disk1:file1") -> library::Track
{
    library::Track result;
    result.identity = identity;
    result.size = 1234;
    result.modified = -34;
    result.rate = 48000;
    result.status = library::Status::available;
    return result;
}

const TrackMarks kFirst{{0., 21.5, std::nullopt, kDuration, 51., 65., 7., 8.},
                        {{33.25, kDuration}}};
const TrackMarks kSecond{{std::nullopt, 7.5, {}, {}, 55., {}, {}, 88.},
                         {{14.5, 14.5 + 1. / 48000.}}};

auto waitForResult(MarkQueue &queue) -> MarkQueue::Result
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    do
    {
        if (const auto result = queue.poll())
            return *result;
        std::this_thread::yield();
    } while (std::chrono::steady_clock::now() < deadline);
    throw std::runtime_error("Timed out waiting for a mark queue result");
}
} // namespace

TEST_CASE("Track memory persists eight positions and the last interval across reopen",
          "[track-memory]")
{
    MemoryFixture files;
    auto first = track("disk1:file Ñ");
    const auto second = track("disk1:file2");
    {
        TrackMemory memory(files.path());
        CHECK(memory.read(first, kDuration) == TrackMarks{});
        memory.save(first, kDuration, kFirst);
        memory.save(second, kDuration, kSecond);
    }
    {
        TrackMemory reopened(files.path());
        first.path = "moved somewhere/other name.wav";
        first.id = 999;
        CHECK(reopened.read(first, kDuration) == kFirst);
        CHECK(reopened.read(second, kDuration) == kSecond);
        auto changed = kFirst;
        changed.cues[1].reset();
        changed.cues[7].reset();
        changed.loop.reset();
        reopened.save(first, kDuration, changed);
        CHECK(reopened.read(first, kDuration) == changed);
        reopened.save(first, kDuration, {});
    }
    TrackMemory reopened(files.path());
    CHECK(reopened.read(first, kDuration) == TrackMarks{});
    CHECK(reopened.read(second, kDuration) == kSecond);
}

TEST_CASE("Replacing the source revision does not inherit or overwrite other marks",
          "[track-memory]")
{
    TrackMemory memory(":memory:");
    const auto original = track();
    memory.save(original, kDuration, kFirst);
    auto changed = original;
    ++changed.size;
    CHECK(memory.read(changed, kDuration) == TrackMarks{});
    changed = original;
    ++changed.modified;
    CHECK(memory.read(changed, kDuration) == TrackMarks{});
    memory.save(changed, kDuration, kSecond);
    CHECK(memory.read(changed, kDuration) == kSecond);
    CHECK(memory.read(original, kDuration) == kFirst);
}

TEST_CASE("Track memory rejects invalid positions and leaves previous marks available",
          "[track-memory]")
{
    TrackMemory memory(":memory:");
    const auto source = track();
    memory.save(source, kDuration, kFirst);

    SECTION("invalid sources are not written")
    {
        CHECK(memory.read(track(""), kDuration) == TrackMarks{});
        CHECK_THROWS_AS(memory.save(track(""), kDuration, kFirst), std::invalid_argument);
        CHECK_THROWS_AS(memory.save(source, 0., kFirst), std::invalid_argument);
    }
    SECTION("positions must be finite and within the track")
    {
        for (double invalid : {-1., kDuration + 0.001, std::numeric_limits<double>::infinity(),
                               std::numeric_limits<double>::quiet_NaN()})
        {
            auto marks = kFirst;
            marks.cues[7] = invalid;
            CHECK_THROWS_AS(memory.save(source, kDuration, marks), std::invalid_argument);
        }
    }
    SECTION("loops must span at least one source frame")
    {
        for (const auto &interval :
             {std::pair{12., 5.}, std::pair{12., 12.}, std::pair{12., 12. + .1 / source.rate}})
        {
            auto marks = kFirst;
            marks.loop = interval;
            CHECK_THROWS_AS(memory.save(source, kDuration, marks), std::invalid_argument);
        }
    }
    CHECK(memory.read(source, kDuration) == kFirst);
}

TEST_CASE("Track memory reports malformed rows and preserves data on a blocked write",
          "[track-memory]")
{
    MemoryFixture files;
    TrackMemory memory(files.path());
    const auto source = track();
    memory.save(source, kDuration, kFirst);
    const auto connection = sql::open(files.path());
    SECTION("reject corrupt positions on read")
    {
        sql::execute(connection.get(), "UPDATE track_marks SET cue0=-42");
        CHECK_THROWS_AS(memory.read(source, kDuration), std::runtime_error);
    }
    SECTION("leave other values untouched when the update fails")
    {
        {
            sql::Transaction writer(connection.get());
            CHECK_THROWS_AS(memory.save(source, kDuration, kSecond), std::runtime_error);
        }
        CHECK(memory.read(source, kDuration) == kFirst);
        memory.save(source, kDuration, kSecond);
        CHECK(memory.read(source, kDuration) == kSecond);
    }
}

TEST_CASE("Track memory refuses existing files with another schema", "[track-memory]")
{
    MemoryFixture files;
    const auto file = files.path();
    std::filesystem::create_directories(file.parent_path());
    SECTION("another SQLite format")
    {
        const auto connection = sql::open(file);
        sql::execute(connection.get(),
                     "CREATE TABLE existing(value INTEGER); INSERT INTO existing VALUES(42)");
        CHECK_THROWS_AS(TrackMemory(file), std::runtime_error);
        sql::Statement row(connection.get(), "SELECT value FROM existing");
        REQUIRE(row.step());
        CHECK(row.integer(0) == 42);
    }
    SECTION("future version")
    {
        const auto source = track();
        TrackMemory memory(file);
        memory.save(source, kDuration, kFirst);
        const auto connection = sql::open(file);
        sql::execute(connection.get(), "PRAGMA user_version=6");
        CHECK_THROWS_AS(TrackMemory(file), std::runtime_error);
        sql::Statement row(connection.get(), "PRAGMA user_version");
        REQUIRE(row.step());
        CHECK(row.integer(0) == 6);
        CHECK(memory.read(source, kDuration) == kFirst);
    }
    SECTION("damaged or non database bytes")
    {
        const std::string fixture = "isolated fixture with no SQLite header";
        {
            std::ofstream output(file, std::ios::binary);
            REQUIRE(static_cast<bool>(output << fixture));
        }
        CHECK_THROWS_AS(TrackMemory(file), std::runtime_error);
        std::ifstream input(file, std::ios::binary);
        const std::string restored{std::istreambuf_iterator<char>(input),
                                   std::istreambuf_iterator<char>()};
        CHECK(restored == fixture);
    }
}

TEST_CASE("Track memory upgrades legacy marks once and rolls back an incomplete migration",
          "[track-memory]")
{
    MemoryFixture files;
    const auto file = files.path();
    std::filesystem::create_directories(file.parent_path());
    const auto connection = sql::open(file);
    sql::execute(connection.get(), R"SQL(
        CREATE TABLE track_marks(
            identity TEXT NOT NULL CHECK(length(identity)>0),
            size INTEGER NOT NULL CHECK(size>=0),
            modified INTEGER NOT NULL,
            cue0 REAL, cue1 REAL, cue2 REAL, cue3 REAL,
            loop_start REAL, loop_end REAL,
            PRIMARY KEY(identity,size,modified),
            CHECK((loop_start IS NULL AND loop_end IS NULL) OR
                (loop_start IS NOT NULL AND loop_end IS NOT NULL AND loop_end>loop_start))
        ) STRICT, WITHOUT ROWID;
        INSERT INTO track_marks VALUES ('disk1:file1',1234,-34,0,21.5,NULL,92.5,33.25,92.5);
        PRAGMA application_id=0x444a544d;
        PRAGMA user_version=1;
    )SQL");
    SECTION("legacy positions and interval survive and new positions start empty")
    {
        const auto source = track();
        const TrackMarks legacy{{0., 21.5, std::nullopt, kDuration}, {{33.25, kDuration}}};
        {
            TrackMemory memory(file);
            CHECK(memory.read(source, kDuration) == legacy);
            memory.save(source, kDuration, kFirst);
        }
        TrackMemory reopened(file);
        CHECK(reopened.read(source, kDuration) == kFirst);
        sql::Statement version(connection.get(), "PRAGMA user_version");
        REQUIRE(version.step());
        CHECK(version.integer(0) == 5);
    }
    SECTION("a failed schema change leaves the previous schema and data available")
    {
        sql::execute(connection.get(), "ALTER TABLE track_marks ADD COLUMN cue5 REAL");
        CHECK_THROWS_AS(TrackMemory(file), std::runtime_error);
        sql::Statement version(connection.get(), "PRAGMA user_version");
        REQUIRE(version.step());
        CHECK(version.integer(0) == 1);
        sql::Statement columns(connection.get(),
                               "SELECT count(*) FROM pragma_table_info('track_marks') "
                               "WHERE name IN ('cue4','cue6','cue7')");
        REQUIRE(columns.step());
        CHECK(columns.integer(0) == 0);
        sql::Statement original(connection.get(), "SELECT cue3,loop_start FROM track_marks");
        REQUIRE(original.step());
        CHECK(original.real(0) == kDuration);
        CHECK(original.real(1) == 33.25);
    }
}

TEST_CASE("Mark queue reserves result slots and delivers tickets in order", "[track-memory]")
{
    constexpr std::uint64_t kCapacity = 64;
    MarkQueue queue(":memory:");
    const auto source = std::make_shared<const library::Track>(track());
    CHECK(queue.submit({}, kDuration) == 0);
    CHECK(queue.submit(source, kDuration, {}, TrackMarks::kTransitionMask << 1U) == 0);
    for (std::uint64_t ticket = 1; ticket <= kCapacity; ++ticket)
        REQUIRE(queue.submit(source, kDuration) == ticket);
    CHECK(queue.submit(source, kDuration) == 0);
    for (std::uint64_t ticket = 1; ticket <= kCapacity; ++ticket)
    {
        const auto result = waitForResult(queue);
        CHECK(result.ticket == ticket);
        CHECK(result.success);
        CHECK(result.marks == TrackMarks{});
        if (ticket == 1)
            CHECK(queue.submit(source, kDuration, {}, 0) == kCapacity + 1);
    }
    CHECK(waitForResult(queue).ticket == kCapacity + 1);
    CHECK_FALSE(queue.poll().has_value());
}

TEST_CASE("Mark queue merges sparse edits and drains them when closed", "[track-memory]")
{
    MemoryFixture files;
    const auto source = std::make_shared<const library::Track>(track());
    {
        TrackMemory memory(files.path());
        memory.save(*source, kDuration, kFirst);
    }
    {
        MarkQueue queue(files.path());
        REQUIRE(queue.submit(source, kDuration) == 1);
        REQUIRE(queue.submit(source, kDuration, kSecond, 1U << 1U) == 2);
        REQUIRE(queue.submit(source, kDuration, {}, 1U) == 3);
        REQUIRE(queue.submit(source, kDuration, kSecond, 1U << 8U) == 4);
        REQUIRE(queue.submit(source, kDuration, {}, 1U << 1U) == 5);
        REQUIRE(queue.submit(source, kDuration, kSecond, 1U << 1U) == 6);
        REQUIRE(queue.submit(source, kDuration, {}, 1U << 4U) == 7);
        REQUIRE(queue.submit(source, kDuration, {}, 1U << 7U) == 8);
        REQUIRE(queue.submit(source, kDuration, kSecond, 1U << 7U) == 9);
        const auto first = waitForResult(queue);
        CHECK(first.ticket == 1);
        CHECK(first.success);
        CHECK(first.marks == kFirst);
        const auto existingCue = waitForResult(queue);
        CHECK(existingCue.ticket == 2);
        CHECK(existingCue.success);
        CHECK(existingCue.marks == kFirst);
        // Pending writes complete even without consuming their results.
    }
    TrackMemory reopened(files.path());
    auto expected = kFirst;
    expected.cues[0].reset();
    expected.cues[1] = kSecond.cues[1];
    expected.cues[4].reset();
    expected.cues[7] = kSecond.cues[7];
    expected.loop = kSecond.loop;
    CHECK(reopened.read(*source, kDuration) == expected);
}

TEST_CASE("Named loops reopen independently of other marks and revisions", "[track-memory]")
{
    MemoryFixture files;
    auto source = track();
    TrackMarks named;
    named.named = {NamedLoop{"Entrada", 3., 4.}, NamedLoop{"Ñ", 35., 39.},
                   NamedLoop{"Final", 88., kDuration}, NamedLoop{"Muestra", 0., 1. / source.rate}};
    {
        TrackMemory store(files.path());
        store.save(source, kDuration, named);
    }
    TrackMemory store(files.path());
    CHECK(store.read(source, kDuration) == named);
    auto changed = source;
    ++changed.modified;
    CHECK(store.read(changed, kDuration) == TrackMarks{});
    const auto preserved = named;
    named.named[2].reset();
    named.named[0]->name = "Inicio";
    store.save(source, kDuration, named);
    CHECK(store.read(source, kDuration) == named);
    store.save(changed, kDuration, preserved);
    store.save(source, kDuration, {});
    CHECK(store.read(source, kDuration) == TrackMarks{});
    CHECK(store.read(changed, kDuration) == preserved);
}

TEST_CASE("Named loop edits preserve previous marks on invalid or failed batch", "[track-memory]")
{
    MemoryFixture files;
    const auto source = track();
    TrackMemory store(files.path());
    auto marks = kFirst;
    marks.named[0] = NamedLoop{"Inicio", 1., 2.};
    store.save(source, kDuration, marks);
    SECTION("boundaries must pass both rounding rules")
    {
        for (const auto &value : {NamedLoop{"X", 1., kDuration + .0001},
                                  NamedLoop{"X", std::numeric_limits<double>::quiet_NaN(), 2.},
                                  NamedLoop{" ", 1., 2.}, NamedLoop{std::string(121, 'a'), 1., 2.},
                                  NamedLoop{"X", 1. + .2 / source.rate, 1. + .7 / source.rate},
                                  NamedLoop{"X", 1. - .1 / source.rate, 1. + .4 / source.rate}})
        {
            auto bad = marks;
            bad.named[0] = value;
            CHECK_THROWS_AS(store.save(source, kDuration, bad), std::invalid_argument);
        }
    }
    SECTION("failure after named row writes rolls back every change")
    {
        const auto db = sql::open(files.path());
        sql::execute(db.get(), "CREATE TRIGGER refuse_update BEFORE UPDATE ON track_marks "
                               "BEGIN SELECT RAISE(ABORT,'fixture'); END");
        auto changed = marks;
        changed.named[0]->name = "Cambiado";
        changed.cues[0] = 15.;
        CHECK_THROWS_AS(store.save(source, kDuration, changed), std::runtime_error);
    }
    CHECK(store.read(source, kDuration) == marks);
}

TEST_CASE("Mark worker edits named slots without overwriting cues or last loop", "[track-memory]")
{
    MemoryFixture files;
    const auto source = std::make_shared<const library::Track>(track());
    {
        TrackMemory store(files.path());
        store.save(*source, kDuration, kFirst);
    }
    auto submitted = kSecond;
    submitted.named[0] = NamedLoop{"Primero", 8., 12.};
    submitted.named[3] = NamedLoop{"Último", 35., 37.};
    {
        MarkQueue queue(files.path());
        REQUIRE(queue.submit(source, kDuration, submitted, TrackMarks::namedLoopBit(3)) == 1);
        REQUIRE(queue.submit(source, kDuration, submitted, TrackMarks::namedLoopBit(0)) == 2);
        REQUIRE(queue.submit(source, kDuration, {}, TrackMarks::namedLoopBit(3)) == 3);
        const auto result = waitForResult(queue);
        CHECK(result.ticket == 1);
        REQUIRE(result.success);
        CHECK(result.marks.named[3] == submitted.named[3]);
        CHECK_FALSE(result.marks.named[0]);
    }
    auto expected = kFirst;
    expected.named[0] = submitted.named[0];
    TrackMemory store(files.path());
    CHECK(store.read(*source, kDuration) == expected);
}

TEST_CASE("Version 2 marks migration keeps a backup with committed WAL data", "[track-memory]")
{
    MemoryFixture files;
    const auto source = track();
    {
        TrackMemory store(files.path());
        store.save(source, kDuration, kFirst);
    }
    const auto legacy = sql::open(files.path());
    sql::execute(legacy.get(), "PRAGMA journal_mode=WAL; PRAGMA wal_autocheckpoint=0; "
                               "ALTER TABLE track_marks DROP COLUMN suppressed_cues;"
                               "ALTER TABLE track_marks DROP COLUMN transition_exit;"
                               "ALTER TABLE track_marks DROP COLUMN transition_entry;"
                               "DROP TABLE named_loops; PRAGMA user_version=2; "
                               "UPDATE track_marks SET cue0=9;");
    {
        TrackMemory migrated(files.path());
        auto expected = kFirst;
        expected.cues[0] = 9.;
        CHECK(migrated.read(source, kDuration) == expected);
    }
    auto backupDirectory = files.path();
    backupDirectory += ".before-v5";
    const auto old = sql::openReadOnly(backupDirectory / files.path().filename());
    sql::Statement version(old.get(), "PRAGMA user_version");
    REQUIRE(version.step());
    CHECK(version.integer(0) == 2);
    sql::Statement cue(old.get(), "SELECT cue0 FROM track_marks");
    REQUIRE(cue.step());
    CHECK(cue.real(0) == 9.);
}

TEST_CASE("Transition marks persist independently of cues, loops and source revisions",
          "[track-memory]")
{
    MemoryFixture files;
    const auto source = std::make_shared<const library::Track>(track());
    auto original = kFirst;
    original.named[2] = NamedLoop{"Loop", 4., 8.};
    {
        TrackMemory memory(files.path());
        memory.save(*source, kDuration, original);
    }
    MarkQueue queue(files.path());
    const auto edit = [&](const TrackMarks &marks, unsigned mask)
    {
        const auto ticket = queue.submit(source, kDuration, marks, mask);
        REQUIRE(ticket != 0);
        auto result = waitForResult(queue);
        REQUIRE(result.ticket == ticket);
        return result;
    };
    const TrackMarks pair{.entry = 0., .exit = kDuration};
    auto expected = original;
    expected.entry = pair.entry;
    expected.exit = pair.exit;
    auto result = edit(pair, TrackMarks::kTransitionMask);
    CHECK(result.success);
    CHECK(result.marks == expected);

    for (const auto &invalid :
         {TrackMarks{.entry = -1.}, TrackMarks{.exit = kDuration + 1.},
          TrackMarks{.entry = 8., .exit = 8.}, TrackMarks{.entry = 8., .exit = 7.},
          TrackMarks{.entry = std::numeric_limits<double>::quiet_NaN()},
          TrackMarks{.exit = std::numeric_limits<double>::infinity()}})
        CHECK(!edit(invalid, TrackMarks::kTransitionMask).success);

    TrackMemory reader(files.path());
    CHECK(reader.read(*source, kDuration) == expected);
    auto revision = *source;
    ++revision.modified;
    CHECK(reader.read(revision, kDuration) == TrackMarks{});

    result = edit({}, 1U);
    expected.cues[0].reset();
    CHECK(result.success);
    CHECK(result.marks == expected);
    result = edit(TrackMarks{.exit = 32.}, TrackMarks::kTransitionMask);
    expected.entry.reset();
    expected.exit = 32.;
    CHECK(result.success);
    CHECK(result.marks == expected);
    result = edit({}, TrackMarks::kTransitionMask);
    expected.exit.reset();
    CHECK(result.success);
    CHECK(reader.read(*source, kDuration) == expected);
}

TEST_CASE("Version 3 marks migration preserves named loops and legacy cues", "[track-memory]")
{
    MemoryFixture files;
    const auto source = track();
    auto expected = kFirst;
    expected.named[2] = NamedLoop{"Loop", 4., 8.};
    {
        TrackMemory memory(files.path());
        memory.save(source, kDuration, expected);
    }
    {
        const auto legacy = sql::open(files.path());
        sql::execute(legacy.get(), "ALTER TABLE track_marks DROP COLUMN suppressed_cues;"
                                   "ALTER TABLE track_marks DROP COLUMN transition_exit;"
                                   "ALTER TABLE track_marks DROP COLUMN transition_entry;"
                                   "PRAGMA user_version=3");
    }
    TrackMemory migrated(files.path());
    CHECK(migrated.read(source, kDuration) == expected);
    auto archived = files.path();
    archived += ".before-v5";
    const auto backup = sql::openReadOnly(archived / files.path().filename());
    sql::Statement version(backup.get(), "PRAGMA user_version");
    REQUIRE(version.step());
    CHECK(version.integer(0) == 3);
    sql::Statement loop(backup.get(), "SELECT name,start,end FROM named_loops WHERE slot=2");
    REQUIRE(loop.step());
    CHECK(loop.text(0) == "Loop");
    CHECK(loop.real(1) == 4.);
    CHECK(loop.real(2) == 8.);
}

TEST_CASE("An isolated transition mark survives without other marks", "[track-memory]")
{
    MemoryFixture files;
    const auto source = track();
    {
        TrackMemory memory(files.path());
        memory.save(source, kDuration, TrackMarks{.entry = 0.});
    }
    TrackMemory reopened(files.path());
    CHECK(reopened.read(source, kDuration) == TrackMarks{.entry = 0.});
    reopened.save(source, kDuration, TrackMarks{.entry = 1., .exit = kDuration});
    CHECK(reopened.read(source, kDuration / 2.) == TrackMarks{.entry = 1.});
    reopened.save(source, kDuration, {});
    CHECK(reopened.read(source, kDuration) == TrackMarks{});
    const auto db = sql::openReadOnly(files.path());
    sql::Statement rows(db.get(), "SELECT count(*) FROM track_marks");
    REQUIRE(rows.step());
    CHECK(rows.integer(0) == 0);
}

TEST_CASE("File cues fill only empty slots with positions inside the track", "[track-memory]")
{
    TrackMemory memory(":memory:");
    auto source = track();
    auto tags = std::make_shared<library::FileAnalysis>();
    tags->cues = {library::FileCue{0., "Intro", 0x77AA88U},
                  library::FileCue{20., "Local wins here", {}},
                  library::FileCue{-1., "", {}},
                  library::FileCue{std::numeric_limits<double>::infinity(), "", {}},
                  library::FileCue{std::numeric_limits<double>::quiet_NaN(), "", {}},
                  library::FileCue{kDuration + 0.001, "", {}},
                  library::FileCue{kDuration, "", {}}};
    auto local = TrackMarks{};
    local.cues[1] = 12.;
    memory.save(source, kDuration, local);
    source.fileTags = tags;
    auto expected = local;
    expected.cues[0] = 0.;
    expected.cues[6] = kDuration;
    expected.importedCues = 1U | (1U << 6U);
    CHECK(memory.read(source, kDuration) == expected);
    memory.save(source, kDuration, expected);
    source.fileTags.reset();
    CHECK(memory.read(source, kDuration) == local);
}

TEST_CASE("Sparse cue edits preserve external provenance and suppress Shift-deleted slots",
          "[track-memory]")
{
    MemoryFixture files;
    auto source = track();
    auto tags = std::make_shared<library::FileAnalysis>();
    tags->cues[0] = library::FileCue{5., "Intro", 0x77AA88U};
    tags->cues[4] = library::FileCue{40., "Final", {}};
    source.fileTags = tags;
    const auto taggedTrack = std::make_shared<const library::Track>(source);
    source.fileTags.reset();
    const auto plainTrack = std::make_shared<const library::Track>(source);
    {
        MarkQueue queue(files.path());
        const auto edit = [&](const auto &track, const TrackMarks &marks, unsigned dirty)
        {
            const auto ticket = queue.submit(track, kDuration, marks, dirty);
            REQUIRE(ticket != 0);
            const auto result = waitForResult(queue);
            REQUIRE(result.ticket == ticket);
            REQUIRE(result.success);
            return result.marks;
        };
        // An explicit deletion can arrive before the first read with tags.
        CHECK(edit(plainTrack, {}, 1U) == TrackMarks{});
        TrackMarks replacement;
        replacement.cues[4] = 60.;
        CHECK(edit(taggedTrack, replacement, 1U << 4U).cues[4] == 40.);
        replacement.cues[1] = 12.;
        replacement.loop.emplace(5., 7.);
        const auto edited = edit(taggedTrack, replacement, (1U << 8U) | (1U << 1U));
        CHECK_FALSE(edited.cues[0]);
        CHECK(edited.cues[1] == 12.);
        CHECK(edited.cues[4] == 40.);
        CHECK(edited.importedCues == (1U << 4U));
    }
    TrackMemory reopened(files.path());
    auto local = reopened.read(source, kDuration);
    CHECK(local.cues[1] == 12.);
    CHECK_FALSE(local.cues[4]);
    CHECK(local.loop == std::pair{5., 7.});
    CHECK(local.importedCues == 0U);
    source.fileTags = tags;
    CHECK_FALSE(reopened.read(source, kDuration).cues[0]);
    ++source.modified;
    CHECK(reopened.read(source, kDuration).cues[0] == 5.);
}
TEST_CASE("Rekey preserves local marks and cue suppressions across reopen", "[track-memory]")
{
    MemoryFixture files;
    auto legacy = track();
    legacy.path = "fixtures/silence.wav";
    auto current = legacy;
    current.identity = "stable:file1";
    auto tags = std::make_shared<library::FileAnalysis>();
    tags->cues[2] = library::FileCue{5., "Suppressed", {}};
    auto expected = kFirst;
    expected.named[0] = NamedLoop{"Inicio", 2., 4.};
    expected.named[3] = NamedLoop{"Final", 88., kDuration};
    expected.entry = 1.;
    expected.exit = 92.;
    auto otherRevision = legacy;
    ++otherRevision.modified;
    auto otherSize = current;
    ++otherSize.size;
    {
        TrackMemory memory(files.path());
        memory.save(legacy, kDuration, expected);
        memory.save(otherRevision, kDuration, kSecond);
        memory.save(otherSize, kDuration, kSecond);
    }
    {
        MarkQueue queue(files.path());
        REQUIRE(queue.submit(std::make_shared<const library::Track>(legacy), kDuration, {},
                             1U << 2U) != 0);
        REQUIRE(waitForResult(queue).success);
    }
    {
        TrackMemory memory(files.path());
        REQUIRE(memory.rekey(legacy, current));
    }
    TrackMemory reopened(files.path());
    REQUIRE(reopened.rekey(legacy, current));
    CHECK(reopened.read(legacy, kDuration) == TrackMarks{});
    CHECK(reopened.read(otherRevision, kDuration) == kSecond);
    CHECK(reopened.read(otherSize, kDuration) == kSecond);
    current.fileTags = tags;
    CHECK(reopened.read(current, kDuration) == expected);
    legacy.fileTags = tags;
    CHECK(reopened.read(legacy, kDuration).cues[2] == 5.);
}

TEST_CASE("Rekey requires matching source revisions and distinct nonempty identities",
          "[track-memory]")
{
    auto legacy = track();
    legacy.path = "fixtures/silence.wav";
    auto current = legacy;
    current.identity = "stable:file1";
    TrackMemory memory(":memory:");
    memory.save(legacy, kDuration, kFirst);

    SECTION("path mismatch") { current.path = "fixtures/other.wav"; }
    SECTION("size mismatch") { ++current.size; }
    SECTION("modification mismatch") { ++current.modified; }
    SECTION("same identity") { current.identity = legacy.identity; }
    SECTION("missing legacy identity")
    {
        auto missing = legacy;
        missing.identity.clear();
        CHECK_FALSE(memory.rekey(missing, current));
        CHECK(memory.read(legacy, kDuration) == kFirst);
        CHECK(memory.read(current, kDuration) == TrackMarks{});
        return;
    }
    SECTION("missing current identity") { current.identity.clear(); }

    CHECK_FALSE(memory.rekey(legacy, current));
    CHECK(memory.read(legacy, kDuration) == kFirst);
    if (current.identity != legacy.identity)
        CHECK(memory.read(current, kDuration) == TrackMarks{});
}

TEST_CASE("Rekey handles named-only rows and rejects collisions across either table",
          "[track-memory]")
{
    const auto legacy = track();
    const auto current = track("stable:file1");
    TrackMemory memory(":memory:");
    TrackMarks namedOnly;
    namedOnly.named[1] = NamedLoop{"Loop", 4., 8.};

    SECTION("named-only source moves")
    {
        memory.save(legacy, kDuration, namedOnly);
        REQUIRE(memory.rekey(legacy, current));
        CHECK(memory.read(legacy, kDuration) == TrackMarks{});
        CHECK(memory.read(current, kDuration) == namedOnly);
    }
    SECTION("destination marks prevent moving named-only source")
    {
        memory.save(legacy, kDuration, namedOnly);
        memory.save(current, kDuration, kFirst);
        CHECK_FALSE(memory.rekey(legacy, current));
        CHECK(memory.read(legacy, kDuration) == namedOnly);
        CHECK(memory.read(current, kDuration) == kFirst);
    }
    SECTION("destination named loops prevent moving source marks")
    {
        memory.save(legacy, kDuration, kFirst);
        memory.save(current, kDuration, namedOnly);
        CHECK_FALSE(memory.rekey(legacy, current));
        CHECK(memory.read(legacy, kDuration) == kFirst);
        CHECK(memory.read(current, kDuration) == namedOnly);
    }
    SECTION("destination named loops in a different slot also collide")
    {
        TrackMarks otherLoop;
        otherLoop.named[2] = NamedLoop{"Otro", 12., 15.};
        memory.save(legacy, kDuration, namedOnly);
        memory.save(current, kDuration, otherLoop);
        CHECK_FALSE(memory.rekey(legacy, current));
        CHECK(memory.read(legacy, kDuration) == namedOnly);
        CHECK(memory.read(current, kDuration) == otherLoop);
    }
}

TEST_CASE("Rekey rolls back both tables if the second update fails", "[track-memory]")
{
    MemoryFixture files;
    const auto legacy = track();
    const auto current = track("stable:file1");
    TrackMemory memory(files.path());
    auto marks = kFirst;
    marks.named[0] = NamedLoop{"Inicio", 2., 4.};
    memory.save(legacy, kDuration, marks);
    const auto db = sql::open(files.path());
    sql::execute(db.get(), "CREATE TRIGGER refuse_rekey BEFORE UPDATE OF identity ON named_loops "
                           "BEGIN SELECT RAISE(ABORT,'fixture'); END");

    CHECK_THROWS_AS(memory.rekey(legacy, current), std::runtime_error);
    CHECK(memory.read(legacy, kDuration) == marks);
    CHECK(memory.read(current, kDuration) == TrackMarks{});

    sql::execute(db.get(), "DROP TRIGGER refuse_rekey");
    REQUIRE(memory.rekey(legacy, current));
    CHECK(memory.read(legacy, kDuration) == TrackMarks{});
    CHECK(memory.read(current, kDuration) == marks);
}

#if defined(__APPLE__)
TEST_CASE("Temporary track marks require the entire old device key", "[track-memory][remount]")
{
    MemoryFixture files;
    const auto path = files.path().parent_path().parent_path() / "temporary.wav";
    std::ofstream(path, std::ios::binary) << "stamp only";
    auto source = library::inspect(path.string(), false);
    REQUIRE(source.identity.starts_with("mac1:"));
    source.rate = 48000;
    struct stat info{};
    REQUIRE(lstat(path.c_str(), &info) == 0);
    auto old = source;
    old.identity = std::to_string(info.st_dev) + source.identity.substr(41);
    TrackMarks saved;
    saved.cues[2] = 1.25;
    bool migrate = true;
    SECTION("exact match") {}
    SECTION("same inode on a different mount")
    {
        old.identity = std::to_string(info.st_dev + 1LL) + source.identity.substr(41);
        migrate = false;
    }
    SECTION("the file changed after loading")
    {
        std::ofstream(path, std::ios::app) << "modified";
        migrate = false;
    }
    SECTION("the file is gone")
    {
        REQUIRE(std::filesystem::remove(path));
        migrate = false;
    }
    {
        TrackMemory memory(files.path());
        memory.save(old, kDuration, saved);
    }
    {
        MarkQueue queue(files.path());
        REQUIRE(queue.submit(std::make_shared<const library::Track>(source), kDuration));
        const auto result = waitForResult(queue);
        REQUIRE(result.success);
        CHECK(result.marks == (migrate ? saved : TrackMarks{}));
    }
    TrackMemory memory(files.path());
    CHECK(memory.read(old, kDuration) == (migrate ? TrackMarks{} : saved));
    CHECK(memory.read(source, kDuration) == (migrate ? saved : TrackMarks{}));
}
#endif
} // namespace dj::io
