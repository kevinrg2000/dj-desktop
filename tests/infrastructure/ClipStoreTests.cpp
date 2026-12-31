#include "infrastructure/ClipStore.h"

#include "audio/engine/Engine.h"
#include "infrastructure/WavReader.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace dj::clips
{
namespace
{
namespace fs = std::filesystem;
namespace sql = library::sql;

struct Sandbox
{
    fs::path root =
        fs::canonical(fs::temp_directory_path()) /
        ("dj-clips-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

    Sandbox()
    {
        if (!fs::create_directory(root))
            throw std::runtime_error("Could not create the isolated Compases fixture");
    }

    ~Sandbox()
    {
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }

    auto userData() const -> fs::path { return root / "用户 Compases"; }
};

auto take(std::string id = "silence", int rate = 48000) -> Clip
{
    return {std::move(id), "Sección ñ", 0, 1, rate, framesAt(kBar, rate, 12345)};
}

auto project() -> Project
{
    return {"project",
            "Presentación ñ",
            12345,
            {take(), take("second", 44100)},
            {{0, 0, 0, 0, 16}, {1, 1, 0, 4, 8}, {0, 0, 40, 8, 8}}};
}

auto silence(const Clip &clip) -> audio::Track
{
    return {static_cast<double>(clip.rate), std::vector<float>(clip.frames),
            std::vector<float>(clip.frames)};
}

auto bytes(const fs::path &path) -> std::string
{
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void createLegacy(const fs::path &folder)
{
    fs::create_directory(folder);
    const auto db = sql::open(folder / "clips.sqlite3");
    sql::execute(db.get(), R"SQL(
        PRAGMA application_id=1145717580;
        PRAGMA user_version=1;
        PRAGMA foreign_keys=ON;
        CREATE TABLE projects(
            id TEXT PRIMARY KEY NOT NULL, name TEXT NOT NULL,
            bpm INTEGER NOT NULL CHECK(bpm BETWEEN 6000 AND 20000),
            revision INTEGER NOT NULL UNIQUE CHECK(revision>0)
        ) STRICT;
        CREATE TABLE recordings(
            project TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
            ordinal INTEGER NOT NULL CHECK(ordinal BETWEEN 0 AND 255),
            id TEXT NOT NULL, name TEXT NOT NULL,
            source INTEGER NOT NULL CHECK(source BETWEEN 0 AND 2),
            bars INTEGER NOT NULL CHECK(bars IN(1,2,4,8)),
            rate INTEGER NOT NULL CHECK(rate IN(44100,48000)),
            frames INTEGER NOT NULL CHECK(frames BETWEEN 1 AND 1536000),
            PRIMARY KEY(project,ordinal), UNIQUE(project,id)
        ) STRICT;
        CREATE TABLE parts(
            project TEXT NOT NULL, ordinal INTEGER NOT NULL CHECK(ordinal BETWEEN 0 AND 255),
            clip INTEGER NOT NULL, lane INTEGER NOT NULL CHECK(lane IN(0,1)),
            position INTEGER NOT NULL CHECK(position BETWEEN 0 AND 127),
            offset INTEGER NOT NULL CHECK(offset BETWEEN 0 AND 127),
            duration INTEGER NOT NULL CHECK(duration BETWEEN 1 AND 128),
            PRIMARY KEY(project,ordinal),
            FOREIGN KEY(project,clip) REFERENCES recordings(project,ordinal) ON DELETE CASCADE
        ) STRICT;
        CREATE INDEX parts_recording ON parts(project,clip);
        INSERT INTO projects VALUES('original','Original ñ',12000,4),('older','Older',12345,2);
        INSERT INTO recordings VALUES('original',0,'legacy','Take ñ',2,1,48000,96000);
        INSERT INTO parts VALUES('original',0,0,1,36,4,8);
    )SQL");
}

void createLegacyV2(const fs::path &folder)
{
    createLegacy(folder);
    const auto db = sql::open(folder / "clips.sqlite3");
    sql::execute(db.get(), R"SQL(
        ALTER TABLE recordings ADD COLUMN steps INTEGER NOT NULL DEFAULT 0
            CHECK(steps IN(0,1,2,4,8,16));
        UPDATE recordings SET source=1,frames=12000,steps=2;
        UPDATE parts SET offset=0,duration=2;
        PRAGMA user_version=2;
    )SQL");
}

void createLegacyV3(const fs::path &folder)
{
    createLegacyV2(folder);
    const auto db = sql::open(folder / "clips.sqlite3");
    sql::execute(db.get(), R"SQL(
        PRAGMA foreign_keys=ON;
        DROP TABLE parts;
        CREATE TABLE patterns(
            project TEXT NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
            id INTEGER NOT NULL, ordinal INTEGER NOT NULL, title TEXT NOT NULL,
            bars INTEGER NOT NULL, level_a INTEGER NOT NULL, level_b INTEGER NOT NULL,
            level_c INTEGER NOT NULL, level_d INTEGER NOT NULL, muted INTEGER NOT NULL,
            PRIMARY KEY(project,id), UNIQUE(project,ordinal)
        ) STRICT;
        CREATE TABLE parts(
            project TEXT NOT NULL, pattern INTEGER NOT NULL, ordinal INTEGER NOT NULL,
            clip INTEGER NOT NULL, lane INTEGER NOT NULL, position INTEGER NOT NULL,
            offset INTEGER NOT NULL, duration INTEGER NOT NULL, gain INTEGER NOT NULL,
            PRIMARY KEY(project,pattern,ordinal),
            FOREIGN KEY(project,pattern) REFERENCES patterns(project,id) ON DELETE CASCADE,
            FOREIGN KEY(project,clip) REFERENCES recordings(project,ordinal) ON DELETE CASCADE
        ) STRICT;
        CREATE TABLE sequences(
            project TEXT NOT NULL, ordinal INTEGER NOT NULL, pattern INTEGER NOT NULL,
            PRIMARY KEY(project,ordinal),
            FOREIGN KEY(project,pattern) REFERENCES patterns(project,id) ON DELETE CASCADE
        ) STRICT;
        CREATE INDEX parts_recording ON parts(project,clip);
        CREATE INDEX sequences_pattern ON sequences(project,pattern);
        INSERT INTO patterns VALUES
            ('original',7,-1,'Variación',2,100,80,60,40,2),
            ('original',0,0,'Base',8,100,100,100,100,0),
            ('original',12,1,'Guardado',1,100,100,100,100,0),
            ('older',0,-1,'Base',8,100,100,100,100,0);
        INSERT INTO parts VALUES('original',7,0,0,3,20,1,1,45),('original',0,0,0,1,10,0,2,90);
        INSERT INTO sequences VALUES('original',0,0),('original',1,7),('original',2,0),
                                    ('older',0,0);
        PRAGMA user_version=3;
    )SQL");
}

void downgradeToV6(const fs::path &folder)
{
    const auto db = sql::open(folder / "clips.sqlite3");
    sql::execute(db.get(), R"SQL(
        ALTER TABLE projects DROP COLUMN lane_a;
        ALTER TABLE projects DROP COLUMN lane_b;
        ALTER TABLE projects DROP COLUMN lane_c;
        ALTER TABLE projects DROP COLUMN lane_d;
        ALTER TABLE recordings DROP COLUMN root_note;
        ALTER TABLE parts DROP COLUMN semitones;
        PRAGMA user_version=6;
    )SQL");
}

void removeSyncColumn(const fs::path &folder)
{
    // Reproduce the preceding schema, where every recording was a manual take or sample.
    downgradeToV6(folder);
    const auto db = sql::open(folder / "clips.sqlite3");
    sql::execute(db.get(), "ALTER TABLE recordings DROP COLUMN preserve_pitch; "
                           "ALTER TABLE recordings DROP COLUMN synced; PRAGMA user_version=4");
}
} // namespace

TEST_CASE("Compases reopens ordered project and clip metadata independently of original WAVs",
          "[clips]")
{
    const Sandbox data;
    const auto base = data.userData();
    auto mix = project();
    {
        ClipStore store(base);
        CHECK(store.projects().empty());
        store.save(mix);
        store.save({"other", "Otro", 12000, {}, {}});
        REQUIRE(store.projects().front().id == "other");
        mix.name = "Revisión más reciente";
        store.save(mix);
    }

    ClipStore reopened(base);
    const auto projects = reopened.projects();
    REQUIRE(projects.size() == 2);
    REQUIRE(projects[1].id == "other");
    REQUIRE(projects[1].clips.empty());
    const auto &saved = projects.front();
    CHECK(saved.id == mix.id);
    CHECK(saved.name == mix.name);
    CHECK(saved.bpm100 == 12345);
    CHECK(saved.parts == mix.parts);
    REQUIRE(saved.clips.size() == 2);
    CHECK(saved.clips.at(1).name == mix.clips.at(1).name);
    CHECK(saved.clips.at(1).frames == mix.clips.at(1).frames);
    CHECK(saved.clips.at(1).rate == 44100);
    CHECK_THROWS_AS(reopened.read(saved.clips.front()), std::runtime_error);
}

TEST_CASE("Compases reopens saved short samples and percussion at their native length", "[clips]")
{
    const Sandbox data;
    const auto folder = data.userData();
    auto mix = project();
    mix.clips.push_back({"sample", "Muestra", 1, 1, 44100, framesAt(4, 44100, mix.bpm100), 4});
    mix.clips.push_back({"hit", "Golpe", 3, 1, 48000, framesAt(1, 48000, mix.bpm100), 1});
    REQUIRE(place(mix, {2, 0, 32, 1, 3}));
    REQUIRE(place(mix, {3, 1, 35, 0, 1}));
    {
        ClipStore store(folder);
        for (const auto &clip : mix.clips)
            store.write(clip.id, silence(clip));
        store.save(mix);
    }
    ClipStore store(folder);
    const auto projects = store.projects();
    REQUIRE(projects.size() == 1);
    const auto &saved = projects.front();
    REQUIRE(saved.clips.size() == mix.clips.size());
    CHECK(saved.parts == mix.parts);
    for (std::size_t i = 0; i < mix.clips.size(); ++i)
    {
        const auto &clip = saved.clips[i];
        CHECK(clip.id == mix.clips[i].id);
        CHECK(clip.steps == mix.clips[i].steps);
        CHECK(clip.source == mix.clips[i].source);
        CHECK(store.read(clip)->left.size() == mix.clips[i].frames);
    }
}

TEST_CASE("Compases migrates projects and old takes without modifying WAV bytes", "[clips]")
{
    const Sandbox data;
    const auto folder = data.userData();
    createLegacy(folder);
    ClipStore fixture(data.root / "fixture");
    const Clip take{"legacy", "Take ñ", 2, 1, 48000, 96000};
    const auto original = fixture.write(take.id, silence(take));
    fs::create_directory(folder / "files");
    const auto migratedWave = folder / "files" / original.filename();
    fs::copy_file(original, migratedWave);

    ClipStore store(folder);
    const auto projects = store.projects();
    REQUIRE(projects.size() == 2);
    const auto &saved = projects.front();
    CHECK(saved.id == "original");
    CHECK(saved.name == "Original ñ");
    CHECK(saved.bpm100 == 12000);
    CHECK(projects.back().id == "older");
    REQUIRE(saved.clips.size() == 1);
    CHECK(saved.parts == std::vector<Part>{{0, 1, 36, 4, 8}});
    CHECK(saved.clips.front().steps == 0);
    CHECK(saved.clips.front().ticks() == kBar);
    CHECK(saved.clips.front().source == 2);
    CHECK_FALSE(saved.clips.front().synced);
    CHECK_FALSE(saved.clips.front().preservePitch);
    CHECK(store.read(saved.clips.front())->left.size() == take.frames);
    CHECK(bytes(migratedWave) == bytes(original));
    const auto db = sql::open(folder / "clips.sqlite3");
    sql::Statement version(db.get(), "PRAGMA user_version");
    REQUIRE(version.step());
    CHECK(version.integer(0) == 7);
    CHECK(saved.laneNames == Project{}.laneNames);
    CHECK(saved.clips.front().rootNote == 60);
    CHECK(saved.patternId == 0);
    CHECK(saved.title == "Base");
    CHECK(saved.bars == 8);
    CHECK(saved.levels == std::array{100, 100, 100, 100});
    CHECK(saved.sequence == std::vector{0});
    REQUIRE(fs::is_regular_file(folder / "respaldo-v1-1" / "clips.sqlite3"));
}

TEST_CASE("Compases snapshots a live WAL while preserving v2 short takes on migration", "[clips]")
{
    const Sandbox data;
    const auto folder = data.userData();
    createLegacyV2(folder);
    const auto legacyWriter = sql::open(folder / "clips.sqlite3");
    sql::execute(
        legacyWriter.get(),
        "PRAGMA journal_mode=WAL; UPDATE projects SET name='Desde WAL' WHERE id='original'");
    REQUIRE(fs::is_regular_file(folder / "clips.sqlite3-wal"));

    {
        ClipStore store(folder);
        CHECK(store.projects().size() == 2);
    }
    const auto backupPath = folder / "respaldo-v2-1";
    const auto backup = sql::open(backupPath / "clips.sqlite3");
    sql::Statement oldVersion(backup.get(), "PRAGMA user_version");
    REQUIRE(oldVersion.step());
    CHECK(oldVersion.integer(0) == 2);
    sql::Statement oldName(backup.get(), "SELECT name FROM projects WHERE id='original'");
    REQUIRE(oldName.step());
    CHECK(oldName.text(0) == "Desde WAL");

    ClipStore reopened(folder);
    const auto projects = reopened.projects();
    REQUIRE(projects.size() == 2);
    const auto &saved = projects.front();
    CHECK(saved.name == oldName.text(0));
    REQUIRE(saved.clips.size() == 1);
    CHECK(saved.clips.front().steps == 2);
    CHECK(saved.clips.front().source == 1);
    CHECK(saved.parts == std::vector<Part>{{0, 1, 36, 0, 2}});
    CHECK(saved.sequence == std::vector{0});
    CHECK_FALSE(fs::exists(folder / "respaldo-v2-2"));
#ifndef _WIN32
    CHECK(fs::status(backupPath).permissions() == fs::perms::owner_all);
#endif
}

TEST_CASE("Compases restores the active variation, dormant patterns, mix and block order",
          "[clips]")
{
    const Sandbox data;
    const auto folder = data.userData();
    auto original = project();
    original.others.push_back({.id = 12,
                               .title = "Variación á",
                               .bars = 2,
                               .levels = {100, 80, 60, 0},
                               .muted = {false, true, false, true},
                               .parts = {{0, 3, 0, 0, 16, 0}, {1, 2, 16, 0, 16, 40}}});
    original.others.push_back({.id = 22, .title = "Guardado", .bars = 1});
    original.sequence = {0, 12, 0, 12};
    REQUIRE(switchPattern(original, 12));
    {
        ClipStore store(folder);
        store.save(original);
    }
    ClipStore reopened(folder);
    const auto projects = reopened.projects();
    REQUIRE(projects.size() == 1);
    auto loaded = projects.front();
    CHECK(loaded.patternId == original.patternId);
    CHECK(pattern(loaded, 12) == pattern(original, 12));
    CHECK(loaded.others == original.others);
    CHECK(loaded.sequence == original.sequence);

    // Replacing children must also remove obsolete blocks and dormant patterns.
    REQUIRE(switchPattern(loaded, 0));
    loaded.sequence.assign(1, 0);
    loaded.others.clear();
    reopened.save(loaded);
    const auto saved = reopened.projects();
    REQUIRE(saved.size() == 1);
    CHECK(saved.front().others.empty());
    CHECK(saved.front().parts == loaded.parts);
    CHECK(saved.front().sequence == loaded.sequence);
}

TEST_CASE("Compases migrates v3 patterns and saves custom deck slices", "[clips]")
{
    const Sandbox data;
    const auto folder = data.userData();
    createLegacyV3(folder);
    const auto original = Clip{"legacy", "Take ñ", 1, 1, 48000, 12000, 2};
    {
        ClipStore fixture(data.root / "fixture");
        const auto source = fixture.write(original.id, silence(original));
        fs::create_directory(folder / "files");
        fs::copy_file(source, folder / "files" / source.filename());
    }
    const auto waveform = folder / "files" / "clip-legacy.wav";
    const auto encoded = bytes(waveform);
    REQUIRE_FALSE(encoded.empty());
    {
        ClipStore store(folder);
        const auto projects = store.projects();
        REQUIRE(projects.size() == 2);
        auto migrated = projects.front();
        CHECK(migrated.patternId == 7);
        CHECK(migrated.title == "Variación");
        CHECK(migrated.levels == std::array{100, 80, 60, 40});
        CHECK(migrated.muted == std::array{false, true, false, false});
        CHECK(migrated.parts == std::vector<Part>{{0, 3, 20, 1, 1, 45}});
        CHECK(pattern(migrated, 0).parts == std::vector<Part>{{0, 1, 10, 0, 2, 90}});
        CHECK(pattern(migrated, 12).title == "Guardado");
        CHECK(migrated.sequence == std::vector{0, 7, 0});
        REQUIRE(migrated.clips.size() == 1);
        CHECK(migrated.clips.front().steps == 2);
        CHECK(store.read(migrated.clips.front())->left.size() == original.frames);
        for (const auto steps : {32, 37, 64, 128})
        {
            const auto id = "slice-" + std::to_string(steps);
            const int source = steps == 37 ? 0 : 1;
            const int rate = source == 0 ? 44100 : 48000;
            migrated.clips.push_back(
                {id, "Recorte", source, 1, rate, framesAt(steps, rate, migrated.bpm100), steps});
            store.write(id, silence(migrated.clips.back()));
        }
        store.save(migrated);
    }
    {
        ClipStore store(folder);
        const auto projects = store.projects();
        REQUIRE(projects.size() == 2);
        const auto &migrated = projects.front();
        REQUIRE(migrated.clips.size() == 5);
        const std::array expected{2, 32, 37, 64, 128};
        for (std::size_t i = 0; i < expected.size(); ++i)
        {
            const auto &clip = migrated.clips[i];
            CHECK(clip.steps == expected[i]);
            CHECK(store.read(clip)->left.size() ==
                  framesAt(expected[i], clip.rate, migrated.bpm100));
        }
        CHECK(migrated.sequence == std::vector{0, 7, 0});
    }
    const auto backup = sql::open(folder / "respaldo-v3-1" / "clips.sqlite3");
    sql::Statement oldVersion(backup.get(), "PRAGMA user_version");
    REQUIRE(oldVersion.step());
    CHECK(oldVersion.integer(0) == 3);
    sql::Statement oldParts(backup.get(), "SELECT offset,gain FROM parts WHERE pattern=7");
    REQUIRE(oldParts.step());
    CHECK(oldParts.integer(0) == 1);
    CHECK(oldParts.integer(1) == 45);
    CHECK_FALSE(fs::exists(folder / "respaldo-v3-2"));
    CHECK(bytes(waveform) == encoded);
}

TEST_CASE("Compases upgrades v4 while saving deck-length takes at their original frames", "[clips]")
{
    const Sandbox data;
    const auto folder = data.userData();
    auto mix = project();
    fs::path manualWave;
    {
        ClipStore store(folder);
        const auto &manual = mix.clips.front();
        manualWave = store.write(manual.id, silence(manual));
        store.save(mix);
    }
    removeSyncColumn(folder);
    const auto original = bytes(manualWave);

    const Clip synced{"on-grid", "En rejilla", 1, 2, 44100, 170031, 0, true};
    fs::path syncedWave;
    {
        ClipStore store(folder);
        const auto migrated = store.projects();
        REQUIRE(migrated.size() == 1);
        CHECK(migrated.front().parts == mix.parts);
        REQUIRE(migrated.front().clips.size() == 2);
        CHECK_FALSE(migrated.front().clips.front().synced);
        CHECK(bytes(manualWave) == original);
        mix.clips.push_back(synced);
        REQUIRE(place(mix, {2, 3, 16, 0, synced.ticks()}));
        syncedWave = store.write(synced.id, silence(synced));
        store.save(mix);
    }
    const auto recorded = bytes(syncedWave);
    {
        ClipStore store(folder);
        const auto restored = store.projects();
        REQUIRE(restored.size() == 1);
        CHECK(restored.front().parts == mix.parts);
        REQUIRE(restored.front().clips.size() == 3);
        const auto &clip = restored.front().clips.back();
        CHECK(clip.synced);
        CHECK_FALSE(clip.preservePitch);
        CHECK(clip.ticks() == synced.ticks());
        CHECK(clip.frames == synced.frames);
        const auto pcm = store.read(clip);
        CHECK(pcm->sampleRateHz == synced.rate);
        CHECK(pcm->left.size() == synced.frames);
        CHECK(pcm->right.size() == synced.frames);
        CHECK(bytes(syncedWave) == recorded);
    }
    const auto backup = sql::open(folder / "respaldo-v4-1" / "clips.sqlite3");
    sql::Statement version(backup.get(), "PRAGMA user_version");
    REQUIRE(version.step());
    CHECK(version.integer(0) == 4);
    CHECK_FALSE(fs::exists(folder / "respaldo-v4-2"));
}

TEST_CASE("Compases migrates v5 and saves pitch settings per take without rewriting WAVs",
          "[clips]")
{
    const Sandbox data;
    const auto folder = data.userData();
    auto mix = project();
    auto &take = mix.clips.front();
    take.synced = true;
    fs::path wave;
    {
        ClipStore store(folder);
        store.save(mix);
        wave = store.write(take.id, silence(take));
    }
    const auto original = bytes(wave);
    downgradeToV6(folder);
    {
        const auto db = sql::open(folder / "clips.sqlite3");
        sql::execute(db.get(),
                     "ALTER TABLE recordings DROP COLUMN preserve_pitch; PRAGMA user_version=5");
    }
    for (const auto enabled : {true, false})
    {
        ClipStore store(folder);
        auto restored = store.projects().at(0);
        REQUIRE(restored.clips.size() == 2);
        const auto &previous = restored.clips.front();
        CHECK(previous.synced);
        CHECK(previous.preservePitch != enabled);
        CHECK(previous.id == take.id);
        CHECK(previous.frames == take.frames);
        CHECK(restored.parts == mix.parts);
        CHECK_FALSE(restored.clips.at(1).preservePitch);
        restored.clips.front().preservePitch = enabled;
        store.save(restored);
        CHECK(bytes(wave) == original);
    }
    ClipStore store(folder);
    CHECK(!store.projects().at(0).clips.at(0).preservePitch);
    const auto backup = sql::open(folder / "respaldo-v5-1" / "clips.sqlite3");
    sql::Statement version(backup.get(), "PRAGMA user_version");
    REQUIRE(version.step());
    CHECK(version.integer(0) == 5);
    CHECK_FALSE(fs::exists(folder / "respaldo-v5-2"));
}

TEST_CASE("Compases rejects invalid pitch marks and rolls back a failed toggle", "[clips]")
{
    const Sandbox data;
    const auto folder = data.userData();
    auto mix = project();
    mix.clips.front().synced = true;
    ClipStore store(folder);
    store.save(mix);
    const auto db = sql::open(folder / "clips.sqlite3");
    CHECK_THROWS_AS(sql::execute(db.get(), "UPDATE recordings SET preserve_pitch=2"),
                    std::runtime_error);
    CHECK_THROWS_AS(sql::execute(db.get(), "UPDATE recordings SET preserve_pitch=1 WHERE synced=0"),
                    std::runtime_error);
    mix.clips.back().preservePitch = true;
    CHECK_THROWS_AS(store.save(mix), std::runtime_error);
    mix.clips.back().preservePitch = false;
    mix.clips.front().preservePitch = true;
    mix.clips.front().frames = 16;
    CHECK_THROWS_AS(store.save(mix), std::runtime_error);
    mix.clips.front().frames = framesAt(kBar, mix.clips.front().rate, mix.bpm100);
    REQUIRE(valid(mix));
    sql::execute(db.get(), "CREATE TRIGGER refuse_pitch BEFORE INSERT ON recordings "
                           "WHEN NEW.preserve_pitch=1 BEGIN SELECT Raise(ABORT,'fixture'); END");
    CHECK_THROWS_AS(store.save(mix), std::runtime_error);
    const auto restored = store.projects().at(0);
    REQUIRE(restored.clips.size() == 2);
    CHECK_FALSE(restored.clips.front().preservePitch);
    CHECK_FALSE(restored.clips.back().preservePitch);
    CHECK(restored.parts == mix.parts);
}

TEST_CASE("Compases preserves the saved tempo when a marked take exceeds the new speed limit",
          "[clips]")
{
    const Sandbox data;
    ClipStore store(data.userData());
    Clip clip{"limit", "Límite", 0, 1, 48000, 384000, 0, true, true};
    Project mix{"limit", "Proyecto", 12000, {clip}, {}};
    store.save(mix);
    ++mix.bpm100;
    CHECK_THROWS_AS(store.save(mix), std::runtime_error);
    const auto previous = store.projects().at(0);
    CHECK(previous.bpm100 == 12000);
    CHECK(previous.clips.at(0).preservePitch);
    mix.clips.at(0).preservePitch = false;
    store.save(mix);
    CHECK(store.projects().at(0).bpm100 == mix.bpm100);
}

TEST_CASE("Compases migrates the v6 piano defaults and keeps a snapshot and immutable take",
          "[clips]")
{
    const Sandbox data;
    const auto folder = data.userData();
    auto mix = project();
    auto &clip = mix.clips.front();
    clip.synced = true;
    clip.preservePitch = true;
    Pattern variation{.id = 9, .title = "Variación"};
    variation.parts = {{1, 3, 24, 0, 8, 73}};
    mix.others.push_back(variation);
    mix.sequence = {0, 9, 0};
    fs::path wave;
    {
        ClipStore store(folder);
        wave = store.write(clip.id, silence(clip));
        store.save(mix);
    }
    const auto original = bytes(wave);
    downgradeToV6(folder);
    const auto writer = sql::open(folder / "clips.sqlite3");
    sql::execute(writer.get(), "PRAGMA journal_mode=WAL; UPDATE projects SET name='Desde WAL'");
    {
        ClipStore store(folder);
        auto restored = store.projects().at(0);
        CHECK(restored.name == "Desde WAL");
        CHECK(restored.laneNames == Project{}.laneNames);
        CHECK(restored.parts == mix.parts);
        CHECK(restored.others == mix.others);
        CHECK(restored.sequence == mix.sequence);
        CHECK(restored.clips.at(0).rootNote == 60);
        CHECK(restored.clips.at(1).rootNote == 60);
        CHECK(restored.clips.at(0).preservePitch);
        CHECK(store.read(restored.clips.at(0))->left.size() == clip.frames);

        restored.laneNames = {"Voz ñ", "Bajo", "Platillos", "用户"};
        restored.clips.at(0).rootNote = 0;
        restored.clips.at(1).rootNote = 127;
        restored.parts.at(0).semitones = 12;
        restored.parts.at(1).semitones = -12;
        restored.others.at(0).parts.at(0).semitones = -5;
        store.save(restored);
        mix = std::move(restored);
    }
    ClipStore reopened(folder);
    const auto restored = reopened.projects().at(0);
    CHECK(restored.laneNames == mix.laneNames);
    CHECK(restored.parts == mix.parts);
    CHECK(restored.others == mix.others);
    CHECK(restored.sequence == mix.sequence);
    CHECK(restored.clips.at(0).rootNote == 0);
    CHECK(restored.clips.at(1).rootNote == 127);
    CHECK(bytes(wave) == original);

    const auto backupPath = folder / "respaldo-v6-1" / "clips.sqlite3";
    REQUIRE(fs::is_regular_file(backupPath));
    const auto backup = sql::open(backupPath);
    sql::Statement version(backup.get(), "PRAGMA user_version");
    REQUIRE(version.step());
    CHECK(version.integer(0) == 6);
    sql::Statement row(backup.get(), "SELECT projects.name,preserve_pitch FROM projects "
                                     "JOIN recordings ON recordings.project=projects.id "
                                     "WHERE recordings.ordinal=0");
    REQUIRE(row.step());
    CHECK(row.text(0) == "Desde WAL");
    CHECK(row.integer(1) == 1);
    CHECK_FALSE(fs::exists(folder / "respaldo-v6-2"));
}

TEST_CASE("Compases rejects out-of-range piano data without changing the saved project", "[clips]")
{
    const Sandbox data;
    const auto folder = data.userData();
    auto mix = project();
    ClipStore store(folder);
    store.save(mix);
    SECTION("blank lane name") { mix.laneNames.at(2) = "  "; }
    SECTION("invalid reference note") { mix.clips.at(0).rootNote = 128; }
    SECTION("invalid transposition") { mix.parts.at(0).semitones = -13; }
    SECTION("resulting note below MIDI range")
    {
        mix.clips.at(0).rootNote = 0;
        mix.parts.at(0).semitones = -1;
    }
    SECTION("resulting note above MIDI range in an inactive pattern")
    {
        mix.clips.at(0).rootNote = 127;
        Pattern variation{.id = 9, .title = "Variación"};
        variation.parts = {{0, 0, 0, 0, 16, 100, 1}};
        mix.others.push_back(variation);
    }
    CHECK_THROWS_AS(store.save(mix), std::runtime_error);
    const auto saved = store.projects().at(0);
    CHECK(saved.laneNames == Project{}.laneNames);
    CHECK(saved.clips.at(0).rootNote == 60);
    CHECK(saved.parts == project().parts);
    CHECK(saved.others.empty());
}

TEST_CASE("Compases validates persisted piano data", "[clips]")
{
    const Sandbox data;
    const auto folder = data.userData();
    ClipStore store(folder);
    store.save(project());
    const auto db = sql::open(folder / "clips.sqlite3");
    CHECK_THROWS_AS(sql::execute(db.get(), "UPDATE recordings SET root_note=-1"),
                    std::runtime_error);
    CHECK_THROWS_AS(sql::execute(db.get(), "UPDATE parts SET semitones=13"), std::runtime_error);
    SECTION("invalid lane name") { sql::execute(db.get(), "UPDATE projects SET lane_b=' '"); }
    SECTION("invalid resulting note")
    {
        sql::execute(db.get(), "UPDATE recordings SET root_note=127; UPDATE parts SET semitones=1");
    }
    CHECK_THROWS_AS(store.projects(), std::runtime_error);
}

TEST_CASE("Compases rejects an invalid sync designation without changing saved takes", "[clips]")
{
    const Sandbox data;
    const auto folder = data.userData();
    auto mix = project();
    mix.clips.front().source = 2;
    ClipStore store(folder);
    store.save(mix);
    const auto db = sql::open(folder / "clips.sqlite3");
    CHECK_THROWS_AS(sql::execute(db.get(), "UPDATE recordings SET synced=2"), std::runtime_error);
    CHECK_THROWS_AS(sql::execute(db.get(), "UPDATE recordings SET synced=1 WHERE source=2"),
                    std::runtime_error);
    CHECK_THROWS_AS(
        sql::execute(db.get(), "UPDATE recordings SET synced=1, frames=4 WHERE source=0"),
        std::runtime_error);
    mix.clips.front().synced = true;
    CHECK_THROWS_AS(store.save(mix), std::runtime_error);
    const auto before = store.projects();
    REQUIRE(before.size() == 1);
    REQUIRE(before.front().clips.size() == 2);
    CHECK_FALSE(before.front().clips.front().synced);
    CHECK(before.front().parts == mix.parts);
}

TEST_CASE("Compases rolls back the v4 migration when an old take is invalid", "[clips]")
{
    const Sandbox data;
    const auto folder = data.userData();
    {
        ClipStore store(folder);
        store.save(project());
    }
    removeSyncColumn(folder);
    const auto database = folder / "clips.sqlite3";
    {
        const auto db = sql::open(database);
        sql::execute(db.get(), "UPDATE recordings SET frames=16");
    }
    const auto before = bytes(database);
    CHECK_THROWS_AS(ClipStore(folder), std::runtime_error);
    CHECK(bytes(database) == before);
    CHECK_FALSE(fs::exists(folder / "respaldo-v4-1"));
}

TEST_CASE("Compases rolls back the v6 migration when a saved pattern is invalid", "[clips]")
{
    const Sandbox data;
    const auto folder = data.userData();
    {
        ClipStore store(folder);
        store.save(project());
    }
    downgradeToV6(folder);
    const auto database = folder / "clips.sqlite3";
    {
        const auto db = sql::open(database);
        sql::execute(db.get(), "UPDATE parts SET offset=127");
    }
    const auto before = bytes(database);
    CHECK_THROWS_AS(ClipStore(folder), std::runtime_error);
    CHECK(bytes(database) == before);
    CHECK_FALSE(fs::exists(folder / "respaldo-v6-1"));
}

TEST_CASE("Compases rolls back a v3 migration with an invalid clip offset", "[clips]")
{
    const Sandbox data;
    const auto folder = data.userData();
    createLegacyV3(folder);
    const auto database = folder / "clips.sqlite3";
    {
        const auto db = sql::open(database);
        sql::execute(db.get(), "UPDATE parts SET offset=2 WHERE pattern=7");
    }
    const auto before = bytes(database);
    CHECK_THROWS_AS(ClipStore(folder), std::runtime_error);
    CHECK(bytes(database) == before);
    CHECK_FALSE(fs::exists(folder / "respaldo-v3-1"));
    const auto db = sql::open(database);
    sql::Statement version(db.get(), "PRAGMA user_version");
    REQUIRE(version.step());
    CHECK(version.integer(0) == 3);
}

TEST_CASE("Compases rolls back schema and rows when a legacy recording cannot migrate", "[clips]")
{
    const Sandbox data;
    const auto folder = data.userData();
    createLegacy(folder);
    const auto database = folder / "clips.sqlite3";
    {
        const auto db = sql::open(database);
        sql::execute(db.get(),
                     "PRAGMA ignore_check_constraints=ON; UPDATE recordings SET source=3");
    }
    const auto before = bytes(database);
    CHECK_THROWS_AS(ClipStore(folder), std::runtime_error);
    CHECK(bytes(database) == before);
    CHECK_FALSE(fs::exists(folder / "respaldo-v1-1"));
    const auto db = sql::open(database);
    sql::Statement version(db.get(), "PRAGMA user_version");
    REQUIRE(version.step());
    CHECK(version.integer(0) == 1);
    sql::Statement parts(db.get(), "SELECT duration FROM parts");
    REQUIRE(parts.step());
    CHECK(parts.integer(0) == 8);
}

TEST_CASE("Compases checks legacy arrangements before committing an otherwise valid schema",
          "[clips]")
{
    for (const auto *change :
         {"UPDATE recordings SET frames=1000", "UPDATE parts SET offset=12",
          "UPDATE parts SET ordinal=5", "INSERT INTO parts VALUES('original',1,0,1,40,0,4)",
          "UPDATE recordings SET id='../bad'"})
    {
        CAPTURE(change);
        const Sandbox data;
        const auto folder = data.userData();
        createLegacy(folder);
        const auto database = folder / "clips.sqlite3";
        {
            const auto db = sql::open(database);
            sql::execute(db.get(), change);
            sql::Statement check(db.get(), "PRAGMA quick_check");
            REQUIRE(check.step());
            REQUIRE(check.text(0) == "ok");
        }
        const auto before = bytes(database);
        CHECK_THROWS_AS(ClipStore(folder), std::runtime_error);
        CHECK(bytes(database) == before);

        const auto db = sql::open(database);
        sql::Statement version(db.get(), "PRAGMA user_version");
        REQUIRE(version.step());
        CHECK(version.integer(0) == 1);
    }
}

TEST_CASE("A corrupt v2 pattern is refused and leaves its original database unchanged", "[clips]")
{
    const Sandbox data;
    const auto folder = data.userData();
    createLegacyV2(folder);
    const auto database = folder / "clips.sqlite3";
    {
        const auto db = sql::open(database);
        sql::execute(db.get(), "UPDATE parts SET offset=1");
    }
    const auto before = bytes(database);
    CHECK_THROWS_AS(ClipStore(folder), std::runtime_error);
    CHECK(bytes(database) == before);
    CHECK_FALSE(fs::exists(folder / "respaldo-v2-1"));
}

TEST_CASE("Compases rolls back all edits when a row cannot be stored", "[clips]")
{
    const Sandbox data;
    const auto base = data.userData();
    const auto before = project();
    ClipStore store(base);
    store.save(before);

    auto connection = sql::open(base / "clips.sqlite3");
    sql::execute(connection.get(), "CREATE TRIGGER refuse_part BEFORE INSERT ON parts "
                                   "WHEN NEW.position=8 BEGIN SELECT Raise(ABORT,'fixture'); END");
    auto edit = before;
    edit.name = "Cambio";
    edit.laneNames.front() = "Voz";
    edit.clips.front().rootNote = 63;
    edit.parts.front() = {0, 0, 8, 0, 16, 100, -2};
    REQUIRE(valid(edit));
    REQUIRE_THROWS_AS(store.save(edit), std::runtime_error);

    const auto after = store.projects();
    REQUIRE(after.size() == 1);
    CHECK(after.front().name == before.name);
    CHECK(after.front().laneNames == before.laneNames);
    CHECK(after.front().parts == before.parts);
    REQUIRE(after.front().clips.size() == 2);
    CHECK(after.front().clips.front().rootNote == before.clips.front().rootNote);
}

TEST_CASE("Compases writes immutable stereo float WAV recognized by the deck reader", "[clips]")
{
    const Sandbox data;
    ClipStore store(data.userData());
    const auto clip = take();
    const auto original = silence(clip);
    const auto file = store.write(clip.id, original);
    const auto encoded = bytes(file);
    REQUIRE(encoded.size() == 56U + 8U * clip.frames);
    const auto decoded = store.read(clip);
    REQUIRE(decoded);
    CHECK(decoded->left == original.left);
    CHECK(decoded->right == original.right);
    CHECK(decoded->sampleRateHz == clip.rate);
    CHECK(io::readWav(file, [] { return false; }).format == io::TrackFormat::wavFloat);
    CHECK_THROWS_AS(store.write(clip.id, original), std::runtime_error);
    CHECK(bytes(file) == encoded);
    CHECK(std::distance(fs::directory_iterator(file.parent_path()), fs::directory_iterator{}) == 1);

    auto wrong = clip;
    --wrong.frames;
    CHECK_THROWS_AS(store.read(wrong), std::runtime_error);
    auto rate = clip;
    rate.rate = 44100;
    CHECK_THROWS_AS(store.read(rate), std::runtime_error);
    fs::resize_file(file, 100);
    CHECK_THROWS_AS(store.read(clip), std::runtime_error);
}

TEST_CASE("Compases rejects invalid paths and incomplete and non-finite takes", "[clips]")
{
    const Sandbox data;
    const auto base = data.userData();
    ClipStore store(base);
    auto clip = take();
    auto pcm = silence(clip);
    CHECK_THROWS_AS(store.write("../outside", pcm), std::runtime_error);
    clip.id = "../outside";
    CHECK_THROWS_AS(store.read(clip), std::runtime_error);

    pcm.right.at(10) = std::numeric_limits<float>::quiet_NaN();
    CHECK_THROWS_AS(store.write("invalid", pcm), std::runtime_error);
    CHECK(fs::is_empty(base / "files"));
    pcm.right.at(10) = 0.0F;
    const auto path = store.write("invalid", pcm);
    REQUIRE(fs::is_regular_file(path));
#ifndef _WIN32
    REQUIRE(fs::status(base).permissions() == fs::perms::owner_all);
    const auto link = path.parent_path() / "clip-link.wav";
    fs::create_symlink(path, link);
    clip.id = "link";
    CHECK_THROWS_AS(store.read(clip), std::runtime_error);
    CHECK_THROWS_AS(store.write("link", pcm), std::runtime_error);
    REQUIRE(fs::is_symlink(link));

    const auto directoryLink = data.root / "linked";
    fs::create_directory_symlink(base, directoryLink);
    CHECK_THROWS_AS(ClipStore(directoryLink), std::runtime_error);
#endif
}

TEST_CASE("Compases preserves unsupported and damaged databases", "[clips]")
{
    const Sandbox data;
    const auto folder = data.userData();
    fs::create_directory(folder);
    const auto database = folder / "clips.sqlite3";

    SECTION("incompatible identity")
    {
        auto connection = sql::open(database);
        sql::execute(connection.get(),
                     "CREATE TABLE fixture(a); INSERT INTO fixture VALUES('preserve')");
    }
    SECTION("future version")
    {
        {
            ClipStore store(folder);
            store.save(project());
        }
        auto connection = sql::open(database);
        sql::execute(connection.get(), "PRAGMA user_version=8");
    }
    SECTION("corruption")
    {
        std::ofstream file(database, std::ios::binary);
        file << "not a project database";
    }

    const auto original = bytes(database);
    CHECK_THROWS_AS(ClipStore(folder), std::runtime_error);
    CHECK(bytes(database) == original);
}
} // namespace dj::clips
