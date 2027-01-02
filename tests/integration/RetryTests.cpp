#include "app/CatalogWorker.h"
#include "features/waveform/Waveform.h"
#include "infrastructure/MediaInfo.h"
#include "infrastructure/catalog/Catalog.h"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <fstream>
#include <future>
#include <stdexcept>

namespace
{
using namespace dj::library;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

constexpr int kSampleRate = 48'000;
const Analysis kPrior{4, kSampleRate, 12345, 0, 0, -1, -2., .8, .3};
const Analysis kCurrent{4, kSampleRate, 0, {}, {}, 4, -3., .75, .27};
const dj::grid::BeatGrid kManual{10000, 2};

auto asUtf8(const fs::path &path) -> std::string
{
    const auto text = path.u8string();
    return {text.begin(), text.end()};
}

struct RetryLibrary
{
    const fs::path root =
        fs::current_path() /
        ("retry-test-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const fs::path database = root / "retry.sqlite";

    RetryLibrary() { REQUIRE(fs::create_directory(root)); }
    ~RetryLibrary()
    {
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }

    void add(std::string name, const Analysis &analysis, int version,
             std::optional<dj::grid::BeatGrid> grid = {})
    {
        const auto file = root / (name + ".wav");
        constexpr char silence[] = "RIFF\x2c\0\0\0WAVEfmt \x10\0\0\0\x01\0\x01\0"
                                   "\x80\xbb\0\0\0\x77\x01\0\x02\0\x10\0"
                                   "data\x08\0\0\0\0\0\0\0\0\0\0\0";
        static_assert(sizeof(silence) - 1 == 52);
        std::ofstream stream(file, std::ios::binary);
        stream.write(silence, sizeof(silence) - 1);
        stream.close();
        REQUIRE(stream.good());

        Catalog catalog(database);
        const auto path = asUtf8(file);
        REQUIRE(catalog.add({inspect(path, true)}) == 1);
        const auto track = catalog.find(path);
        REQUIRE(track);
        REQUIRE(track->status == Status::available);
        catalog.saveAnalysis(*track, analysis);
        if (grid)
            catalog.saveGrid(*track, grid);
        auto db = sql::open(database);
        sql::Statement change(db.get(), "UPDATE track_analysis SET version=? WHERE track=?");
        change.bind(1, static_cast<Id>(version));
        change.bind(2, track->id);
        change.finish();
    }

    void damageKeepingStamp(const char *name) const
    {
        const auto file = root / (std::string{name} + ".wav");
        const auto path = asUtf8(file);
        const auto before = inspect(path, false);
        const auto modified = fs::last_write_time(file);
        std::fstream stream(file, std::ios::in | std::ios::out | std::ios::binary);
        stream.put('X');
        stream.close();
        REQUIRE(stream.good());
        fs::last_write_time(file, modified);
        REQUIRE(sameSource(before, inspect(path, false)));
    }

    void checkStored(const Track &track, const Analysis &expected, int version) const
    {
        auto db = sql::open(database);
        sql::Statement query(db.get(), "SELECT bpm100,gain_db,version,eq_low,eq_mid,eq_high "
                                       "FROM track_analysis WHERE track=?");
        query.bind(1, track.id);
        REQUIRE(query.step());
        CHECK(query.integer(0) == expected.bpm100);
        CHECK(query.real(1) == expected.gainDb);
        CHECK(query.integer(2) == version);
        for (int band = 0; band < 3; ++band)
            if (expected.eqDb)
            {
                CHECK_FALSE(query.isNull(3 + band));
                CHECK(query.real(3 + band) == (*expected.eqDb)[static_cast<std::size_t>(band)]);
            }
            else
                CHECK(query.isNull(3 + band));
    }

    void watchUpdates() const
    {
        auto db = sql::open(database);
        sql::execute(db.get(), R"SQL(
            CREATE TABLE test_updates(track INTEGER);
            CREATE TRIGGER test_watch_update AFTER UPDATE ON track_analysis BEGIN
                INSERT INTO test_updates(track) VALUES(new.track);
            END;
        )SQL");
    }

    auto updates(const Track &track) const -> Id
    {
        auto db = sql::open(database);
        sql::Statement query(db.get(), "SELECT count(*) FROM test_updates WHERE track=?");
        query.bind(1, track.id);
        REQUIRE(query.step());
        return query.integer(0);
    }

    auto track(const CatalogResult &view, const char *name) const -> const Track &
    {
        const auto path = asUtf8(root / (std::string{name} + ".wav"));
        const auto row = std::ranges::find(view.page.rows, path, &Track::path);
        REQUIRE(row != view.page.rows.end());
        return *row;
    }
};

auto waitForRetry(CatalogWorker &worker, const auto &condition) -> CatalogResult
{
    const auto deadline = std::chrono::steady_clock::now() + 10s;
    do
    {
        if (auto result = worker.take(); result && result->ready && condition(*result))
            return *result;
        std::this_thread::yield();
    } while (std::chrono::steady_clock::now() < deadline);
    throw std::runtime_error("Catalog worker did not publish the expected retry state");
}

TEST_CASE(
    "A broken map gets one automatic repair without touching a manual grid or retrying silence",
    "[catalog-analysis][retry]")
{
    RetryLibrary fixture;
    fixture.add("damaged", kPrior, kAnalysisVersion, kManual);
    {
        auto db = sql::open(fixture.database);
        sql::execute(db.get(), "UPDATE track_analysis SET beat_frames=X'01'");
    }
    fixture.add("partial", kCurrent, kAnalysisVersion);
    fixture.watchUpdates();
    for (int pass = 0; pass < 2; ++pass)
    {
        CatalogWorker worker(fixture.database);
        const auto view =
            waitForRetry(worker, [](const auto &r) { return !r.analyzing && r.analyzed == 2; });
        CHECK(view.analysisErrors == 0);
        CHECK(view.reused == 1 + pass);
        const auto &fixed = fixture.track(view, "damaged");
        CHECK(fixed.grid == kManual);
        CHECK(currentAnalysis(fixed));
        CHECK(fixture.updates(fixed) == 1);
        CHECK(fixture.updates(fixture.track(view, "partial")) == 0);
    }
}

TEST_CASE("Analysis upgrades all older records once and retries only incomplete current results",
          "[catalog-analysis][retry]")
{
    const auto expectedKey = 4;
    auto complete = kPrior;
    complete.key = expectedKey;
    const auto version = kAnalysisVersion;
    RetryLibrary fixture;
    fixture.add("legacy-partial", kPrior, 1, kManual);
    fixture.add("legacy-complete", complete, 3);
    fixture.add("current-partial", kCurrent, version);
    fixture.add("corrected", kCurrent, 3, kManual);
    fixture.watchUpdates();

    {
        CatalogWorker worker(fixture.database);
        const auto initial =
            waitForRetry(worker, [](const auto &r) { return !r.analyzing && r.analyzed == 4; });
        CHECK(initial.retryCompleted == 0);
        CHECK(initial.incomplete == 2);
        CHECK(initial.analysisErrors == 0);
        CHECK(initial.reused == 1);
        const auto &legacy = fixture.track(initial, "legacy-partial");
        CHECK(legacy.analysisVersion == version);
        CHECK(legacy.analysis == kPrior);
        CHECK(legacy.grid == kManual);
        CHECK(fixture.updates(legacy) == 1);
        for (const auto *name : {"legacy-complete", "corrected"})
        {
            const auto &track = fixture.track(initial, name);
            CHECK(track.analysisVersion == version);
            CHECK(fixture.updates(track) == 1);
        }
        CHECK(fixture.track(initial, "legacy-complete").analysis == complete);
        CHECK(fixture.track(initial, "corrected").analysis == kCurrent);
        CHECK(fixture.track(initial, "corrected").grid == kManual);
        CHECK(fixture.updates(fixture.track(initial, "current-partial")) == 0);

        for (std::uint64_t attempt : std::array<std::uint64_t, 2>{1, 2})
        {
            worker.retryIncomplete();
            const auto retried =
                waitForRetry(worker, [attempt](const auto &r)
                             { return !r.analyzing && r.retryCompleted == attempt; });
            CHECK(retried.incomplete == 2);
            CHECK(retried.analysisErrors == 0);
            CHECK(retried.reused == 2);
            CHECK(fixture.track(retried, "legacy-partial").analysis == kPrior);
            CHECK(fixture.track(retried, "legacy-partial").grid == kManual);
            CHECK(fixture.track(retried, "legacy-complete").analysis == complete);
            CHECK(fixture.track(retried, "legacy-complete").analysisVersion == version);
            CHECK(fixture.track(retried, "current-partial").analysis == kCurrent);
            CHECK(fixture.track(retried, "corrected").analysisVersion == version);
            CHECK(fixture.track(retried, "corrected").grid == kManual);
            CHECK(fixture.updates(fixture.track(retried, "legacy-partial")) ==
                  static_cast<Id>(attempt + 1));
            CHECK(fixture.updates(fixture.track(retried, "current-partial")) ==
                  static_cast<Id>(attempt));
            CHECK(fixture.updates(fixture.track(retried, "corrected")) == 1);
            CHECK(fixture.updates(fixture.track(retried, "legacy-complete")) == 1);
        }
    }

    CatalogWorker reopened(fixture.database);
    const auto view =
        waitForRetry(reopened, [](const auto &r) { return !r.analyzing && r.analyzed == 4; });
    CHECK(view.retryCompleted == 0);
    CHECK(view.incomplete == 2);
    CHECK(view.reused == 4);
    CHECK(fixture.track(view, "legacy-partial").analysis == kPrior);
    CHECK(fixture.track(view, "current-partial").analysis == kCurrent);
    CHECK(fixture.updates(fixture.track(view, "legacy-partial")) == 3);
    CHECK(fixture.updates(fixture.track(view, "current-partial")) == 2);
    CHECK(fixture.updates(fixture.track(view, "legacy-complete")) == 1);
    CHECK(fixture.updates(fixture.track(view, "corrected")) == 1);
}

TEST_CASE("Deck loading checks the analysis version before reusing tempo and first beat",
          "[catalog-analysis][retry]")
{
    RetryLibrary fixture;
    auto cached = kPrior;
    cached.key = 4;
    cached.eqDb = std::array{-1., -2., -.5};
    int version = 2;
    SECTION("V2 upgrades detection") {}
    SECTION("V3 preserves compatible tempo, phase and key") { version = 3; }
    SECTION("V4 preserves compatible tempo, phase, key and EQ") { version = 4; }
    fixture.add("cached", cached, version, kManual);
    const auto path = fixture.root / "cached.wav";
    const auto keep = [] { return false; };
    Catalog catalog(fixture.database);
    auto expected = catalog.find(asUtf8(path));
    REQUIRE(expected);
    REQUIRE(expected->analysisVersion == version);
    REQUIRE(expected->analysis);
    expected->analysis->eqDb = cached.eqDb; // Defend against stale data supplied directly.

    const auto fresh = dj::io::prepareFile(path, expected, keep, true);
    REQUIRE(fresh.source);
    REQUIRE(fresh.source->analysis);
    REQUIRE(fresh.waveform);
    CHECK(fresh.source->analysisVersion == kAnalysisVersion);
    const bool preserve = version >= 3;
    const auto &analysis = *fresh.source->analysis;
    CHECK(analysis.bpm100 == (preserve ? cached.bpm100 : 0));
    CHECK(analysis.key == (preserve ? cached.key : -1));
    CHECK(fresh.source->analysis->gainDb == kPrior.gainDb);
    CHECK(analysis.eqDb == (version == 4 ? cached.eqDb : std::nullopt));
    CHECK(fresh.waveform->bpm == analysis.bpm100 / 100.);
    CHECK(fresh.waveform->pulseFrame == analysis.pulseFrame);
    CHECK(fresh.waveform->firstBeatFrame == analysis.firstBeatFrame);
    CHECK(analysis.pulseFrame == (preserve ? cached.pulseFrame : std::nullopt));
    CHECK(analysis.firstBeatFrame == (preserve ? cached.firstBeatFrame : std::nullopt));
    CHECK(catalog.find(asUtf8(path))->grid == kManual);

    catalog.saveAnalysis(*expected, cached);
    const auto reused = dj::io::prepareFile(path, catalog.find(asUtf8(path)), keep, false);
    REQUIRE(reused.source);
    REQUIRE(reused.waveform);
    CHECK(reused.source->analysisVersion == kAnalysisVersion);
    CHECK(reused.source->analysis == cached);
    CHECK(reused.waveform->firstBeatFrame == cached.firstBeatFrame);
}

TEST_CASE("A v3 or v4 analysis fills missing phase only from a compatible measurement",
          "[catalog-analysis][retry]")
{
    auto prior = kPrior;
    prior.firstBeatFrame.reset();
    prior.eqDb = std::array{-2., -1., -.5};
    Track track;
    track.analysis = prior;
    auto measured = kPrior;
    SECTION("Matching tempo and pulse") {}
    SECTION("Different pulse") { measured.pulseFrame = 1; }
    SECTION("Different tempo") { measured.bpm100 = 12500; }
    const bool matches = prior.bpm100 == measured.bpm100 && prior.pulseFrame == measured.pulseFrame;
    for (const int version : {3, 4})
    {
        track.analysisVersion = version;
        const auto merged = dj::io::mergeAnalysis(track, measured);
        CHECK(merged.bpm100 == prior.bpm100);
        CHECK(merged.pulseFrame == prior.pulseFrame);
        CHECK(merged.firstBeatFrame == (matches ? measured.firstBeatFrame : std::nullopt));
        CHECK(merged.eqDb == (version == 4 ? prior.eqDb : std::nullopt));
    }
}

TEST_CASE("V9 retries missing rhythm marks once and respects manual and complete analyses",
          "[catalog-analysis][retry]")
{
    int previous = 5;
    SECTION("V5 results") {}
    SECTION("V6 results") { previous = 6; }
    SECTION("V7 results") { previous = 7; }
    SECTION("V8 results") { previous = 8; }

    RetryLibrary fixture;
    auto complete = kPrior;
    complete.key = 3;
    auto missingKey = kPrior;
    missingKey.eqDb = std::array{-.5, -2., -1.5};
    auto missingDownbeat = complete;
    missingDownbeat.firstBeatFrame.reset();
    missingDownbeat.eqDb = missingKey.eqDb;
    auto missingPulse = complete;
    missingPulse.pulseFrame.reset();
    auto missingRhythm = missingDownbeat;
    missingRhythm.pulseFrame.reset();
    fixture.add("previous", complete, previous);
    fixture.add("missing-key", missingKey, previous, kManual);
    fixture.add("missing-bpm", kCurrent, previous);
    fixture.add("missing-downbeat", missingDownbeat, previous);
    fixture.add("missing-pulse", missingPulse, previous);
    fixture.add("missing-rhythm", missingRhythm, previous);
    fixture.add("corrected", kCurrent, previous, kManual);
    fixture.watchUpdates();
    for (int pass = 0; pass < 2; ++pass)
    {
        CatalogWorker worker(fixture.database);
        const auto view =
            waitForRetry(worker, [](const auto &r) { return !r.analyzing && r.analyzed == 7; });
        CHECK(view.reused == (pass == 0 ? 2 : 7));
        CHECK(view.analysisErrors == 0);
        CHECK(view.incomplete == 2);
        CHECK(fixture.track(view, "corrected").grid == kManual);
        CHECK(fixture.track(view, "missing-key").grid == kManual);
        CHECK(fixture.track(view, "missing-key").analysis == missingKey);
        CHECK(fixture.track(view, "previous").analysis == complete);
        CHECK(fixture.track(view, "missing-bpm").analysis == kCurrent);
        CHECK(fixture.track(view, "missing-downbeat").analysis == missingDownbeat);
        CHECK(fixture.track(view, "missing-pulse").analysis == missingPulse);
        CHECK(fixture.track(view, "missing-rhythm").analysis == missingRhythm);
        for (const auto *name : {"corrected", "previous"})
        {
            const auto &track = fixture.track(view, name);
            CHECK(track.analysisVersion == previous);
            CHECK(fixture.updates(track) == 0);
        }
        for (const auto *name :
             {"missing-key", "missing-bpm", "missing-downbeat", "missing-pulse", "missing-rhythm"})
        {
            const auto &track = fixture.track(view, name);
            CHECK(track.analysisVersion == kAnalysisVersion);
            CHECK(fixture.updates(track) == 1);
        }
    }
}

TEST_CASE("A newer analysis fills an absent downbeat only within the stored pulse phase",
          "[catalog-analysis][retry]")
{
    constexpr std::int64_t kOffset = 1200;
    constexpr std::int64_t kBeatFrames = 24'000;
    constexpr std::int64_t kToleranceFrames = 480;
    const Analysis previous{480'000, kSampleRate, 12000, kOffset, {},
                            -1,      -2.,         .8,    .3,      std::array{-1., -2., -.5}};
    Track track;
    track.analysis = previous;
    track.analysisVersion = 6;
    auto measured = previous;
    measured.pulseFrame = kOffset + kBeatFrames;
    measured.firstBeatFrame = kOffset + 3 * kBeatFrames;
    measured.key = 4;
    measured.gainDb = 0.;
    measured.eqDb.reset();

    bool compatible = true;
    SECTION("Equivalent pulse with a new downbeat") {}
    SECTION("Estimated phase within one envelope interval")
    {
        *measured.pulseFrame += kToleranceFrames;
        *measured.firstBeatFrame += kToleranceFrames;
    }
    SECTION("Phase outside the tolerance")
    {
        *measured.pulseFrame += kToleranceFrames + 1;
        *measured.firstBeatFrame += kToleranceFrames + 1;
        compatible = false;
    }
    SECTION("The new pulse and downbeat disagree")
    {
        *measured.pulseFrame += kBeatFrames / 2;
        compatible = false;
    }
    SECTION("Changed tempo")
    {
        measured.bpm100 = 12001;
        compatible = false;
    }
    SECTION("The manual grid intentionally has no marker")
    {
        track.grid = dj::grid::BeatGrid{12000, {}};
        compatible = false;
    }
    const auto merged = dj::io::mergeAnalysis(track, measured);
    CHECK(merged.bpm100 == previous.bpm100);
    CHECK(merged.pulseFrame == previous.pulseFrame);
    CHECK(merged.firstBeatFrame == (compatible ? measured.firstBeatFrame : std::nullopt));
    CHECK(merged.key == measured.key);
    CHECK(merged.gainDb == previous.gainDb);
    CHECK(merged.eqDb == previous.eqDb);
}

TEST_CASE("A newer analysis preserves the stored downbeat and rejects competing bar phases",
          "[catalog-analysis][retry]")
{
    constexpr std::int64_t kOffset = 1200;
    constexpr std::int64_t kBeatFrames = 24'000;
    const Analysis previous{480'000, kSampleRate, 12000, {}, kOffset + 2 * kBeatFrames};
    Track track;
    track.analysis = previous;
    track.analysisVersion = 6;
    auto measured = previous;
    measured.pulseFrame = kOffset;

    bool compatible = true;
    SECTION("Downbeat absent from the new measurement") { measured.firstBeatFrame.reset(); }
    SECTION("Same downbeat one bar later") { *measured.firstBeatFrame += 4 * kBeatFrames; }
    SECTION("Same pulse but a different downbeat")
    {
        *measured.firstBeatFrame += kBeatFrames;
        compatible = false;
    }
    SECTION("Source has no previous anchors and the new anchors conflict")
    {
        track.analysis->firstBeatFrame.reset();
        *measured.pulseFrame += kBeatFrames / 2;
        compatible = false;
    }
    const auto merged = dj::io::mergeAnalysis(track, measured);
    CHECK(merged.pulseFrame == (compatible ? measured.pulseFrame : std::nullopt));
    CHECK(merged.firstBeatFrame == track.analysis->firstBeatFrame);
}

TEST_CASE("Version 4 upgrades only once and preserves existing EQ and the manual grid",
          "[catalog-analysis][retry]")
{
    RetryLibrary fixture;
    auto prior = kPrior;
    prior.pulseFrame.reset();
    prior.firstBeatFrame.reset();
    prior.key = 4;
    prior.eqDb = std::array{-2., -1., -.5};
    fixture.add("upgrade", prior, 4, kManual);
    fixture.watchUpdates();
    for (int opening = 0; opening < 2; ++opening)
    {
        CatalogWorker worker(fixture.database);
        const auto ready =
            waitForRetry(worker, [](const auto &r) { return !r.analyzing && r.analyzed == 1; });
        const auto &track = fixture.track(ready, "upgrade");
        CHECK(ready.analysisErrors == 0);
        CHECK(ready.reused == opening);
        CHECK(track.analysisVersion == kAnalysisVersion);
        CHECK(track.analysis == prior);
        CHECK(track.grid == kManual);
        CHECK(fixture.updates(track) == 1);
    }
}

TEST_CASE("Version 4 fills pulse without replacing a confirmed first beat or measured EQ",
          "[catalog-analysis][retry]")
{
    auto prior = kPrior;
    prior.pulseFrame.reset();
    prior.eqDb = std::array{-.5, -1., -2.};
    Track track;
    track.analysis = prior;
    track.analysisVersion = 4;
    auto measured = kPrior;
    measured.eqDb = std::array{-1., -.5, 0.};
    SECTION("Compatible first beat") {}
    SECTION("Conflicting first beat") { measured.firstBeatFrame = 2; }
    const auto result = dj::io::mergeAnalysis(track, measured);
    CHECK(result.firstBeatFrame == prior.firstBeatFrame);
    CHECK(result.pulseFrame ==
          (measured.firstBeatFrame == prior.firstBeatFrame ? measured.pulseFrame : std::nullopt));
    CHECK(result.eqDb == prior.eqDb);
}

TEST_CASE("Retry discards incompatible cached lengths and continues the batch",
          "[catalog-analysis][retry]")
{
    RetryLibrary fixture;
    auto stale = kPrior;
    stale.frames = 1;
    fixture.add("stale", stale, 1, kManual);
    fixture.add("next", kCurrent, 1);
    fixture.watchUpdates();
    CatalogWorker worker(fixture.database);
    const auto view =
        waitForRetry(worker, [](const auto &r) { return !r.analyzing && r.analyzed == 2; });
    CHECK(view.analysisErrors == 0);
    const auto &repaired = fixture.track(view, "stale");
    REQUIRE(repaired.analysis);
    CHECK(repaired.analysis->frames == 4);
    CHECK(repaired.analysis->gainDb == 0.);
    CHECK(repaired.analysis->bpm100 == 0);
    CHECK(repaired.grid == kManual);
    CHECK(fixture.updates(repaired) == 1);
    const auto &next = fixture.track(view, "next");
    CHECK(fixture.updates(next) == 1);
    CHECK(next.analysis == kCurrent);
}

TEST_CASE("A refresh during the availability scan keeps the explicit retry",
          "[catalog-analysis][retry]")
{
    RetryLibrary fixture;
    fixture.add("partial", kCurrent, kAnalysisVersion);
    fixture.watchUpdates();
    CatalogWorker worker(fixture.database);
    const auto idle = [](const auto &r) { return !r.analyzing && r.analyzed == 1; };
    REQUIRE(waitForRetry(worker, idle).reused == 1);
    // Edits take priority over scanning. Schedule a refresh after the worker
    // accepts the retry and before it inspects the first file.
    REQUIRE(worker.submit(
        [&](Catalog &)
        {
            worker.retryIncomplete();
            if (!worker.submit(
                    [&](Catalog &)
                    {
                        worker.refresh();
                        return std::string{};
                    }))
                throw std::runtime_error("Unexpected full change queue");
            return std::string{};
        }));
    const auto done =
        waitForRetry(worker, [&](const auto &r) { return idle(r) && r.retryCompleted == 1; });
    CHECK(done.reused == 0);
    CHECK(done.incomplete == 1);
    CHECK(fixture.updates(fixture.track(done, "partial")) == 1);
}

TEST_CASE("Cancelling a requested analysis preserves the prior result and permits a restart",
          "[catalog-analysis][retry]")
{
    bool full{};
    SECTION("Only incomplete tracks") { full = false; }
    SECTION("Entire library") { full = true; }
    RetryLibrary fixture;
    fixture.add("partial", kPrior, kAnalysisVersion, kManual);
    fixture.watchUpdates();
    std::promise<void> started, release;
    auto released = release.get_future();
    CatalogWorker worker(fixture.database);
    CHECK(waitForRetry(worker, [](const auto &r) { return !r.analyzing && r.analyzed == 1; })
              .incomplete == 1);
    REQUIRE(worker.submit(
        [&](Catalog &)
        {
            started.set_value();
            released.wait_for(10s);
            return std::string{};
        }));
    const auto running = started.get_future().wait_for(5s);
    const auto request = [&]
    {
        if (full)
            worker.reanalyzeAll();
        else
            worker.retryIncomplete();
    };
    request();
    worker.cancel();
    release.set_value();
    REQUIRE(running == std::future_status::ready);
    const auto cancelled = waitForRetry(
        worker, [](const auto &r) { return !r.analyzing && r.message.starts_with("Cancelado"); });
    const auto &track = fixture.track(cancelled, "partial");
    CHECK(track.analysis == kPrior);
    CHECK(track.grid == kManual);
    CHECK(fixture.updates(track) == 0);
    CHECK(cancelled.reanalysis.state ==
          (full ? ReanalysisState::cancelled : ReanalysisState::idle));
    CHECK(cancelled.reanalysis.current == 0);
    CHECK(cancelled.reanalysis.rows.empty());
    CHECK(cancelled.reanalysis.processed == 0);
    request();
    const auto retried =
        waitForRetry(worker, [&](const auto &r)
                     { return !r.analyzing && r.retryCompleted > cancelled.retryCompleted; });
    CHECK(retried.incomplete == 1);
    CHECK(retried.reused == 0);
    const auto &updated = fixture.track(retried, "partial");
    REQUIRE(updated.analysis);
    if (full)
    {
        CHECK(updated.analysis->gainDb == 0.);
        CHECK(retried.reanalysis.id > cancelled.reanalysis.id);
        CHECK(retried.reanalysis.state == ReanalysisState::completed);
        CHECK(retried.reanalysis.processed == 1);
        CHECK(retried.reanalysis.total == 1);
        REQUIRE(retried.reanalysis.rows.size() == 1);
        CHECK(retried.reanalysis.rows[0].id == updated.id);
        CHECK(retried.reanalysis.rows[0].state == ReanalysisRowState::verified);
    }
    else
        CHECK(updated.analysis == kPrior);
    CHECK(updated.grid == kManual);
    CHECK(fixture.updates(track) == 1);
}
TEST_CASE("A partial retry clears the previous full pass indicators", "[catalog-analysis][retry]")
{
    RetryLibrary fixture;
    fixture.add("prior", kCurrent, kAnalysisVersion);
    CatalogWorker worker(fixture.database);
    const auto idle = [](const auto &r) { return !r.analyzing && r.analyzed == 1; };
    static_cast<void>(waitForRetry(worker, idle));
    worker.reanalyzeAll();
    const auto full =
        waitForRetry(worker, [&](const auto &r) { return idle(r) && r.retryCompleted == 1; });
    REQUIRE(full.reanalysis.state == ReanalysisState::completed);
    REQUIRE(full.reanalysis.rows.size() == 1);
    worker.retryIncomplete();
    const auto partial =
        waitForRetry(worker, [&](const auto &r) { return idle(r) && r.retryCompleted == 2; });
    CHECK(partial.reanalysis.state == ReanalysisState::idle);
    CHECK(partial.reanalysis.id == 0);
    CHECK(partial.reanalysis.rows.empty());
}

TEST_CASE("Locating a missing track preserves both modes of a requested analysis",
          "[catalog-analysis][retry]")
{
    bool full{};
    SECTION("Only incomplete tracks") { full = false; }
    SECTION("Entire library") { full = true; }
    RetryLibrary fixture;
    auto prior = full ? kPrior : kCurrent;
    prior.key = 4;
    fixture.add("relink", prior, kAnalysisVersion);
    fixture.add("next", prior, kAnalysisVersion);
    fixture.watchUpdates();

    const auto relocated = fixture.root / "relocated.wav";
    fs::rename(fixture.root / "relink.wav", relocated);
    CatalogWorker worker(fixture.database);
    const auto idle = [](const auto &r) { return !r.analyzing && r.analyzed == 2; };
    const auto before = waitForRetry(worker, idle);
    const auto missing = fixture.track(before, "relink");
    REQUIRE(missing.status == Status::missing);

    // The relink signals a resume while the worker is checking availability.
    // The resume runs after that check starts the explicit analysis.
    REQUIRE(worker.submit(
        [&](Catalog &)
        {
            if (full)
                worker.reanalyzeAll();
            else
                worker.retryIncomplete();
            if (!worker.submit(
                    [&](Catalog &db)
                    {
                        db.relink(missing.id, missing.revision, inspect(asUtf8(relocated), true));
                        worker.resumeAnalysis();
                        return std::string{};
                    }))
                throw std::runtime_error("Unexpected full change queue");
            return std::string{};
        }));
    const auto after =
        waitForRetry(worker, [&](const auto &r) { return idle(r) && r.retryCompleted == 1; });
    CHECK(after.reused == 0);
    CHECK(after.analysisErrors == 0);
    CHECK(fixture.updates(fixture.track(after, "next")) == 1);
    const auto &located = fixture.track(after, "relocated");
    CHECK(located.status == Status::available);
    CHECK(fixture.updates(located) == 1);
}

TEST_CASE("Full reanalysis replaces automatic measurements and preserves manual and protected data",
          "[catalog-analysis][retry]")
{
    RetryLibrary fixture;
    auto complete = kPrior;
    complete.key = 4;
    complete.eqDb = std::array{-1., -2., -.5};
    fixture.add("complete", complete, kAnalysisVersion, kManual);
    fixture.add("corrupt", complete, kAnalysisVersion);
    fixture.add("future", complete, kAnalysisVersion + 1);
    fixture.add("unavailable", complete, kAnalysisVersion);
    fixture.watchUpdates();
    REQUIRE(fs::remove(fixture.root / "unavailable.wav"));
    const auto idle = [](const auto &r) { return !r.analyzing && r.analyzed == 4; };

    {
        CatalogWorker worker(fixture.database);
        const auto initial = waitForRetry(worker, idle);
        CHECK(fixture.track(initial, "complete").analysis == complete);

        worker.retryIncomplete();
        const auto partial =
            waitForRetry(worker, [&](const auto &r) { return idle(r) && r.retryCompleted == 1; });
        CHECK(fixture.updates(fixture.track(partial, "complete")) == 0);

        fixture.damageKeepingStamp("corrupt");
        worker.reanalyzeAll();
        const auto full =
            waitForRetry(worker, [&](const auto &r) { return idle(r) && r.retryCompleted == 2; });
        CHECK(full.reused == 0);
        CHECK(full.analysisErrors == 3);
        CHECK(full.incomplete == 1);
        CHECK(full.reanalysis.state == ReanalysisState::completed);
        CHECK(full.reanalysis.current == 0);
        CHECK(full.reanalysis.processed == 4);
        CHECK(full.reanalysis.total == 4);
        CHECK(full.reanalysis.errors == 3);
        CHECK(full.reanalysis.incomplete == 1);
        const auto &corrupt = fixture.track(full, "corrupt");
        CHECK(corrupt.status == Status::incompatible);
        fixture.checkStored(corrupt, complete, kAnalysisVersion);
        CHECK(fixture.updates(corrupt) == 0);
        const auto &future = fixture.track(full, "future");
        fixture.checkStored(future, complete, kAnalysisVersion + 1);
        CHECK(fixture.updates(future) == 0);

        const auto &track = fixture.track(full, "complete");
        const Analysis measured{4, kSampleRate, 0, {}, {}, -1, 0., 0., 0.};
        CHECK(track.analysis == measured);
        CHECK(track.grid == kManual);
        CHECK(fixture.updates(track) == 1);

        const auto &unavailable = fixture.track(full, "unavailable");
        REQUIRE(full.reanalysis.rows.size() == 4);
        const auto checkOutcome = [&](Id id, ReanalysisRowState state)
        {
            const auto mark = std::ranges::find(full.reanalysis.rows, id, &ReanalysisRow::id);
            REQUIRE(mark != full.reanalysis.rows.end());
            CHECK(mark->state == state);
        };
        checkOutcome(track.id, ReanalysisRowState::verified);
        checkOutcome(corrupt.id, ReanalysisRowState::failed);
        checkOutcome(future.id, ReanalysisRowState::failed);
        checkOutcome(unavailable.id, ReanalysisRowState::skipped);

        Query query;
        query.text = "corrupt";
        worker.query(query);
        const auto filtered = waitForRetry(worker, [](const auto &r) { return r.page.total == 1; });
        CHECK(filtered.reanalysis.id == full.reanalysis.id);
        REQUIRE(filtered.reanalysis.rows.size() == 1);
        CHECK(filtered.reanalysis.rows[0].id == corrupt.id);
        CHECK(filtered.reanalysis.rows[0].state == ReanalysisRowState::failed);
    }

    CatalogWorker reopened(fixture.database);
    const auto view = waitForRetry(reopened, idle);
    const auto &track = fixture.track(view, "complete");
    REQUIRE(track.analysis);
    CHECK(track.analysis->gainDb == 0.);
    CHECK(track.grid == kManual);
    CHECK(fixture.updates(track) == 1);
}
TEST_CASE("Single reanalysis updates one track despite duplicate playlist occurrences",
          "[catalog-analysis][retry][retry-one]")
{
    RetryLibrary fixture;
    fixture.add("target", kPrior, kAnalysisVersion, kManual);
    fixture.add("witness", kCurrent, kAnalysisVersion);
    fixture.watchUpdates();
    Query playlist;
    {
        Catalog catalog(fixture.database);
        const auto target = catalog.find(asUtf8(fixture.root / "target.wav"));
        REQUIRE(target);
        playlist.playlist = catalog.create("Duplicates");
        catalog.append(playlist.playlist, target->id);
        catalog.append(playlist.playlist, target->id);
        auto db = sql::open(fixture.database);
        sql::Statement title(db.get(), "UPDATE tracks SET title='Selected track' WHERE id=?");
        title.bind(1, target->id);
        title.finish();
    }
    {
        CatalogWorker worker(fixture.database);
        const auto idle =
            waitForRetry(worker, [](const auto &r) { return !r.analyzing && r.analyzed == 2; });
        const auto &witness = fixture.track(idle, "witness");
        REQUIRE(fs::remove(fixture.root / "witness.wav"));
        worker.query(playlist);
        const auto duplicates =
            waitForRetry(worker, [&](const auto &r)
                         { return r.page.rows.size() == 2 && r.page.rows[0].item != 0; });
        CHECK(duplicates.page.rows[0].item != duplicates.page.rows[1].item);
        REQUIRE(worker.reanalyzeOne(duplicates.page.rows[1]));
        const auto completed = waitForRetry(
            worker, [](const auto &r)
            { return r.reanalysis.id != 0 && r.reanalysis.state == ReanalysisState::completed; });
        const auto &target = fixture.track(completed, "target");
        CHECK(completed.reanalysis.singleId == target.id);
        CHECK(completed.reanalysis.singleTitle == "Selected track");
        CHECK(completed.reanalysis.total == 1);
        CHECK(completed.reanalysis.processed == 1);
        CHECK(completed.reanalysis.errors == 0);
        const Analysis measured{4, kSampleRate, 0, {}, {}, -1, 0., 0., 0.};
        CHECK(target.analysis == measured);
        CHECK(target.grid == kManual);
        CHECK(fixture.updates(target) == 1);
        CHECK(fixture.updates(witness) == 0);
        Catalog stored(fixture.database);
        const auto untouched = stored.find(witness.path);
        REQUIRE(untouched);
        CHECK(untouched->status == Status::available);
        CHECK(untouched->analysis == kCurrent);
    }
    Catalog reopened(fixture.database);
    const auto saved = reopened.find(asUtf8(fixture.root / "target.wav"));
    REQUIRE(saved);
    REQUIRE(saved->analysis);
    CHECK(saved->analysis->gainDb == 0.);
    CHECK(saved->grid == kManual);
    CHECK(fixture.updates(*saved) == 1);
}

TEST_CASE("Single reanalysis preserves previous results when a source or revision is invalid",
          "[catalog-analysis][retry][retry-one]")
{
    bool removed{}, changed{}, future{};
    SECTION("File disappears after the row was read") { removed = true; }
    SECTION("Source changes after the row was read") { changed = true; }
    SECTION("A future analysis version cannot be overwritten") { future = true; }
    SECTION("A stale row revision cannot be overwritten") {}
    const auto version = kAnalysisVersion + (future ? 1 : 0);
    RetryLibrary fixture;
    fixture.add("target", kPrior, version, kManual);
    fixture.watchUpdates();
    CatalogWorker worker(fixture.database);
    const auto idle =
        waitForRetry(worker, [](const auto &r) { return !r.analyzing && r.analyzed == 1; });
    auto selected = fixture.track(idle, "target");
    if (removed)
        REQUIRE(fs::remove(fixture.root / "target.wav"));
    else if (changed)
    {
        std::ofstream file(fixture.root / "target.wav", std::ios::binary | std::ios::app);
        file.put('x');
        file.close();
        REQUIRE(file.good());
    }
    else if (!future)
        ++selected.revision;
    REQUIRE(worker.reanalyzeOne(selected));
    const auto done = waitForRetry(worker,
                                   [](const auto &r)
                                   {
                                       return r.reanalysis.id != 0 &&
                                              (r.reanalysis.state == ReanalysisState::completed ||
                                               r.reanalysis.state == ReanalysisState::failed);
                                   });
    CHECK(done.reanalysis.singleId == selected.id);
    CHECK(done.reanalysis.total == 1);
    if (done.reanalysis.state == ReanalysisState::completed)
        CHECK(done.reanalysis.errors == 1);
    fixture.checkStored(selected, kPrior, version);
    CHECK(fixture.updates(selected) == 0);
}

TEST_CASE("Single reanalysis rejects invalid rows and cancels before any write",
          "[catalog-analysis][retry][retry-one]")
{
    RetryLibrary fixture;
    fixture.add("target", kPrior, kAnalysisVersion, kManual);
    fixture.watchUpdates();
    std::promise<void> started, release;
    auto released = release.get_future();
    CatalogWorker worker(fixture.database);
    const auto idle =
        waitForRetry(worker, [](const auto &r) { return !r.analyzing && r.analyzed == 1; });
    const auto &selected = fixture.track(idle, "target");
    auto invalid = selected;
    invalid.id = 0;
    CHECK(!worker.reanalyzeOne(invalid));
    invalid = selected;
    invalid.status = Status::missing;
    CHECK(!worker.reanalyzeOne(invalid));

    REQUIRE(worker.submit(
        [&](Catalog &)
        {
            started.set_value();
            released.wait_for(10s);
            return std::string{};
        }));
    const auto running = started.get_future().wait_for(5s);
    const auto accepted = worker.reanalyzeOne(selected);
    worker.cancel();
    release.set_value();
    REQUIRE(running == std::future_status::ready);
    REQUIRE(accepted);
    const auto stopped = waitForRetry(worker, [](const auto &r)
                                      { return r.reanalysis.state == ReanalysisState::cancelled; });
    CHECK(stopped.reanalysis.singleId == selected.id);
    CHECK(stopped.reanalysis.processed == 0);
    CHECK(stopped.reanalysis.current == 0);
    CHECK(fixture.track(stopped, "target").analysis == kPrior);
    fixture.checkStored(selected, kPrior, kAnalysisVersion);
    CHECK(fixture.updates(selected) == 0);
}

TEST_CASE("Selection reanalysis updates only unique current tracks",
          "[catalog-analysis][retry-selected]")
{
    RetryLibrary fixture;
    for (const auto *name : {"first", "second", "stale", "absent", "locked", "witness"})
        fixture.add(name, kPrior, kAnalysisVersion, kManual);
    {
        Catalog db(fixture.database);
        const auto locked = db.find(asUtf8(fixture.root / "locked.wav"));
        REQUIRE(locked);
        db.status(locked->id, locked->revision, Status::protectedContent);
    }
    fixture.watchUpdates();

    CatalogWorker worker(fixture.database);
    const auto idle =
        waitForRetry(worker, [](const auto &r) { return !r.analyzing && r.analyzed == 5; });
    const auto &first = fixture.track(idle, "first");
    const auto &second = fixture.track(idle, "second");
    const auto &stale = fixture.track(idle, "stale");
    const auto &absent = fixture.track(idle, "absent");
    const auto &locked = fixture.track(idle, "locked");
    const auto &witness = fixture.track(idle, "witness");
    auto old = stale, occurrence = first;
    ++old.revision;
    occurrence.item = 42;
    REQUIRE(fs::remove(fixture.root / "absent.wav"));
    REQUIRE(fs::remove(fixture.root / "witness.wav"));

    CHECK_FALSE(worker.reanalyzeSelection({}));
    const auto ticket = worker.reanalyzeSelection({first, old, absent, locked, occurrence, second});
    REQUIRE(ticket != 0);
    const auto done = waitForRetry(
        worker, [ticket](const auto &r)
        { return r.reanalysis.id == ticket && r.reanalysis.state == ReanalysisState::completed; });
    CHECK(done.reanalysis.selection);
    CHECK(done.reanalysis.singleId == 0);
    CHECK(done.reanalysis.total == 5);
    CHECK(done.reanalysis.processed == 5);
    CHECK(done.reanalysis.skipped == 3);
    CHECK(done.reanalysis.errors == 0);

    for (const auto *track : {&first, &second})
    {
        const auto row = std::ranges::find(done.reanalysis.rows, track->id, &ReanalysisRow::id);
        REQUIRE(row != done.reanalysis.rows.end());
        CHECK(row->state == ReanalysisRowState::verified);
        CHECK(fixture.updates(*track) == 1);
        const auto stored = Catalog(fixture.database).find(track->path);
        REQUIRE(stored);
        REQUIRE(stored->analysis);
        CHECK(stored->analysis->gainDb == 0.);
        CHECK(stored->grid == kManual);
    }
    for (const auto *unprocessed : {&stale, &absent, &locked, &witness})
    {
        fixture.checkStored(*unprocessed, kPrior, kAnalysisVersion);
        CHECK(fixture.updates(*unprocessed) == 0);
    }
    CHECK(fixture.track(done, "witness").status == Status::available);
}

TEST_CASE("Cancelled selection reanalysis cannot fall back to a catalog scan",
          "[catalog-analysis][retry-selected]")
{
    RetryLibrary fixture;
    fixture.add("first", kPrior, kAnalysisVersion, kManual);
    fixture.add("second", kPrior, kAnalysisVersion);
    fixture.watchUpdates();
    CatalogWorker worker(fixture.database);
    const auto idle =
        waitForRetry(worker, [](const auto &r) { return !r.analyzing && r.analyzed == 2; });
    const auto &first = fixture.track(idle, "first");
    const auto &second = fixture.track(idle, "second");
    std::promise<void> started, release;
    auto released = release.get_future();
    REQUIRE(worker.submit(
        [&](Catalog &)
        {
            started.set_value();
            released.wait_for(10s);
            return std::string{};
        }));
    const auto running = started.get_future().wait_for(5s);
    const auto ticket = worker.reanalyzeSelection({first, second});
    const auto duplicate = worker.reanalyzeSelection({first});
    worker.reanalyzeAll();
    worker.cancel();
    release.set_value();
    REQUIRE(running == std::future_status::ready);
    REQUIRE(ticket != 0);
    CHECK(duplicate == 0);
    const auto stopped = waitForRetry(
        worker, [ticket](const auto &r)
        { return r.reanalysis.id == ticket && r.reanalysis.state == ReanalysisState::cancelled; });
    CHECK(stopped.reanalysis.selection);
    CHECK(stopped.reanalysis.total == 2);
    CHECK(stopped.reanalysis.processed == 0);
    CHECK(stopped.reanalysis.current == 0);
    CHECK(stopped.retryCompleted == 0);
    CHECK(fixture.updates(first) == 0);
    CHECK(fixture.updates(second) == 0);
}

TEST_CASE("Protected sources are never submitted during a full, incomplete or individual retry",
          "[catalog-analysis][retry][drm]")
{
    RetryLibrary fixture;
    constexpr int kPreviousVersion = 8;
    fixture.add("locked", kPrior, kPreviousVersion);
    Track locked;
    {
        Catalog db(fixture.database);
        locked = *db.find(asUtf8(fixture.root / "locked.wav"));
        db.status(locked.id, locked.revision, Status::protectedContent);
        locked.status = Status::protectedContent;
    }
    fixture.watchUpdates();
    int eligible{};
    SECTION("Protected sources only") {}
    SECTION("A playable source remains eligible")
    {
        fixture.add("normal", kCurrent, kAnalysisVersion);
        eligible = 1;
    }

    CatalogWorker worker(fixture.database);
    const auto initial = waitForRetry(
        worker, [&](const auto &r)
        { return !r.analyzing && r.page.total == eligible + 1 && r.analyzed == eligible; });
    REQUIRE(fixture.track(initial, "locked").status == Status::protectedContent);
    fixture.checkStored(locked, kPrior, kPreviousVersion);
    CHECK_FALSE(worker.reanalyzeOne(locked));
    for (std::uint64_t pass = 1; pass <= 3; ++pass)
    {
        if (pass == 2)
            worker.retryIncomplete();
        else
            worker.reanalyzeAll();
        const auto result = waitForRetry(worker, [&](const auto &r)
                                         { return !r.analyzing && r.retryCompleted == pass; });
        CHECK(result.analysisTotal == eligible);
        CHECK(result.analyzed == eligible);
        CHECK(result.analysisErrors == 0);
        if (pass == 2)
            CHECK(result.reanalysis.id == 0);
        else
        {
            CHECK(result.reanalysis.total == eligible);
            CHECK(result.reanalysis.processed == eligible);
            CHECK(result.reanalysis.state == ReanalysisState::completed);
        }
        CHECK(fixture.track(result, "locked").status == Status::protectedContent);
        fixture.checkStored(locked, kPrior, kPreviousVersion);
        CHECK(fixture.updates(locked) == 0);
        CHECK(std::ranges::none_of(result.reanalysis.rows,
                                   [&](const auto &row) { return row.id == locked.id; }));
    }
}

#if defined(__APPLE__)
TEST_CASE("MP3 at 32 kHz recovers a rejected reference in place on launch or duplicate import",
          "[catalog-analysis][retry]")
{
    RetryLibrary fixture;
    const auto file = fixture.root / "legacy.mp3";
    const auto path = asUtf8(file);
    std::ofstream stream(file, std::ios::binary);
    std::string packet(576, '\0');
    packet.replace(0, 3, "\xff\xfb\x98", 3);
    for (int i = 0; i < 75; ++i)
        stream << packet;
    stream.close();
    REQUIRE(stream.good());
    Id id{}, list{};
    {
        Catalog db(fixture.database);
        auto rejected = inspect(path, false);
        rejected.title = "Old";
        rejected.status = Status::incompatible;
        REQUIRE(db.add({rejected}) == 1);
        id = db.find(path)->id;
        db.favorite(id, true);
        list = db.create("Saved");
        db.append(list, id);
        SECTION("Launch") {}
        SECTION("Repeat import") { CHECK(db.add({inspect(path, true)}) == 0); }
        SECTION("Changed file")
        {
            std::ofstream(file, std::ios::binary | std::ios::app) << packet;
            CatalogWorker worker(fixture.database);
            const auto r =
                waitForRetry(worker, [](const auto &v) { return !v.analyzing && v.analyzed == 1; });
            REQUIRE(r.page.rows.size() == 1);
            CHECK(r.page.rows.front().status == Status::changed);
            CHECK_FALSE(r.page.rows.front().analysis);
            return;
        }
    }
    for (int pass = 0; pass < 2; ++pass)
    {
        CatalogWorker worker(fixture.database);
        const auto r =
            waitForRetry(worker, [](const auto &v) { return !v.analyzing && v.analyzed == 1; });
        CHECK(r.analysisErrors == 0);
        CHECK(r.reused == pass);
        REQUIRE(r.page.rows.size() == 1);
        const auto &row = r.page.rows.front();
        CHECK(row.id == id);
        CHECK(row.revision == 1);
        CHECK(row.favorite);
        CHECK(row.status == Status::available);
        REQUIRE(row.analysis);
        CHECK(row.analysis->rate == 48000);
        CHECK(row.analysis->frames == 129600);
        CHECK(row.analysis->bpm100 == 0);
        CHECK(row.analysis->key == -1);
    }
    Catalog db(fixture.database);
    Query q;
    q.playlist = list;
    q.text = "legacy";
    REQUIRE(db.page(q).total == 1);
    CHECK(db.page(q).rows.front().id == id);
}
#endif

} // namespace
