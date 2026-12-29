#include "infrastructure/PadStore.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <limits>
#include <stdexcept>

namespace dj::io
{
namespace
{
namespace fs = std::filesystem;
namespace sql = library::sql;
using audio::Deck;

struct Sandbox
{
    fs::path directory =
        fs::canonical(fs::temp_directory_path()) /
        ("dj-pads-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

    ~Sandbox()
    {
        std::error_code ignored;
        fs::remove_all(directory, ignored);
    }
    auto database() const -> fs::path { return directory / "sampler-v1.sqlite3"; }
};

const audio::Track kProbe{44100., {0.125F, -0.5F, 0.F}, {-0.25F, 0.F, 0.0625F}};

auto legacyStore(const Sandbox &data) -> sql::Connection
{
    REQUIRE(fs::create_directory(data.directory));
    auto db = sql::open(data.database());
    sql::execute(db.get(), R"SQL(
        PRAGMA journal_mode=WAL;
        PRAGMA wal_autocheckpoint=0;
        PRAGMA application_id=1145720900;
        PRAGMA user_version=1;
        CREATE TABLE pads(
            deck INTEGER NOT NULL CHECK(deck BETWEEN 0 AND 1),
            pad INTEGER NOT NULL CHECK(pad BETWEEN 0 AND 7),
            name TEXT NOT NULL CHECK(length(CAST(name AS BLOB)) BETWEEN 1 AND 120),
            rate INTEGER NOT NULL CHECK(rate IN(44100,48000)),
            frames INTEGER NOT NULL CHECK(frames BETWEEN 1 AND rate*32),
            left BLOB NOT NULL CHECK(length(left)=frames*4),
            right BLOB NOT NULL CHECK(length(right)=frames*4),
            PRIMARY KEY(deck,pad)
        ) STRICT;
        WITH RECURSIVE locations(n) AS (VALUES(0) UNION ALL SELECT n+1 FROM locations WHERE n<15)
        INSERT INTO pads
            SELECT n/8,n%8,'Toma ñ '||n,44100,2,zeroblob(8),x'0000803e00000000' FROM locations;
    )SQL");
    return db;
}
} // namespace

TEST_CASE("Sampler reopens and removes independent pad assignments", "[pad-store]")
{
    const Sandbox data;
    {
        PadStore store(data.directory);
        CHECK_FALSE(store.load(Deck::a, 0).track);
        store.save(Deck::a, 0, "Sección ñ", kProbe);
        store.save(Deck::b, 7, "Silencio", {48000., {0.F, 0.F}, {0.F, 0.F}});
    }
    {
        PadStore store(data.directory);
        const auto saved = store.load(Deck::a, 0);
        REQUIRE(saved.track);
        CHECK(saved.name == "Sección ñ");
        CHECK(saved.track->left == kProbe.left);
        CHECK(saved.track->right == kProbe.right);
        CHECK(saved.track->sampleRateHz == kProbe.sampleRateHz);
        const auto other = store.load(Deck::b, 7);
        REQUIRE(other.track);
        CHECK(other.track->sampleRateHz == 48000.);
        const auto db = sql::open(data.database());
        sql::Statement bytes(db.get(), "SELECT hex(left) FROM pads WHERE deck=0 AND pad=0");
        REQUIRE(bytes.step());
        CHECK(bytes.text(0) == "0000003E000000BF00000000");
        bytes.finish();
        store.remove(Deck::a, 0);
        store.remove(Deck::a, 0);
    }
    PadStore store(data.directory);
    CHECK_FALSE(store.load(Deck::a, 0).track);
    CHECK(store.load(Deck::b, 7).name == "Silencio");
}

TEST_CASE("Sampler rejects bad writes and retains the previous assignment", "[pad-store]")
{
    const Sandbox data;
    PadStore store(data.directory);
    store.save(Deck::a, 3, "Anterior", kProbe);
    auto invalid = kProbe;
    invalid.right[0] = std::numeric_limits<float>::infinity();
    CHECK_THROWS_AS(store.save(Deck::a, 3, "Nuevo", invalid), std::runtime_error);
    CHECK_THROWS_AS(store.save(Deck::a, 3, " ", kProbe), std::runtime_error);
    CHECK_THROWS_AS(store.save(Deck::a, 3, "X\nY", kProbe), std::runtime_error);
    CHECK_THROWS_AS(store.save(Deck::a, 3, std::string(121, 'a'), kProbe), std::runtime_error);
    CHECK_THROWS_AS(store.save(Deck::a, 3, "Grande", {48000., {0.F, 0.F}, {0.F}}),
                    std::runtime_error);
    CHECK_THROWS_AS(store.save(Deck::a, 3, "Tasa", {96000., {0.F}, {0.F}}), std::runtime_error);
    CHECK_THROWS_AS(store.load(Deck::count, 0), std::runtime_error);
    CHECK_THROWS_AS(store.remove(Deck::b, 8), std::runtime_error);

    const auto db = sql::open(data.database());
    sql::execute(db.get(), R"SQL(
        CREATE TRIGGER refuse_update BEFORE UPDATE ON pads
        BEGIN SELECT RAISE(ABORT,'fixture'); END
    )SQL");
    CHECK_THROWS_AS(store.save(Deck::a, 3, "Nuevo", kProbe), std::runtime_error);
    CHECK(store.load(Deck::a, 3).name == "Anterior");
    sql::execute(db.get(), "DROP TRIGGER refuse_update");
    store.save(Deck::a, 3, "Nuevo", kProbe);
    CHECK(store.load(Deck::a, 3).name == "Nuevo");
}

TEST_CASE("Sampler rejects a damaged row independently of other pads", "[pad-store]")
{
    const Sandbox data;
    {
        PadStore store(data.directory);
        store.save(Deck::a, 0, "A", kProbe);
        store.save(Deck::a, 1, "B", {44100., {0.F}, {0.F}});
        store.save(Deck::b, 0, "C", kProbe);
    }
    const auto db = sql::open(data.database());
    sql::execute(db.get(), R"SQL(
        PRAGMA ignore_check_constraints=ON;
        UPDATE pads SET left=x'00000000' WHERE deck=0 AND pad=0;
        UPDATE pads SET right=x'0000c07f' WHERE deck=0 AND pad=1;
    )SQL");
    PadStore store(data.directory);
    CHECK_THROWS_AS(store.load(Deck::a, 0), std::runtime_error);
    CHECK_THROWS_AS(store.load(Deck::a, 0, 0, false), std::runtime_error);
    CHECK_THROWS_AS(store.load(Deck::a, 1), std::runtime_error);
    const auto good = store.load(Deck::b, 0);
    REQUIRE(good.track);
    CHECK(good.track->right == kProbe.right);
}

TEST_CASE("Sampler bounds the persisted audio to 32 seconds at the native rate", "[pad-store]")
{
    const Sandbox data;
    PadStore store(data.directory);
    constexpr std::size_t limit = 48000 * 32;
    audio::Track silence{48000., std::vector<float>(limit), std::vector<float>(limit)};
    store.save(Deck::a, 0, "Máximo", silence);
    silence.left.push_back(0.F);
    silence.right.push_back(0.F);
    CHECK_THROWS_AS(store.save(Deck::a, 0, "Demasiado largo", silence), std::runtime_error);
    silence.left.pop_back();
    silence.right.pop_back();
    silence.sampleRateHz = 44100.;
    CHECK_THROWS_AS(store.save(Deck::b, 0, "Demasiado largo", silence), std::runtime_error);
    const auto saved = store.load(Deck::a, 0);
    REQUIRE(saved.track);
    CHECK(saved.track->left.size() == limit);
    CHECK(saved.name == "Máximo");
    CHECK_FALSE(store.load(Deck::b, 0).track);
}

TEST_CASE("Sampler refuses foreign, newer and linked stores", "[pad-store]")
{
    const Sandbox data;
    SECTION("unrelated SQLite")
    {
        REQUIRE(fs::create_directory(data.directory));
        const auto db = sql::open(data.database());
        sql::execute(db.get(), "CREATE TABLE fixture(a); INSERT INTO fixture VALUES(42)");
        CHECK_THROWS_AS(PadStore(data.directory), std::runtime_error);
        sql::Statement row(db.get(), "SELECT a FROM fixture");
        REQUIRE(row.step());
        CHECK(row.integer(0) == 42);
    }
    SECTION("newer schema")
    {
        {
            const PadStore store(data.directory);
        }
        const auto db = sql::open(data.database());
        sql::execute(db.get(), "PRAGMA user_version=3");
        CHECK_THROWS_AS(PadStore(data.directory), std::runtime_error);
    }
#ifndef _WIN32
    SECTION("database link")
    {
        REQUIRE(fs::create_directory(data.directory));
        fs::create_symlink(data.directory / "uncreated", data.database());
        CHECK_THROWS_AS(PadStore(data.directory), std::runtime_error);
        CHECK_FALSE(fs::exists(data.directory / "uncreated"));
    }
#endif
}

TEST_CASE("Sampler migrates all legacy pads and retains a backup including WAL", "[pad-store]")
{
    const Sandbox data;
    const auto legacy = legacyStore(data);
    const PadStore migrated(data.directory);
    PadStore reopened(data.directory);
    const auto backup = sql::openReadOnly(data.directory / "sampler-v1.sqlite3.before-v2.0" /
                                          data.database().filename());
    sql::Statement version(backup.get(), "PRAGMA user_version");
    REQUIRE(version.step());
    CHECK(version.integer(0) == 1);
    sql::Statement originals(backup.get(), "SELECT name,hex(right) FROM pads ORDER BY deck,pad");
    for (const auto deck : {Deck::a, Deck::b})
    {
        CHECK(reopened.selected(deck) == 0);
        for (unsigned pad = 0; pad < 8; ++pad)
        {
            REQUIRE(originals.step());
            const auto expected = "Toma ñ " + std::to_string(static_cast<unsigned>(deck) * 8 + pad);
            CHECK(originals.text(0) == expected);
            CHECK(originals.text(1) == "0000803E00000000");
            const auto restored = reopened.load(deck, pad);
            REQUIRE(restored.track);
            CHECK(restored.name == expected);
            CHECK(restored.track->right.front() == 0.25F);
            CHECK(restored.level == 100);
            CHECK_FALSE(reopened.load(deck, pad, 1).track);
        }
    }
    CHECK_FALSE(originals.step());
    CHECK_FALSE(fs::exists(data.directory / "sampler-v1.sqlite3.before-v2.1"));
}

TEST_CASE("A failed Sampler migration rolls back the version and schema", "[pad-store]")
{
    const Sandbox data;
    const auto legacy = legacyStore(data);
    sql::execute(legacy.get(), "ALTER TABLE pads RENAME COLUMN right TO right_fixture");
    CHECK_THROWS_AS(PadStore(data.directory), std::runtime_error);
    sql::Statement version(legacy.get(), "PRAGMA user_version");
    REQUIRE(version.step());
    CHECK(version.integer(0) == 1);
    sql::Statement originals(legacy.get(),
                             "SELECT count(*) FROM pads WHERE length(right_fixture)=8");
    REQUIRE(originals.step());
    CHECK(originals.integer(0) == 16);
    sql::Statement copies(legacy.get(), "SELECT name FROM sqlite_schema WHERE name='pads_legacy'");
    CHECK_FALSE(copies.step());
}

TEST_CASE("Sampler waits for a new attempt if a legacy writer holds the database", "[pad-store]")
{
    const Sandbox data;
    const auto legacy = legacyStore(data);
    {
        const sql::Transaction writer(legacy.get());
        CHECK_THROWS_AS(PadStore(data.directory), std::runtime_error);
        CHECK_FALSE(fs::exists(data.directory / "sampler-v1.sqlite3.before-v2.0"));
    }
    PadStore store(data.directory);
    CHECK(store.load(Deck::b, 7).name == "Toma ñ 15");
}

TEST_CASE("Sampler persists 64 independent destinations and selected banks", "[pad-store]")
{
    const Sandbox data;
    {
        PadStore store(data.directory);
        for (const auto deck : {Deck::a, Deck::b})
            for (unsigned bank = 0; bank < 4; ++bank)
                for (unsigned pad = 0; pad < 8; ++pad)
                {
                    const auto position = static_cast<unsigned>(deck) * 32 + bank * 8 + pad;
                    store.save(deck, pad, "Toma " + std::to_string(position), kProbe, bank);
                    store.level(deck, pad, bank, position);
                }
        store.select(Deck::a, 3);
        store.select(Deck::b, 1);
    }
    PadStore store(data.directory);
    CHECK(store.selected(Deck::a) == 3);
    CHECK(store.selected(Deck::b) == 1);
    for (const auto deck : {Deck::a, Deck::b})
        for (unsigned bank = 0; bank < 4; ++bank)
            for (unsigned pad = 0; pad < 8; ++pad)
            {
                const auto position = static_cast<unsigned>(deck) * 32 + bank * 8 + pad;
                const auto info = store.load(deck, pad, bank, false);
                CHECK_FALSE(info.track);
                CHECK(info.name == "Toma " + std::to_string(position));
                CHECK(info.level == position);
                CHECK(info.seconds == 3. / 44100.);
            }
    store.remove(Deck::a, 0, 2);
    CHECK(store.load(Deck::a, 0, 2).name.empty());
    CHECK(store.load(Deck::a, 0, 1).name == "Toma 8");
    CHECK(store.load(Deck::b, 0, 2).name == "Toma 48");
    CHECK_THROWS_AS(store.level(Deck::a, 0, 2, 50), std::runtime_error);
    store.save(Deck::a, 0, "Otra", kProbe, 2);
    CHECK(store.load(Deck::a, 0, 2).level == 100);
}

TEST_CASE("Sampler validates selection and writes gains independently of PCM", "[pad-store]")
{
    const Sandbox data;
    PadStore store(data.directory);
    store.save(Deck::b, 7, "Anterior", kProbe, 3);
    CHECK_THROWS_AS(store.select(Deck::b, 4), std::runtime_error);
    CHECK_THROWS_AS(store.select(Deck::count, 0), std::runtime_error);
    CHECK_THROWS_AS(store.load(Deck::b, 7, 4), std::runtime_error);
    CHECK_THROWS_AS(store.level(Deck::b, 7, 3, 101), std::runtime_error);
    const auto db = sql::open(data.database());
    sql::execute(db.get(), R"SQL(
        CREATE TRIGGER refuse_update BEFORE UPDATE ON pads
        BEGIN SELECT RAISE(ABORT,'fixture'); END;
    )SQL");
    store.level(Deck::b, 7, 3, 50);
    CHECK_THROWS_AS(store.save(Deck::b, 7, "Reemplazo", kProbe, 3), std::runtime_error);
    CHECK(store.load(Deck::b, 7, 3).level == 50);
    CHECK(store.load(Deck::b, 7, 3).name == "Anterior");
    sql::execute(db.get(), "DROP TRIGGER refuse_update");
    store.save(Deck::b, 7, "Reemplazo", kProbe, 3);
    CHECK(store.load(Deck::b, 7, 3).level == 100);
    sql::execute(db.get(), R"SQL(
        PRAGMA ignore_check_constraints=ON;
        INSERT INTO selected_banks VALUES (0,99);
        INSERT INTO pad_levels VALUES (1,3,7,101);
    )SQL");
    CHECK_THROWS_AS(store.selected(Deck::a), std::runtime_error);
    CHECK(store.selected(Deck::b) == 0);
    CHECK_THROWS_AS(store.load(Deck::b, 7, 3, false), std::runtime_error);
    CHECK_FALSE(store.load(Deck::b, 7, 0).track);
}
TEST_CASE("Sampler renames one stored destination without altering its audio or gain",
          "[pad-store]")
{
    const Sandbox data;
    {
        PadStore store(data.directory);
        store.save(Deck::b, 7, "Original", kProbe, 3);
        store.save(Deck::b, 7, "Otro banco", kProbe, 0);
        store.level(Deck::b, 7, 3, 31);
        store.rename(Deck::b, 7, 3, "Toma ñ 音 🌊");
    }
    PadStore store(data.directory);
    const auto saved = store.load(Deck::b, 7, 3);
    REQUIRE(saved.track);
    CHECK(saved.name == "Toma ñ 音 🌊");
    CHECK(saved.level == 31);
    CHECK(saved.track->sampleRateHz == kProbe.sampleRateHz);
    CHECK(saved.track->left == kProbe.left);
    CHECK(saved.track->right == kProbe.right);
    CHECK(store.load(Deck::b, 7).name == "Otro banco");
}

TEST_CASE("Sampler rejects an invalid rename and preserves a failed metadata write", "[pad-store]")
{
    const Sandbox data;
    PadStore store(data.directory);
    store.save(Deck::a, 0, "Original", kProbe);
    CHECK_THROWS_AS(store.rename(Deck::a, 1, 0, "Sin muestra"), std::runtime_error);
    for (const auto *name :
         {"", " ", "Control\n", "\xc2\x85", "\xe2\x80\xa8", "\xc0\xaf", "\xe0\x80\x80",
          "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xc3", "\xe2\x28\xa1"})
        CHECK_THROWS_AS(store.rename(Deck::a, 0, 0, name), std::runtime_error);
    CHECK_THROWS_AS(store.rename(Deck::a, 0, 0, std::string(119, 'a') + "ñ"), std::runtime_error);
    const auto maximum = std::string(118, 'a') + "ñ";
    store.rename(Deck::a, 0, 0, maximum);
    const auto db = sql::open(data.database());
    sql::execute(db.get(), R"SQL(
        CREATE TRIGGER refuse_name BEFORE UPDATE OF name ON pads
        BEGIN SELECT RAISE(ABORT,'fixture'); END;
    )SQL");
    CHECK_THROWS_AS(store.rename(Deck::a, 0, 0, "Falla"), std::runtime_error);
    CHECK(store.load(Deck::a, 0).name == maximum);
}
} // namespace dj::io
