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
        fs::temp_directory_path() /
        ("dj-pads-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

    ~Sandbox()
    {
        std::error_code ignored;
        fs::remove_all(directory, ignored);
    }
    auto database() const -> fs::path { return directory / "sampler-v1.sqlite3"; }
};

const audio::Track kProbe{44100., {0.125F, -0.5F, 0.F}, {-0.25F, 0.F, 0.0625F}};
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
        sql::execute(db.get(), "PRAGMA user_version=2");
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
} // namespace dj::io
