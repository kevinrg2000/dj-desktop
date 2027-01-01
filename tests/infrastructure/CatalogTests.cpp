#include "infrastructure/catalog/Catalog.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <fstream>
#include <limits>
#include <stdexcept>

#ifndef _WIN32
#include <csignal>
#include <cstdlib>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace dj::library
{
namespace
{
class LocalCatalog
{
  public:
    LocalCatalog()
    {
        const auto base = std::filesystem::temp_directory_path();
        const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
        directory = base / ("dj-catalog-" + std::to_string(unique));
        if (!std::filesystem::create_directory(directory))
            throw std::runtime_error("Could not create isolated catalog fixture");
    }

    ~LocalCatalog()
    {
        std::error_code ignored;
        std::filesystem::remove_all(directory, ignored);
    }

    auto path() const -> std::filesystem::path { return directory / "library.sqlite3"; }

    auto track(std::string_view name) const -> Track
    {
        const std::filesystem::path local(std::u8string(name.begin(), name.end()));
        const auto utf8 = (directory / local).u8string();
        Track result;
        result.path.assign(utf8.begin(), utf8.end());
        result.size = 321;
        result.modified = 12;
        result.rate = 48000;
        result.seconds = 92.5;
        result.status = Status::available;
        return result;
    }

  private:
    std::filesystem::path directory;
};

auto bytes(const std::filesystem::path &path) -> std::string
{
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

auto ids(const Page &page) -> std::vector<Id>
{
    std::vector<Id> result;
    for (const auto &track : page.rows)
        result.push_back(track.id);
    return result;
}

auto schema(sqlite3 *db) -> Id
{
    sql::Statement statement(db, "PRAGMA user_version");
    REQUIRE(statement.step());
    return statement.integer(0);
}
} // namespace

TEST_CASE("Catalog preserves explicit references and search indexes across reopen", "[catalog]")
{
    LocalCatalog local;
    auto first = local.track("A/Río Ñ.wav");
    first.identity = "disk1/file1";
    first.title = "Presentación";
    first.artist = "Delta Sur";
    first.album = "Tránsito";
    first.genre = "Electrónica";
    auto alternate = local.track("B/Río Ñ.wav");
    alternate.identity = first.identity;
    Id original{};
    {
        Catalog db(local.path());
        REQUIRE(db.add({first, alternate}) == 1);
        REQUIRE_FALSE(db.find(alternate.path).has_value());
        alternate.identity = "disk1/file2";
        REQUIRE(db.add({alternate}) == 1);
        REQUIRE(db.add({first}) == 0);
        original = db.find(first.path).value().id;
        db.favorite(original, true);
        db.status(original, 2, Status::missing);
        REQUIRE(db.find(first.path)->status == Status::available);
    }
    Catalog db(local.path());
    Query query;
    query.text = "RI\xcc\x81O N\xcc\x83";
    REQUIRE(db.page(query).total == 2);
    query.favorites = true;
    REQUIRE(ids(db.page(query)) == std::vector<Id>{original});
    query = {};
    query.text = "\"del\" transit-elec";
    REQUIRE(ids(db.page(query)) == std::vector<Id>{original});
    query.text = "OR";
    REQUIRE(db.page(query).total == 0);
    query.text = "— ‘?!’";
    REQUIRE(db.page(query).total == 0);
    query.text = "rio n";
    const auto sources = db.sources();
    REQUIRE(sources.total == 2);
    REQUIRE(sources.favorites == 1);
    REQUIRE(sources.folders.size() == 2);
    query.folder = sources.folders.at(1);
    REQUIRE(db.page(query).total == 1);
    query.folder = local.path().parent_path().string();
    REQUIRE(db.page(query).total == 0);
    REQUIRE(db.batch(original, 100).size() == 1);
}

TEST_CASE("Playlist occurrences persist independently through filtered removal and reordering",
          "[catalog]")
{
    LocalCatalog local;
    const auto first = local.track("Elegida.wav");
    const auto second = local.track("Siguiente.wav");
    Id list{};
    Id chosen{};
    Id alternate{};
    {
        Catalog db(local.path());
        REQUIRE(db.add({first, second}) == 2);
        chosen = db.find(first.path)->id;
        alternate = db.find(second.path)->id;
        list = db.create("Sesión de prueba");
        REQUIRE_THROWS(db.create("SESIO\xcc\x81N DE PRUEBA"));
        REQUIRE_THROWS(db.create("  "));
        db.append(list, chosen);
        db.append(list, alternate);
        db.append(list, chosen);
    }
    Catalog db(local.path());
    Query query;
    query.playlist = list;
    REQUIRE(ids(db.page(query)) == std::vector<Id>{chosen, alternate, chosen});
    query.text = "ele";
    const auto matches = db.page(query);
    REQUIRE(matches.rows.size() == 2);
    REQUIRE(matches.rows.front().item != matches.rows.back().item);
    db.drop(matches.rows.back().item);
    query.text.clear();
    REQUIRE(ids(db.page(query)) == std::vector<Id>{chosen, alternate});
    db.move(db.page(query).rows.back().item, -1);
    REQUIRE(ids(db.page(query)) == std::vector<Id>{alternate, chosen});
    db.rename(list, "Tarde");
    REQUIRE(db.sources().lists.front().name == "Tarde");
    db.erase(list);
    REQUIRE(db.sources().lists.empty());
    REQUIRE(db.page({}).total == 2);
}

TEST_CASE("Catalog saves both decks atomically and preserves a previous session on error",
          "[catalog]")
{
    LocalCatalog local;
    const auto first = local.track("A.wav");
    const auto second = local.track("B.wav");
    {
        Catalog db(local.path());
        REQUIRE(db.add({first, second}) == 2);
        const auto a = db.find(first.path).value();
        const auto b = db.find(second.path).value();
        db.save(Memory{Saved{a, 42, 48000, a.revision}, Saved{b, 84, 48000, b.revision}});
        db.status(b.id, b.revision, Status::missing);
        REQUIRE_THROWS(
            db.save(Memory{Saved{a, 200, 48000, a.revision}, Saved{b, 300, 48000, b.revision}}));
        REQUIRE_THROWS(db.save(Memory{
            Saved{a, 15, std::numeric_limits<double>::infinity(), a.revision}, std::nullopt}));
    }
    Catalog db(local.path());
    const auto saved = db.sources().saved;
    REQUIRE(saved[0]->frame == 42);
    REQUIRE(saved[1]->frame == 84);
    REQUIRE(saved[1]->track.status == Status::missing);
    db.remove(saved[1]->track.id);
    REQUIRE_FALSE(db.sources().saved[1].has_value());
    db.save({});
    REQUIRE_FALSE(db.sources().saved[0].has_value());
    REQUIRE(db.find(first.path).has_value());
}

TEST_CASE(
    "Relinking a moved source keeps the revision and replacement invalidates a saved position",
    "[catalog]")
{
    LocalCatalog local;
    auto old = local.track("old.wav");
    old.identity = "source-1";
    Catalog db(local.path());
    REQUIRE(db.add({old}) == 1);
    const auto original = db.find(old.path).value();
    const auto list = db.create("Lista");
    db.append(list, original.id);
    db.favorite(original.id, true);
    db.save(Memory{Saved{original, 42, 48000, original.revision}, std::nullopt});
    auto moved = local.track("moved.wav");
    moved.identity = old.identity;
    db.relink(original.id, original.revision, moved);
    REQUIRE_FALSE(db.find(old.path).has_value());
    REQUIRE(db.find(moved.path)->revision == original.revision);
    REQUIRE(db.find(moved.path)->favorite);
    const auto other = local.track("other.wav");
    REQUIRE(db.add({other}) == 1);
    REQUIRE_THROWS(db.relink(original.id, original.revision, other));
    ++moved.modified;
    db.relink(original.id, original.revision, moved);
    const auto current = db.find(moved.path).value();
    REQUIRE(current.revision == original.revision + 1);
    REQUIRE(db.sources().saved[0]->revision == original.revision);
    REQUIRE(db.sources().saved[0]->track.revision == current.revision);
    Query query;
    query.text = "old";
    REQUIRE(db.page(query).total == 0);
    query.text = "moved";
    query.playlist = list;
    REQUIRE(ids(db.page(query)) == std::vector<Id>{original.id});
    db.clear();
    REQUIRE(db.sources().lists.empty());
    REQUIRE_FALSE(db.sources().saved[0].has_value());
    REQUIRE(db.page(query).total == 0);
    REQUIRE(db.add({old}) == 1);
    REQUIRE(db.find(old.path)->id > original.id);
}

TEST_CASE("Up next preserves order and duplicate occurrences across reopen", "[catalog][upnext]")
{
    LocalCatalog local;
    const auto first = local.track("Primera.wav");
    const auto second = local.track("Segunda.wav");
    Query queue;
    Id one{}, two{}, regular{};
    {
        Catalog db(local.path());
        REQUIRE(db.add({first, second}) == 2);
        const auto a = db.find(first.path).value();
        const auto b = db.find(second.path).value();
        one = a.id;
        two = b.id;
        queue.playlist = db.sources().upNext.id;
        REQUIRE(queue.playlist > 0);
        regular = db.create("A continuación");
        db.append(regular, two);
        REQUIRE_THROWS(db.rename(queue.playlist, "Otro nombre"));
        REQUIRE_THROWS(db.erase(queue.playlist));
        REQUIRE_THROWS(db.append(queue.playlist, one));

        db.enqueue(std::array{TrackRef{one, a.revision}, TrackRef{two, b.revision},
                              TrackRef{one, a.revision}});
        const auto queued = db.page(queue);
        REQUIRE(ids(queued) == std::vector<Id>{one, two, one});
        REQUIRE(queued.rows.front().item != queued.rows.back().item);
        db.move(queued.rows.back().item, -1);
        REQUIRE(ids(db.page(queue)) == std::vector<Id>{one, one, two});
        db.drop(queued.rows.front().item);
    }
    Catalog db(local.path());
    const auto sources = db.sources();
    CHECK(sources.upNext.id == queue.playlist);
    CHECK(sources.upNext.count == 2);
    REQUIRE(sources.lists.size() == 1);
    CHECK(sources.lists.front().id == regular);
    CHECK(sources.lists.front().name == "A continuación");
    CHECK(ids(db.page(queue)) == std::vector<Id>{one, two});
    CHECK(ids(db.page(Query{.playlist = regular})) == std::vector<Id>{two});

    db.remove(two);
    CHECK(ids(db.page(queue)) == std::vector<Id>{one});
    db.clear();
    CHECK(db.sources().upNext.id == queue.playlist);
    CHECK(db.sources().upNext.count == 0);
    CHECK(db.sources().lists.empty());
    CHECK(db.page(queue).total == 0);
    REQUIRE(db.add({second}) == 1);
    const auto inserted = db.find(second.path).value();
    db.enqueue(std::array{TrackRef{inserted.id, inserted.revision}});
    CHECK(ids(db.page(queue)) == std::vector<Id>{inserted.id});
}

TEST_CASE("An invalid up next batch preserves the previously committed queue", "[catalog][upnext]")
{
    LocalCatalog local;
    Catalog db(local.path());
    const auto first = local.track("Primera.wav");
    const auto second = local.track("Segunda.wav");
    REQUIRE(db.add({first, second}) == 2);
    const auto a = db.find(first.path).value();
    const auto b = db.find(second.path).value();
    const auto saved = TrackRef{a.id, a.revision};
    db.enqueue(std::array{saved});
    TrackRef invalid{b.id, b.revision};
    SECTION("A stale revision") { ++invalid.revision; }
    SECTION("A missing catalog row") { db.remove(b.id); }
    SECTION("An unavailable file") { db.status(b.id, b.revision, Status::missing); }
    SECTION("A protected file") { db.status(b.id, b.revision, Status::protectedContent); }
    SECTION("An inconsistent protection flag fails closed")
    {
        auto raw = sql::open(local.path());
        sql::execute(raw.get(), "PRAGMA ignore_check_constraints=ON");
        sql::Statement update(raw.get(), "UPDATE tracks SET protected_content=1 WHERE id=?");
        update.bind(1, b.id);
        update.finish();
    }
    SECTION("A failure writing the last item")
    {
        auto raw = sql::open(local.path());
        sql::execute(raw.get(), R"SQL(
            CREATE TRIGGER stop_queue BEFORE INSERT ON playlist_items
            WHEN new.position=2 BEGIN
                SELECT RAISE(ABORT,'injected');
            END;
        )SQL");
    }
    const Query queue{.playlist = db.sources().upNext.id};
    CHECK_THROWS(db.enqueue(std::array{saved, invalid}));
    CHECK(ids(db.page(queue)) == std::vector<Id>{a.id});
    CHECK(db.sources().upNext.count == 1);
}

TEST_CASE("Up next rejects batches that exceed its bounds", "[catalog][upnext]")
{
    LocalCatalog local;
    Catalog db(local.path());
    const auto input = local.track("Uno.wav");
    REQUIRE(db.add({input}) == 1);
    const auto track = db.find(input.path).value();
    const auto reference = TrackRef{track.id, track.revision};
    CHECK_NOTHROW(db.enqueue({}));
    CHECK_THROWS(db.enqueue(std::vector<TrackRef>(4097, reference)));
    CHECK(db.sources().upNext.count == 0);
    db.enqueue(std::array{reference});

    auto raw = sql::open(local.path());
    sql::Statement position(raw.get(), "UPDATE playlist_items SET position=?");
    position.bind(1, std::numeric_limits<Id>::max() - 1);
    position.finish();
    CHECK_THROWS(db.enqueue(std::array{reference, reference}));
    CHECK(db.sources().upNext.count == 1);
    CHECK_NOTHROW(db.enqueue(std::array{reference}));
    CHECK_THROWS(db.enqueue(std::array{reference}));
    CHECK(db.sources().upNext.count == 2);
}

TEST_CASE("Version 9 gains a separate up next queue", "[catalog][upnext]")
{
    LocalCatalog local;
    const auto input = local.track("Set.wav");
    Id list{}, id{};
    {
        Catalog db(local.path());
        REQUIRE(db.add({input}) == 1);
        id = db.find(input.path)->id;
        list = db.create("A continuación");
        db.append(list, id);
    }
    {
        auto raw = sql::open(local.path());
        sql::execute(
            raw.get(),
            "DROP TABLE history_items; DROP TABLE history_sessions; DROP TABLE smart_lists; "
            "ALTER TABLE track_analysis DROP COLUMN source_info; ALTER TABLE track_analysis DROP "
            "COLUMN energy; "
            "DELETE FROM playlists WHERE name_key=''; PRAGMA user_version=9");
    }
    Catalog db(local.path());
    const auto sources = db.sources();
    CHECK(schema(sql::open(local.path()).get()) == 13);
    REQUIRE(sources.lists.size() == 1);
    CHECK(sources.lists.front().id == list);
    CHECK(sources.upNext.id > 0);
    CHECK(sources.upNext.id != list);
    CHECK(sources.upNext.count == 0);
    CHECK(ids(db.page(Query{.playlist = list})) == std::vector<Id>{id});
}

TEST_CASE("A version 9 migration retains one private copy of the committed WAL",
          "[catalog][migration-backup]")
{
    namespace fs = std::filesystem;
    LocalCatalog local;
    const auto input = local.track("Set.wav");
    Id list{}, id{};
    {
        Catalog db(local.path());
        REQUIRE(db.add({input}) == 1);
        const auto track = db.find(input.path).value();
        id = track.id;
        list = db.create("A continuación");
        db.append(list, id);
        db.save(Memory{Saved{track, 4321, track.rate, track.revision}, std::nullopt});
    }
    auto writer = sql::open(local.path());
    sql::execute(writer.get(),
                 "PRAGMA journal_mode=WAL; PRAGMA wal_autocheckpoint=0;"
                 "DROP TABLE history_items; DROP TABLE history_sessions; DROP TABLE smart_lists; "
                 "ALTER TABLE track_analysis DROP COLUMN source_info; ALTER TABLE track_analysis "
                 "DROP COLUMN energy; "
                 "DELETE FROM playlists WHERE name_key=''; PRAGMA user_version=9;"
                 "UPDATE tracks SET favorite=1;");
    auto wal = local.path();
    wal += "-wal";
    REQUIRE(fs::file_size(wal) > 0);
    auto staged = local.path();
    staged += ".before-migration";
    auto archive = local.path();
    archive += ".before-v10";
    auto numbered = archive;
    numbered += ".1";

    SECTION("A collision is skipped and the archived version can recover the library")
    {
        REQUIRE(fs::create_directory(archive));
        const auto existing = archive / "library.sqlite3";
        std::ofstream(existing) << "keep";
#ifndef _WIN32
        fs::create_directory_symlink(archive, numbered);
        numbered = archive;
        numbered += ".2";
#endif
        {
            Catalog db(local.path());
            REQUIRE(db.sources().upNext.id > 0);
            REQUIRE(schema(writer.get()) == 13);
        }
        const auto saved = numbered / "library.sqlite3";
        REQUIRE(fs::is_regular_file(saved));
        CHECK(bytes(existing) == "keep");
        CHECK_FALSE(fs::exists(staged));
#ifndef _WIN32
        CHECK(fs::status(numbered).permissions() == fs::perms::owner_all);
        CHECK(fs::status(saved).permissions() == (fs::perms::owner_read | fs::perms::owner_write));
#endif
        const auto before = bytes(saved);
        LocalCatalog recover;
        REQUIRE(fs::copy_file(saved, recover.path()));
        REQUIRE(schema(sql::open(recover.path()).get()) == 9);
        Catalog recovered(recover.path());
        CHECK(recovered.find(input.path)->favorite);
        CHECK(ids(recovered.page(Query{.playlist = list})) == std::vector<Id>{id});
        REQUIRE(recovered.sources().saved[0]);
        CHECK(recovered.sources().saved[0]->frame == 4321);
        Catalog reopened(local.path());
        CHECK(reopened.sources().upNext.count == 0);
        CHECK(bytes(saved) == before);
        auto extra = archive;
#ifdef _WIN32
        extra += ".2";
#else
        extra += ".3";
#endif
        CHECK_FALSE(fs::exists(extra));
    }
    SECTION("A staging collision leaves the previous catalog intact")
    {
        std::ofstream(staged) << "keep";
        CHECK_THROWS(Catalog{local.path()});
        CHECK(schema(writer.get()) == 9);
        CHECK(bytes(staged) == "keep");
        CHECK_FALSE(fs::exists(archive));
    }
    SECTION("All archive slots occupied leaves version 9 ready to retry")
    {
        for (int i = 0; i <= 256; ++i)
        {
            auto occupied = archive;
            if (i != 0)
                occupied += "." + std::to_string(i);
            std::ofstream(occupied) << "keep";
        }
        CHECK_THROWS(Catalog{local.path()});
        CHECK(schema(writer.get()) == 9);
        CHECK_FALSE(fs::exists(staged));
        CHECK(bytes(archive) == "keep");
        REQUIRE(fs::remove(numbered));
        Catalog recovered(local.path());
        CHECK(recovered.sources().upNext.id > 0);
        CHECK(schema(writer.get()) == 13);
        CHECK(schema(sql::open(numbered / "library.sqlite3").get()) == 9);
        CHECK(bytes(archive) == "keep");
    }
#ifndef _WIN32
    SECTION("A short write during backup leaves the original ready to retry")
    {
        writer.reset();
        const auto child = fork();
        REQUIRE(child >= 0);
        if (child == 0)
        {
            constexpr rlim_t kLimit = 4096;
            rlimit limits{};
            if (getrlimit(RLIMIT_FSIZE, &limits) != 0 || limits.rlim_max < kLimit)
                std::_Exit(2);
            limits.rlim_cur = kLimit;
            if (setrlimit(RLIMIT_FSIZE, &limits) != 0 || std::signal(SIGXFSZ, SIG_IGN) == SIG_ERR)
                std::_Exit(3);
            try
            {
                Catalog limited(local.path());
            }
            catch (const std::runtime_error &)
            {
                std::_Exit(0);
            }
            std::_Exit(4);
        }
        int status{};
        REQUIRE(waitpid(child, &status, 0) == child);
        REQUIRE(WIFEXITED(status));
        REQUIRE(WEXITSTATUS(status) == 0);
        CHECK(schema(sql::open(local.path()).get()) == 9);
        CHECK_FALSE(fs::exists(staged));
        CHECK_FALSE(fs::exists(archive));
        Catalog retry(local.path());
        CHECK(retry.sources().upNext.id > 0);
        CHECK(schema(sql::open(local.path()).get()) == 13);
        CHECK(schema(sql::open(archive / "library.sqlite3").get()) == 9);
    }
#endif
    SECTION("A failed migration keeps the staged copy and does not duplicate it on retry")
    {
        sql::execute(writer.get(), "CREATE TRIGGER stop_queue BEFORE INSERT ON playlists "
                                   "BEGIN SELECT RAISE(ABORT,'injected'); END;");
        REQUIRE_THROWS(Catalog{local.path()});
        const auto saved = staged / "library.sqlite3";
        REQUIRE(fs::is_regular_file(saved));
        CHECK(schema(sql::open(saved).get()) == 9);
        const auto before = bytes(saved);
        CHECK_THROWS(Catalog{local.path()});
        CHECK(bytes(saved) == before);
        CHECK(schema(writer.get()) == 9);
        CHECK_FALSE(fs::exists(archive));
    }
}

TEST_CASE("A failed playlist swap rolls back all position changes", "[catalog]")
{
    LocalCatalog local;
    Catalog db(local.path());
    const auto first = local.track("Primera.wav");
    const auto second = local.track("Segunda.wav");
    REQUIRE(db.add({first, second}) == 2);
    const auto one = db.find(first.path)->id;
    const auto two = db.find(second.path)->id;
    Query query;
    query.playlist = db.create("Cambios");
    db.append(query.playlist, one);
    db.append(query.playlist, two);
    auto writer = sql::open(local.path());
    sql::execute(writer.get(), R"SQL(
        CREATE TRIGGER stop_swap BEFORE UPDATE OF position ON playlist_items
        WHEN old.position=1 AND new.position=0 BEGIN
            SELECT RAISE(ABORT,'injected');
        END;
    )SQL");
    REQUIRE_THROWS(db.move(db.page(query).rows.front().item, 1));
    REQUIRE(ids(db.page(query)) == std::vector<Id>{one, two});
    REQUIRE(ids(Catalog(local.path()).page(query)) == std::vector<Id>{one, two});
}

TEST_CASE("Concurrent writer contention preserves the last committed catalog", "[catalog]")
{
    LocalCatalog local;
    Catalog db(local.path());
    const auto input = local.track("Ocupado.wav");
    auto writer = sql::open(local.path());
    sql::execute(writer.get(), "BEGIN IMMEDIATE");
    REQUIRE_THROWS(db.add({input}));
    REQUIRE(db.sources().total == 0);
    sql::execute(writer.get(), "ROLLBACK");
    REQUIRE(db.add({input}) == 1);
    REQUIRE(db.sources().total == 1);
}

TEST_CASE("Catalog batch writes roll back when a row is invalid", "[catalog]")
{
    LocalCatalog local;
    Catalog db(local.path());
    auto malformed = local.track("max.wav");
    malformed.seconds = std::numeric_limits<double>::quiet_NaN();
    REQUIRE_THROWS(db.add({local.track("valid.wav"), malformed}));
    REQUIRE(db.sources().total == 0);
    Query query;
    query.text = "valid";
    REQUIRE(db.page(query).total == 0);
}

TEST_CASE("Catalog beat grids persist, support tempo-only values and reset", "[catalog][grid]")
{
    LocalCatalog local;
    auto input = local.track("Pulsación Ñ.wav");
    input.identity = "grid-source";
    input.rate = 44100;
    input.seconds = 5.0 / input.rate;
    const grid::BeatGrid kTempoOnly{3000, std::nullopt};
    const grid::BeatGrid kLastFrame{30000, 4};
    const grid::BeatGrid kFirstFrame{12345, 0};
    {
        Catalog db(local.path());
        REQUIRE(db.add({input}) == 1);
        auto track = db.find(input.path).value();
        REQUIRE_FALSE(track.grid);
        db.saveGrid(track, kTempoOnly);
        REQUIRE(db.add({input}) == 0);
        track = db.find(input.path).value();
        REQUIRE(track.grid == kTempoOnly);
        db.saveGrid(track, kLastFrame);
    }
    {
        Catalog db(local.path());
        const auto track = db.find(input.path).value();
        REQUIRE(track.grid == kLastFrame);
        REQUIRE_THROWS(db.saveGrid(track, grid::BeatGrid{2999, 0}));
        REQUIRE_THROWS(db.saveGrid(track, grid::BeatGrid{30001, 0}));
        REQUIRE_THROWS(db.saveGrid(track, grid::BeatGrid{12000, -1}));
        REQUIRE_THROWS(db.saveGrid(track, grid::BeatGrid{12000, 5}));
        REQUIRE_THROWS(
            db.saveGrid(track, grid::BeatGrid{12000, std::numeric_limits<std::int64_t>::max()}));
        REQUIRE(db.find(track.path)->grid == kLastFrame);
        db.saveGrid(track, kFirstFrame);
        REQUIRE(db.find(track.path)->grid == kFirstFrame);
        db.saveGrid(db.find(track.path).value(), std::nullopt);
    }
    REQUIRE_FALSE(Catalog(local.path()).find(input.path)->grid);
}

TEST_CASE("Catalog binds the grid to the source revision and rate", "[catalog][grid]")
{
    LocalCatalog local;
    auto input = local.track("Pista.wav");
    input.identity = "grid-source";
    Catalog db(local.path());
    REQUIRE(db.add({input}) == 1);
    const grid::BeatGrid kGrid{12000, 42};
    db.saveGrid(db.find(input.path).value(), kGrid);
    const auto before = db.find(input.path).value();
    auto checkInvalidStamp = [&](Track invalid)
    {
        REQUIRE_THROWS(db.saveGrid(invalid, std::nullopt));
        REQUIRE(db.find(input.path)->grid == kGrid);
    };
    auto invalid = before;
    ++invalid.size;
    checkInvalidStamp(invalid);
    invalid = before;
    ++invalid.modified;
    checkInvalidStamp(invalid);
    invalid = before;
    invalid.identity += "replacement";
    checkInvalidStamp(invalid);
    invalid = before;
    invalid.rate = 44100;
    checkInvalidStamp(invalid);

    auto moved = local.track("Movida.wav");
    moved.identity = input.identity;
    db.relink(before.id, before.revision, moved);
    const auto afterMove = db.find(moved.path).value();
    REQUIRE_FALSE(db.find(before.path));
    REQUIRE(afterMove.revision == before.revision);
    REQUIRE(afterMove.grid == kGrid);
    REQUIRE_THROWS(db.saveGrid(before, std::nullopt));

    moved.rate = 44100;
    db.relink(afterMove.id, afterMove.revision, moved);
    const auto afterRate = db.find(moved.path).value();
    REQUIRE(afterRate.revision == afterMove.revision);
    REQUIRE_FALSE(afterRate.grid);
    db.saveGrid(afterRate, kGrid);
    const auto afterSave = db.find(moved.path).value();
    ++moved.modified;
    db.relink(afterSave.id, afterSave.revision, moved);
    const auto afterReplacement = db.find(moved.path).value();
    REQUIRE(afterReplacement.revision == afterSave.revision + 1);
    REQUIRE_FALSE(afterReplacement.grid);
    REQUIRE_THROWS(db.saveGrid(afterSave, kGrid));
    db.saveGrid(afterReplacement, kGrid);
    db.remove(afterReplacement.id);
    auto raw = sql::open(local.path());
    sql::Statement remaining(raw.get(), "SELECT count(*) FROM beat_grid");
    REQUIRE(remaining.step());
    REQUIRE(remaining.integer(0) == 0);
}

TEST_CASE("Catalog beat grid writes roll back and reject stale competing edits", "[catalog][grid]")
{
    LocalCatalog local;
    Catalog db(local.path());
    auto input = local.track("Concurrencia.wav");
    input.identity = "grid-source";
    REQUIRE(db.add({input}) == 1);
    const grid::BeatGrid kInitial{12500, 42};
    const grid::BeatGrid kReplacement{13200, 12};
    db.saveGrid(db.find(input.path).value(), kInitial);
    const auto expected = db.find(input.path).value();
    auto raw = sql::open(local.path());
    sql::execute(raw.get(), R"SQL(
        CREATE TRIGGER stop_grid AFTER UPDATE ON beat_grid BEGIN
            SELECT RAISE(FAIL,'injected');
        END;
    )SQL");
    REQUIRE_THROWS(db.saveGrid(expected, kReplacement));
    REQUIRE(db.find(input.path)->grid == kInitial);
    sql::execute(raw.get(), "DROP TRIGGER stop_grid");

    Catalog second(local.path());
    sql::execute(raw.get(), "BEGIN IMMEDIATE; UPDATE beat_grid SET bpm100=14000");
    REQUIRE_THROWS(db.saveGrid(expected, kReplacement));
    REQUIRE(db.find(input.path)->grid == kInitial);
    sql::execute(raw.get(), "ROLLBACK");
    second.saveGrid(expected, kReplacement);
    REQUIRE_THROWS(db.saveGrid(expected, std::nullopt));
    REQUIRE(Catalog(local.path()).find(input.path)->grid == kReplacement);
}

TEST_CASE("Version 5 migrates to track analysis without altering existing sessions",
          "[catalog][analysis]")
{
    LocalCatalog local;
    auto input = local.track("Sesión.wav");
    input.identity = "analysis-source";
    const grid::BeatGrid kManual{12500, 42};
    Id playlist{};
    {
        Catalog db(local.path());
        REQUIRE(db.add({input}) == 1);
        const auto track = db.find(input.path).value();
        db.saveGrid(track, kManual);
        playlist = db.create("Retener");
        db.append(playlist, track.id);
        db.save(Memory{Saved{track, 55, 48000, track.revision}, std::nullopt});
    }
    {
        auto previous = sql::open(local.path());
        sql::execute(
            previous.get(),
            "DROP TABLE history_items; DROP TABLE history_sessions; DROP TABLE smart_lists; "
            "ALTER TABLE tracks DROP COLUMN protected_content; "
            "DROP TABLE track_analysis; PRAGMA user_version=5");
    }
    const Analysis measured{4440000, 48000, 12935, 251, 1251,
                            23,      -2.75, 0.78,  0.2, std::array{-2., -.75, 0.}};
    {
        Catalog db(local.path());
        REQUIRE(schema(sql::open(local.path()).get()) == 13);
        const auto track = db.find(input.path).value();
        CHECK(track.grid == kManual);
        CHECK_FALSE(track.analysis);
        db.saveAnalysis(track, measured);
        REQUIRE(db.add({input}) == 0);
        CHECK(db.find(input.path)->revision == track.revision);
    }
    Catalog db(local.path());
    const auto reopened = db.find(input.path).value();
    CHECK(reopened.analysis == measured);
    CHECK(reopened.analysisVersion == kAnalysisVersion);
    CHECK(reopened.grid == kManual);
    const auto batch = db.batch(0, 10);
    REQUIRE(batch.size() == 1);
    CHECK(batch.front().analysis == measured);
    CHECK(batch.front().analysisVersion == kAnalysisVersion);
    CHECK(batch.front().grid == kManual);
    Query query;
    query.playlist = playlist;
    const auto rows = db.page(query).rows;
    REQUIRE(rows.size() == 1);
    CHECK(rows.front().analysis == measured);
    CHECK(rows.front().analysisVersion == kAnalysisVersion);
    CHECK(rows.front().item > 0);
    const auto saved = db.sources().saved[0];
    REQUIRE(saved);
    CHECK(saved->track.id == reopened.id);
    CHECK(saved->track.analysis == measured);
    CHECK(saved->track.analysisVersion == kAnalysisVersion);
    CHECK(saved->frame == 55);
    CHECK(saved->rate == 48000);
    CHECK(saved->revision == reopened.revision);
}

TEST_CASE("Version 6 migration preserves metadata and adds nullable EQ by revision",
          "[catalog][analysis]")
{
    LocalCatalog local;
    auto input = local.track("EQ.wav");
    input.identity = "eq-source";
    input.title = "Existing title";
    input.artist = "Existing artist";
    const grid::BeatGrid kManual{12500, 42};
    constexpr Analysis kPrevious{4440000, 48000, 12935, 251, 1251, 23, -2.75, 0.78, 0.2};
    {
        Catalog old(local.path());
        REQUIRE(old.add({input}) == 1);
        const auto track = old.find(input.path).value();
        old.saveAnalysis(track, kPrevious);
        old.saveGrid(track, kManual);
    }
    {
        const auto old = sql::open(local.path());
        sql::execute(old.get(), R"SQL(
            DROP TABLE history_items; DROP TABLE history_sessions; DROP TABLE smart_lists;
            ALTER TABLE tracks DROP COLUMN protected_content;
            ALTER TABLE track_analysis DROP COLUMN source_info; ALTER TABLE track_analysis DROP COLUMN energy;
            ALTER TABLE track_analysis DROP COLUMN beat_frames;
            ALTER TABLE track_analysis DROP COLUMN eq_high;
            ALTER TABLE track_analysis DROP COLUMN eq_mid;
            ALTER TABLE track_analysis DROP COLUMN eq_low;
            UPDATE track_analysis SET version=3;
            PRAGMA user_version=6;
        )SQL");
    }
    auto enhanced = kPrevious;
    enhanced.eqDb = std::array{-2., -.5, 0.};
    {
        Catalog migrated(local.path());
        CHECK(schema(sql::open(local.path()).get()) == 13);
        const auto track = migrated.find(input.path).value();
        CHECK(track.analysis == kPrevious);
        CHECK(track.analysisVersion == 3);
        CHECK(track.grid == kManual);
        CHECK(track.title == input.title);
        CHECK(track.artist == input.artist);
        migrated.saveAnalysis(track, enhanced);
    }
    Catalog reopened(local.path());
    const auto track = reopened.find(input.path).value();
    CHECK(track.analysis == enhanced);
    CHECK(track.analysisVersion == kAnalysisVersion);
    CHECK(track.revision == 1);
    CHECK(track.grid == kManual);
    reopened.saveAnalysis(track, kPrevious);
    CHECK(reopened.find(input.path)->analysis == kPrevious);
}

TEST_CASE("Current catalog opens complete and incomplete analyses from the previous algorithm",
          "[catalog][analysis]")
{
    LocalCatalog local;
    auto a = local.track("Uno.wav");
    auto b = local.track("Dos.wav");
    a.identity = "one";
    b.identity = "two";
    constexpr Analysis kComplete{4440000, 48000, 12750, 400, 2000, 18, -1.5, 0.8, 0.3};
    constexpr Analysis kIncomplete{4440000, 48000};
    const grid::BeatGrid kManual{12800, 800};
    {
        Catalog db(local.path());
        REQUIRE(db.add({a, b}) == 2);
        const auto one = db.find(a.path).value();
        const auto two = db.find(b.path).value();
        db.saveAnalysis(one, kComplete);
        db.saveAnalysis(two, kIncomplete);
        db.saveGrid(two, kManual);
    }
    {
        auto previous = sql::open(local.path());
        sql::execute(previous.get(), "UPDATE track_analysis SET version=1");
    }
    Catalog db(local.path());
    const auto batch = db.batch(0, 2);
    REQUIRE(batch.size() == 2);
    CHECK(batch[0].analysis == kComplete);
    CHECK(batch[0].analysisVersion == 1);
    CHECK(batch[1].analysis == kIncomplete);
    CHECK(batch[1].analysisVersion == 1);
    CHECK(batch[1].grid == kManual);
    Query query;
    query.text = "Dos";
    const auto page = db.page(query);
    REQUIRE(page.rows.size() == 1);
    CHECK(page.rows.front().analysisVersion == 1);
    CHECK(page.rows.front().grid == kManual);
    db.saveAnalysis(batch[1], kComplete);
    const auto updated = db.find(b.path).value();
    CHECK(updated.analysisVersion == kAnalysisVersion);
    CHECK(updated.analysis == kComplete);
    CHECK(updated.grid == kManual);
    CHECK(db.find(a.path)->analysisVersion == 1);
}

TEST_CASE("Catalog analysis follows the current available source and revision",
          "[catalog][analysis]")
{
    LocalCatalog local;
    auto input = local.track("Pista.wav");
    input.identity = "analysis-source";
    Catalog db(local.path());
    REQUIRE(db.add({input}) == 1);
    const auto initial = db.find(input.path).value();
    Analysis measured{4440000, 48000}; // A completed analysis of silence.
    db.saveAnalysis(initial, measured);
    REQUIRE(db.find(initial.path)->analysis == measured);

    auto stale = initial;
    ++stale.modified;
    CHECK_THROWS(db.saveAnalysis(stale, measured));
    stale = initial;
    ++stale.size;
    CHECK_THROWS(db.saveAnalysis(stale, measured));
    stale = initial;
    stale.identity = "another-source";
    CHECK_THROWS(db.saveAnalysis(stale, measured));

    db.status(initial.id, initial.revision, Status::missing);
    CHECK_FALSE(db.find(initial.path)->analysis);
    CHECK_THROWS(db.saveAnalysis(initial, measured));
    db.status(initial.id, initial.revision, Status::available);
    CHECK(db.find(initial.path)->analysis == measured);

    auto moved = local.track("Movida.wav");
    moved.identity = input.identity;
    db.relink(initial.id, initial.revision, moved);
    const auto renamed = db.find(moved.path).value();
    CHECK(renamed.analysis == measured);
    CHECK_THROWS(db.saveAnalysis(initial, measured));
    moved.rate = 44100;
    db.relink(renamed.id, renamed.revision, moved);
    const auto newRate = db.find(moved.path).value();
    CHECK(newRate.revision == renamed.revision);
    CHECK_FALSE(newRate.analysis);
    CHECK_THROWS(db.saveAnalysis(renamed, measured));
    measured.rate = 44100;
    measured.frames = 4079250;
    db.saveAnalysis(newRate, measured);

    ++moved.modified;
    db.relink(newRate.id, newRate.revision, moved);
    const auto replaced = db.find(moved.path).value();
    CHECK(replaced.revision == newRate.revision + 1);
    CHECK_FALSE(replaced.analysis);
    CHECK_THROWS(db.saveAnalysis(newRate, measured));
    db.saveAnalysis(replaced, measured);
    db.remove(replaced.id);
    CHECK_THROWS(db.saveAnalysis(replaced, measured));
    auto raw = sql::open(local.path());
    sql::Statement remaining(raw.get(), "SELECT count(*) FROM track_analysis");
    REQUIRE(remaining.step());
    CHECK(remaining.integer(0) == 0);
}

TEST_CASE("Invalid, interrupted and incompatible analyses do not overwrite the result",
          "[catalog][analysis]")
{
    LocalCatalog local;
    auto input = local.track("Pista.wav");
    input.identity = "analysis-source";
    Catalog db(local.path());
    REQUIRE(db.add({input}) == 1);
    const auto track = db.find(input.path).value();
    constexpr Analysis kInitial{4440000, 48000, 12935, 251, 1251,
                                23,      -2.75, 0.78,  0.2, std::array{-2., -1., 0.}};
    db.saveAnalysis(track, kInitial);
    auto value = kInitial;
    SECTION("PCM and analysis limits")
    {
        value.rate = 96000;
        CHECK_THROWS(db.saveAnalysis(track, value));
        value = kInitial;
        value.frames = 24000001;
        CHECK_THROWS(db.saveAnalysis(track, value));
        value = kInitial;
        value.bpm100 = 5999;
        CHECK_THROWS(db.saveAnalysis(track, value));
        value.bpm100 = 0;
        CHECK_THROWS(db.saveAnalysis(track, value));
        value = kInitial;
        value.firstBeatFrame = value.frames;
        CHECK_THROWS(db.saveAnalysis(track, value));
        value.firstBeatFrame = -1;
        CHECK_THROWS(db.saveAnalysis(track, value));
        value = kInitial;
        value.key = 24;
        CHECK_THROWS(db.saveAnalysis(track, value));
        value = kInitial;
        value.gainDb = 6.01;
        CHECK_THROWS(db.saveAnalysis(track, value));
        value.gainDb = std::numeric_limits<double>::quiet_NaN();
        CHECK_THROWS(db.saveAnalysis(track, value));
        value = kInitial;
        value.peak = std::numeric_limits<double>::infinity();
        CHECK_THROWS(db.saveAnalysis(track, value));
        value = kInitial;
        value.rms = -0.1;
        CHECK_THROWS(db.saveAnalysis(track, value));
    }
    SECTION("A failing transaction rolls back")
    {
        auto raw = sql::open(local.path());
        sql::execute(raw.get(), R"SQL(
            CREATE TRIGGER stop_analysis AFTER UPDATE ON track_analysis BEGIN
                SELECT RAISE(FAIL,'injected');
            END;
        )SQL");
        value.gainDb = -1.;
        value.eqDb = std::array{0., -.5, -1.};
        CHECK_THROWS(db.saveAnalysis(track, value));
    }
    SECTION("EQ range and completeness")
    {
        for (const auto invalid : {-2.01, .01, std::numeric_limits<double>::infinity(),
                                   std::numeric_limits<double>::quiet_NaN()})
        {
            value.eqDb = std::array{-1., invalid, -1.};
            CHECK_THROWS(db.saveAnalysis(track, value));
        }
        auto raw = sql::open(local.path());
        CHECK_THROWS(sql::execute(raw.get(), "UPDATE track_analysis SET eq_high=NULL"));
        CHECK_THROWS(sql::execute(raw.get(), "UPDATE track_analysis SET eq_low=1"));
    }
    SECTION("A newer result is hidden and preserved")
    {
        auto raw = sql::open(local.path());
        sql::execute(raw.get(), "UPDATE track_analysis SET version=version+1");
        CHECK_FALSE(db.find(track.path)->analysis);
        CHECK(db.find(track.path)->analysisVersion == 0);
        CHECK_FALSE(db.page({}).rows.front().analysis);
        CHECK_FALSE(db.batch(0, 10).front().analysis);
        CHECK_THROWS_AS(db.saveAnalysis(track, kInitial), AnalysisConflict);
        sql::execute(raw.get(), "UPDATE track_analysis SET version=version-1");
    }
    CHECK(db.find(track.path)->analysis == kInitial);
}

TEST_CASE("Catalog migrates persisted schema versions and refuses unsafe migration", "[catalog]")
{
    SECTION("Version 1 preserves ID and builds an index for the old filename")
    {
        LocalCatalog local;
        {
            auto old = sql::open(local.path());
            sql::execute(old.get(), R"SQL(
                PRAGMA application_id=1145717826;
                PRAGMA user_version=1;
                CREATE TABLE tracks(id INTEGER PRIMARY KEY AUTOINCREMENT, path TEXT NOT NULL UNIQUE,
                    identity TEXT NOT NULL, filename TEXT NOT NULL, folder TEXT NOT NULL,
                    size INTEGER NOT NULL CHECK(size>=0), modified INTEGER NOT NULL,
                    revision INTEGER NOT NULL DEFAULT 1 CHECK(revision>0),
                    status INTEGER NOT NULL CHECK(status BETWEEN 0 AND 5),
                    added_at INTEGER NOT NULL DEFAULT (unixepoch())) STRICT;
                CREATE UNIQUE INDEX tracks_identity ON tracks(identity) WHERE identity<>'';
                CREATE INDEX tracks_folder ON tracks(folder);
                INSERT INTO tracks(id,path,identity,filename,folder,size,modified,revision,status)
                VALUES(42,'test','source','Río Ñ.wav','test',1,2,3,1);
            )SQL");
        }
        Catalog db(local.path());
        Query query;
        query.text = "rio";
        REQUIRE(ids(db.page(query)) == std::vector<Id>{42});
        REQUIRE(db.find("test")->revision == 3);
        REQUIRE(schema(sql::open(local.path()).get()) == 13);
        auto backup = local.path();
        backup += ".before-migration";
        REQUIRE_FALSE(std::filesystem::exists(backup));
    }
    SECTION("Versions 2 and 3 reopen twice without changing existing data")
    {
        for (int previous = 2; previous <= 3; ++previous)
        {
            CAPTURE(previous);
            LocalCatalog local;
            const auto input = local.track("Conservar.wav");
            Id id{};
            {
                Catalog db(local.path());
                REQUIRE(db.add({input}) == 1);
                id = db.find(input.path)->id;
            }
            {
                auto old = sql::open(local.path());
                sql::execute(old.get(), "DROP TABLE history_items; DROP TABLE history_sessions; "
                                        "DROP TABLE smart_lists; "
                                        "ALTER TABLE tracks DROP COLUMN protected_content; "
                                        "DROP TABLE track_analysis; DROP TABLE beat_grid; DROP "
                                        "TABLE saved_decks; PRAGMA user_version=3");
                if (previous == 2)
                    sql::execute(old.get(), "DROP TABLE playlist_items; DROP TABLE playlists; "
                                            "PRAGMA user_version=2");
            }
            for (int attempt = 0; attempt < 2; ++attempt)
            {
                Catalog db(local.path());
                REQUIRE(db.find(input.path)->id == id);
            }
        }
    }
    SECTION("Version 4 preserves tracks, playlist and paused position")
    {
        LocalCatalog local;
        const auto input = local.track("Retener Ñ.wav");
        Id list{};
        Id id{};
        {
            Catalog db(local.path());
            REQUIRE(db.add({input}) == 1);
            const auto track = db.find(input.path).value();
            id = track.id;
            list = db.create("Reapertura");
            db.append(list, id);
            db.favorite(id, true);
            db.save(Memory{Saved{track, 55, 48000, track.revision}, std::nullopt});
        }
        {
            auto old = sql::open(local.path());
            sql::execute(
                old.get(),
                "DROP TABLE history_items; DROP TABLE history_sessions; DROP TABLE smart_lists; "
                "ALTER TABLE tracks DROP COLUMN protected_content; "
                "DROP TABLE track_analysis; DROP TABLE beat_grid; PRAGMA user_version=4");
        }
        Catalog db(local.path());
        Query query;
        query.playlist = list;
        REQUIRE(ids(db.page(query)) == std::vector<Id>{id});
        REQUIRE(db.find(input.path)->favorite);
        REQUIRE_FALSE(db.find(input.path)->grid);
        const auto saved = db.sources().saved[0];
        REQUIRE(saved);
        REQUIRE(saved->track.id == id);
        REQUIRE(saved->frame == 55);
        REQUIRE(schema(sql::open(local.path()).get()) == 13);
    }
    SECTION("Version 4 rolls back the schema when a reader blocks the commit")
    {
        LocalCatalog local;
        {
            Catalog db(local.path());
            REQUIRE(db.create("Retener") > 0);
        }
        auto reader = sql::open(local.path());
        sql::execute(
            reader.get(),
            "DROP TABLE history_items; DROP TABLE history_sessions; DROP TABLE smart_lists; "
            "ALTER TABLE tracks DROP COLUMN protected_content; "
            "DROP TABLE track_analysis; DROP TABLE beat_grid; PRAGMA user_version=4; BEGIN");
        REQUIRE(schema(reader.get()) == 4);
        const auto before = bytes(local.path());
        REQUIRE_THROWS(Catalog{local.path()});
        sql::execute(reader.get(), "ROLLBACK");
        REQUIRE(bytes(local.path()) == before);
        REQUIRE(schema(reader.get()) == 4);
        auto backup = local.path();
        backup += ".before-migration";
        REQUIRE(schema(sql::open(backup / "library.sqlite3").get()) == 4);
        REQUIRE(std::filesystem::remove(backup / "library.sqlite3"));
        REQUIRE(std::filesystem::remove(backup));
        REQUIRE(Catalog(local.path()).sources().lists.at(0).name == "Retener");
        REQUIRE(schema(reader.get()) == 13);
    }
    SECTION("A failing schema step retains a coherent copy of the previous file")
    {
        LocalCatalog local;
        {
            Catalog db(local.path());
            REQUIRE(db.add({local.track("Conservar.wav")}) == 1);
        }
        {
            auto old = sql::open(local.path());
            sql::execute(old.get(), "PRAGMA user_version=2");
        }
        const auto before = bytes(local.path());
        REQUIRE_THROWS(Catalog{local.path()});
        REQUIRE(bytes(local.path()) == before);
        auto backup = local.path();
        backup += ".before-migration";
        REQUIRE(schema(sql::open(backup / "library.sqlite3").get()) == 2);
    }
    SECTION("A busy writer does not leave a stranded migration backup")
    {
        LocalCatalog local;
        {
            Catalog db(local.path());
            REQUIRE(db.create("Set") > 0);
        }
        auto other = sql::open(local.path());
        sql::execute(
            other.get(),
            "DROP TABLE history_items; DROP TABLE history_sessions; DROP TABLE smart_lists; "
            "ALTER TABLE tracks DROP COLUMN protected_content; "
            "DROP TABLE track_analysis; DROP TABLE beat_grid; DROP TABLE saved_decks; PRAGMA "
            "user_version=3; BEGIN IMMEDIATE");
        REQUIRE_THROWS(Catalog{local.path()});
        sql::execute(other.get(), "ROLLBACK");
        Catalog recovered(local.path());
        REQUIRE(recovered.sources().lists.at(0).name == "Set");
    }
    SECTION("Failure to create a backup leaves the previous file intact")
    {
        LocalCatalog local;
        {
            Catalog db(local.path());
            REQUIRE(db.add({local.track("Conservar.wav")}) == 1);
        }
        {
            auto old = sql::open(local.path());
            sql::execute(
                old.get(),
                "DROP TABLE history_items; DROP TABLE history_sessions; DROP TABLE smart_lists; "
                "ALTER TABLE tracks DROP COLUMN protected_content; "
                "DROP TABLE track_analysis; DROP TABLE beat_grid; DROP TABLE "
                "saved_decks; PRAGMA user_version=3");
        }
        auto backup = local.path();
        backup += ".before-migration";
        REQUIRE(std::filesystem::create_directory(backup));
        const auto before = bytes(local.path());
        REQUIRE_THROWS(Catalog{local.path()});
        REQUIRE(bytes(local.path()) == before);
    }
}

TEST_CASE("Catalog leaves corrupt and future data untouched", "[catalog]")
{
    LocalCatalog local;
    SECTION("Corrupt")
    {
        std::ofstream output(local.path(), std::ios::binary);
        output << "broken database";
    }
    SECTION("Future")
    {
        auto database = sql::open(local.path());
        sql::execute(database.get(), "PRAGMA application_id=1145717826; PRAGMA user_version=14");
    }
    SECTION("Unrelated database")
    {
        auto database = sql::open(local.path());
        sql::execute(database.get(), "CREATE TABLE unrelated(name TEXT)");
    }
    const auto before = bytes(local.path());
    REQUIRE_FALSE(before.empty());
    REQUIRE_THROWS(Catalog{local.path()});
    REQUIRE(bytes(local.path()) == before);
}

TEST_CASE("Catalog searches and pages 10000 synthetic references in stable order", "[catalog]")
{
    LocalCatalog local;
    Catalog db(local.path());
    for (int batch = 0; batch < 4; ++batch)
    {
        std::vector<Track> inputs;
        for (int row = 0; row < 2500; ++row)
        {
            auto item = local.track(std::to_string(batch * 2500 + row) + ".wav");
            item.title = "Elemento con título igual";
            constexpr std::array labels{"Alfa", "Beta", "Gamma", "Delta"};
            item.artist = std::string("Origen ") + labels.at(static_cast<std::size_t>(row % 4));
            inputs.push_back(std::move(item));
        }
        REQUIRE(db.add(inputs) == 2500);
    }
    Query query;
    query.text = "elem orI gam";
    auto page = db.page(query);
    REQUIRE(page.total == 2500);
    REQUIRE(page.rows.size() == 100);
    REQUIRE(page.rows.front().id == 3);
    REQUIRE(page.rows.back().id == 399);
    query.offset = 100;
    page = db.page(query);
    REQUIRE(page.total == 2500);
    REQUIRE(page.rows.front().id == 403);
    query.offset = 2500;
    page = db.page(query);
    REQUIRE(page.total == 2500);
    REQUIRE(page.rows.empty());

    query.continuous = true;
    page = db.page(query);
    CHECK(page.offset == 0);
    CHECK(page.total == 2500);
    REQUIRE(page.rows.size() == 2500);
    CHECK(page.rows[99].id == 399);
    CHECK(page.rows[100].id == 403);
    CHECK(page.rows.back().id == 9999);

    query.text.clear();
    page = db.page(query);
    CHECK(page.total == 10000);
    REQUIRE(page.rows.size() == 10000);
    CHECK(page.rows.front().id == 1);
    CHECK(page.rows.back().id == 10000);

    query.folderPreview = true;
    query.folder = db.sources().folders.front();
    const auto preview = db.page(query);
    CHECK(preview.offset == query.offset);
    CHECK(preview.total == 10000);
    CHECK(preview.rows.size() == 4096);
}

TEST_CASE("Continuous catalog reads preserve ordering and filters across the 100 row boundary",
          "[catalog][continuous]")
{
    LocalCatalog local;
    Catalog db(local.path());
    constexpr int kCount = 986;
    Query query{.sort = Sort::title, .offset = 900, .anchor = 801, .continuous = true};
    const auto empty = db.page(query);
    CHECK(empty.offset == 0);
    CHECK(empty.total == 0);
    CHECK(empty.rows.empty());

    std::vector<Track> inputs;
    inputs.reserve(kCount);
    for (int i = 1; i <= kCount; ++i)
    {
        auto track = local.track("Synthetic " + std::to_string(i) + ".wav");
        track.genre = i % 2 == 0 ? "Even" : "Odd";
        inputs.push_back(std::move(track));
    }
    REQUIRE(db.add({inputs.front()}) == 1);
    const auto single = db.page(query);
    CHECK(single.total == 1);
    CHECK(ids(single) == std::vector<Id>{1});

    REQUIRE(db.add(std::vector<Track>(inputs.begin() + 1, inputs.end())) == kCount - 1);
    const auto all = db.page(query);
    CHECK(all.offset == 0);
    CHECK(all.total == kCount);
    REQUIRE(all.rows.size() == kCount);
    CHECK(all.rows.front().id == 1);
    CHECK(all.rows[99].id == 100);
    CHECK(all.rows[100].id == 101);
    CHECK(all.rows.back().id == kCount);

    query.descending = true;
    query.genre = "Even";
    query.text = "syn";
    const auto filtered = db.page(query);
    CHECK(filtered.total == kCount / 2);
    REQUIRE(filtered.rows.size() == kCount / 2);
    CHECK(filtered.rows.front().id == kCount);
    CHECK(filtered.rows.back().id == 2);

    query.text = "— ?!";
    const auto noTerms = db.page(query);
    CHECK(noTerms.offset == 0);
    CHECK(noTerms.total == 0);
    CHECK(noTerms.rows.empty());
}

TEST_CASE("Continuous catalog search intersects internal fragments across searchable fields",
          "[catalog][continuous]")
{
    LocalCatalog local;
    Catalog db(local.path());
    std::vector<Track> tracks;
    constexpr int kFillerCount = 105;
    for (int row = 0; row < kFillerCount; ++row)
    {
        auto filler = local.track("Synthetic " + std::to_string(row) + ".wav");
        filler.title = "Synthetic";
        tracks.push_back(std::move(filler));
    }

    auto target = local.track("Ancestro/Carpéta/Archívo.wav");
    target.title = "Zafiró";
    target.artist = "Madrúgada Straße";
    target.album = "Horizónte";
    target.genre = "Percusión";
    auto wrongFolder = target;
    wrongFolder.path = local.track("Carpéta/Otra/Archívo.wav").path;
    wrongFolder.title = "Opción Zafiró";
    auto wrongGenre = target;
    wrongGenre.path = local.track("Otra/Carpéta/Archívo.wav").path;
    wrongGenre.title = "Opción Zafiró";
    wrongGenre.genre = "Ambiental";
    tracks.insert(tracks.end(), {wrongFolder, wrongGenre, target});
    REQUIRE(db.add(tracks) == kFillerCount + 3);
    const auto targetId = db.find(target.path).value().id;

    Query query{.sort = Sort::title, .continuous = true};
    const auto all = db.page(query);
    REQUIRE(all.rows.size() == kFillerCount + 3);
    REQUIRE(all.rows.back().id == targetId);

    query.text = "RPÉ ZÓNT CHÍ RUG ÁFIR CUS Straße";
    const auto matches = db.page(query);
    CHECK(matches.total == 1);
    CHECK(ids(matches) == std::vector<Id>{targetId});

    query.text = "afir\" OR \"synthetic*";
    CHECK(db.page(query).total == 0);
    query.text = "%_*!";
    CHECK(db.page(query).total == 0);
}

TEST_CASE("Catalog applies exact genre, search and favorites before paging", "[catalog]")
{
    LocalCatalog local;
    Catalog db(local.path());
    std::vector<Track> tracks;
    for (int row = 0; row < 243; ++row)
    {
        auto track = local.track(std::to_string(row) + ".wav");
        track.title = "Synthetic";
        track.genre = row % 2 == 0 ? "Percusión local" : "Percusión local 2";
        tracks.push_back(std::move(track));
    }
    tracks.back().genre.clear();
    REQUIRE(db.add(tracks) == 243);
    CHECK(db.sources().genres == std::vector<std::string>{"Percusión local", "Percusión local 2"});

    Query filter;
    filter.genre = tracks.front().genre;
    filter.text = "synt percusion";
    const auto firstPage = db.page(filter);
    CHECK(firstPage.total == 121);
    REQUIRE(firstPage.rows.size() == 100);
    CHECK(firstPage.rows.front().id == 1);
    CHECK(firstPage.rows.back().id == 199);
    filter.offset = 100;
    const auto secondPage = db.page(filter);
    CHECK(secondPage.total == 121);
    REQUIRE(secondPage.rows.size() == 21);
    CHECK(secondPage.rows.front().id == 201);
    CHECK(secondPage.rows.back().id == 241);

    db.favorite(241, true);
    db.favorite(242, true);
    filter.offset = 0;
    filter.favorites = true;
    CHECK(ids(db.page(filter)) == std::vector<Id>{241});
    filter.genre = "' OR 1=1 --";
    CHECK(db.page(filter).total == 0);
}
TEST_CASE("Catalog sorts effective analyses globally before paging with unknowns last",
          "[catalog][analysis]")
{
    LocalCatalog local;
    Catalog db(local.path());
    std::vector<Track> inputs;
    for (int i = 0; i < 102; ++i)
    {
        auto row = local.track(std::to_string(1000 + i) + ".wav");
        row.identity = std::to_string(1000 + i);
        inputs.push_back(std::move(row));
    }
    REQUIRE(db.add(inputs) == 102);
    const auto faster = db.find(inputs.front().path).value();
    const auto slower = db.find(inputs.back().path).value();
    Analysis fast{4440000, 48000, 16900};
    fast.key = 11;
    fast.gainDb = -2.25;
    Analysis slow{4440000, 48000, 9000};
    slow.key = 2;
    slow.gainDb = -10.5;
    db.saveAnalysis(faster, fast);
    db.saveAnalysis(slower, slow);
    db.saveGrid(faster, grid::BeatGrid{8000});
    Query query;
    REQUIRE(query.sort == Sort::bpm);
    const auto expectFirst = [&](Id a, Id b)
    {
        const auto page = db.page(query);
        REQUIRE(page.total == 102);
        CHECK(page.rows[0].id == a);
        CHECK(page.rows[1].id == b);
        CHECK_FALSE(page.rows[2].analysis);
    };
    expectFirst(faster.id, slower.id);
    query.descending = true;
    expectFirst(slower.id, faster.id);
    query.descending = false;
    for (const auto key : {Sort::key, Sort::gain})
    {
        query.sort = key;
        expectFirst(slower.id, faster.id);
    }
    query.offset = 100;
    const auto secondPage = db.page(query);
    REQUIRE(secondPage.rows.size() == 2);
    CHECK_FALSE(secondPage.rows.front().analysis);
    query.offset = 0;
    query.playlist = db.create("Mezcla");
    db.append(query.playlist, faster.id);
    db.append(query.playlist, slower.id);
    db.append(query.playlist, slower.id);
    CHECK(ids(db.page(query)) == std::vector<Id>{faster.id, slower.id, slower.id});
    query.playlistSort = true;
    CHECK(ids(db.page(query)) == std::vector<Id>{slower.id, slower.id, faster.id});
    const auto sortedOccurrences = db.page(query).rows;
    CHECK(sortedOccurrences[0].item < sortedOccurrences[1].item);
}

TEST_CASE("Catalog reimport revalidates the old reference without replacing its saved data",
          "[catalog][analysis]")
{
    LocalCatalog local;
    Catalog db(local.path());
    auto input = local.track("Guardada.wav");
    input.identity = "original";
    REQUIRE(db.add({input}) == 1);
    const auto reference = db.find(input.path).value();
    const grid::BeatGrid kGrid{12700, 20};
    constexpr Analysis kAnalysis{4440000, 48000, 12500};
    db.saveAnalysis(reference, kAnalysis);
    db.saveGrid(reference, kGrid);
    Query playlist;
    playlist.playlist = db.create("Conservar");
    db.append(playlist.playlist, reference.id);
    db.save(Memory{Saved{reference, 49, reference.rate, reference.revision}, std::nullopt});

    auto changed = input;
    changed.identity = "replacement";
    changed.status = Status::incompatible;
    changed.size += 40;
    CHECK(db.add({changed}) == 0);
    auto row = db.find(input.path).value();
    CHECK(row.status == Status::changed);
    CHECK(row.revision == reference.revision);
    CHECK(row.identity == reference.identity);
    CHECK_FALSE(row.analysis);
    CHECK(row.grid == kGrid);
    CHECK(ids(db.page(playlist)) == std::vector<Id>{reference.id});
    REQUIRE(db.sources().saved[0]);
    CHECK(db.sources().saved[0]->frame == 49);
    CHECK(db.sources().saved[0]->track.status == Status::changed);

    REQUIRE(db.add({input}) == 0);
    row = db.find(input.path).value();
    CHECK(row.status == Status::available);
    CHECK(row.analysis == kAnalysis);
    CHECK(row.grid == kGrid);
    CHECK(db.sources().saved[0]->track.analysis == kAnalysis);

    changed = input;
    ++changed.modified;
    REQUIRE(db.add({changed}) == 0);
    CHECK(db.find(input.path)->status == Status::changed);
}
TEST_CASE("Version 8 preserves legacy incompatibility and persists protection separately",
          "[catalog][protected-content]")
{
    LocalCatalog local;
    auto legacy = local.track("Legacy.wav");
    legacy.identity = "legacy-file";
    legacy.status = Status::incompatible;
    auto locked = local.track("Protected.m4p");
    locked.identity = "protected-file";
    locked.status = Status::protectedContent;
    auto playable = local.track("Playable.wav");
    playable.identity = "playable-file";
    {
        Catalog db(local.path());
        REQUIRE(db.add({legacy, playable}) == 2);
    }
    {
        const auto old = sql::open(local.path());
        sql::execute(
            old.get(),
            "DROP TABLE history_items; DROP TABLE history_sessions; DROP TABLE smart_lists; "
            "ALTER TABLE tracks DROP COLUMN protected_content; "
            "ALTER TABLE track_analysis DROP COLUMN source_info; ALTER TABLE track_analysis DROP "
            "COLUMN energy; "
            "ALTER TABLE track_analysis DROP COLUMN beat_frames; "
            "PRAGMA user_version=7");
    }
    Id lockedId{};
    {
        Catalog db(local.path());
        CHECK(schema(sql::open(local.path()).get()) == 13);
        CHECK(db.find(legacy.path)->status == Status::incompatible);
        CHECK(db.analysisCount() == 2);
        REQUIRE(db.add({locked}) == 1);
        const auto track = db.find(locked.path);
        REQUIRE(track);
        lockedId = track->id;
        CHECK(track->status == Status::protectedContent);
        CHECK(db.sources().total == 3);
        CHECK(db.sources().issues == 2);
        CHECK(db.analysisCount() == 2);
        CHECK(db.batch(0, 100).size() == 3);
        const auto candidates = db.batch(0, 100, true);
        REQUIRE(candidates.size() == 2);
        CHECK(candidates[0].status == Status::incompatible);
        CHECK(candidates[1].status == Status::available);
        CHECK(db.batch(lockedId, 100, true).empty());
        Query filter;
        filter.issues = true;
        filter.sort = Sort::status;
        const auto issues = db.page(filter);
        REQUIRE(issues.rows.size() == 2);
        CHECK(issues.rows.back().status == Status::protectedContent);
        const auto sqlite = sql::open(local.path());
        sql::Statement saved(sqlite.get(),
                             "SELECT status,protected_content FROM tracks WHERE id=?");
        saved.bind(1, lockedId);
        REQUIRE(saved.step());
        CHECK(saved.integer(0) == 5);
        CHECK(saved.integer(1) == 1);
    }
    Catalog reopened(local.path());
    CHECK(reopened.find(locked.path)->status == Status::protectedContent);
    CHECK(reopened.analysisCount() == 2);
}

TEST_CASE("Protection follows source identity through recheck, status and relink",
          "[catalog][protected-content]")
{
    LocalCatalog local;
    Catalog db(local.path());
    auto input = local.track("Existing.m4p");
    input.identity = "same-source";
    REQUIRE(db.add({input}) == 1);
    const auto original = db.find(input.path);
    REQUIRE(original);
    auto locked = input;
    locked.status = Status::protectedContent;
    locked.rate = 0.;
    CHECK(db.add({locked}) == 0);
    CHECK(db.find(input.path)->status == Status::protectedContent);
    CHECK(db.analysisCount() == 0);
    CHECK(db.add({input}) == 0);
    CHECK(db.find(input.path)->status == Status::available);

    db.status(original->id, original->revision, Status::protectedContent);
    db.status(original->id, original->revision + 1, Status::available);
    CHECK(db.find(input.path)->status == Status::protectedContent);
    auto replacement = locked;
    replacement.identity = "other-source";
    replacement.modified++;
    CHECK(db.add({replacement}) == 0);
    const auto changed = db.find(input.path);
    REQUIRE(changed);
    CHECK(changed->status == Status::changed);
    CHECK(changed->revision == original->revision);
    CHECK(db.analysisCount() == 1);

    replacement.path = local.track("Moved.m4p").path;
    db.relink(original->id, changed->revision, replacement);
    const auto moved = db.find(replacement.path);
    REQUIRE(moved);
    CHECK(moved->id == original->id);
    CHECK(moved->revision == original->revision + 1);
    CHECK(moved->status == Status::protectedContent);
    CHECK(db.batch(0, 1, true).empty());

    auto clear = input;
    clear.path = local.track("Clear.wav").path;
    db.relink(moved->id, moved->revision, clear);
    CHECK(db.find(clear.path)->status == Status::available);
    CHECK(db.analysisCount() == 1);
}

TEST_CASE("An anchor follows the track across pages after the order or BPM changes",
          "[catalog][analysis]")
{
    LocalCatalog local;
    Catalog db(local.path());
    std::vector<Track> inputs;
    for (int i = 0; i < 102; ++i)
    {
        auto row = local.track(std::to_string(1000 + i) + ".wav");
        row.artist = i == 101 ? "Outro" : "Intro";
        row.identity = std::to_string(1000 + i);
        inputs.push_back(std::move(row));
    }
    REQUIRE(db.add(inputs) == 102);
    const auto anchor = db.find(inputs.back().path).value();
    Query query;
    query.anchor = anchor.id;
    query.sort = Sort::title;
    auto page = db.page(query);
    CHECK(page.offset == 100);
    REQUIRE(page.rows.size() == 2);
    CHECK(page.rows.back().id == query.anchor);

    query.descending = true;
    page = db.page(query);
    CHECK(page.offset == 0);
    REQUIRE_FALSE(page.rows.empty());
    CHECK(page.rows.front().id == anchor.id);

    query.sort = Sort::bpm;
    query.descending = false;
    page = db.page(query);
    CHECK(page.offset == 100);
    db.saveGrid(anchor, grid::BeatGrid{9750});
    query.offset = 100;
    page = db.page(query);
    CHECK(page.offset == 0);
    REQUIRE_FALSE(page.rows.empty());
    CHECK(page.rows.front().id == anchor.id);

    query.text = "Intro";
    page = db.page(query);
    CHECK(page.total == 101);
    CHECK(page.offset == query.offset);
    REQUIRE(page.rows.size() == 1);
    CHECK(page.rows.back().id != anchor.id);
    query.folderPreview = true;
    const auto parent = local.path().parent_path().u8string();
    query.folder.assign(parent.begin(), parent.end());
    query.text.clear();
    query.offset = 0;
    page = db.page(query);
    REQUIRE(page.rows.size() == 102);
    CHECK(page.offset == 0);
    CHECK(page.rows.back().id == anchor.id);
}

TEST_CASE("A playlist anchor follows an exact occurrence when returning to manual order",
          "[catalog][analysis]")
{
    LocalCatalog local;
    const auto input = local.track("Dos apariciones.wav");
    Catalog db(local.path());
    REQUIRE(db.add({input}) == 1);
    const auto track = db.find(input.path).value();
    Query query;
    query.playlist = db.create("Conjunto");
    for (int i = 0; i < 102; ++i)
        db.append(query.playlist, track.id);
    query.offset = 100;
    const auto lastPage = db.page(query);
    REQUIRE(lastPage.rows.size() == 2);
    CHECK(lastPage.offset == 100);
    query.anchor = lastPage.rows.back().item;
    query.offset = 0;
    CHECK(db.page(query).offset == 100);
    query.descending = true;
    const auto reversed = db.page(query);
    CHECK(reversed.offset == 0);
    REQUIRE_FALSE(reversed.rows.empty());
    CHECK(reversed.rows.front().item == query.anchor);
    CHECK(reversed.rows.front().id == track.id);

    query.continuous = true;
    query.descending = false;
    const auto continuous = db.page(query);
    CHECK(continuous.offset == 0);
    CHECK(continuous.total == 102);
    REQUIRE(continuous.rows.size() == 102);
    CHECK(continuous.rows[100].item == lastPage.rows.front().item);
    CHECK(continuous.rows.back().item == lastPage.rows.back().item);
    db.move(continuous.rows.back().item, -1);
    db.drop(continuous.rows[100].item);
    const auto edited = db.page(query);
    REQUIRE(edited.rows.size() == 101);
    CHECK(edited.rows.back().item == query.anchor);
}
TEST_CASE("Catalog title order and BPM ties compare digit runs naturally", "[catalog][analysis]")
{
    LocalCatalog local;
    Catalog db(local.path());
    constexpr std::array names{"Track 10",
                               "Track 3",
                               "Track 02",
                               "Track 2",
                               "Track 18446744073709551616",
                               "Track 9223372036854775807",
                               "Track 000",
                               "Track 0",
                               "Track 1",
                               "Track 4"};
    for (std::size_t i = 0; i < names.size(); ++i)
    {
        auto row = local.track(std::string(names[i]) + ".wav");
        row.title = names[i];
        row.identity = std::to_string(i);
        REQUIRE(db.add({row}) == 1);
        if (i != 8)
        {
            const Analysis value{4440000, 48000, i == 9 ? 12500 : 12000};
            db.saveAnalysis(db.find(row.path).value(), value);
        }
    }
    const auto titles = [&](const Query &query)
    {
        std::vector<std::string> result;
        for (const auto &row : db.page(query).rows)
            result.push_back(row.title);
        return result;
    };
    Query query;
    query.sort = Sort::title;
    const std::vector<std::string> ordered{"Track 0",
                                           "Track 000",
                                           "Track 1",
                                           "Track 2",
                                           "Track 02",
                                           "Track 3",
                                           "Track 4",
                                           "Track 10",
                                           "Track 9223372036854775807",
                                           "Track 18446744073709551616"};
    CHECK(titles(query) == ordered);
    query.descending = true;
    CHECK(titles(query) == std::vector<std::string>{ordered.rbegin(), ordered.rend()});
    query.sort = Sort::bpm;
    CHECK(titles(query) == std::vector<std::string>{"Track 4", "Track 0", "Track 000", "Track 2",
                                                    "Track 02", "Track 3", "Track 10",
                                                    "Track 9223372036854775807",
                                                    "Track 18446744073709551616", "Track 1"});
    query.descending = false;
    CHECK(titles(query) ==
          std::vector<std::string>{"Track 0", "Track 000", "Track 2", "Track 02", "Track 3",
                                   "Track 10", "Track 9223372036854775807",
                                   "Track 18446744073709551616", "Track 4", "Track 1"});
}

} // namespace dj::library

namespace dj::library
{
namespace
{
auto variableAnalysis(int rate = 48000) -> Analysis
{
    Analysis result{.frames = 32LL * rate,
                    .rate = rate,
                    .bpm100 = 12000,
                    .pulseFrame = 1024,
                    .key = 14,
                    .gainDb = -1.,
                    .peak = .8,
                    .rms = .2};
    result.beatFrames.push_back(*result.pulseFrame);
    for (int i = 0; i < 63; ++i)
        result.beatFrames.push_back(result.beatFrames.back() + rate / 2 + i * 5 - 173);
    result.firstBeatFrame = result.beatFrames[3];
    return result;
}
} // namespace

TEST_CASE("Version 9 adds positions for variable beats and leaves version 8 grids intact",
          "[catalog][analysis]")
{
    LocalCatalog local;
    auto source = local.track("Beat map.wav");
    source.identity = "beat-map";
    const grid::BeatGrid manual{12000, 1234};
    const auto uniform = Analysis{.frames = 32 * 48000,
                                  .rate = 48000,
                                  .bpm100 = 12000,
                                  .pulseFrame = 12,
                                  .firstBeatFrame = 48012,
                                  .key = 18};
    {
        Catalog db(local.path());
        REQUIRE(db.add({source}) == 1);
        const auto track = db.find(source.path).value();
        db.saveGrid(track, manual);
        db.saveAnalysis(track, uniform);
        db.favorite(track.id, true);
        db.save(Memory{Saved{track, 4321, track.rate, track.revision}, std::nullopt});
    }
    {
        const auto old = sql::open(local.path());
        sql::execute(old.get(), R"SQL(
            DROP TABLE history_items; DROP TABLE history_sessions; DROP TABLE smart_lists;
            ALTER TABLE track_analysis DROP COLUMN source_info; ALTER TABLE track_analysis DROP COLUMN energy;
            ALTER TABLE track_analysis DROP COLUMN beat_frames;
            UPDATE track_analysis SET version=8;
            PRAGMA user_version=8;
        )SQL");
    }
    const auto variable = variableAnalysis();
    {
        Catalog migrated(local.path());
        const auto raw = sql::open(local.path());
        CHECK(schema(raw.get()) == 13);
        sql::Statement added(raw.get(), "SELECT beat_frames FROM track_analysis");
        REQUIRE(added.step());
        CHECK(added.isNull(0));
        added.finish();
        const auto track = migrated.find(source.path).value();
        CHECK(track.analysis == uniform);
        CHECK(track.analysisVersion == 8);
        CHECK(currentAnalysis(track));
        CHECK(track.favorite);
        CHECK(track.grid == manual);
        migrated.saveAnalysis(track, variable);
    }
    Catalog reopened(local.path());
    const auto track = reopened.find(source.path).value();
    CHECK(track.analysis == variable);
    CHECK(track.analysisVersion == 9);
    CHECK(track.grid == manual);
    CHECK(reopened.page({}).rows.front().analysis == variable);
    CHECK(reopened.batch(0, 2).front().analysis == variable);
    const auto saved = reopened.sources().saved[0];
    REQUIRE(saved);
    CHECK(saved->track.analysis == variable);
    CHECK(saved->frame == 4321);
    const auto raw = sql::open(local.path());
    sql::Statement stored(raw.get(), "SELECT length(beat_frames), hex(substr(beat_frames,1,4)) "
                                     "FROM track_analysis");
    REQUIRE(stored.step());
    CHECK(stored.integer(0) == 256);
    CHECK(stored.text(1) == "00040000");
    auto backup = local.path();
    backup += ".before-migration";
    CHECK_FALSE(std::filesystem::exists(backup));
}

TEST_CASE("Variable beat frame caches round trip at both rates with or without a first time",
          "[catalog][analysis]")
{
    auto rate = 44100;
    SECTION("44.1 kHz") {}
    SECTION("48 kHz") { rate = 48000; }
    LocalCatalog local;
    auto source = local.track("Beat only.wav");
    source.rate = rate;
    source.identity = "beat-only";
    auto analysis = variableAnalysis(rate);
    analysis.firstBeatFrame.reset();
    {
        Catalog db(local.path());
        REQUIRE(db.add({source}) == 1);
        db.saveAnalysis(db.find(source.path).value(), analysis);
    }
    Catalog reopened(local.path());
    const auto track = reopened.find(source.path).value();
    CHECK(track.analysis == analysis);
    CHECK(currentAnalysis(track));
    const auto manual =
        grid::BeatGrid{analysis.bpm100, analysis.pulseFrame,
                       std::make_shared<const std::vector<std::int64_t>>(analysis.beatFrames)};
    CHECK_THROWS(reopened.saveGrid(track, manual));
    CHECK_FALSE(reopened.find(source.path)->grid);
    auto fixed = analysis;
    fixed.beatFrames.clear();
    reopened.saveAnalysis(track, fixed);
    CHECK(reopened.find(source.path)->analysis == fixed);
    const auto raw = sql::open(local.path());
    sql::Statement clear(raw.get(), "SELECT beat_frames FROM track_analysis");
    REQUIRE(clear.step());
    CHECK(clear.isNull(0));
}

TEST_CASE("Catalog rejects invalid variable beat positions atomically", "[catalog][analysis]")
{
    LocalCatalog local;
    auto source = local.track("Invalid positions.wav");
    source.identity = "invalid-positions";
    Catalog db(local.path());
    REQUIRE(db.add({source}) == 1);
    const auto track = db.find(source.path).value();
    const auto reference = variableAnalysis();
    db.saveAnalysis(track, reference);
    auto bad = reference;
    SECTION("Too few beats") { bad.beatFrames.resize(23); }
    SECTION("Too many beats") { bad.beatFrames.resize(2049); }
    SECTION("Unsorted") { bad.beatFrames[8] = bad.beatFrames[7] - 1; }
    SECTION("Duplicate") { bad.beatFrames[8] = bad.beatFrames[7]; }
    SECTION("Too close") { bad.beatFrames[8] = bad.beatFrames[7] + bad.rate * 22 / 100 - 1; }
    SECTION("Too far") { bad.beatFrames[8] = bad.beatFrames[7] + bad.rate * 125 / 100 + 1; }
    SECTION("Beyond audio") { bad.beatFrames.back() = bad.frames; }
    SECTION("Missing initial pulse") { bad.pulseFrame.reset(); }
    SECTION("Wrong initial pulse") { bad.pulseFrame = bad.beatFrames[1]; }
    SECTION("First time after the first bar") { bad.firstBeatFrame = bad.beatFrames[4]; }
    SECTION("First time between beats") { bad.firstBeatFrame = bad.beatFrames[3] + 1; }
    CHECK_THROWS(db.saveAnalysis(track, bad));
    CHECK(db.find(source.path)->analysis == reference);
}

TEST_CASE("A malformed variable grid keeps the track and non-rhythmic analysis data",
          "[catalog][analysis]")
{
    LocalCatalog local;
    auto source = local.track("Malformed.wav");
    source.identity = "malformed-source";
    const auto reference = variableAnalysis();
    {
        Catalog db(local.path());
        REQUIRE(db.add({source}) == 1);
        db.saveAnalysis(db.find(source.path).value(), reference);
    }
    {
        const auto raw = sql::open(local.path());
        const char *alter{"UPDATE track_analysis SET beat_frames=X'01'"};
        SECTION("Unaligned byte count") {}
        SECTION("Oversized blob")
        {
            alter = "UPDATE track_analysis SET beat_frames=zeroblob(8196)";
        }
        SECTION("Aligned but invalid positions")
        {
            alter = "UPDATE track_analysis SET beat_frames=zeroblob(256)";
        }
        SECTION("Blob from an old version") { alter = "UPDATE track_analysis SET version=8"; }
        sql::execute(raw.get(), alter);
    }
    Catalog reopened(local.path());
    const auto track = reopened.find(source.path).value();
    auto preserved = reference;
    preserved.beatFrames.clear();
    preserved.pulseFrame.reset();
    preserved.firstBeatFrame.reset();
    CHECK(track.analysis == preserved);
    CHECK(track.status == Status::available);
    CHECK(reopened.page({}).total == 1);
    CHECK(track.damagedGrid);
    CHECK_FALSE(currentAnalysis(track));
    reopened.saveAnalysis(track, reference);
    const auto repaired = Catalog(local.path()).find(source.path).value();
    CHECK(currentAnalysis(repaired));
    CHECK_FALSE(repaired.damagedGrid);
    CHECK(repaired.analysis == reference);
}

TEST_CASE("An exported catalog includes committed WAL data and restores independently",
          "[catalog][copy-catalog]")
{
    namespace fs = std::filesystem;
    LocalCatalog local;
    auto input = local.track("Río Ñ.wav");
    input.identity = "backup-track";
    input.title = "Preparación Ñ";
    auto analysis = variableAnalysis();
    analysis.energy = 0.375;
    const grid::BeatGrid manual{12300, 4321};
    Id list{}, queue{}, id{};
    {
        Catalog db(local.path());
        REQUIRE(db.add({input}) == 1);
        const auto track = db.find(input.path).value();
        id = track.id;
        list = db.create("Selección");
        db.append(list, id);
        db.append(list, id);
        db.save(Memory{Saved{track, 1234, track.rate, track.revision}, std::nullopt});
        db.saveGrid(track, manual);
        db.saveAnalysis(track, analysis);
        queue = db.sources().upNext.id;
        const auto ref = TrackRef{id, track.revision};
        db.enqueue(std::array{ref, ref});
    }
    auto writer = sql::open(local.path());
    sql::execute(writer.get(), "PRAGMA journal_mode=WAL; PRAGMA wal_autocheckpoint=0;"
                               "PRAGMA foreign_keys=ON; UPDATE tracks SET favorite=1;");
    int expected = 13;
    SECTION("Version 13") {}
    SECTION("Version 12")
    {
        sql::execute(writer.get(),
                     "ALTER TABLE track_analysis DROP COLUMN source_info; PRAGMA user_version=12;");
        expected = 12;
    }
    SECTION("Version 11")
    {
        sql::execute(writer.get(),
                     "ALTER TABLE track_analysis DROP COLUMN source_info; ALTER TABLE "
                     "track_analysis DROP COLUMN energy; PRAGMA user_version=11;");
        expected = 11;
    }
    SECTION("Version 10")
    {
        sql::execute(writer.get(), "DROP TABLE history_items; DROP TABLE history_sessions; "
                                   "DROP TABLE smart_lists; ALTER TABLE track_analysis DROP COLUMN "
                                   "source_info; ALTER TABLE track_analysis DROP COLUMN energy; "
                                   "PRAGMA user_version=10;");
        expected = 10;
    }
    SECTION("Version 9")
    {
        sql::execute(
            writer.get(),
            "DROP TABLE history_items; DROP TABLE history_sessions; DROP TABLE smart_lists; "
            "ALTER TABLE track_analysis DROP COLUMN source_info; ALTER TABLE track_analysis DROP "
            "COLUMN energy; "
            "DELETE FROM playlists WHERE name_key=''; PRAGMA user_version=9;");
        expected = 9;
    }
    auto wal = local.path();
    wal += "-wal";
    REQUIRE(fs::file_size(wal) > 0);
    const auto original = bytes(local.path());
    const auto committedWal = bytes(wal);
    sql::Transaction uncommitted(writer.get());
    sql::execute(writer.get(), "UPDATE tracks SET favorite=0;");

    const auto exportFolder = local.path().parent_path() / fs::path(u8"Respaldo Ñ");
    const auto exported = exportFolder / "catalog.sqlite3";
    sql::copyCatalog(local.path(), exportFolder);
    REQUIRE(fs::is_regular_file(exported));
    CHECK(std::distance(fs::directory_iterator(exportFolder), fs::directory_iterator{}) == 1);
    CHECK(schema(sql::open(exported).get()) == expected);
    CHECK(bytes(local.path()) == original);
    CHECK(bytes(wal) == committedWal);
    const auto snapshot = bytes(exported);
    const auto recoveredFolder = local.path().parent_path() / fs::path(u8"Perfil vacío");
    sql::copyCatalog(exported, recoveredFolder);
    const auto recoveredFile = recoveredFolder / "catalog.sqlite3";
    REQUIRE(schema(sql::open(recoveredFile).get()) == expected);
    Catalog recovered(recoveredFile);
    CHECK(recovered.find(input.path)->title == input.title);
    CHECK(recovered.find(input.path)->favorite);
    if (expected < 12)
        analysis.energy.reset();
    CHECK(recovered.find(input.path)->analysis == analysis);
    REQUIRE(recovered.find(input.path)->grid);
    CHECK(recovered.find(input.path)->grid == manual);
    REQUIRE(recovered.sources().saved[0]);
    CHECK(recovered.sources().saved[0]->frame == 1234);
    CHECK(ids(recovered.page(Query{.playlist = list})) == std::vector<Id>{id, id});
    const auto restoredQueue = recovered.sources().upNext;
    if (expected >= 10)
    {
        CHECK(restoredQueue.id == queue);
        CHECK(ids(recovered.page(Query{.playlist = queue})) == std::vector<Id>{id, id});
    }
    else
    {
        CHECK(restoredQueue.count == 0);
    }
    CHECK(bytes(exported) == snapshot);
}

TEST_CASE("Exporting a catalog rejects unsafe destinations without touching existing content",
          "[catalog][copy-catalog]")
{
    namespace fs = std::filesystem;
    LocalCatalog local;
    {
        Catalog db(local.path());
        REQUIRE(db.create("Lista") > 0);
    }
    auto destination = local.path().parent_path() / "salida";
    const auto original = bytes(local.path());
    SECTION("Missing parent") { destination /= "nueva"; }
    SECTION("Existing folder")
    {
        REQUIRE(fs::create_directory(destination));
        std::ofstream(destination / "catalog.sqlite3") << "preserve";
    }
    SECTION("Existing file") { std::ofstream(destination) << "preserve"; }
#ifndef _WIN32
    SECTION("Existing destination symlink")
    {
        const auto target = local.path().parent_path() / "target";
        REQUIRE(fs::create_directory(target));
        std::ofstream(target / "catalog.sqlite3") << "preserve";
        fs::create_directory_symlink(target, destination);
    }
#endif
    REQUIRE_THROWS(sql::copyCatalog(local.path(), destination));
    CHECK(bytes(local.path()) == original);
    if (fs::is_directory(destination))
        CHECK(bytes(destination / "catalog.sqlite3") == "preserve");
    else if (fs::is_regular_file(destination))
        CHECK(bytes(destination) == "preserve");
    else
        CHECK_FALSE(fs::exists(destination.parent_path()));
}

TEST_CASE("Exporting an invalid catalog leaves source and destination intact",
          "[catalog][copy-catalog]")
{
    namespace fs = std::filesystem;
    LocalCatalog local;
    const auto destination = local.path().parent_path() / "salida";
    SECTION("Missing source") {}
    SECTION("Corrupt source") { std::ofstream(local.path()) << "not sqlite"; }
    SECTION("Unrelated database")
    {
        auto raw = sql::open(local.path());
        sql::execute(raw.get(), "CREATE TABLE unrelated(name TEXT);");
    }
    SECTION("A catalog identity without the required schema")
    {
        auto raw = sql::open(local.path());
        sql::execute(raw.get(), "PRAGMA application_id=1145717826; PRAGMA user_version=10;");
    }
    SECTION("A renamed track column")
    {
        Catalog catalog(local.path());
        auto raw = sql::open(local.path());
        sql::execute(raw.get(), "ALTER TABLE tracks RENAME COLUMN favorite TO broken;");
    }
    SECTION("Missing internal queue")
    {
        Catalog catalog(local.path());
        auto raw = sql::open(local.path());
        sql::execute(raw.get(), "DELETE FROM playlists WHERE name_key='';");
    }
    const bool hadSource = fs::exists(local.path());
    const auto original = bytes(local.path());
    CHECK_THROWS(sql::copyCatalog(local.path(), destination));
    CHECK_FALSE(fs::exists(destination));
    CHECK(fs::exists(local.path()) == hadSource);
    CHECK(bytes(local.path()) == original);
}

TEST_CASE("Tone counts span the filtered source before pagination and preserve row anchors",
          "[catalog][fifths]")
{
    LocalCatalog local;
    Catalog db(local.path());
    std::vector<Track> inputs;
    for (int i = 0; i < 108; ++i)
    {
        auto row = local.track(std::to_string(i) + ".wav");
        row.identity = "tone-" + std::to_string(i);
        row.title = i == 107 ? "Outro" : "Intro";
        row.genre = i == 106 ? "Rock" : "Dance";
        inputs.push_back(std::move(row));
    }
    REQUIRE(db.add(inputs) == 108);
    auto analysis = variableAnalysis();
    for (std::size_t i = 0; i < inputs.size(); ++i)
    {
        if (i == 105)
            continue;
        analysis.key = i < 102 ? 0 : i < 104 ? 21 : i == 104 ? -1 : 7;
        db.saveAnalysis(db.find(inputs[i].path).value(), analysis);
    }
    Query query{.text = "Intro", .genre = "Dance", .countTones = true};
    const auto first = db.page(query);
    CHECK(first.total == 106);
    CHECK(first.rows.size() == 100);
    CHECK(first.tones.keys[0] == 102);
    CHECK(first.tones.keys[21] == 2);
    CHECK(first.tones.keys[7] == 0);
    CHECK(first.tones.unknown == 2);
    query.tone = 0;
    query.offset = 100;
    const auto last = db.page(query);
    REQUIRE(last.rows.size() == 2);
    CHECK(last.total == 102);
    CHECK(last.tones.keys == first.tones.keys);
    CHECK(last.tones.unknown == 2);
    query.anchor = last.rows.back().id;
    query.offset = 0;
    CHECK(db.page(query).offset == 100);
    query.anchor = 0;
    query.tone = 21;
    const auto minor = db.page(query);
    REQUIRE(minor.rows.size() == 2);
    Query anchored = query;
    anchored.anchor = minor.rows.back().id;
    anchored.offset = 100;
    const auto focused = db.page(anchored);
    REQUIRE(focused.offset == 0);
    REQUIRE(focused.rows.size() == 2);
    CHECK(focused.rows.back().id == anchored.anchor);
    for (const auto &row : minor.rows)
        CHECK(row.analysis.value().key == 21);
    query.tone = -1;
    const auto unknown = db.page(query);
    CHECK(unknown.total == 2);
    for (const auto &row : unknown.rows)
        CHECK((!row.analysis || row.analysis->key == -1));
    query.tone = 23;
    CHECK(db.page(query).total == 0);
    CHECK(db.page(query).tones.keys[0] == 102);
    query.countTones = false;
    query.tone = 0;
    CHECK(db.page(query).total == 102);
    query.countTones = true;
    query.continuous = true;
    const auto continuous = db.page(query);
    CHECK(continuous.total == 102);
    CHECK(continuous.rows.size() == 102);
    CHECK(continuous.tones.keys == first.tones.keys);
    CHECK(continuous.tones.unknown == first.tones.unknown);
    query.tone = 24;
    CHECK_THROWS_AS(db.page(query), std::invalid_argument);
    query.tone = -2;
    CHECK_THROWS_AS(db.page(query), std::invalid_argument);
}

TEST_CASE("Tone filters respect repeated items, smart lists and temporary paths",
          "[catalog][fifths]")
{
    LocalCatalog local;
    Catalog db(local.path());
    auto a = local.track("One.wav"), b = local.track("Two.wav");
    a.identity = "tone-a";
    b.identity = "tone-b";
    REQUIRE(db.add({a, b}) == 2);
    const auto track = db.find(a.path).value();
    const auto other = db.find(b.path).value();
    auto analysis = variableAnalysis();
    analysis.key = 23;
    db.saveAnalysis(track, analysis);
    const auto playlist = db.create("Library");
    db.append(playlist, track.id);
    db.append(playlist, other.id);
    db.append(playlist, track.id);
    auto page = db.page(Query{.playlist = playlist, .tone = 23, .countTones = true});
    REQUIRE(page.rows.size() == 2);
    CHECK(page.rows[0].item != page.rows[1].item);
    CHECK(page.tones.unknown == 1);
    CHECK(page.tones.keys[23] == 2);
    const auto smart = db.saveSmart(0, "Selected", SmartRule{.key = 23, .genre = {}});
    page = db.page(Query{.smartList = smart, .tone = -1, .countTones = true});
    CHECK(page.total == 0);
    CHECK(page.tones.keys[23] == 1);
    const auto session = db.startHistory(1000);
    db.appendHistory(session, {track.id, track.revision}, 0, 1200);
    db.appendHistory(session, {track.id, track.revision}, 1, 1300);
    page = db.page(Query{.history = session, .tone = 23, .countTones = true});
    CHECK(page.total == 2);
    CHECK(page.tones.keys[23] == 2);
    page = db.page(Query{.text = "One",
                         .folderPreview = true,
                         .previewPaths = {a.path, b.path},
                         .countTones = true});
    REQUIRE(page.rows.size() == 1);
    CHECK(page.rows.front().id == track.id);
    CHECK(page.tones.unknown == 0);
    CHECK(page.tones.keys[23] == 1);
    Query batch{
        .text = "One", .folderPreview = true, .tone = 23, .countTones = true, .continuous = true};
    batch.previewPaths.assign(257, a.path);
    batch.previewPaths[255] = b.path;
    batch.previewPaths.emplace_back("missing");
    page = db.page(batch);
    REQUIRE(page.rows.size() == 256);
    CHECK(page.tones.keys[23] == 256);
    CHECK(page.tones.unknown == 0);
    batch.tone = -1;
    page = db.page(batch);
    CHECK(page.total == 0);
    CHECK(page.tones.keys[23] == 256);
    db.status(track.id, track.revision, Status::missing);
    page = db.page(Query{
        .folderPreview = true, .previewPaths = {a.path, b.path}, .tone = -1, .countTones = true});
    CHECK(page.tones.unknown == 2);
    CHECK(page.total == 2);
    CHECK(db.page(Query{.history = session, .tone = 23, .countTones = true}).total == 0);
}

TEST_CASE("Deleting missing tracks requires the confirmed reference and missing status",
          "[catalog][purge-missing]")
{
    LocalCatalog local;
    Catalog db(local.path());
    CHECK(db.sources().missing == 0);
    CHECK(db.missingTracks().empty());
    CHECK(db.removeMissing({}) == 0);
    auto absent = local.track("Absent.wav");
    absent.identity = "volume/first";
    const auto recovered = local.track("Recovered.wav");
    const auto unconfirmed = local.track("Unconfirmed.wav");
    REQUIRE(db.add({absent, recovered, unconfirmed}) == 3);
    const auto a = db.find(absent.path).value();
    const auto b = db.find(recovered.path).value();
    const auto c = db.find(unconfirmed.path).value();
    db.status(a.id, a.revision, Status::missing);
    db.status(b.id, b.revision, Status::missing);
    auto confirmed = db.missingTracks();
    REQUIRE(confirmed.size() == 2);
    CHECK(db.sources().missing == 2);
    CHECK(confirmed[0].id == a.id);
    CHECK(confirmed[0].revision == a.revision);
    CHECK(confirmed[0].path == a.path);
    CHECK(confirmed[0].identity == a.identity);
    CHECK(confirmed[0].size == a.size);
    CHECK(confirmed[0].modified == a.modified);
    CHECK(confirmed[0].status == Status::missing);
    CHECK(confirmed[1].id == b.id);
    db.status(c.id, c.revision, Status::missing);

    for (auto status : {Status::available, Status::pending, Status::denied, Status::changed,
                        Status::incompatible, Status::protectedContent})
    {
        db.status(b.id, b.revision, status);
        CHECK(db.removeMissing({confirmed[1]}) == 0);
        CHECK(db.find(b.path).value().status == status);
    }
    const auto &candidate = confirmed[0];
    {
        auto stale = candidate;
        SECTION("Changed ID") { stale.id = b.id; }
        SECTION("Changed revision") { ++stale.revision; }
        SECTION("Changed path") { stale.path = b.path; }
        SECTION("Changed identity") { stale.identity += "-replacement"; }
        SECTION("Changed size") { ++stale.size; }
        SECTION("Changed modification time") { ++stale.modified; }
        CHECK(db.removeMissing({stale}) == 0);
        CHECK(db.find(a.path).has_value());
    }

    CHECK(db.removeMissing(confirmed) == 1);
    CHECK(db.removeMissing(confirmed) == 0);
    CHECK_FALSE(db.find(a.path).has_value());
    CHECK(db.find(b.path).has_value());
    CHECK(db.find(c.path).has_value());
    CHECK(db.sources().missing == 1);
    CHECK(db.sources().total == 2);
}

TEST_CASE("Deleting missing tracks preserves a file that returned after confirmation",
          "[catalog][purge-missing]")
{
    LocalCatalog local;
    Catalog db(local.path());
    const auto recovered = local.track("Recovered.wav");
    const auto absent = local.track("Absent.wav");
    REQUIRE(db.add({recovered, absent}) == 2);
    const auto a = db.find(recovered.path).value();
    const auto b = db.find(absent.path).value();
    db.status(a.id, a.revision, Status::missing);
    db.status(b.id, b.revision, Status::missing);
    const auto confirmed = db.missingTracks();
    REQUIRE(confirmed.size() == 2);

    const auto returned = local.path().parent_path() / "Recovered.wav";
    {
        std::ofstream output(returned, std::ios::binary);
        output << "synthetic test data";
    }
    REQUIRE(bytes(returned) == "synthetic test data");
    CHECK(db.removeMissing(confirmed) == 1);
    CHECK(ids(db.page(Query{.text = "Recovered"})) == std::vector<Id>{a.id});
    CHECK(db.page(Query{.text = "Absent"}).total == 0);
    CHECK(bytes(returned) == "synthetic test data");
}

TEST_CASE("Deleting a missing track removes its index and dependent rows only",
          "[catalog][purge-missing]")
{
    LocalCatalog local;
    Catalog db(local.path());
    auto absent = local.track("Absent.wav");
    absent.identity = "volume/absent";
    const auto retained = local.track("Retained.wav");
    REQUIRE(db.add({absent, retained}) == 2);
    const auto a = db.find(absent.path).value();
    const auto b = db.find(retained.path).value();
    const auto list = db.create("Set");
    db.append(list, a.id);
    db.append(list, b.id);
    db.enqueue(std::array{TrackRef{a.id, a.revision}, TrackRef{b.id, b.revision}});
    db.save(Memory{Saved{a, 0, a.rate, a.revision}, Saved{b, 0, b.rate, b.revision}});
    db.saveGrid(a, grid::BeatGrid{12000});
    db.saveAnalysis(a, variableAnalysis());
    const auto history = db.startHistory(1000);
    db.appendHistory(history, {a.id, a.revision}, 0, 1200);
    db.appendHistory(history, {b.id, b.revision}, 1, 1300);
    db.status(a.id, a.revision, Status::missing);

    REQUIRE(db.removeMissing(db.missingTracks()) == 1);
    const auto sources = db.sources();
    CHECK(sources.total == 1);
    CHECK(sources.missing == 0);
    CHECK(ids(db.page(Query{.playlist = list})) == std::vector<Id>{b.id});
    CHECK(ids(db.page(Query{.playlist = sources.upNext.id})) == std::vector<Id>{b.id});
    CHECK(ids(db.page(Query{.history = history})) == std::vector<Id>{b.id});
    CHECK_FALSE(sources.saved[0].has_value());
    REQUIRE(sources.saved[1].has_value());
    CHECK(sources.saved[1]->track.id == b.id);
    CHECK(ids(db.page(Query{.text = "Retained"})) == std::vector<Id>{b.id});

    auto raw = sql::open(local.path());
    sql::Statement dependent(raw.get(), R"SQL(
        SELECT (SELECT count(*) FROM track_search WHERE rowid=?1)
             + (SELECT count(*) FROM beat_grid WHERE track=?1)
             + (SELECT count(*) FROM track_analysis WHERE track=?1)
    )SQL");
    dependent.bind(1, a.id);
    REQUIRE(dependent.step());
    CHECK(dependent.integer(0) == 0);
}

TEST_CASE("Deleting missing tracks rolls back earlier deletions if a later deletion fails",
          "[catalog][purge-missing]")
{
    LocalCatalog local;
    Catalog db(local.path());
    const auto first = local.track("First.wav");
    const auto second = local.track("Second.wav");
    REQUIRE(db.add({first, second}) == 2);
    const auto a = db.find(first.path).value();
    const auto b = db.find(second.path).value();
    const auto list = db.create("Set");
    db.append(list, a.id);
    db.append(list, b.id);
    db.status(a.id, a.revision, Status::missing);
    db.status(b.id, b.revision, Status::missing);
    const auto confirmed = db.missingTracks();
    REQUIRE(confirmed.size() == 2);
    REQUIRE(confirmed.front().id == a.id);

    auto raw = sql::open(local.path());
    sql::execute(raw.get(), R"SQL(
        CREATE TRIGGER reject_missing BEFORE DELETE ON tracks WHEN old.filename='Second.wav'
        BEGIN SELECT RAISE(ABORT,'injected'); END;
    )SQL");
    CHECK_THROWS(db.removeMissing(confirmed));
    CHECK(db.sources().missing == 2);
    CHECK(ids(db.page(Query{.text = "First"})) == std::vector<Id>{a.id});
    CHECK(ids(db.page(Query{.text = "Second"})) == std::vector<Id>{b.id});
    CHECK(ids(db.page(Query{.playlist = list})) == std::vector<Id>{a.id, b.id});
}

TEST_CASE("Smart lists apply effective BPM and temporary filters across pages",
          "[catalog][smart-list]")
{
    LocalCatalog local;
    Catalog db(local.path());
    std::vector<Track> inputs;
    for (int index = 0; index < 104; ++index)
    {
        auto input = local.track(std::to_string(index) + ".wav");
        input.title = index % 2 == 0 ? "Alfa" : "Delta";
        input.identity = "smart-fixture-" + std::to_string(index);
        input.genre = "Prueba";
        inputs.push_back(std::move(input));
    }
    REQUIRE(db.add(inputs) == 104);
    auto analysis = variableAnalysis();
    for (int index = 0; index < 103; ++index)
    {
        const auto track = db.find(inputs[static_cast<std::size_t>(index)].path).value();
        analysis.bpm100 = index == 0 ? 11800 : index == 102 ? 12401 : 12400;
        analysis.key = 5;
        db.saveAnalysis(track, analysis);
    }
    const SmartRule rule{11800, 12400, 5, "Prueba", false, true};
    CHECK(db.countSmart(rule) == 102);
    const auto list = db.saveSmart(0, "Apertura Ñ", rule);
    CHECK_THROWS(db.saveSmart(0, "  apertura N\xcc\x83 ", rule));
    CHECK_THROWS(db.saveSmart(list, "Invalida", SmartRule{12400, 11800, 5, "", false, false}));
    CHECK_THROWS(db.countSmart({}));
    CHECK(db.page(Query{.smartList = list}).total == 102);
    const auto last = db.find(inputs[102].path).value();
    db.saveGrid(last, grid::BeatGrid{12300, 4321});
    const auto page = db.page(Query{.offset = 100, .smartList = list});
    CHECK(page.total == 103);
    CHECK(page.rows.size() == 3);
    const auto focused = db.page(Query{.anchor = page.rows.back().id, .smartList = list});
    CHECK(focused.offset == 100);
    CHECK(db.page(Query{.text = "alfa", .smartList = list}).total == 52);
    CHECK(db.page(Query{.genre = "Otro", .smartList = list}).total == 0);
    REQUIRE(db.sources().smartLists.size() == 1);
    CHECK(db.sources().smartLists.front().count == 103);
    CHECK(db.sources().smartLists.front().rule == rule);
    {
        Catalog reopened(local.path());
        CHECK(reopened.sources().smartLists.front().id == list);
        const auto zero = reopened.saveSmart(list, "Sin resultados", SmartRule{.genre = "Otro"});
        CHECK(zero == list);
        CHECK(reopened.page(Query{.smartList = list}).total == 0);
        reopened.eraseSmart(list);
    }
    CHECK(db.sources().smartLists.empty());
    CHECK(db.find(last.path)->grid->bpm100 == 12300);
    CHECK(db.sources().total == 104);
}

TEST_CASE("Smart source counts share the current catalog snapshot", "[catalog][smart-list]")
{
    LocalCatalog local;
    Catalog db(local.path());
    auto input = local.track("Prueba.wav");
    input.identity = "synthetic-main";
    input.genre = "Electrónica";
    auto noAnalysis = local.track("Prueba incompleta.wav");
    noAnalysis.identity = "synthetic-partial";
    noAnalysis.genre = input.genre;
    REQUIRE(db.add({input, noAnalysis}) == 2);
    auto track = db.find(input.path).value();
    const auto incomplete = db.find(noAnalysis.path).value();
    const auto bpm = SmartRule{.minBpm100 = 12000,
                               .maxBpm100 = 12400,
                               .key = 5,
                               .genre = input.genre,
                               .favorites = true,
                               .available = true};
    const auto same = SmartRule{.genre = input.genre, .available = true};
    const auto none = SmartRule{.key = 22};
    const auto list = db.saveSmart(0, "Lista 2", bpm);
    const auto duplicate = db.saveSmart(0, "Lista 10", bpm);
    const auto genre = db.saveSmart(0, "Lista 11", same);
    const auto empty = db.saveSmart(0, "Lista 12", none);
    const auto verify = [&](const std::array<std::pair<Id, int>, 4> &expected)
    {
        const auto sources = db.sources();
        REQUIRE(sources.smartLists.size() == expected.size());
        for (std::size_t i = 0; i < expected.size(); ++i)
        {
            const auto &item = sources.smartLists[i];
            CHECK(item.id == expected[i].first);
            CHECK(item.count == expected[i].second);
            CHECK(item.count == db.countSmart(item.rule));
            CHECK(item.count == db.page(Query{.smartList = item.id}).total);
        }
    };

    verify({{{list, 0}, {duplicate, 0}, {genre, 2}, {empty, 0}}});
    db.saveAnalysis(track, {.frames = 4440000, .rate = 48000, .bpm100 = 12401, .key = 5});
    db.favorite(track.id, true);
    db.saveGrid(track, grid::BeatGrid{12400, 4000});
    verify({{{list, 1}, {duplicate, 1}, {genre, 2}, {empty, 0}}});
    track = db.find(input.path).value();
    db.saveGrid(track, std::nullopt);
    verify({{{list, 0}, {duplicate, 0}, {genre, 2}, {empty, 0}}});
    db.saveAnalysis(track, {.frames = 4440000, .rate = 48000, .bpm100 = 12000, .key = 5});
    db.status(incomplete.id, incomplete.revision, Status::protectedContent);
    verify({{{list, 1}, {duplicate, 1}, {genre, 1}, {empty, 0}}});
    db.status(track.id, track.revision, Status::missing);
    verify({{{list, 0}, {duplicate, 0}, {genre, 0}, {empty, 0}}});
    db.eraseSmart(duplicate);
    REQUIRE(db.sources().smartLists.size() == 3);
    db.clear();
    CHECK(db.sources().smartLists.empty());
}

TEST_CASE("History reopens repeated deck appearances in first-play order", "[catalog][history]")
{
    LocalCatalog local;
    const auto fixture = local.track("Alfa.wav");
    Id session{}, newer{};
    {
        Catalog db(local.path());
        CHECK(db.sources().history.empty());
        REQUIRE(db.add({fixture}) == 1);
        const auto track = db.find(fixture.path).value();
        const TrackRef ref{track.id, track.revision};
        session = db.startHistory(1000);
        newer = db.startHistory(5000);
        db.appendHistory(session, ref, 1, 1300);
        db.appendHistory(session, ref, 0, 1100);
        db.appendHistory(session, ref, 0, 1300);
        CHECK_THROWS(db.appendHistory(session, ref, 0, 100));
        CHECK_THROWS(db.appendHistory(newer, {ref.id, ref.revision + 1}, 0, 5100));
        db.status(ref.id, ref.revision, Status::missing);
    }
    Catalog db(local.path());
    const auto sessions = db.sources().history;
    REQUIRE(sessions.size() == 2);
    CHECK(sessions[0].id == newer);
    CHECK(sessions[0].count == 0);
    CHECK(sessions[1].count == 3);
    const auto page = db.page(Query{.history = session});
    CHECK(page.total == 3);
    REQUIRE(page.rows.size() == 3);
    CHECK(page.rows[0].playedAt == 1100);
    CHECK(page.rows[1].playedAt == 1300);
    CHECK(page.rows[1].playedDeck == 1);
    CHECK(page.rows[2].playedDeck == 0);
    CHECK(page.rows[0].item != page.rows[1].item);
    CHECK(page.rows[0].id == page.rows[1].id);
    CHECK(page.rows[0].status == Status::missing);
    db.eraseHistory(session);
    CHECK(db.page(Query{.history = session}).total == 0);
    REQUIRE(db.sources().history.size() == 1);
    CHECK(db.sources().history.front().id == newer);
    CHECK(db.find(fixture.path).has_value());
}

TEST_CASE("Version 10 keeps a private snapshot on migration to preparation mode",
          "[catalog][migration-backup]")
{
    LocalCatalog local;
    const auto fixture = local.track("Alfa.wav");
    {
        Catalog db(local.path());
        REQUIRE(db.add({fixture}) == 1);
        const auto track = db.find(fixture.path).value();
        db.enqueue(std::array{TrackRef{track.id, track.revision}});
    }
    const auto legacy = sql::open(local.path());
    sql::execute(legacy.get(), "DROP TABLE history_items; DROP TABLE history_sessions; "
                               "DROP TABLE smart_lists; ALTER TABLE track_analysis DROP COLUMN "
                               "source_info; ALTER TABLE track_analysis DROP COLUMN energy; "
                               "PRAGMA user_version=10;");
    {
        Catalog migrated(local.path());
        CHECK(migrated.sources().upNext.count == 1);
        CHECK(migrated.sources().smartLists.empty());
        CHECK(migrated.sources().history.empty());
        CHECK(schema(legacy.get()) == 13);
    }
    auto archive = local.path();
    archive += ".before-v11";
    const auto old = sql::openReadOnly(archive / "library.sqlite3");
    CHECK(schema(old.get()) == 10);
    sql::Statement count(old.get(), "SELECT count(*) FROM playlist_items");
    REQUIRE(count.step());
    CHECK(count.integer(0) == 1);
}
TEST_CASE("Catalog migrates energy without expiring existing analysis", "[catalog][analysis]")
{
    LocalCatalog local;
    auto input = local.track("Analysis fixture.wav");
    input.identity = "analysis-energy";
    auto analysis = variableAnalysis();
    {
        Catalog db(local.path());
        REQUIRE(db.add({input}) == 1);
        db.saveAnalysis(db.find(input.path).value(), analysis);
    }
    const auto original = sql::open(local.path());
    sql::execute(original.get(), "ALTER TABLE track_analysis DROP COLUMN source_info; ALTER TABLE "
                                 "track_analysis DROP COLUMN energy; PRAGMA user_version=11;");
    auto archive = local.path();
    archive += ".before-v12";
    Catalog db(local.path());
    CHECK(schema(original.get()) == 13);
    CHECK(schema(sql::openReadOnly(archive / "library.sqlite3").get()) == 11);
    const auto saved = db.find(input.path).value();
    CHECK(saved.analysis == analysis);
    CHECK(currentAnalysis(saved));

    analysis.energy = 0.625;
    db.saveAnalysis(saved, analysis);
    CHECK(Catalog(local.path()).find(input.path)->analysis == analysis);
    for (const auto invalid : {-1., 1.01, std::numeric_limits<double>::infinity(),
                               std::numeric_limits<double>::quiet_NaN()})
    {
        auto rejected = analysis;
        rejected.energy = invalid;
        CHECK_THROWS(db.saveAnalysis(saved, rejected));
        CHECK(db.find(input.path)->analysis == analysis);
    }
    ++input.modified;
    db.relink(saved.id, saved.revision, input);
    CHECK(db.find(input.path)->revision > saved.revision);
    CHECK_THROWS_AS(db.saveAnalysis(saved, analysis), AnalysisConflict);
    CHECK_FALSE(db.find(input.path)->analysis);
}
} // namespace dj::library

namespace dj::library
{
TEST_CASE("Identity promotion rejects changed stamps, competing rows and stale revisions",
          "[catalog][remount]")
{
    LocalCatalog files;
    auto source = files.track("Before.wav");
    source.identity = "16777230:1234:98765";
    Catalog db(files.path());
    REQUIRE(db.add({source}) == 1);
    const auto before = db.find(source.path).value();
    auto now = before;
    now.identity = "mac1:12345678-1122-3344-aabb-66778899aabb:1234:98765";
    int moves{};
    const auto move = [&]
    {
        ++moves;
        return true;
    };
    for (const auto *invalid : {"mac1:12345678-1122-3344-aabb-66778899aabb:1235:98765",
                                "mac1:12345678-1122-3344-aabb-66778899aabb:1234:98766",
                                "mac1:00000000-0000-0000-0000-000000000000:1234:98765",
                                "mac1:bogus:1234:98765", "16777231:1234:98765"})
    {
        auto other = now;
        other.identity = invalid;
        CHECK(!db.upgradeIdentity(before, other, move));
    }
    auto bad = now;
    ++bad.modified;
    CHECK(!db.upgradeIdentity(before, bad, move));
    bad = now;
    --bad.size;
    CHECK(!db.upgradeIdentity(before, bad, move));
    bad = now;
    bad.status = Status::denied;
    CHECK(!db.upgradeIdentity(before, bad, move));
    bad = before;
    ++bad.revision;
    CHECK(!db.upgradeIdentity(bad, now, move));
    bad = now;
    bad.path = files.track("Elsewhere.wav").path;
    CHECK(!db.upgradeIdentity(before, bad, move));
    REQUIRE(db.add({bad}) == 1);
    CHECK(!db.upgradeIdentity(before, now, move));
    CHECK(moves == 0);
    db.remove(db.find(bad.path)->id);
    CHECK(!db.upgradeIdentity(before, now, [] { return false; }));
    CHECK_THROWS(
        db.upgradeIdentity(before, now, []() -> bool { throw std::runtime_error("blocked"); }));
    CHECK(db.find(source.path)->identity == before.identity);
    REQUIRE(db.upgradeIdentity(before, now, move));
    CHECK(!db.upgradeIdentity(before, now, move));
    auto newVolume = now;
    newVolume.identity[5] = 'a';
    CHECK(!db.upgradeIdentity(now, newVolume, move));
    CHECK(moves == 1);
    CHECK(db.find(source.path)->identity == now.identity);
}

TEST_CASE("Malformed legacy keys cannot acquire a new volume", "[catalog][remount]")
{
    LocalCatalog files;
    for (const auto *device : {"", "0", "-1", "011", "foo", "2147483648", "99999999999999999999"})
    {
        Catalog db(":memory:");
        auto prior = files.track("Before.wav");
        prior.identity = std::string(device) + ":1234:98765";
        REQUIRE(db.add({prior}) == 1);
        auto current = prior;
        current.identity = "mac1:12345678-1122-3344-aabb-66778899aabb:1234:98765";
        CHECK(!db.upgradeIdentity(db.find(prior.path).value(), current, [] { return true; }));
    }
}
} // namespace dj::library
