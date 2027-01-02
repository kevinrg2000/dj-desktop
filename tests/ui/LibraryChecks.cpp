#include "SilentCabin.h"
#include "app/Library.h"
#include "app/LiveControls.h"
#include "features/library/FolderAnalysis.h"
#include "infrastructure/MediaInfo.h"
#include "infrastructure/catalog/Catalog.h"
#include "ui/Cabin.h"

#include <cmath>
#include <limits>

namespace
{
using namespace dj;
using namespace dj::fixture;
using audio::Deck;
using audio::State;

constexpr int kBrowseTrackCount = 986;
constexpr int kLongPlaylistCount = 101;

struct Studio
{
    std::unique_ptr<audio::test::TestBackend> backend =
        std::make_unique<audio::test::TestBackend>();
    const audio::test::Hardware &hw = backend->hw;
    app::Session session{std::move(backend)};
    library::Library model;

    explicit Studio(const std::filesystem::path &db) : model(session, db) {}

    auto wait(const auto &predicate, const char *action) -> app::ViewState
    {
        return waitFor(
            &hw, session,
            [this, &predicate](const auto &view)
            {
                model.update(view);
                return predicate(view);
            },
            action);
    }

    void ready()
    {
        wait([this](const auto &) { return model.ready; }, "catalog available");
    }
};

struct Workspace
{
    juce::File root =
        juce::File::getCurrentWorkingDirectory().getNonexistentChildFile("catalog-ui", "");
    Workspace() { check(root.createDirectory().wasOk(), "isolated data folder"); }
    ~Workspace() { root.deleteRecursively(); }
};

void prepare(const std::filesystem::path &db, const juce::File &a, const juce::File &b)
{
    Studio studio(db);
    auto &model = studio.model;
    auto &session = studio.session;
    studio.ready();
    check(session.load(Deck::a, a) && session.load(Deck::b, b), "select local files");
    studio.wait([](const auto &v) { return v.tracks[0].source && v.tracks[1].source; },
                "confirmed files");
    check(!model.canSave[0] && !model.canSave[1] && model.sources.total == 0,
          "temporary stays private");
    model.add({a, b, a});
    studio.wait([&](const auto &) { return model.canSave[0] && model.canSave[1]; },
                "match catalog with generations");
    check(model.sources.total == 2, "deduplicate import");
    studio.wait([&](const auto &) { return !model.analyzing && model.analyzed == 2; },
                "initial analysis finished");
    model.retryIncomplete();
    studio.wait([&](const auto &) { return model.notice == "2 sin BPM o tono"; },
                "silent tracks have no tempo or key after retry");
    check(!model.analyzing && model.analysisErrors == 0 && model.reused == 0,
          "reanalysis distinguishes absent estimates from errors");
    {
        library::Catalog catalog(db);
        auto hidden = catalog.find(b.getFullPathName().toStdString());
        check(hidden && hidden->analysis, "second track has a saved analysis");
        auto distinct = *hidden->analysis;
        distinct.bpm100 = 11000;
        distinct.key = 4;
        distinct.gainDb = -2.;
        catalog.saveAnalysis(*hidden, distinct);
    }
    library::Query narrowed;
    narrowed.text = "Amanecer";
    model.search(narrowed);
    studio.wait([&](const auto &) { return !model.searching && model.page.rows.size() == 1; },
                "only one track shown");
    const auto existingDeck = session.loadGeneration(Deck::a);
    model.reanalyzeAll();
    studio.wait(
        [&](const auto &)
        {
            library::Catalog catalog(db);
            const auto other = catalog.find(b.getFullPathName().toStdString());
            return other && other->analysis && other->analysis->gainDb == 0. &&
                   model.notice == "2 sin BPM o tono";
        },
        "full reanalysis updates tracks outside the search");
    check(model.analyzed == 2 && model.reused == 0 &&
              session.loadGeneration(Deck::a) == existingDeck,
          "full reanalysis covers library and keeps loaded deck");
    model.search({});
    studio.wait([&](const auto &) { return !model.searching && model.page.rows.size() == 2; },
                "show full library again");
    const auto id = model.page.rows.front().id;
    model.favorite(id, true);
    model.create("Apertura");
    studio.wait([&](const auto &) { return model.sources.lists.size() == 1; }, "create playlist");
    const auto list = model.sources.lists.front().id;
    for (const auto track : {id, model.page.rows.back().id, id})
        model.append(list, track);
    studio.wait([&](const auto &) { return model.sources.lists.front().count == 3; },
                "allow repetitions");
    library::Query query;
    query.playlist = list;
    model.search(query);
    studio.wait([&](const auto &) { return !model.searching && model.page.rows.size() == 3; },
                "playlist results");
    const auto last = model.page.rows.back().item;
    model.move(last, -1);
    studio.wait([&](const auto &) { return model.page.rows[1].item == last; },
                "move only second occurrence");
    model.drop(last);
    model.rename(list, juce::String::fromUTF8("Preparación"));
    studio.wait([&](const auto &) { return model.sources.lists.front().name == "Preparación"; },
                "rename");
    check(model.page.rows.size() == 2 && model.sources.favorites == 1,
          "playlist items and favorite");
    session.play(Deck::a);
    session.play(Deck::b);
    session.setCrossfader(0.2F);
    studio.wait(
        [](const auto &v)
        {
            return v.engine.decks[0].positionSeconds > 0.03 &&
                   v.engine.decks[1].positionSeconds > 0.03;
        },
        "mix simulated silence");
    session.pause(Deck::a);
    session.pause(Deck::b);
    studio.wait([](const auto &v) { return v.engine.decks[1].state == State::paused; }, "pause");
    session.seek(Deck::a, 12.25);
    session.seek(Deck::b, 23.5);
    studio.wait(
        [&](const auto &v)
        {
            return v.engine.decks[0].positionSeconds == 12.25 &&
                   v.engine.decks[1].positionSeconds == 23.5 && model.canSave[0] &&
                   model.canSave[1];
        },
        "position");
    model.beginSessionReview();
    model.save(true, true);
    studio.wait([&](const auto &) { return model.sources.saved[0] && model.sources.saved[1]; },
                "save both decks");
    check(!model.canRestore[0] && !model.canRestore[1], "occupied decks may not be replaced");
}

void restore(const std::filesystem::path &db)
{
    Studio studio(db);
    studio.ready();
    auto &model = studio.model;
    check(model.sources.total == 2 && model.sources.lists.at(0).count == 2 &&
              model.sources.favorites == 1,
          "catalog, playlist and favorites survive restart");
    const auto initial = studio.wait(
        [&](const auto &) { return model.canRestore[0] && model.canRestore[1]; }, "review session");
    check(initial.tracks[0].generation == 0 && initial.tracks[1].generation == 0,
          "no startup load");
    model.beginSessionReview();
    model.restore(true, true);
    const auto result =
        studio.wait([](const auto &v) { return v.tracks[0].source && v.tracks[1].source; },
                    "restore chosen decks");
    for (std::size_t i = 0; i < 2; ++i)
    {
        const auto &deck = result.engine.decks[i];
        const auto &saved = *model.sources.saved[i];
        check(deck.state == State::paused && !deck.playRequested &&
                  std::abs(deck.positionSeconds * saved.rate - static_cast<double>(saved.frame)) <=
                      1.0,
              "restore exact frame paused at source rate");
    }
    for (int i = 0; i < 16; ++i)
        renderSilentBlock(studio.hw);
    const auto end = studio.session.poll();
    check(end.engine.decks[0].positionSeconds == 12.25 &&
              end.engine.decks[1].positionSeconds == 23.5 &&
              end.engine.crossfader == initial.engine.crossfader && end.route == initial.route,
          "stable pause, no route or mix changes");
}

void cancelRestore(const std::filesystem::path &db)
{
    Studio studio(db);
    studio.ready();
    auto &model = studio.model;
    auto &session = studio.session;
    model.beginSessionReview();
    model.restore(false, true);
    studio.wait([](const auto &v)
                { return v.tracks[1].source && v.engine.decks[1].state == State::paused; },
                "restore only B");
    check(session.loadGeneration(Deck::a) == 0, "unselected deck remains empty");
    model.beginSessionReview();
    model.restore(true, false);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!session.snapshot().decks[0].commandPending)
    {
        if (std::chrono::steady_clock::now() > deadline)
            throw std::runtime_error("restore queued before next block");
        const auto view = session.poll();
        model.update(view);
        std::this_thread::yield();
    }
    for (int i = 0; i < 40; ++i)
        session.seek(Deck::b, 3.0);
    session.cancel(Deck::a);
    const auto stable = studio.wait(
        [&](const auto &v)
        {
            return v.tracks[0].generation == 0 && session.canRestore(Deck::a) &&
                   !v.engine.decks[1].commandPending;
        },
        "cancel pressed after restore queued on a full ring");
    check(stable.engine.decks[0].state == State::empty &&
              stable.engine.decks[1].state == State::paused &&
              stable.engine.decks[1].positionSeconds == 3.0,
          "late restore cannot occupy A or affect B");
}

void longPlaylist(const std::filesystem::path &db)
{
    library::Catalog catalog(db);
    const auto rows = catalog.page({}).rows;
    const auto list = catalog.create("Set largo");
    for (int i = 0; i < kLongPlaylistCount; ++i)
        catalog.append(list, rows.at(i == 99 ? 1U : 0U).id);
}

template <class T> auto find(juce::Component &parent, const juce::String &id = {}) -> T *
{
    for (auto *child : parent.getChildren())
    {
        if (auto *control = dynamic_cast<T *>(child);
            control && (id.isEmpty() || child->getComponentID() == id))
            return control;
        if (auto *control = find<T>(*child, id))
            return control;
    }
    return nullptr;
}

enum class RestoreStage
{
    review,
    decoding,
    queued,
    rendered
};

void manualDeckSettings(const std::filesystem::path &db, RestoreStage stage)
{
    Studio studio(db);
    studio.ready();
    auto &session = studio.session;
    auto &model = studio.model;
    app::LiveControls live(session);
    model.beginSessionReview();
    if (stage != RestoreStage::review)
        model.restore(true, true);
    if (stage == RestoreStage::queued || stage == RestoreStage::rendered)
    {
        waitFor(
            nullptr, session,
            [&](const auto &v)
            {
                live.update(v);
                return v.engine.decks[0].commandPending;
            },
            "restoration queued before manual settings");
        if (stage == RestoreStage::rendered)
            renderSilentBlock(studio.hw);
    }

    const auto activity = session.activity(Deck::a);
    live.dispatch("a.sampler", 0);
    live.dispatch("a.hot", 1);
    live.dispatch("a.pitch", .5F);
    live.dispatch("a.mid", .8F);
    live.dispatch("a.level", .6F);
    live.dispatch("cross", .7F);
    check(session.activity(Deck::a) == activity, "non-intervening controls preserve review");

    live.dispatch("a.pitch", .75F);
    live.dispatch("a.sampler", 1);
    if (stage == RestoreStage::review)
        model.restore(true, true);
    const auto final = studio.wait(
        [&](const auto &v)
        {
            live.update(v);
            return session.canRestore(Deck::a) && v.tracks[1].source;
        },
        "manual pitch and pad mode prevail and B restores");
    check(final.engine.decks[0].state == State::empty && !final.engine.decks[0].playRequested &&
              live.decks[0].pitch == .75F && live.decks[0].mode == app::PadMode::sampler &&
              live.decks[1].pitch == .5F && live.decks[1].mode == app::PadMode::hot &&
              final.engine.decks[1].state == State::paused,
          "manual settings survive cancellation without playing or affecting B");
}

void manualBrowserLoad(const std::filesystem::path &db, const juce::File &replacement,
                       bool cancelWhileFull = false)
{
    Studio studio(db);
    studio.ready();
    ui::TrackBrowser browser(studio.session, db);
    browser.setSize(1280, 300);
    browser.pressBrowse();
    auto *results = find<juce::TableListBox>(browser, "library-results");
    auto *loadA = find<juce::Button>(browser, "library-load-a");
    check(results && loadA, "find native manual load controls");
    studio.wait(
        [&](const auto &v)
        {
            browser.show(v);
            return results->getTableListBoxModel()->getNumRows() == 2;
        },
        "two catalog tracks");
    browser.browse(1);
    studio.model.beginSessionReview();
    studio.model.restore(false, true);
    studio.wait([](const auto &v) { return v.tracks[1].source != nullptr; }, "restore B first");
    studio.model.beginSessionReview();
    studio.model.restore(true, false);
    const auto queued = waitFor(
        nullptr, studio.session,
        [&](const auto &v)
        {
            browser.show(v);
            return v.engine.decks[0].commandPending;
        },
        "refresh browser while restoration is queued");
    check(loadA->isEnabled(), "manual Load remains available during restoration");
    if (cancelWhileFull)
        for (int i = 0; i < 40; ++i)
            studio.session.seek(Deck::b, 3.0);
    loadA->onClick();
    const auto manual = studio.session.loadGeneration(Deck::a);
    check(manual != 0 && manual != queued.tracks[0].generation, "manual load supersedes restore");
    browser.load(Deck::a);
    check(studio.session.loadGeneration(Deck::a) == manual, "reject repeated load during decoding");
    if (cancelWhileFull)
    {
        studio.session.cancel(Deck::a);
        const auto final =
            studio.wait([&](const auto &) { return studio.session.canRestore(Deck::a); },
                        "discard restored generation even after cancellation of the manual load");
        check(final.tracks[0].generation == 0 && final.engine.decks[0].state == State::empty &&
                  final.engine.decks[1].state == State::paused &&
                  final.engine.decks[1].positionSeconds == 3.0,
              "cancelled load leaves no hidden track and preserves other deck");
        return;
    }
    const auto final = studio.wait(
        [&](const auto &v) { return v.tracks[0].file == replacement && v.tracks[1].source; },
        "confirm manual track on A and restore on B");
    check(final.engine.decks[0].state == State::ready &&
              final.engine.decks[1].state == State::paused,
          "manual load and independent restore never start playback");
}

void checkContinuousLayout(ui::Cabin &cabin, juce::TableListBox &results, juce::Button &expand,
                           const juce::File &screens)
{
    for (const auto [width, height, rows] :
         {std::array{960, 660, 4}, std::array{1280, 800, 5}, std::array{1920, 1080, 8}})
    {
        cabin.setSize(width, height);
        check(results.getNumRowsOnScreen() == rows,
              "docked table shows the approved number of full rows");
        if (width == 960)
            continue;
        for (const auto view : {"dock", "expanded"})
        {
            auto &scrollbar = results.getVerticalScrollBar();
            check(scrollbar.isVisible(), "continuous table has a visible scroll bar");
            scrollbar.scrollToTop(juce::sendNotificationSync);
            check(results.getVerticalPosition() == 0., "scroll to the start of the playlist");
            scrollbar.scrollToBottom(juce::sendNotificationSync);
            const auto *viewport = results.getViewport();
            const auto end = viewport->getHeight() + viewport->getViewPositionY();
            check(results.getVerticalPosition() > 0. &&
                      end >= kLongPlaylistCount * results.getRowHeight() &&
                      viewport->getViewPositionY() <= 99 * results.getRowHeight(),
                  "playlist rows 100 and 101 both visible after scrolling");
            check(results.getSelectedRow() == 0, "scrolling preserves the selected appearance");
            capture(cabin, screens,
                    "playlist-100-101-" + juce::String(view) + "-" + juce::String(width));
            expand.onClick();
        }
    }
}

void nativeBrowser(const std::filesystem::path &db)
{
    auto backend = std::make_unique<audio::test::TestBackend>();
    const auto &hw = backend->hw;
    app::Session session(std::move(backend));
    ui::Cabin cabin(session, false, db);
    cabin.setSize(1280, 800);
    auto *browser = find<ui::TrackBrowser>(cabin);
    auto *results = find<juce::TableListBox>(cabin, "library-results");
    auto *search = find<juce::TextEditor>(cabin, "library-search");
    auto *expand = find<juce::Button>(cabin, "library-toggle");
    check(browser && results && search && expand, "native catalog controls");
    const auto waitRows = [&](int count, int selected = -1)
    {
        waitFor(
            &hw, session,
            [&](const auto &v)
            {
                browser->show(v);
                return results->getTableListBoxModel()->getNumRows() == count &&
                       (selected < 0 || results->getSelectedRow() == selected);
            },
            "native search results");
    };
    waitRows(2);
    browser->pressBrowse();
    browser->focusSearch();
    check(!browser->expanded() && results->getParentComponent()->isVisible(),
          "Browse and Search keep the catalog docked");
    const auto screens = juce::File::getCurrentWorkingDirectory().getChildFile("library-screens");
    check(screens.createDirectory().wasOk(), "screenshot directory");
    for (const auto width : {960, 1280, 1920})
    {
        cabin.setSize(width, width == 960 ? 660 : width == 1280 ? 800 : 1080);
        capture(cabin, screens, "library-" + juce::String(width));
    }
    auto *sources = find<juce::ListBox>(cabin, "library-sources");
    check(sources && sources->getListBoxModel(), "source navigation");
    int listRow = -1;
    for (int i = 0; i < sources->getListBoxModel()->getNumRows(); ++i)
        if (sources->getListBoxModel()->getNameForRow(i).startsWith("Set largo"))
            listRow = i;
    check(listRow > 0, "find saved set by name");
    sources->selectRow(listRow);
    waitRows(kLongPlaylistCount);
    check(!find<juce::Button>(cabin, "library-previous-page") &&
              !find<juce::Button>(cabin, "library-next-page"),
          "persistent library has no page controls");
    checkContinuousLayout(cabin, *results, *expand, screens);
    browser->browse(99);
    check(results->getSelectedRow() == 99, "Browse jumps to playlist row 100");
    check(results->keyPressed(juce::KeyPress{juce::KeyPress::downKey}) &&
              results->getSelectedRow() == 100,
          "Down crosses to playlist row 101");
    check(results->keyPressed(juce::KeyPress{juce::KeyPress::upKey}) &&
              results->getSelectedRow() == 99,
          "Up crosses back to playlist row 100");
    browser->browse(1);
    check(results->getSelectedRow() == 100, "Browse crosses to playlist row 101");
    expand->onClick();
    check(browser->expanded() && results->getSelectedRow() == 100,
          "explicit expansion preserves the selected appearance");
    browser->browse(-1);
    browser->browse(-1);
    check(results->getSelectedRow() == 98 && session.loadGeneration(Deck::a) == 0 &&
              session.loadGeneration(Deck::b) == 0,
          "reverse Browse and scrolling never load a deck");
    browser->browse(1);
    auto *down = find<juce::Button>(cabin, "library-item-down");
    auto *up = find<juce::Button>(cabin, "library-item-up");
    check(down && down->isEnabled() && up, "playlist reorder controls available");
    const auto titleAt = [&](int row)
    { return results->getTableListBoxModel()->getCellTooltip(row, ui::BrowserTable::title); };
    const auto movedTitle = titleAt(99);
    const auto neighborTitle = titleAt(100);
    check(movedTitle != neighborTitle, "identify the two appearances around the former boundary");
    down->onClick();
    browser->load(Deck::a);
    check(session.loadGeneration(Deck::a) == 0, "reject old selection during playlist edit");
    waitRows(kLongPlaylistCount, 100);
    check(up->isEnabled() && titleAt(100) == movedTitle && titleAt(99) == neighborTitle,
          "moved appearance stays selected past row 100");
    up->onClick();
    waitRows(kLongPlaylistCount, 99);
    check(titleAt(99) == movedTitle && titleAt(100) == neighborTitle,
          "same appearance stays selected when moved back to row 100");
    expand->onClick();
    check(!browser->expanded() && results->getSelectedRow() == 99,
          "return to the dock preserves selection");
    sources->selectRow(0);
    waitRows(2);
    search->setText("Amanecer", false);
    search->onTextChange();
    waitRows(1);
    browser->load(Deck::b);
    waitFor(
        &hw, session,
        [&](const auto &v)
        {
            browser->show(v);
            return v.tracks[1].source && v.engine.decks[1].state == State::ready;
        },
        "load selection from persistent search using Browse and Load");
    check(session.loadGeneration(Deck::a) == 0, "selection does not load A");
    const auto original = session.poll().tracks[1].file;
    const auto moved = original.getSiblingFile("moved.wav");
    check(original.moveFileTo(moved), "temporarily relocate fixture");
    {
        const SilentFile substitute(original.getParentDirectory(), "Amanecer", 48000, 16);
        check(substitute.file == original, "same path, different identity");
        browser->load(Deck::a);
        const auto rejected = waitFor(
            &hw, session,
            [&](const auto &v)
            {
                browser->show(v);
                return v.tracks[0].error.isNotEmpty();
            },
            "catalog must reject substituted file");
        check(rejected.engine.decks[0].state == State::empty, "no substituted audio");
    }
    check(moved.moveFileTo(original), "restore original fixture");
}

auto browseTitle(int row) -> juce::String
{
    return "Browse " + juce::String{row}.paddedLeft('0', 3);
}

void prepareBrowseRows(const std::filesystem::path &db, const juce::File &first,
                       const juce::File &second)
{
    library::Catalog catalog(db);
    std::vector<library::Track> tracks;
    tracks.reserve(kBrowseTrackCount);
    for (int i = 0; i < kBrowseTrackCount; ++i)
    {
        library::Track track{};
        const auto title = browseTitle(i);
        const auto path = (db.parent_path() / (title.toStdString() + ".wav")).u8string();
        track.path.assign(path.begin(), path.end());
        track.identity = title.toStdString();
        track.status = library::Status::available;
        if (i == 23 || i == 204)
        {
            const auto &file = i == 23 ? first : second;
            track = library::inspect(file.getFullPathName().toStdString(), true);
            check(track.status == library::Status::available, "inspect synthetic Browse WAV");
        }
        track.title = title.toStdString();
        tracks.push_back(std::move(track));
    }
    check(catalog.add(tracks) == kBrowseTrackCount, "seed 986 synthetic references");
    const auto selected = catalog.find(tracks[23].path);
    check(selected.has_value(), "find synthetic favorite by path");
    catalog.favorite(selected->id, true);
}

void browseBursts(const std::filesystem::path &db)
{
    const Workspace fixtures;
    const auto &folder = fixtures.root;
    const SilentFile first(folder, browseTitle(23), 44100, 16);
    const SilentFile second(folder, browseTitle(204), 48000, 16);
    prepareBrowseRows(db, first.file, second.file);
    auto backend = std::make_unique<audio::test::TestBackend>();
    const auto &hw = backend->hw;
    app::Session session(std::move(backend));
    ui::TrackBrowser browser(session, db);
    browser.setSize(1280, 450);
    browser.pressBrowse();
    auto *results = find<juce::TableListBox>(browser, "library-results");
    auto *search = find<juce::TextEditor>(browser, "library-search");
    auto *sources = find<juce::ListBox>(browser, "library-sources");
    check(results && search && sources, "find controls for Browse bursts");
    const auto waitTitle = [&](const juce::String &title, int rowIndex, int rowCount)
    {
        auto *tableModel = results->getTableListBoxModel();
        waitFor(
            &hw, session,
            [&](const auto &view)
            {
                browser.show(view);
                const auto row = results->getSelectedRow();
                return results->getParentComponent()->isVisible() && row == rowIndex &&
                       tableModel->getNumRows() == rowCount &&
                       fixture::trackTitle(
                           tableModel->getCellTooltip(row, ui::BrowserTable::title)) == title;
            },
            ("browse selects " + title).toRawUTF8());
    };
    const auto waitSelected = [&](int row) { waitTitle(browseTitle(row), row, kBrowseTrackCount); };
    const auto rejectPendingLoad = [&]
    {
        browser.load(Deck::a);
        check(session.loadGeneration(Deck::a) == 0, "load blocked until the latest query result");
    };
    waitSelected(0);
    browser.browse(99);
    for (int i = 0; i < 3; ++i)
        browser.browse(1);
    waitSelected(102);

    for (const int step : {-3, -1, 3})
        browser.browse(step);
    waitSelected(101);

    for (const int step : {128, 76, -2})
        browser.browse(step);
    waitSelected(303);
    browser.browse(std::numeric_limits<int>::max());
    waitSelected(kBrowseTrackCount - 1);
    browser.browse(std::numeric_limits<int>::min());
    waitSelected(0);
    check(results->keyPressed(juce::KeyPress{juce::KeyPress::endKey}), "End selects the last row");
    waitSelected(kBrowseTrackCount - 1);
    check(results->keyPressed(juce::KeyPress{juce::KeyPress::homeKey}),
          "Home selects the first row");
    waitSelected(0);
    check(session.loadGeneration(Deck::a) == 0 && session.loadGeneration(Deck::b) == 0,
          "navigation through all 986 rows leaves decks empty");

    browser.browse(204);
    waitSelected(204);
    search->setText(browseTitle(7), false);
    search->onTextChange();
    browser.browse(90);
    rejectPendingLoad();
    waitTitle(browseTitle(7), 0, 1);

    search->setText({}, false);
    search->onTextChange();
    waitSelected(7);
    browser.browse(197);
    waitSelected(204);
    sources->selectRow(1);
    browser.browse(-80);
    rejectPendingLoad();
    waitTitle(browseTitle(23), 0, 1);

    const auto startDraft = [&](const juce::String &text, Deck deck)
    {
        const auto selected = results->getSelectedRow();
        const auto generation = session.loadGeneration(deck);
        // The editor already displays the draft, but JUCE still owes onTextChange.
        search->setText(text, true);
        browser.load(deck);
        check(session.loadGeneration(deck) == generation, "load rejects an unapplied search");
        browser.browse(-1);
        check(results->getSelectedRow() == selected, "browse ignores the unapplied search text");
        search->onTextChange();
    };
    const auto verifyLoad = [&](Deck deck, const juce::File &file)
    {
        browser.load(deck);
        waitFor(
            &hw, session,
            [&](const auto &view)
            {
                browser.show(view);
                const auto i = static_cast<std::size_t>(deck);
                return view.tracks[i].file == file && view.engine.decks[i].state == State::ready;
            },
            "confirmed search selection loads silence");
    };
    sources->selectRow(0);
    waitSelected(0);
    browser.browse(204);
    waitSelected(204);
    startDraft(browseTitle(23), Deck::a);
    waitTitle(browseTitle(23), 0, 1);
    verifyLoad(Deck::a, first.file);

    browser.openFolder(folder);
    waitTitle(first.file.getFileName(), 0, 2);
    browser.browse(1);
    waitTitle(second.file.getFileName(), 1, 2);
    startDraft(browseTitle(23), Deck::b);
    waitTitle(browseTitle(23), 0, 1);
    check(sources->getSelectedRow() == 0, "folder search uses all catalog titles");
    verifyLoad(Deck::b, first.file);
    startDraft({}, Deck::b);
    waitTitle(second.file.getFileName(), 1, 2);
    browser.browse(-1);
    waitTitle(first.file.getFileName(), 0, 2);
    browser.browse(1);
    waitTitle(second.file.getFileName(), 1, 2);
    verifyLoad(Deck::b, second.file);
}

void checkMissingReview()
{
    using library::CatalogAction;
    const Workspace workspace;
    const auto folder = workspace.root.getFullPathName().toStdString();
    const auto db =
        std::filesystem::path(std::u8string(folder.begin(), folder.end())) / "review.db";
    const SilentFile restored(workspace.root, "Returned", 44100, 16);
    const SilentFile gone(workspace.root, "Removed", 44100, 16);
    const auto parked = workspace.root.getChildFile("hold");
    {
        library::Catalog catalog(db);
        check(catalog.add({library::inspect(restored.file.getFullPathName().toStdString(), true),
                           library::inspect(gone.file.getFullPathName().toStdString(), true)}) == 2,
              "create references for missing review");
    }
    Studio studio(db);
    auto &model = studio.model;
    auto &session = studio.session;
    check(session.load(Deck::a, restored.file) && session.load(Deck::b, gone.file),
          "prepare both silent decks before removing files");
    studio.wait(
        [&](const auto &)
        { return model.canSave[0] && model.canSave[1] && model.analyzed == 2 && !model.analyzing; },
        "both decks reference analyzed files");
    check(restored.file.moveFileTo(parked) && gone.file.deleteFile(), "disconnect test WAVs");
    model.refresh();
    studio.wait([&](const auto &) { return model.sources.missing == 2 && !model.analyzing; },
                "scan absent references");
    const auto awaitReceipt = [&](CatalogAction action, std::uint64_t ticket)
    {
        check(ticket != 0, "submit missing review action");
        studio.wait([&](const auto &) { return model.receipt(action).ticket == ticket; },
                    "receive missing review action");
        const auto result = model.receipt(action);
        check(result.saved, "missing action succeeded");
        return result.value;
    };
    session.play(Deck::a);
    session.play(Deck::b);
    const auto start = studio.wait(
        [](const auto &v)
        {
            return v.engine.decks[0].positionSeconds > .03 &&
                   v.engine.decks[1].positionSeconds > .03;
        },
        "both silent decks playing");
    const auto cancelled = model.reviewMissing();
    check(awaitReceipt(CatalogAction::missingReview, cancelled) == 2 && model.sources.total == 2,
          "a review alone cannot erase references");
    const auto review = model.reviewMissing();
    check(awaitReceipt(CatalogAction::missingReview, review) == 2, "confirm two, not a query");
    check(!model.removeMissing(cancelled), "superseded review cannot delete");
    check(parked.moveFileTo(restored.file), "restore original before confirmation");
    const auto removal = model.removeMissing(review);
    check(!model.removeMissing(review), "confirmation is single use");
    check(awaitReceipt(CatalogAction::missingRemoval, removal) == 1 && model.sources.total == 1,
          "restored reference survived confirmation");
    check(awaitReceipt(CatalogAction::missingReview, model.reviewMissing()) == 0,
          "review excludes returned files even before the next scan");
    const auto after = session.poll();
    for (std::size_t index = 0; index < 2; ++index)
    {
        const auto &deck = after.engine.decks[index];
        check(deck.loadGeneration == start.engine.decks[index].loadGeneration &&
                  deck.positionSeconds > start.engine.decks[index].positionSeconds &&
                  deck.state == State::playing,
              "both active decks advance across removal");
    }
    check(restored.file.existsAsFile(), "review never deletes source files");
    std::cout << "PASS: two active silent decks, cancelled and stale reviews, returned file, "
                 "single-use removal"
              << std::endl;
}

enum class MissingDialogChoice
{
    escape,
    cancel,
    remove,
};

void answerMissingDialog(juce::DialogWindow &window, MissingDialogChoice choice,
                         const juce::File &screens)
{
    const juce::Component::SafePointer dialog{&window};
    auto *sheet = dialog->getContentComponent();
    check(dialog->getName() == "Borrar ausentes" && sheet, "open missing review sheet");
    juce::Button *cancel = nullptr;
    juce::Button *remove = nullptr;
    bool showsGlobalCount = false;
    for (auto *child : sheet->getChildren())
    {
        if (auto *button = dynamic_cast<juce::Button *>(child))
        {
            if (button->getButtonText() == "Cancelar")
                cancel = button;
            if (button->getButtonText() == "Borrar ausentes")
                remove = button;
        }
        if (auto *label = dynamic_cast<juce::Label *>(child))
            showsGlobalCount |= label->getText().containsChar('2');
    }
    check(cancel && cancel->isEnabled() && remove && remove->isEnabled() && showsGlobalCount,
          "confirmation shows the two global candidates and both actions");
    if (screens != juce::File{})
        capture(*sheet, screens, "borrar-ausentes-aviso");
    if (choice == MissingDialogChoice::escape)
        check(static_cast<juce::Component &>(window).keyPressed(
                  juce::KeyPress{juce::KeyPress::escapeKey}),
              "Escape is handled by the confirmation");
    else
        (choice == MissingDialogChoice::cancel ? cancel : remove)->onClick();
    check(!dialog || !dialog->isCurrentlyModal(), "answer dismisses the confirmation");
    if (dialog)
        dialog->setVisible(false);
}

void selectMissingSource(juce::ListBox &sources, const juce::String &name)
{
    auto *model = sources.getListBoxModel();
    for (int row = 0; row < model->getNumRows(); ++row)
    {
        const auto label = model->getNameForRow(row);
        if (label == name || label.startsWith(name + ","))
        {
            sources.selectRow(row);
            return;
        }
    }
    check(false, "find the requested native source");
}

struct MissingReviewCatalog
{
    const Workspace workspace;
    const std::string dbName =
        workspace.root.getChildFile("missing-ui.db").getFullPathName().toStdString();
    const std::filesystem::path db{std::u8string(dbName.begin(), dbName.end())};
    const SilentFile first{workspace.root, "Ausencia visible", 44100, 16};
    const SilentFile second{workspace.root, "Otra ausencia", 44100, 16};
    const SilentFile keep{workspace.root, "Silencio conservado", 44100, 16};
    const juce::File incompatible = workspace.root.getChildFile("Incompatible.wav");

    const juce::File parked = workspace.root.getChildFile("pending.wav");

    MissingReviewCatalog()
    {
        check(incompatible.replaceWithText("invalid synthetic WAV"), "create malformed fixture");
        library::Catalog catalog(db);
        std::vector<library::Track> tracks;
        for (const auto &file : {first.file, second.file, keep.file, incompatible})
            tracks.push_back(library::inspect(file.getFullPathName().toStdString(), true));
        check(catalog.add(tracks) == 4, "seed native missing review");
        const auto keptTrack = catalog.find(keep.file.getFullPathName().toStdString());
        check(keptTrack.has_value(), "find the available playlist entry");
        const auto playlist = catalog.create("Lista de ensayo");
        catalog.append(playlist, keptTrack->id);
        const auto history = catalog.startHistory(1000);
        catalog.appendHistory(history, {keptTrack->id, keptTrack->revision}, 0, 2000);
        check(first.file.moveFileTo(parked) && second.file.deleteFile(),
              "remove the two silent sources");
    }

    void verifyRemoval(bool returned) const
    {
        check(keep.file.existsAsFile() && incompatible.existsAsFile(),
              "removal preserves both other source files");
        library::Catalog catalog(db);
        const auto findTrack = [&](const juce::File &file)
        { return catalog.find(file.getFullPathName().toStdString()); };
        check(findTrack(first.file).has_value() == returned &&
                  first.file.existsAsFile() == returned && !findTrack(second.file) &&
                  findTrack(keep.file) && findTrack(incompatible),
              "catalog retains playable and incompatible entries after confirmation");
    }
};

auto openMissingDialog(juce::Button &remove, const auto &wait) -> juce::DialogWindow &
{
    check(remove.isEnabled() && static_cast<bool>(remove.onClick),
          "missing review is available in the current source");
    remove.onClick();
    juce::DialogWindow *window = nullptr;
    wait(
        [&]
        {
            window =
                dynamic_cast<juce::DialogWindow *>(juce::Component::getCurrentlyModalComponent());
            return window != nullptr;
        },
        "review finishes with a native confirmation");
    return *window;
}

void exerciseMissingDialog(juce::Button &remove, library::Library &model, const auto &wait,
                           const juce::File &dialogGallery, const MissingReviewCatalog *recover)
{
    using library::CatalogAction;
    for (const auto choice :
         {MissingDialogChoice::escape, MissingDialogChoice::cancel, MissingDialogChoice::remove})
    {
        auto &window = openMissingDialog(remove, wait);
        if (recover && choice == MissingDialogChoice::remove)
            check(recover->parked.moveFileTo(recover->first.file),
                  "restore selected file while confirming");
        answerMissingDialog(window, choice,
                            choice == MissingDialogChoice::escape ? dialogGallery : juce::File{});
        if (choice != MissingDialogChoice::remove)
            check(model.receipt(CatalogAction::missingRemoval).ticket == 0 &&
                      model.sources.missing == 2 && model.sources.total == 4,
                  "dismissing the review preserves both missing references");
    }
    wait(
        [&]
        {
            return model.receipt(CatalogAction::missingRemoval).saved &&
                   model.sources.total == (recover ? 3 : 2) && model.sources.missing == 0 &&
                   !remove.isEnabled() && !model.searching;
        },
        "remove only confirmed absences and refresh returned files");
}

void checkMissingReviewSourceChange(juce::ListBox &sources, juce::Button &remove,
                                    const library::Library &model, const auto &wait)
{
    using library::CatalogAction;
    const auto previous = model.receipt(CatalogAction::missingReview).ticket;
    remove.onClick();
    check(!remove.isEnabled(), "review is pending before the browser consumes the response");
    selectMissingSource(sources, "Lista de ensayo");
    wait(
        [&]
        {
            return model.receipt(CatalogAction::missingReview).ticket != previous &&
                   !model.searching && model.page.rows.size() == 1;
        },
        "receive the abandoned review in a playlist with one available track");
    const auto review = model.receipt(CatalogAction::missingReview);
    check(review.saved && review.value == 2 && !juce::Component::getCurrentlyModalComponent() &&
              model.receipt(CatalogAction::missingRemoval).ticket == 0 &&
              model.sources.missing == 2,
          "a review from the previous source cannot open a confirmation or remove references");
    check(model.page.rows.front().status == library::Status::available && remove.isVisible() &&
              remove.isEnabled(),
          "the playlist offers global cleanup although its own track is available");
    answerMissingDialog(openMissingDialog(remove, wait), MissingDialogChoice::cancel, {});
    check(model.sources.folders.size() == 1, "one saved folder for the cleanup fixture");
    const juce::File folder{juce::String::fromUTF8(model.sources.folders.front().c_str())};
    selectMissingSource(sources, folder.getFileName());
    wait([&] { return !model.searching && model.page.rows.size() == 4; },
         "show the saved folder before checking missing references");
    check(remove.isVisible() && remove.isEnabled(), "global cleanup in a saved folder");
    answerMissingDialog(openMissingDialog(remove, wait), MissingDialogChoice::escape, {});
    selectMissingSource(sources, "Todas");
    wait([&] { return remove.isEnabled() && !model.searching && model.page.rows.size() == 4; },
         "return to Todas and allow a fresh review");
}

void checkMissingHistory(ui::TrackBrowser &browser, const auto &wait)
{
    auto &model = browser.library();
    auto *sources = find<juce::ListBox>(browser, "library-sources");
    auto *search = find<juce::TextEditor>(browser, "library-search");
    auto *remove = find<juce::Button>(browser, "library-remove-missing");
    auto *session = find<juce::Button>(browser, "library-history-session");
    auto *toggle = find<juce::Button>(browser, "library-history-toggle");
    check(sources && search && remove && session && toggle, "history cleanup controls");
    selectMissingSource(*sources, "Historial");
    wait([&] { return !model.searching && model.page.total == 1; }, "open a stored session");
    search->setText("none", false);
    search->onTextChange();
    wait([&] { return !model.searching && !model.page.total; }, "empty history filter");
    const auto original = browser.getBounds();
    for (const auto width : {960, 1280, 1920})
    {
        browser.setSize(width, 480);
        check(
            remove->isVisible() && remove->isEnabled() && remove->getWidth() == 146 &&
                session->isVisible() && session->getWidth() >= 80 && search->getWidth() >= 76 &&
                toggle->getWidth() >= 157 && !toggle->getBounds().intersects(remove->getBounds()),
            "global cleanup fits next to an empty filtered history without clipping the selector");
    }
    browser.setBounds(original);
    auto &dialog = openMissingDialog(*remove, wait);
    selectMissingSource(*sources, "Todas");
    answerMissingDialog(dialog, MissingDialogChoice::remove, {});
    wait([&] { return !model.searching && model.page.total == 4; }, "return to all tracks");
    check(model.receipt(library::CatalogAction::missingRemoval).ticket == 0,
          "changing the source invalidates even an already open confirmation");
}

void selectMissingTarget(juce::TextEditor &search, juce::TableListBox &results,
                         const library::Library &model, const juce::File &file, const auto &wait)
{
    search.setText({}, false);
    search.onTextChange();
    auto *rows = results.getTableListBoxModel();
    wait([&] { return !model.searching && rows->getNumRows() == 3; },
         "an unrelated issue remains visible alongside the absences");
    for (int row = 0; row < rows->getNumRows(); ++row)
    {
        const auto &entry = model.page.rows.at(static_cast<std::size_t>(row));
        if (entry.status == library::Status::missing &&
            entry.path == file.getFullPathName().toStdString())
        {
            results.selectRow(row);
            check(results.getSelectedRow() == row, "missing row is the active Load target");
            return;
        }
    }
    check(false, "find the first missing file in issues");
}

enum class MissingSource
{
    issues,
    all,
};

void checkNativeMissingReview(bool expanded, MissingSource origin, bool returned = false)
{
    const MissingReviewCatalog catalog;
    auto backend = std::make_unique<audio::test::TestBackend>();
    auto &hw = backend->hw;
    app::Session session(std::move(backend));
    ui::Cabin cabin(session, false, catalog.db);
    cabin.setSize(1280, 800);
    auto *browser = find<ui::TrackBrowser>(cabin);
    auto *sources = find<juce::ListBox>(cabin, "library-sources");
    auto *results = find<juce::TableListBox>(cabin, "library-results");
    auto *search = find<juce::TextEditor>(cabin, "library-search");
    auto *toggle = find<juce::Button>(cabin, "library-toggle");
    auto *options = find<juce::Button>(cabin, "library-track-actions");
    auto *remove = find<juce::Button>(cabin, "library-remove-missing");
    check(browser && sources && results && search && toggle && options && remove,
          "native missing review controls");
    if (expanded)
        toggle->onClick();
    check(browser->expanded() == expanded, "exercise the requested library view");
    auto &model = browser->library();
    const auto wait = [&](const auto &condition, const char *action)
    {
        waitFor(
            &hw, session,
            [&](const auto &view)
            {
                browser->show(view);
                return condition();
            },
            action);
    };
    wait([&] { return model.sources.missing == 2 && !model.searching && !model.analyzing; },
         "scan missing references in the native browser");
    const auto issues = origin == MissingSource::issues;
    selectMissingSource(*sources, issues ? "Por revisar" : "Todas");
    wait([&] { return remove->isVisible() && remove->isEnabled() && !model.searching; },
         "enable Borrar ausentes in the chosen source");
    if (!issues && expanded)
    {
        checkMissingReviewSourceChange(*sources, *remove, model, wait);
        checkMissingHistory(*browser, wait);
    }
    check(remove->getButtonText() == juce::String::fromUTF8("Borrar ausentes…") &&
              options->isVisible() && options->getY() == remove->getY() &&
              options->getRight() == remove->getX(),
          "Borrar ausentes sits next to Acciones");
    search->setText("visible", false);
    search->onTextChange();
    wait([&] { return !model.searching && results->getTableListBoxModel()->getNumRows() == 1; },
         "search hides the second missing reference");
    const auto screens = juce::File::getCurrentWorkingDirectory().getChildFile("library-screens");
    check(screens.createDirectory().wasOk(), "create missing review gallery");
    const auto prefix = issues ? "borrar-ausentes-" : "ausentes-todas-";
    capture(cabin, screens, juce::String(prefix) + (expanded ? "ampliada" : "cabina"));
    if (expanded && issues)
        selectMissingTarget(*search, *results, model, catalog.first.file, wait);
    exerciseMissingDialog(*remove, model, wait, !expanded && issues ? screens : juce::File{},
                          returned ? &catalog : nullptr);
    check(remove->isVisible() == issues,
          "only Por revisar keeps the disabled action with no absences");
    check(results->getSelectedRow() < 0 &&
              results->getTableListBoxModel()->getNumRows() == (expanded && issues ? 1 : 0),
          "purging the selected row does not arm another issue");
    const auto *loadA = find<juce::Button>(cabin, "library-load-a");
    auto *loadB = find<juce::Button>(cabin, "library-load-b");
    check(loadA && loadB && !loadA->isEnabled() && !loadB->isEnabled(),
          "both Load buttons are disabled");
    browser->loadFromController(Deck::a);
    loadB->onClick();
    const auto state = session.poll();
    check(!state.tracks[0].loading && !state.tracks[1].loading &&
              !state.engine.decks[0].commandPending && !state.engine.decks[1].commandPending &&
              session.loadGeneration(Deck::a) == 0 && session.loadGeneration(Deck::b) == 0,
          "Load from controller and screen ignore a purged target");
    catalog.verifyRemoval(returned);
    if (!issues && expanded)
    {
        selectMissingSource(*sources, "Lista de ensayo");
        wait([&] { return !model.searching && model.page.rows.size() == 1; },
             "reopen the unaffected playlist after cleanup");
        check(!remove->isVisible(), "playlist hides the action when no reference is absent");
    }
}

void partial(const std::filesystem::path &db)
{
    Studio studio(db);
    auto &model = studio.model;
    studio.wait([&](const auto &) { return model.sources.issues == 1 && model.canRestore[0]; },
                "missing B and eligible A");
    check(!model.canRestore[1], "missing source blocked");
    model.beginSessionReview();
    studio.session.pause(Deck::a);
    model.restore(true, false);
    check(studio.session.loadGeneration(Deck::a) == 0, "intervening action invalidates dialog");
    model.beginSessionReview();
    model.restore(true, true);
    studio.wait([](const auto &v)
                { return v.tracks[0].source && v.engine.decks[0].state == State::paused; },
                "independent A restoration");
    check(studio.session.loadGeneration(Deck::b) == 0, "B remains empty");
    model.forget();
    studio.wait([&](const auto &) { return !model.sources.saved[0] && !model.sources.saved[1]; },
                "forget session");
    check(studio.session.snapshot().decks[0].state == State::paused, "forget never unloads deck");
    model.clear();
    studio.wait([&](const auto &)
                { return model.sources.total == 0 && model.sources.lists.empty(); },
                "clear catalog");
}
void waitForFolder(library::FolderAnalysis &folder, const std::vector<library::Track> &cached,
                   const auto &done, bool suspended = false)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!done() && std::chrono::steady_clock::now() < deadline)
    {
        folder.update(cached, suspended);
        std::this_thread::yield();
    }
    check(done(), "temporary file analysis completed");
}

auto taggedSilence(const juce::File &directory, const juce::String &name) -> juce::File
{
    constexpr int kRate = 48000;
    constexpr int kAudioBytes = kRate * 2;
    constexpr char kTag[] = "ID3\3\0\0\0\0\0\16TBPM\0\0\0\4\0\0\0"
                            "127";
    constexpr int kTagBytes = sizeof(kTag) - 1;
    const auto file = directory.getChildFile(name + ".wav");
    juce::FileOutputStream stream(file);
    check(stream.openedOk(), "create tagged WAV");
    stream.write("RIFF", 4);
    stream.writeInt(36 + kAudioBytes + 8 + kTagBytes);
    stream.write("WAVEfmt ", 8);
    stream.writeInt(16);
    stream.writeShort(1);
    stream.writeShort(1);
    stream.writeInt(kRate);
    stream.writeInt(kRate * 2);
    stream.writeShort(2);
    stream.writeShort(16);
    stream.write("data", 4);
    stream.writeInt(kAudioBytes);
    check(stream.writeRepeatedByte(0, kAudioBytes), "write silence");
    check(stream.write("id3 ", 4) && stream.writeInt(kTagBytes) && stream.write(kTag, kTagBytes),
          "write BPM tag");
    stream.flush();
    check(stream.getStatus().wasOk(), "save tagged WAV");
    return file;
}

void keepTemporaryBatchSource()
{
    const Workspace fixtures;
    const auto first = taggedSilence(fixtures.root, "first");
    const auto second = taggedSilence(fixtures.root, "second");
    library::FolderAnalysis folder;
    const auto matches = [&](const juce::File &file, bool useFile)
    {
        const auto *track = folder.find(file);
        return track && track->analysis && track->analysis->sources &&
               track->analysis->sources->preferFile == useFile &&
               track->analysis->bpm100 == (useFile ? 12700 : 0);
    };
    folder.append({library::inspect(first.getFullPathName().toStdString(), false)});
    waitForFolder(folder, {}, [&] { return folder.finished() == 1; });
    check(matches(first, true), "temporary batch starts with file tempo");
    folder.setAnalysisSource(false);
    folder.append({library::inspect(second.getFullPathName().toStdString(), false)});
    check(folder.reanalyze(first), "queue a manual analysis with DJ Desktop source");
    folder.setAnalysisSource(true);
    folder.update({}, false);
    waitForFolder(folder, {}, [&] { return !folder.singleRunning(); }, true);
    check(!folder.singleFailed() && matches(first, false), "manual request uses its own source");
    folder.setAnalysisSource(false);
    waitForFolder(folder, {}, [&] { return folder.finished() == 2; });
    check(matches(second, true), "late rows retain the temporary batch source");
    folder.start({second});
    waitForFolder(folder, {}, [&] { return folder.finished() == 1; });
    check(matches(second, false), "new temporary batch uses the current source");
}

void reanalyzeTemporary()
{
    const Workspace fixtures;
    const SilentFile first(fixtures.root, "recalculate", 48000, 16);
    const SilentFile second(fixtures.root, "sibling", 44100, 16);
    auto previous = library::inspect(first.file.getFullPathName().toStdString(), true);
    previous.analysis =
        library::Analysis{.frames = 48000 * 60, .rate = 48000, .bpm100 = 12500, .key = 4};
    previous.analysisVersion = library::kAnalysisVersion;
    const std::vector<library::Track> cached{previous};

    library::FolderAnalysis folder;
    auto savedTrack = previous;
    savedTrack.id = 1;
    savedTrack.analysisVersion = 7;
    savedTrack.analysis->pulseFrame = 173;
    folder.start({first.file});
    waitForFolder(folder, {savedTrack}, [&] { return folder.finished() == 1; });
    const auto *upgraded = folder.find(first.file);
    check(upgraded && upgraded->analysisVersion == library::kAnalysisVersion &&
              upgraded->analysis == savedTrack.analysis && upgraded->id == savedTrack.id,
          "automatic folder preparation preserves valid tempo, key and phase on a grid retry");

    folder.start({first.file});
    waitForFolder(folder, cached, [&] { return folder.finished() == 1; });
    check(folder.find(first.file)->analysis == previous.analysis && folder.incomplete() == 0,
          "initial folder preparation can reuse the existing metadata");
    check(folder.reanalyze(first.file) && folder.singleRunning() &&
              folder.singlePath() == first.file && !folder.reanalyze(second.file),
          "forced analysis has one active request");
    waitForFolder(folder, cached, [&] { return !folder.singleRunning(); });
    const auto *updated = folder.find(first.file);
    check(updated && updated->analysis && updated->analysis->bpm100 == 0 &&
              updated->analysis->key < 0 && !folder.singleFailed() &&
              folder.singlePath() == first.file && folder.total() == 1 && folder.finished() == 1 &&
              folder.incomplete() == 1 && folder.errors() == 0,
          "forcing a temporary file bypasses the cached estimate without counting it twice");

    check(folder.reanalyze(second.file), "scan a sibling not included in the original request");
    waitForFolder(folder, cached, [&] { return !folder.singleRunning(); });
    check(folder.find(second.file) && folder.find(second.file)->analysis &&
              !folder.find(second.file)->id && !folder.singleFailed() && folder.total() == 1 &&
              folder.finished() == 1 && folder.incomplete() == 1,
          "sibling result stays temporary and does not extend the original batch");

    const auto saved = updated->analysis;
    check(folder.reanalyze(first.file) && first.file.replaceWithText("no longer this track"),
          "change the selected file after requesting reanalysis");
    waitForFolder(folder, cached, [&] { return !folder.singleRunning(); });
    check(folder.singleFailed() && folder.singlePath() == first.file &&
              folder.find(first.file)->analysis == saved && folder.errors() == 0,
          "an invalidated single request preserves the prior result and folder counts");

    check(folder.reanalyze(second.file), "queue a final single-track analysis");
    folder.update(cached, false);
    folder.start({});
    check(!folder.update({}, false) && !folder.singleRunning() && !folder.singleFailed() &&
              folder.singlePath() == juce::File{} && !folder.find(second.file),
          "changing the folder clears the single request and rejects old results");
}

void reanalyzeTemporarySelection()
{
    using library::ReanalysisState;
    const Workspace fixtures;
    const auto first = taggedSilence(fixtures.root, "selected-first");
    const auto second = taggedSilence(fixtures.root, "selected-second");
    const auto third = taggedSilence(fixtures.root, "selected-missing");
    const auto other = taggedSilence(fixtures.root, "unselected");
    const auto protectedFile = taggedSilence(fixtures.root, "selected-protected");
    auto protectedStamp = library::inspect(protectedFile.getFullPathName().toStdString(), false);
    protectedStamp.status = library::Status::protectedContent;
    library::FolderAnalysis folder;
    folder.start({first, second, third, other, protectedFile});
    waitForFolder(folder, {protectedStamp}, [&] { return folder.finished() == 5; });
    const auto firstStamp = *folder.find(first);
    const auto secondStamp = *folder.find(second);
    const auto thirdStamp = *folder.find(third);
    const auto otherAnalysis = folder.find(other)->analysis;
    check(firstStamp.analysis && firstStamp.analysis->bpm100 == 12700,
          "temporary source starts with file BPM before forced analysis");
    auto stale = secondStamp;
    ++stale.modified;
    const auto complete = [&]
    { return folder.selectionProgress().state == ReanalysisState::completed; };

    folder.setAnalysisSource(false);
    check(folder.reanalyzeSelection({firstStamp, firstStamp, stale, thirdStamp, protectedStamp}),
          "start just the deduplicated temporary selection");
    check(third.deleteFile(), "unlink a selected fixture after the selection was recorded");
    check(!folder.update({}, true) && !folder.selectionProgress().current &&
              !folder.selectionProgress().processed && !folder.singleRunning(),
          "pending selection waits while catalog analysis owns the worker turn");
    check(folder.temporaryId(first) < -1 && folder.temporaryId(other) == 0 &&
              folder.temporaryId(second) != folder.temporaryId(first),
          "selection highlighting has distinct non-catalog IDs");
    folder.setAnalysisSource(true);
    waitForFolder(folder, {}, complete);
    const auto &passed = folder.selectionProgress();
    check(passed.total == 4 && passed.processed == 4 && passed.skipped == 3 && passed.errors == 0 &&
              passed.incomplete == 1 && passed.rows.size() == 4 &&
              folder.find(first)->analysis->bpm100 == 0 &&
              folder.find(second)->analysis == secondStamp.analysis &&
              folder.find(other)->analysis == otherAnalysis && folder.finished() == 5 &&
              folder.find(protectedFile)->status == library::Status::protectedContent,
          "selection reanalyzes only the valid target and keeps the chosen data source");

    check(folder.reanalyzeSelection({*folder.find(first), secondStamp}) && folder.update({}, false),
          "start an outstanding selection request");
    folder.cancelSelection();
    check(folder.selectionProgress().state == ReanalysisState::cancelled &&
              folder.find(first)->analysis->bpm100 == 0 && folder.find(second),
          "cancelling a selection retains all previous rows");
    check(folder.reanalyzeSelection({secondStamp}), "start a replacement selection after cancel");
    waitForFolder(folder, {}, complete);
    check(folder.selectionProgress().total == 1 && folder.selectionProgress().processed == 1 &&
              folder.selectionProgress().skipped == 0 && folder.find(first)->analysis->bpm100 == 0,
          "an in-flight cancelled result cannot update a later selection or its rows");

    check(folder.reanalyzeSelection({secondStamp}), "start one final selection before navigation");
    folder.update({}, false);
    folder.start({other});
    waitForFolder(folder, {}, [&] { return folder.finished() == 1; });
    check(folder.selectionProgress().state == ReanalysisState::idle &&
              folder.temporaryId(second) == 0 && !folder.find(second),
          "navigation clears selection results and rejects replies for the prior folder");
}
} // namespace

void checkLibrary()
{
    checkMissingReview();
    checkNativeMissingReview(false, MissingSource::issues);
    checkNativeMissingReview(true, MissingSource::issues);
    checkNativeMissingReview(true, MissingSource::issues, true);
    checkNativeMissingReview(false, MissingSource::all);
    checkNativeMissingReview(true, MissingSource::all);
    keepTemporaryBatchSource();
    reanalyzeTemporary();
    reanalyzeTemporarySelection();
    const Workspace workspace;
    const auto path =
        workspace.root.getChildFile("catalog.sqlite3").getFullPathName().toStdString();
    const std::filesystem::path db{std::u8string(path.begin(), path.end())};
    const SilentFile first(workspace.root, "Amanecer", 44100, 16);
    const SilentFile second(workspace.root, juce::String::fromUTF8("Océano"), 48000, 24);
    prepare(db, first.file, second.file);
    restore(db);
    cancelRestore(db);
    for (const auto stage : {RestoreStage::review, RestoreStage::decoding, RestoreStage::queued,
                             RestoreStage::rendered})
        manualDeckSettings(db, stage);
    manualBrowserLoad(db, second.file);
    manualBrowserLoad(db, second.file, true);
    longPlaylist(db);
    nativeBrowser(db);
    browseBursts(db.parent_path() / "browse-burst.sqlite3");
    check(second.file.deleteFile(), "remove only synthetic fixture");
    partial(db);
    check(first.file.existsAsFile(), "clearing the catalog leaves original intact");
    std::cout
        << "PASS: native library, playlists, explicit paused restore, partial recovery and Browse"
        << std::endl;
}
