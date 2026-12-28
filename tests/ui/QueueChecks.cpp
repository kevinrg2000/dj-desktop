#include "BrowserMenuFixture.h"
#include "features/library/TrackBrowser.h"
#include "infrastructure/MediaInfo.h"
#include "infrastructure/catalog/Catalog.h"

namespace
{
using namespace dj;
using fixture::check;

struct QueueFiles
{
    juce::File folder = juce::File::getCurrentWorkingDirectory().getNonexistentChildFile(
        "queue-check", juce::String{});
    std::filesystem::path database{
        folder.getChildFile("queue.sqlite3").getFullPathName().toStdString()};
    QueueFiles() { check(folder.createDirectory().wasOk(), "create queue fixtures"); }
    ~QueueFiles() { folder.deleteRecursively(); }
};

template <class T> auto control(juce::Component &parent, const juce::String &id) -> T &
{
    auto *found = parent.findChildWithID(id);
    for (auto *child : parent.getChildren())
        if (!found)
            found = child->findChildWithID(id);
    auto *typed = dynamic_cast<T *>(found);
    check(typed != nullptr, "queue control not found");
    return *typed;
}

struct Screen
{
    std::unique_ptr<audio::test::TestBackend> backend =
        std::make_unique<audio::test::TestBackend>();
    const audio::test::Hardware &hw = backend->hw;
    app::Session session{std::move(backend)};
    ui::TrackBrowser browser;
    library::Library &model = browser.library();
    juce::ListBox &sources = control<juce::ListBox>(browser, "library-sources");
    juce::TableListBox &table = control<juce::TableListBox>(browser, "library-results");

    explicit Screen(const std::filesystem::path &db) : browser(session, db)
    {
        browser.setSize(1280, 520);
        button("library-toggle").onClick();
        wait([&] { return model.ready && model.page.total == 2 && !model.analyzing; },
             "open queue test library");
    }

    void wait(const auto &condition, const char *message)
    {
        fixture::waitFor(
            &hw, session,
            [&](const auto &view)
            {
                browser.show(view);
                return !model.searching && condition();
            },
            message);
    }

    void idleDecks() const
    {
        check(session.loadGeneration(audio::Deck::a) == 0 &&
                  session.loadGeneration(audio::Deck::b) == 0,
              "queue must not load either deck");
    }

    auto source(int row) -> juce::String { return sources.getListBoxModel()->getNameForRow(row); }
    void openQueue(int size)
    {
        check(source(1).startsWith("Favoritas") &&
                  source(2).startsWith(juce::String::fromUTF8("A continuación")) &&
                  source(3).startsWith("Por revisar"),
              "ordered queue source between favorites and review");
        check(source(2).endsWith(juce::String(size)), "sidebar counts appearances including zero");
        sources.selectRow(2);
        wait(
            [&]
            {
                return model.page.total == size &&
                       (size == 0 ||
                        (!model.page.rows.empty() && model.page.rows.front().item != 0));
            },
            "queue page loaded");
        idleDecks();
    }
    auto button(const char *id) -> juce::Button & { return control<juce::Button>(browser, id); }
};

void seed(const QueueFiles &files, const juce::File &first, const juce::File &second)
{
    library::Catalog catalog(files.database);
    const std::array tracks{library::inspect(first.getFullPathName().toStdString(), true),
                            library::inspect(second.getFullPathName().toStdString(), true)};
    check(catalog.add({tracks.begin(), tracks.end()}) == 2, "save two silent tracks");
    int bpm = 10000;
    for (const auto &track : tracks)
    {
        catalog.saveAnalysis(catalog.find(track.path).value(),
                             {.frames = 2880000, .rate = 48000, .bpm100 = bpm, .key = 0});
        bpm += 2000;
    }
    catalog.append(catalog.create("A continuación"), catalog.find(tracks[1].path)->id);
}

void captureQueue(Screen &screen, const juce::File &shots, const juce::String &prefix)
{
    for (const auto width : {960, 1280, 1920})
    {
        screen.browser.setSize(width, width == 960 ? 280 : width == 1280 ? 440 : 670);
        const auto row = screen.sources.getRowPosition(2, true);
        check(row.getY() >= 0 && row.getBottom() <= screen.sources.getHeight(),
              "queue source and count stay visible after resizing");
        fixture::capture(screen.browser, shots, prefix + juce::String(width));
        if (width == 1280)
            fixture::capture(screen.browser, shots, prefix + "retina", 2);
        screen.browser.setDocked(true);
        screen.browser.restoreDock();
        screen.browser.setSize(width, width == 960 ? 185 : width == 1280 ? 241 : 356);
        fixture::capture(screen.browser, shots, prefix + "dock-" + juce::String(width));
        screen.browser.setDocked(false);
        screen.button("library-toggle").onClick();
        screen.wait([&] { return screen.sources.getSelectedRow() == 2; },
                    "restore queue after resize");
    }
}

#if JUCE_MAC
void enqueueThree(Screen &screen, const juce::File &shots)
{
    const auto first = screen.model.page.rows.front().id;
    fixture::secondaryClick(screen.table, 0, juce::ModifierKeys::rightButtonModifier);
    screen.table.selectRow(1);
    fixture::useTrackMenu(true, false, 2);
    for (const int row : {0, 1, 0})
    {
        const int expected = screen.model.sources.upNext.count + 1;
        fixture::secondaryClick(screen.table, row, juce::ModifierKeys::rightButtonModifier);
        if (expected == 1)
        {
            auto *popup = juce::Component::getCurrentlyModalComponent();
            check(popup != nullptr, "queue menu visible");
            fixture::capture(*popup, shots, "menu-queue");
        }
        fixture::useTrackMenu(true, false, 2);
        screen.wait([&] { return screen.model.sources.upNext.count == expected; },
                    "add saved track from its context menu");
        check(screen.table.getSelectedRow() == row && screen.sources.getSelectedRow() == 0,
              "append keeps selection and origin");
    }
    screen.openQueue(3);
    const auto &items = screen.model.page.rows;
    check(items.size() == 3 && items[0].id == first && items[1].id != first &&
              items[2].id == first && items[0].item != items[2].item,
          "menu ignores a stale target and repeated tracks retain distinct ids");
    captureQueue(screen, shots, "queue-");
}

void checkMissingSource(Screen &screen, const juce::File &track)
{
    fixture::secondaryClick(screen.table, 0, juce::ModifierKeys::rightButtonModifier);
    const auto hidden = track.getSiblingFile("unplugged.wav");
    check(track.moveFileTo(hidden), "simulate disconnect after opening the menu");
    fixture::useTrackMenu(true, false, 2);
    screen.wait([&]
                { return screen.model.queueReceipt.ticket > 0 && !screen.model.queueEditing(); },
                "queue failure reported");
    check(!screen.model.queueReceipt.saved && screen.table.getSelectedRow() == 0 &&
              screen.model.sources.upNext.count == 0,
          "missing file keeps selection and queue");
    check(hidden.moveFileTo(track), "restore fixture");
    screen.idleDecks();
}

void checkQueueEdits(Screen &screen, const juce::File &shots)
{
    const auto last = screen.model.page.rows.back().item;
    const auto first = screen.model.page.rows.front().item;
    screen.table.selectRow(2);
    auto &up = screen.button("library-item-up");
    check(up.isEnabled(), "manual order enabled");
    up.onClick();
    screen.wait(
        [&]
        { return screen.model.page.rows.size() == 3 && screen.model.page.rows[1].item == last; },
        "reorder the selected occurrence");
    check(screen.table.getSelectedRow() == 1, "move keeps the occurrence focused");
    check(screen.table.keyPressed({juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0}),
          "open queue actions by keyboard");
    auto *popup = juce::Component::getCurrentlyModalComponent();
    check(popup != nullptr, "remove menu visible");
    fixture::capture(*popup, shots, "menu-remove");
    fixture::useTrackMenu(true, false, 3);
    screen.wait([&]
                { return screen.model.page.total == 2 && screen.model.sources.upNext.count == 2; },
                "remove one occurrence");
    check(screen.table.getSelectedRow() == 1 && screen.model.page.rows.front().item == first &&
              screen.model.page.rows.back().item != last,
          "focus follows the removed occurrence");
    screen.idleDecks();
}
#endif

void crossPage(Screen &screen)
{
    screen.openQueue(101);
    screen.table.selectRow(99);
    const auto occurrence = screen.model.page.rows.back().item;
    auto &down = screen.button("library-item-down");
    check(down.isEnabled(), "queue can move to next page");
    down.onClick();
    screen.browser.load(audio::Deck::a);
    screen.wait(
        [&]
        {
            return screen.model.page.offset == 100 && screen.model.page.rows.size() == 1 &&
                   screen.model.page.rows.front().item == occurrence;
        },
        "move to 101st slot");
    screen.idleDecks();
    screen.button("library-item-up").onClick();
    screen.wait(
        [&]
        {
            return screen.model.page.offset == 0 && screen.model.page.rows.size() == 100 &&
                   screen.model.page.rows.back().item == occurrence;
        },
        "move back to 100th slot");
    check(screen.table.getSelectedRow() == 99, "focus follows queue item on page change");
    screen.idleDecks();
}
} // namespace

void checkQueue()
{
    const QueueFiles files;
    const dj::fixture::SilentFile first(files.folder, "Alfa", 48000, 16),
        second(files.folder, "Beta", 48000, 16);
    seed(files, first.file, second.file);
    const auto shots = juce::File::getCurrentWorkingDirectory().getChildFile("queue-screens");
    check(shots.createDirectory().wasOk(), "prepare queue screenshots");
    {
        Screen screen(files.database);
        screen.openQueue(0);
        captureQueue(screen, shots, "queue-empty-");
    }
#if JUCE_MAC
    {
        Screen screen(files.database);
        checkMissingSource(screen, first.file);
        enqueueThree(screen, shots);
        checkQueueEdits(screen, shots);
    }
    {
        Screen screen(files.database);
        screen.openQueue(2);
        check(screen.model.page.rows.front().id != screen.model.page.rows.back().id,
              "manual order after restart");
        screen.table.selectRow(1);
        screen.browser.load(dj::audio::Deck::b);
        screen.wait([&] { return screen.session.loadGeneration(dj::audio::Deck::b) > 0; },
                    "explicit queue load B");
        dj::fixture::waitFor(
            &screen.hw, screen.session,
            [&](const auto &view)
            {
                return view.engine.decks[1].state == dj::audio::State::ready &&
                       view.tracks[1].name == second.file.getFileName();
            },
            "only focused queue track loads paused");
        check(screen.model.sources.upNext.count == 2, "loading does not consume the queue");
    }
#endif
    {
        dj::library::Catalog catalog(files.database);
        const auto sources = catalog.sources();
        check(sources.total == 2 && sources.lists.size() == 1 && sources.lists.front().count == 1,
              "homonymous playlist and library survive");
        const auto saved = catalog.find(first.file.getFullPathName().toStdString()).value();
        const auto count = static_cast<std::size_t>(101 - sources.upNext.count);
        catalog.enqueue(std::vector<dj::library::TrackRef>(count, {saved.id, saved.revision}));
    }
    Screen screen(files.database);
    crossPage(screen);
    std::cout
        << "PASS: queue menus, duplicate identity, cross-page focus and paused explicit load\n";
}
