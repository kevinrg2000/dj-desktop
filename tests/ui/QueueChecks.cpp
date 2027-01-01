#include "BrowserMenuFixture.h"
#include "features/library/TrackBrowser.h"
#include "infrastructure/MediaInfo.h"
#include "infrastructure/catalog/Catalog.h"

namespace
{
using namespace dj;
using fixture::check;

constexpr int kLargeQueue = 986;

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
                return model.page.total == size && model.page.offset == 0 &&
                       model.page.rows.size() == static_cast<std::size_t>(size) &&
                       table.getTableListBoxModel()->getNumRows() == size &&
                       (size == 0 || model.page.rows.front().item != 0);
            },
            "complete queue loaded");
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

void checkRemovalPendingLoad(Screen &screen, const juce::File &fixtureFile)
{
    const auto &track = screen.model.page.rows.at(1);
    check(screen.model.queueEditing() && !screen.model.searching &&
              screen.table.getSelectedRow() == 1 && track.status == library::Status::available &&
              track.path == fixtureFile.getFullPathName().toStdString() &&
              fixtureFile.existsAsFile(),
          "pending removal still displays the valid fixture");
    check(screen.session.canLoadFromBrowser(audio::Deck::a) &&
              screen.session.canLoadFromBrowser(audio::Deck::b),
          "both decks can receive loads before the pending selection is checked");
    auto &loadB = screen.button("library-load-b");
    screen.browser.loadFromController(audio::Deck::a);
    loadB.onClick();
    const auto state = screen.session.poll();
    screen.idleDecks();
    check(!state.tracks[0].loading && !state.tracks[1].loading &&
              !state.engine.decks[0].commandPending && !state.engine.decks[1].commandPending,
          "controller and button leave both decks idle during queue removal");
    check(!screen.button("library-load-a").isEnabled() && !loadB.isEnabled(),
          "the queue disables both Load buttons during removal");
}

void checkQueueEdits(Screen &screen, const juce::File &shots, const juce::File &fixtureFile)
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
    checkRemovalPendingLoad(screen, fixtureFile);
    screen.wait([&]
                { return screen.model.page.total == 2 && screen.model.sources.upNext.count == 2; },
                "remove one occurrence");
    check(screen.table.getSelectedRow() == 1 && screen.model.page.rows.front().item == first &&
              screen.model.page.rows.back().item != last,
          "focus follows the removed occurrence");
    screen.idleDecks();
}
#endif

void checkQueueScroll(Screen &screen, const juce::File &shots)
{
    auto &table = screen.table;
    auto &bar = table.getVerticalScrollBar();
    for (const auto *id : {"library-previous-page", "library-next-page"})
    {
        const auto *button = screen.browser.findChildWithID(id);
        check(!button || !button->isVisible(), "continuous queue has no page controls");
    }
    check(bar.isVisible(), "queue has a vertical scrollbar");
    table.selectRow(99);
    check(table.keyPressed(juce::KeyPress{juce::KeyPress::downKey}) &&
              table.getSelectedRow() == 100 && !screen.model.searching,
          "Down crosses from row 100 to 101 without a query");
    screen.browser.browse(-1);
    check(table.getSelectedRow() == 99 && !screen.model.searching,
          "controller Browse crosses back in the same table");

    bar.setCurrentRangeStart(98 * table.getRowHeight(), juce::sendNotificationSync);
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent event{juce::Desktop::getInstance().getMainMouseSource(),
                                 {},
                                 {},
                                 0.F,
                                 0.F,
                                 0.F,
                                 0.F,
                                 0.F,
                                 &table,
                                 &table,
                                 now,
                                 {},
                                 now,
                                 0,
                                 false};
    static_cast<juce::Component &>(table).mouseWheelMove(event, {0.F, -.3F, false, false, false});
    check(bar.getCurrentRangeStart() >= 100 * table.getRowHeight() && table.getSelectedRow() == 99,
          "wheel scrolls past row 100 without changing selection");
    bar.scrollToBottom(juce::sendNotificationSync);
    check(table.getComponentForRowNumber(kLargeQueue - 1) != nullptr &&
              table.getSelectedRow() == 99,
          "scrollbar exposes the final row without changing selection");
    fixture::capture(screen.browser, shots,
                     screen.browser.expanded() ? "queue-expanded-986" : "queue-dock-986");

    check(table.keyPressed(juce::KeyPress{juce::KeyPress::endKey}) &&
              table.getSelectedRow() == kLargeQueue - 1 &&
              table.keyPressed(juce::KeyPress{juce::KeyPress::homeKey}) &&
              table.getSelectedRow() == 0,
          "End and Home select the final and first queue occurrences");
    screen.browser.browse(kLargeQueue + 1);
    check(table.getSelectedRow() == kLargeQueue - 1 && screen.sources.getSelectedRow() == 2 &&
              !screen.model.searching,
          "controller Browse clamps at the final occurrence in the same origin");
    screen.idleDecks();
}

void checkQueueMove(Screen &screen)
{
    screen.table.selectRow(99);
    const auto occurrence = screen.model.page.rows[99].item;
    const auto neighbor = screen.model.page.rows[100].item;
    check(occurrence != neighbor && screen.model.page.rows[99].id == screen.model.page.rows[100].id,
          "adjacent occurrences of the same track have distinct identities");
    auto &down = screen.button("library-item-down");
    check(down.isEnabled(), "queue can move to row 101");
    down.onClick();
    screen.browser.load(audio::Deck::a);
    screen.wait(
        [&]
        {
            return screen.model.page.offset == 0 && screen.model.page.rows.size() == kLargeQueue &&
                   screen.model.page.rows[99].item == neighbor &&
                   screen.model.page.rows[100].item == occurrence;
        },
        "move to 101st slot");
    check(screen.table.getSelectedRow() == 100, "focus follows the moved occurrence");
    screen.idleDecks();
    screen.button("library-item-up").onClick();
    screen.wait(
        [&]
        {
            return screen.model.page.offset == 0 && screen.model.page.rows.size() == kLargeQueue &&
                   screen.model.page.rows[99].item == occurrence &&
                   screen.model.page.rows[100].item == neighbor;
        },
        "move back to 100th slot");
    check(screen.table.getSelectedRow() == 99, "focus follows the same occurrence back");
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
        checkQueueEdits(screen, shots, first.file);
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
        const auto count = static_cast<std::size_t>(kLargeQueue - sources.upNext.count);
        catalog.enqueue(std::vector<dj::library::TrackRef>(count, {saved.id, saved.revision}));
    }
    Screen screen(files.database);
    screen.openQueue(kLargeQueue);
    screen.browser.setDocked(true);
    checkQueueScroll(screen, shots);
    checkQueueMove(screen);
    screen.browser.restoreDock();
    screen.browser.setSize(1280, 241);
    checkQueueScroll(screen, shots);
    std::cout
        << "PASS: continuous queue, duplicate identity, reordering and paused explicit load\n";
}
