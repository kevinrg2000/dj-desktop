#include "app/CatalogWorker.h"
#include "infrastructure/MediaInfo.h"
#include "infrastructure/TrackMemory.h"
#include "infrastructure/catalog/Catalog.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <fstream>
#include <future>

namespace
{
using namespace dj::library;
using namespace std::chrono_literals;

auto awaitResult(CatalogWorker &worker, const auto &condition) -> CatalogResult
{
    const auto deadline = std::chrono::steady_clock::now() + 10s;
    while (std::chrono::steady_clock::now() < deadline)
    {
        auto result = worker.take();
        if (result && condition(*result))
            return *result;
        std::this_thread::yield();
    }
    throw std::runtime_error("catalog response timeout");
}

struct Sandbox
{
    std::filesystem::path root =
        std::filesystem::current_path() /
        ("catalog-test-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Sandbox() { REQUIRE(std::filesystem::create_directory(root)); }
    ~Sandbox()
    {
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
    }
};

auto pathText(const std::filesystem::path &path) -> std::string
{
    const auto bytes = path.u8string();
    return {bytes.begin(), bytes.end()};
}

void writeSilence(const std::filesystem::path &path)
{
    // Four silent frames of mono 16-bit PCM at 48 kHz.
    constexpr char wav[] = "RIFF\x2c\0\0\0WAVEfmt \x10\0\0\0\x01\0\x01\0"
                           "\x80\xbb\0\0\0\x77\x01\0\x02\0\x10\0"
                           "data\x08\0\0\0\0\0\0\0\0\0\0\0";
    static_assert(sizeof(wav) - 1 == 52);
    std::ofstream file(path, std::ios::binary);
    file.write(wav, sizeof(wav) - 1);
    file.close();
    REQUIRE(file.good());
}

auto rowAt(const CatalogResult &result, const std::filesystem::path &path) -> const Track &
{
    const auto found = std::ranges::find(result.page.rows, pathText(path), &Track::path);
    REQUIRE(found != result.page.rows.end());
    return *found;
}

auto awaitAnalysis(CatalogWorker &worker, int expected) -> CatalogResult
{
    return awaitResult(worker,
                       [expected](const auto &r)
                       {
                           return r.ready && !r.importing && !r.analyzing &&
                                  r.analysisTotal == expected && r.analyzed == expected;
                       });
}

struct AnalysisFolder
{
    const Sandbox dir;
    const std::filesystem::path catalog = dir.root / "library.sqlite";
    const std::filesystem::path root = dir.root / "Selected";
    const std::filesystem::path nested = root / "Folder" / u8"Selecci\u00f3n";
    const std::filesystem::path first = root / "first.wav";
    const std::filesystem::path second = nested / u8"Silencio \u00d1.WAV";
    const std::filesystem::path damaged = nested / "damaged.wav";

    AnalysisFolder()
    {
        REQUIRE(std::filesystem::create_directories(nested));
        writeSilence(first);
        writeSilence(second);
        std::ofstream(damaged, std::ios::binary) << "not a WAV";
        std::ofstream(nested / "unsupported.txt") << "not a track";
    }
};

TEST_CASE("Invalid keys do not disable later catalog queries or writes", "[catalog][fifths]")
{
    const Sandbox dir;
    CatalogWorker worker(dir.root / "library.sqlite");
    worker.query(Query{.tone = 0, .countTones = true});
    REQUIRE(awaitResult(worker, [](const auto &r) { return r.ready; }).page.total == 0);
    worker.query(Query{.tone = 24, .countTones = true});
    const auto rejected = awaitResult(worker, [](const auto &r) { return !r.message.empty(); });
    CHECK(rejected.ready);
    CHECK(rejected.message.find("tonalidad") != std::string::npos);
    worker.query(Query{.tone = -1, .countTones = true});
    REQUIRE(awaitResult(worker, [](const auto &r) { return r.ready; }).message.empty());
    REQUIRE(worker.submit(
        [](Catalog &db)
        {
            db.create("Still available");
            return "saved";
        }));
    CHECK(awaitResult(worker, [](const auto &r) { return r.message == "saved"; }).ready);
}

TEST_CASE("Library queue is bounded, coalesces outdated searches and commits before shutdown")
{
    const Sandbox dir;
    const auto path = dir.root / "library.sqlite";
    std::promise<void> started, release;
    {
        CatalogWorker worker(path);
        REQUIRE(awaitResult(worker, [](const auto &r) { return r.ready; }).sources.total == 0);
        REQUIRE(worker.submit(
            [&](Catalog &)
            {
                started.set_value();
                release.get_future().wait_for(10s);
                return "done";
            }));
        const auto ready = started.get_future().wait_for(5s);
        int accepted{};
        for (int i = 0; i < 40; ++i)
            if (worker.submit(
                    [i](Catalog &db)
                    {
                        db.create("List " + std::to_string(i));
                        return "";
                    }))
                ++accepted;
        release.set_value();
        REQUIRE(ready == std::future_status::ready);
        REQUIRE(accepted == 32);
    }
    CatalogWorker worker(path);
    auto result = awaitResult(worker, [](const auto &r) { return r.ready; });
    REQUIRE(result.sources.lists.size() == 32);
    REQUIRE(worker.submit(
        [&dir](Catalog &db)
        {
            Track row;
            row.title = "final";
            const auto fullPath = (dir.root / "final.wav").u8string();
            row.path = {fullPath.begin(), fullPath.end()};
            row.identity = "one";
            row.status = Status::available;
            db.add({row});
            return "inserted";
        }));
    for (int i = 0; i < 100; ++i)
    {
        Query q;
        q.text = i == 99 ? "final" : "unused";
        worker.query(std::move(q));
    }
    result = awaitResult(worker, [](const auto &r) { return r.sources.total == 1; });
    REQUIRE(result.page.rows.size() == 1);
    REQUIRE(result.page.rows.front().title == "final");
}

TEST_CASE("Cancellation stops an uncommitted batch and missing files do not become tracks")
{
    const Sandbox dir;
    const auto path = dir.root / "data.db";
    const auto file = dir.root / "bad.wav";
    std::ofstream(file) << "short";
    const auto name = file.u8string();
    const std::string item(name.begin(), name.end());
    CatalogWorker worker(path);
    auto result = awaitResult(worker, [](const auto &r) { return r.ready; });
    std::promise<void> started, release;
    auto finished = release.get_future();
    REQUIRE(worker.submit(
        [&](Catalog &)
        {
            started.set_value();
            finished.wait_for(10s);
            return "";
        }));
    const auto startedInTime = started.get_future().wait_for(5s);
    const bool first = worker.add({item});
    const bool duplicate = worker.add({item});
    worker.cancel();
    release.set_value();
    REQUIRE(startedInTime == std::future_status::ready);
    REQUIRE(first);
    REQUIRE_FALSE(duplicate);
    result = awaitResult(worker, [](const auto &r) { return r.message.starts_with("Cancelado"); });
    REQUIRE(result.sources.total == 0);
    REQUIRE(worker.add({item, item + ".absent"}));
    result = awaitResult(worker, [](const auto &r) { return r.sources.total == 1; });
    REQUIRE(result.page.rows.at(0).status == Status::incompatible);
    REQUIRE(result.message.find("1 sin acceso") != std::string::npos);
    const auto offline = dir.root / "removed";
    std::filesystem::rename(file, offline);
    worker.refresh();
    result = awaitResult(worker,
                         [](const auto &r) { return r.page.rows.at(0).status == Status::missing; });
    REQUIRE(result.sources.issues == 1);
    std::filesystem::rename(offline, file);
    worker.refresh();
    result = awaitResult(worker,
                         [](const auto &r) { return r.page.rows.at(0).status != Status::missing; });
    REQUIRE(result.page.rows.at(0).status == Status::incompatible);
}

TEST_CASE("Cancellation after insertion rolls back both track and search index")
{
    const Sandbox dir;
    Catalog db(dir.root / "data.db");
    Track row;
    row.title = "Canceled";
    const auto file = (dir.root / "sample.wav").u8string();
    row.path = {file.begin(), file.end()};
    int probes{};
    REQUIRE(db.add({row}, [&] { return ++probes == 2; }) == -1);
    REQUIRE(db.sources().total == 0);
    Query q;
    q.text = "canceled";
    REQUIRE(db.page(q).total == 0);
    REQUIRE(db.add({row}) == 1);
    REQUIRE(db.page(q).total == 1);
}

TEST_CASE("An invalid database is never replaced on startup")
{
    const Sandbox dir;
    const auto path = dir.root / "invalid.db";
    const std::string content(4096, 'x');
    std::ofstream(path) << content;
    CatalogWorker worker(path);
    auto result = awaitResult(worker, [](const auto &) { return true; });
    REQUIRE_FALSE(result.ready);
    REQUIRE_FALSE(result.message.empty());
    std::string read;
    std::ifstream(path) >> read;
    REQUIRE(read == content);
}

TEST_CASE("Folder import analyzes nested tracks, persists them and reuses valid analysis",
          "[catalog-analysis]")
{
    const AnalysisFolder fixture;
    {
        CatalogWorker worker(fixture.catalog);
        REQUIRE(awaitResult(worker, [](const auto &r) { return r.ready; }).sources.total == 0);
        REQUIRE(worker.addFolder(pathText(fixture.root)));
        const auto result = awaitAnalysis(worker, 3);
        REQUIRE(result.page.total == 3);
        CHECK(result.analysisErrors == 1);
        CHECK(result.reused == 0);
        for (const auto &file : {fixture.first, fixture.second})
        {
            const auto &track = rowAt(result, file);
            REQUIRE(track.status == Status::available);
            REQUIRE(track.analysis);
            CHECK(track.analysis->frames == 4);
            CHECK(track.analysis->rate == 48000);
            CHECK(track.analysis->bpm100 == 0);
            CHECK_FALSE(track.analysis->pulseFrame);
            CHECK(track.analysis->key == -1);
            CHECK(track.analysis->gainDb == 0.);
            CHECK(track.analysis->peak == 0.);
            CHECK(track.analysis->rms == 0.);
        }
        const auto &broken = rowAt(result, fixture.damaged);
        CHECK(broken.status == Status::incompatible);
        CHECK_FALSE(broken.analysis);
    }
    {
        CatalogWorker worker(fixture.catalog);
        const auto restored = awaitResult(worker, [](const auto &r) { return r.ready; });
        REQUIRE(restored.sources.total == 3);
        REQUIRE(rowAt(restored, fixture.second).analysis);
        REQUIRE(worker.addFolder(pathText(fixture.root)));
        const auto duplicate = awaitAnalysis(worker, 3);
        CHECK(duplicate.sources.total == 3);
        CHECK(duplicate.page.total == 3);
        CHECK(duplicate.reused == 2);
        CHECK(duplicate.analysisErrors == 1);
        CHECK(rowAt(duplicate, fixture.second).analysis ==
              rowAt(restored, fixture.second).analysis);
    }
    const auto disappeared = fixture.second.parent_path() / "moved";
    std::filesystem::rename(fixture.second, disappeared);
    CatalogWorker worker(fixture.catalog);
    const auto unavailable =
        awaitResult(worker,
                    [&](const auto &r)
                    {
                        return r.ready && r.page.total == 3 &&
                               rowAt(r, fixture.second).status == Status::missing;
                    });
    CHECK(unavailable.sources.issues == 2);
    worker.resumeAnalysis();
    const auto resumed = awaitAnalysis(worker, 3);
    CHECK(resumed.reused == 1);
    CHECK(resumed.analysisErrors == 2);
    CHECK(rowAt(resumed, fixture.second).status == Status::missing);
    CHECK_FALSE(rowAt(resumed, fixture.second).analysis);
    CHECK(rowAt(resumed, fixture.first).analysis == rowAt(unavailable, fixture.first).analysis);
}

TEST_CASE("Cancelling a queued folder import leaves no catalog rows and can be retried",
          "[catalog-analysis]")
{
    const AnalysisFolder fixture;
    std::promise<void> started, release;
    auto finished = release.get_future();
    CatalogWorker worker(fixture.catalog);
    REQUIRE(awaitResult(worker, [](const auto &r) { return r.ready; }).sources.total == 0);
    REQUIRE(worker.submit(
        [&](Catalog &)
        {
            started.set_value();
            finished.wait_for(10s);
            return std::string{};
        }));
    const auto startedInTime = started.get_future().wait_for(5s);
    const auto accepted = worker.addFolder(pathText(fixture.root));
    worker.cancel();
    release.set_value();
    REQUIRE(startedInTime == std::future_status::ready);
    REQUIRE(accepted);
    const auto cancelled =
        awaitResult(worker, [](const auto &r)
                    { return !r.importing && !r.analyzing && r.message.starts_with("Cancelado"); });
    CHECK(cancelled.sources.total == 0);
    REQUIRE(worker.addFolder(pathText(fixture.root)));
    const auto complete = awaitAnalysis(worker, 3);
    CHECK(complete.sources.total == 3);
    CHECK(complete.analysisErrors == 1);
}
} // namespace

TEST_CASE("A newer analysis never aborts the remaining queue or gets overwritten",
          "[catalog-analysis]")
{
    const AnalysisFolder fixture;
    {
        CatalogWorker worker(fixture.catalog);
        REQUIRE(worker.addFolder(pathText(fixture.root)));
        REQUIRE(awaitAnalysis(worker, 3).analysisErrors == 1);
    }
    {
        auto db = sql::open(fixture.catalog);
        sql::execute(db.get(), "UPDATE track_analysis SET version=version+1 WHERE track=(SELECT "
                               "min(track) FROM track_analysis); DELETE FROM track_analysis WHERE "
                               "version=(SELECT min(version) FROM track_analysis)");
    }
    {
        CatalogWorker worker(fixture.catalog);
        const auto analyzed = awaitAnalysis(worker, 3);
        CHECK(analyzed.analysisErrors == 2);
        CHECK(analyzed.reused == 0);
        CHECK(std::ranges::count_if(analyzed.page.rows,
                                    [](const auto &row) { return row.analysis.has_value(); }) == 1);
    }
    auto db = sql::open(fixture.catalog);
    sql::Statement result(db.get(), "SELECT max(version) FROM track_analysis");
    REQUIRE(result.step());
    CHECK(result.integer(0) == kAnalysisVersion + 1);
}

TEST_CASE("Suggestion tickets belong to the selected source, deck and page", "[suggestion]")
{
    using dj::audio::Deck;
    const AnalysisFolder files;
    CatalogWorker worker(files.catalog);
    awaitResult(worker, [](const auto &r) { return r.ready; });
    REQUIRE(worker.addFolder(pathText(files.root)));
    const auto initial = awaitAnalysis(worker, 3);
    const auto first = rowAt(initial, files.first);
    const auto second = rowAt(initial, files.second);
    REQUIRE(worker.submit(
        [first, second](Catalog &db)
        {
            auto data = *first.analysis;
            data.bpm100 = 12000;
            data.key = 0;
            db.saveAnalysis(first, data);
            data.bpm100 = 12400;
            data.key = 21;
            db.saveAnalysis(second, data);
            return "seeded";
        }));
    awaitResult(worker, [](const auto &r) { return r.message == "seeded"; });
    SuggestionReference ref;
    ref.excluded[0] = first;
    ref.key = 0;
    ref.bpm = 120.;
    const auto ticket = worker.suggest(Deck::b, ref);
    REQUIRE(ticket != 0);
    const auto choice =
        awaitResult(worker, [&](const auto &r) { return r.suggestion.ticket == ticket; });
    CHECK(choice.suggestion.deck == Deck::b);
    CHECK(choice.suggestion.referenceBpm == 120.);
    REQUIRE(choice.suggestion.match);
    CHECK(choice.suggestion.match->track.id == second.id);
    CHECK(choice.suggestion.match->reason.harmony == HarmonicRelation::relative);
    REQUIRE(worker.submit(
        [second](Catalog &db)
        {
            auto data = *second.analysis;
            data.bpm100 = 14000;
            db.saveAnalysis(second, data);
            return "tempo changed";
        }));
    const auto edited =
        awaitResult(worker, [](const auto &r) { return r.message == "tempo changed"; });
    CHECK_FALSE(edited.suggestion.match);
    REQUIRE(worker.suggest(Deck::a, ref) != 0);
    worker.cancelSuggestion(0);
    const auto cleared = awaitResult(worker, [](const auto &r) { return r.ready; });
    CHECK(cleared.suggestion.ticket == 0);
    CHECK_FALSE(cleared.suggestion.match);
    REQUIRE(worker.suggest(Deck::b, ref) != 0);
    Query noRows;
    noRows.text = "nomatchforfilter";
    worker.query(noRows);
    const auto filtered = awaitResult(worker, [](const auto &r) { return r.page.total == 0; });
    CHECK(filtered.suggestion.ticket == 0);
    const auto none = worker.suggest(Deck::a, ref);
    REQUIRE(none != 0);
    const auto noMatch =
        awaitResult(worker, [&](const auto &r) { return r.suggestion.ticket == none; });
    CHECK_FALSE(noMatch.suggestion.match);
}

TEST_CASE("A single mixed selection commits all chosen folders and only explicit loose files",
          "[catalog-analysis][multi-folder]")
{
    const AnalysisFolder fixture;
    const auto other = fixture.dir.root / "Other";
    REQUIRE(std::filesystem::create_directory(other));
    const auto sameName = other / fixture.first.filename();
    const auto chosen = fixture.dir.root / "single.wav";
    const auto ignored = fixture.dir.root / "leave.wav";
    for (const auto &file : {sameName, chosen, ignored})
        writeSilence(file);
    {
        CatalogWorker worker(fixture.catalog);
        REQUIRE(awaitResult(worker, [](const auto &r) { return r.ready; }).sources.total == 0);
        ImportSelection picks{{pathText(fixture.root), pathText(fixture.nested), pathText(other)},
                              {pathText(chosen), pathText(fixture.first), pathText(chosen)}};
        auto prepared = inspect(pathText(chosen), true);
        prepared.analysis = Analysis{.frames = 4, .rate = 48000, .bpm100 = 12000};
        prepared.analysisVersion = kAnalysisVersion;
        picks.measured.emplace(prepared.path, prepared);
        prepared.path = pathText(sameName);
        picks.measured.emplace(prepared.path, prepared);
        const auto accepted = worker.addSelection(std::move(picks));
        REQUIRE(accepted);
        const auto result = awaitAnalysis(worker, 5);
        REQUIRE(result.sources.total == 5);
        CHECK(result.sources.folders.size() == 4);
        CHECK(result.reused == 1);
        CHECK(result.analysisErrors == 1);
        REQUIRE(rowAt(result, chosen).analysis);
        CHECK(rowAt(result, chosen).analysis->bpm100 == 12000);
        REQUIRE(rowAt(result, sameName).analysis);
        CHECK(rowAt(result, sameName).analysis->bpm100 == 0);
    }
    Catalog reopened(fixture.catalog);
    CHECK(reopened.sources().total == 5);
    CHECK_FALSE(reopened.find(pathText(ignored)));
    for (const auto &file : {fixture.first, fixture.second, chosen, sameName})
    {
        const auto track = reopened.find(pathText(file));
        REQUIRE(track);
        CHECK(track->analysis);
    }
}

TEST_CASE("Temporary preview of several roots is cancellable, bounded and never adds references",
          "[catalog-analysis][multi-folder]")
{
    const AnalysisFolder fixture;
    CatalogWorker worker(fixture.catalog);
    REQUIRE(awaitResult(worker, [](const auto &r) { return r.ready; }).sources.total == 0);
    REQUIRE(worker.addSelection({{}, {pathText(fixture.first)}}));
    REQUIRE(awaitAnalysis(worker, 1).sources.total == 1);
    const auto extra = fixture.dir.root / "More";
    REQUIRE(std::filesystem::create_directory(extra));
    for (int i = 0; i < 72; ++i)
        writeSilence(extra / (std::to_string(i) + ".wav"));
    const auto next = [&worker]
    {
        const auto deadline = std::chrono::steady_clock::now() + 10s;
        while (std::chrono::steady_clock::now() < deadline)
        {
            if (auto page = worker.takePreview())
                return *page;
            std::this_thread::yield();
        }
        throw std::runtime_error("preview timeout");
    };
    worker.preview({{pathText(extra)}, {}});
    CHECK_FALSE(next().done);
    worker.preview({{pathText(fixture.root), pathText(fixture.nested)}, {pathText(fixture.first)}});
    const auto only = next();
    REQUIRE(only.done);
    CHECK(only.tracks.size() == 3);
    const auto prior = std::ranges::find(only.tracks, pathText(fixture.first), &Track::path);
    REQUIRE(prior != only.tracks.end());
    CHECK(prior->analysis.has_value());
    worker.preview({{pathText(extra), pathText(fixture.root)}, {pathText(fixture.second)}});
    std::size_t count{};
    for (;;)
    {
        const auto page = next();
        CHECK(page.tracks.size() <= 64);
        count += page.tracks.size();
        if (page.done)
            break;
    }
    CHECK(count == 75);
    Query filter;
    filter.folderPreview = true;
    filter.previewPaths = {pathText(fixture.first), pathText(fixture.second)};
    worker.query(filter);
    const auto selected = awaitResult(worker, [](const auto &r) { return r.ready; });
    CHECK(selected.page.rows.size() == 1);
    CHECK(selected.sources.total == 1);
}

#if defined(__APPLE__)
TEST_CASE("The first library snapshot after remount keeps analysis, session and marks",
          "[catalog][remount]")
{
    Sandbox box;
    const auto path = box.root / "source.wav";
    const auto catalog = box.root / "catalog.sqlite3";
    const auto marks = box.root / "marks.sqlite3";
    writeSilence(path);
    const auto current = inspect(pathText(path), true);
    REQUIRE(current.status == Status::available);
    REQUIRE(current.identity.starts_with("mac1:"));
    auto legacy = current;
    legacy.identity = "16777230" + current.identity.substr(41);
    const Analysis measured{4, 48000, 12345, 0, 0, 7, -1., .8, .3};
    dj::io::TrackMarks cues;
    cues.cues[3] = 1. / 48000.;
    {
        Catalog db(catalog);
        REQUIRE(db.add({legacy}) == 1);
        legacy = db.find(legacy.path).value();
        db.saveAnalysis(legacy, measured);
        db.saveGrid(legacy, dj::grid::BeatGrid{12400, 1});
        db.favorite(legacy.id, true);
        db.append(db.create("Set"), legacy.id);
        db.save(Memory{Saved{legacy, 1, 48000, legacy.revision}, std::nullopt});
        db.status(legacy.id, legacy.revision, Status::changed);
        dj::io::TrackMemory memory(marks);
        memory.save(legacy, legacy.seconds, cues);
        SECTION("normal upgrade") {}
        SECTION("restart after the marks commit") { REQUIRE(memory.rekey(legacy, current)); }
    }
    for (int visit = 0; visit < 2; ++visit)
    {
        {
            CatalogWorker worker(catalog, true, marks);
            const auto ready = awaitResult(worker, [](const auto &r) { return r.ready; });
            const auto &row = rowAt(ready, path);
            CHECK(row.status == Status::available);
            CHECK(sameSource(current, row));
            CHECK(row.id == legacy.id);
            CHECK(row.revision == legacy.revision);
            CHECK(row.favorite);
            REQUIRE(row.grid);
            CHECK(row.grid->bpm100 == 12400);
            REQUIRE(row.analysis);
            CHECK(row.analysis.value() == measured);
            REQUIRE(ready.sources.saved[0]);
            CHECK(ready.sources.saved[0]->frame == 1);
            CHECK(sameSource(ready.sources.saved[0]->track, current));
            REQUIRE(ready.sources.lists.size() == 1);
            CHECK(ready.sources.lists.front().count == 1);
        }
        dj::io::TrackMemory memory(marks);
        CHECK(memory.read(current, current.seconds) == cues);
        CHECK(memory.read(legacy, legacy.seconds) == dj::io::TrackMarks{});
    }
    REQUIRE(std::filesystem::remove(path));
    writeSilence(path);
    CatalogWorker worker(catalog, true, marks);
    const auto changed = awaitResult(
        worker, [&](const auto &r)
        { return r.ready && !r.page.rows.empty() && rowAt(r, path).status == Status::changed; });
    CHECK(rowAt(changed, path).identity == current.identity);
}

TEST_CASE("An unreadable marks store preserves legacy keys and unrelated library rows",
          "[catalog][remount]")
{
    Sandbox box;
    const auto path = box.root / "legacy.wav";
    const auto other = box.root / "stable.wav";
    const auto catalog = box.root / "catalog.sqlite3";
    const auto marks = box.root / "marks.sqlite3";
    writeSilence(path);
    writeSilence(other);
    auto legacy = inspect(pathText(path), true);
    REQUIRE(legacy.identity.starts_with("mac1:"));
    legacy.identity = "16777230" + legacy.identity.substr(41);
    {
        Catalog db(catalog);
        REQUIRE(db.add({legacy, inspect(pathText(other), true)}) == 2);
        std::ofstream(marks) << "invalid marks database";
    }
    CatalogWorker worker(catalog, true, marks);
    const auto ready = awaitResult(worker, [](const auto &r) { return r.ready; });
    CHECK(rowAt(ready, other).status == Status::available);
    CHECK(rowAt(ready, path).identity == legacy.identity);
    CHECK(rowAt(ready, path).status == Status::changed);
    CHECK(ready.message.find("marcas") != std::string::npos);
}
#endif
