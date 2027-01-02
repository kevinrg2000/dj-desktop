#include "BrowserMenuFixture.h"
#include "features/library/TrackBrowser.h"
#include "infrastructure/MediaInfo.h"
#include "infrastructure/catalog/Catalog.h"

namespace
{
using namespace dj;
using fixture::check;

struct FavoriteFiles
{
    juce::File root =
        juce::File::getCurrentWorkingDirectory().getNonexistentChildFile("favorite-check", {});
    FavoriteFiles() { check(root.createDirectory().wasOk(), "create isolated favorite fixtures"); }
    ~FavoriteFiles() { root.deleteRecursively(); }

    auto database() const -> std::filesystem::path
    {
        return root.getChildFile("favoritas.sqlite3").getFullPathName().toStdString();
    }
};

auto findControl(juce::Component &parent, const char *id) -> juce::Component *
{
    if (parent.getComponentID() == id)
        return &parent;
    for (auto *child : parent.getChildren())
        if (auto *found = findControl(*child, id))
            return found;
    return nullptr;
}

template <class Control> auto control(juce::Component &root, const char *id) -> Control &
{
    auto *found = dynamic_cast<Control *>(findControl(root, id));
    check(found != nullptr, "find favorites control");
    return *found;
}

struct Screen
{
    std::unique_ptr<audio::test::TestBackend> backend =
        std::make_unique<audio::test::TestBackend>();
    const audio::test::Hardware &hardware = backend->hw;
    app::Session session;
    ui::TrackBrowser browser;
    library::Library &model = browser.library();
    juce::TableListBox &table = control<juce::TableListBox>(browser, "library-results");
    juce::ListBox &sources = control<juce::ListBox>(browser, "library-sources");

    explicit Screen(const FavoriteFiles &files)
        : session(std::move(backend), files.root.getChildFile("output.json")),
          browser(session, files.database())
    {
        browser.setDocked(true);
        browser.setSize(1280, 280);
    }

    void wait(const auto &predicate, const char *action)
    {
        fixture::waitFor(
            &hardware, session,
            [&](const auto &view)
            {
                browser.show(view);
                return !model.searching && predicate();
            },
            action);
    }

    auto star(int row) -> juce::Button *
    {
        return dynamic_cast<juce::Button *>(
            table.getCellComponent(ui::BrowserTable::favoriteStar, row));
    }

    auto button(const char *id) -> juce::Button & { return control<juce::Button>(browser, id); }

    auto rowName(int row) -> juce::String
    {
        return static_cast<juce::ListBox &>(table).getListBoxModel()->getNameForRow(row);
    }

    auto sourceName(int row) -> juce::String
    {
        return sources.getListBoxModel()->getNameForRow(row);
    }

    void openSource(const juce::String &label)
    {
        for (int row = 0; row < sources.getListBoxModel()->getNumRows(); ++row)
        {
            if (sourceName(row).startsWith(label))
            {
                sources.selectRow(row);
                return;
            }
        }
        check(false, "find favorite fixture source");
    }

    void expectStars(int count, int rows)
    {
        wait([&] { return model.sources.favorites == count && table.getNumRows() == rows; },
             "favorite update reaches rows and sources");
        check(sourceName(1).startsWith("Favoritas") && sourceName(1).endsWith(juce::String(count)),
              "Favoritas is below Todas with its confirmed accessible count");
    }
};

auto seed(const std::filesystem::path &db, const std::array<juce::File, 2> &files)
    -> std::array<library::Id, 2>
{
    library::Catalog catalog(db);
    const auto first = library::inspect(files[0].getFullPathName().toStdString(), true);
    const auto second = library::inspect(files[1].getFullPathName().toStdString(), true);
    check(catalog.add({first, second}) == 2, "seed favorite fixture catalogue");

    const auto firstRecord = catalog.find(first.path).value();
    const auto secondRecord = catalog.find(second.path).value();
    constexpr int frames = 60 * 48000;
    catalog.saveAnalysis(firstRecord, {.frames = frames, .rate = 48000, .bpm100 = 11000, .key = 0});
    catalog.saveAnalysis(secondRecord,
                         {.frames = frames, .rate = 48000, .bpm100 = 12000, .key = 0});
    const auto playlist = catalog.create("Favoritas de prueba");
    catalog.append(playlist, secondRecord.id);
    catalog.append(playlist, firstRecord.id);
    catalog.append(playlist, secondRecord.id);
    return {firstRecord.id, secondRecord.id};
}

auto mouseEvent(juce::Component &target, bool down, int clicks = 1) -> juce::MouseEvent
{
    const auto local = target.getLocalBounds().getCentre().toFloat();
    const auto time = juce::Time::getCurrentTime();
    return {juce::Desktop::getInstance().getMainMouseSource(),
            local,
            juce::ModifierKeys{down ? juce::ModifierKeys::leftButtonModifier : 0},
            0.F,
            0.F,
            0.F,
            0.F,
            0.F,
            &target,
            &target,
            time,
            local,
            time,
            clicks,
            false};
}

void clickStar(Screen &screen, int row, int clicks = 1)
{
    auto *star = screen.star(row);
    check(star && star->getComponentID() == "library-row-favorite" && star->isVisible() &&
              star->isEnabled(),
          "saved track has an actionable JUCE star");
    auto *component = screen.table.getComponentForRowNumber(row);
    check(component != nullptr, "find row for favorites hit test");
    auto &rowComponent = *component;
    const auto centre = rowComponent.getLocalPoint(star, star->getLocalBounds().getCentre());
    check(rowComponent.getComponentAt(centre) == star, "star is the mouse target inside its cell");
    auto &target = static_cast<juce::Component &>(*star);
    target.mouseDown(mouseEvent(target, true, clicks));
    target.mouseUp(mouseEvent(target, false, clicks));
    if (clicks == 2)
        target.mouseDoubleClick(mouseEvent(target, true, clicks));
}

void checkRecycledCell()
{
    ui::BrowserTable browser;
    browser.setSize(640, 180);
    auto &table = control<juce::TableListBox>(browser, "library-results");
    library::Id changed{};
    browser.onFavorite = [&](library::Id id, bool favorited)
    {
        check(favorited, "new row is not yet a favorite");
        changed = id;
    };
    browser.show({{.key = 1, .title = "Pista anterior", .trackId = 21}}, false);
    auto *star = table.getCellComponent(ui::BrowserTable::favoriteStar, 0);
    check(star != nullptr, "create a favorites cell");
    star->mouseDown(mouseEvent(*star, true));
    browser.show({{.key = 2, .title = "Pista nueva", .trackId = 22}}, false);
    auto *recycled = table.getCellComponent(ui::BrowserTable::favoriteStar, 0);
    check(recycled == star, "new result reuses the pressed cell");
    recycled->mouseUp(mouseEvent(*recycled, false));
    check(changed == 0, "release after reusing the cell cannot change either track");
    recycled->mouseDown(mouseEvent(*recycled, true, 2));
    recycled->mouseUp(mouseEvent(*recycled, false, 2));
    recycled->mouseDoubleClick(mouseEvent(*recycled, true, 2));
    check(changed == 0, "second click on a recycled row cannot change the new track");
    check(recycled->keyPressed(juce::KeyPress{juce::KeyPress::spaceKey}) && changed == 22,
          "keyboard activation uses the cell's current track");
}

void checkScrolledFavorites()
{
    ui::BrowserTable browser;
    browser.setSize(900, 230);
    auto &table = control<juce::TableListBox>(browser, "library-results");
    std::vector<ui::BrowserRow> rows;
    for (int i = 1; i <= 160; ++i)
        rows.push_back({.key = i, .title = "Pista " + juce::String(i), .trackId = 500 + i});
    browser.show(rows, false);
    table.scrollToEnsureRowIsOnscreen(130);
    const auto scroll = browser.scrollY();
    auto *button =
        dynamic_cast<juce::Button *>(table.getCellComponent(ui::BrowserTable::favoriteStar, 130));
    check(button && scroll > 0 && browser.selected() == 0, "browse past the focused row");
    library::Id requested{};
    browser.onFavorite = [&](library::Id id, bool enabled) { requested = enabled ? id : 0; };
    auto &target = static_cast<juce::Component &>(*button);
    target.mouseDown(mouseEvent(target, true));
    target.mouseUp(mouseEvent(target, false));
    check(requested == 631 && !button->getToggleState(), "wait for catalog confirmation");
    browser.show(rows, true);
    auto *unchanged =
        dynamic_cast<juce::Button *>(table.getCellComponent(ui::BrowserTable::favoriteStar, 130));
    check(unchanged && !unchanged->getToggleState() && browser.scrollY() == scroll &&
              browser.selected() == 0,
          "a rejected edit keeps state, position and focus");
    rows[130].favorite = true;
    browser.show(std::move(rows), true);
    auto *saved =
        dynamic_cast<juce::Button *>(table.getCellComponent(ui::BrowserTable::favoriteStar, 130));
    check(saved && saved->getToggleState() && browser.scrollY() == scroll &&
              browser.selected() == 0,
          "a confirmed edit keeps position and focus");
}

void captureFavorites(Screen &screen)
{
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("favorite-screens");
    check(folder.createDirectory().wasOk(), "create favorite screenshot folder");
    for (const auto width : {960, 1280, 1920})
    {
        screen.browser.setSize(width, width == 960 ? 190 : 340);
        check(screen.star(0) && screen.star(0)->getToggleState() && screen.star(1) &&
                  !screen.star(1)->getToggleState(),
              "outlined and filled stars visible at each supported width");
        fixture::capture(screen.browser, folder, "favoritas-cabina-" + juce::String(width));
    }
    screen.browser.setSize(1280, 350);
    screen.button("library-fifths-toggle").onClick();
    screen.wait([&] { return screen.star(0) && screen.star(1); },
                "stars remain available with the fifths wheel");
    auto &header = screen.table.getHeader();
    const auto duration = header.getIndexOfColumnId(ui::BrowserTable::duration, true);
    check(duration >= 0 &&
              header.getColumnPosition(duration).getRight() <=
                  screen.table.getWidth() - screen.table.getViewport()->getScrollBarThickness(),
          "the duration column fits alongside the wheel and favorite stars at 1280");
    fixture::capture(screen.browser, folder, "favoritas-quintas");
    screen.button("library-fifths-toggle").onClick();

    screen.browser.setSize(1280, 460);
    screen.button("library-toggle").onClick();
    screen.wait(
        [&] { return screen.browser.expanded() && screen.star(0) && screen.star(0)->isVisible(); },
        "stars remain available in expanded library");
    fixture::capture(screen.browser, folder, "favoritas-biblioteca");
}

void checkSaving(Screen &screen, const juce::File &first, library::Id expectedId)
{
    screen.expectStars(0, 2);
    const auto ready = screen.session.load(audio::Deck::a, first);
    check(ready != 0, "load isolated silent track A");
    screen.browser.noteManualLoad(audio::Deck::a, first, ready);
    screen.wait(
        [&]
        {
            const auto name = screen.rowName(0);
            return name.contains("Deck A");
        },
        "show the A marker in the first row");
    screen.table.selectRow(1);
    auto &outer = dynamic_cast<ui::BrowserTable &>(*screen.table.getParentComponent());
    check(screen.table.keyPressed({'a', juce::ModifierKeys::commandModifier, 0}),
          "mark both tracks before clicking favorite");
    const auto marks = outer.marks();
    check(marks.size() == 2, "both paths are marked");
    clickStar(screen, 0);
    clickStar(screen, 0, 2);
    screen.expectStars(1, 2);
    check(screen.model.page.rows.front().id == expectedId && screen.star(0) &&
              screen.star(0)->getToggleState() && screen.rowName(0).contains("Deck A"),
          "star and A marker coexist on the clicked row");
    check(screen.table.getSelectedRow() == 1 && outer.marks() == marks,
          "clicking another row's star retains focus row and group marks");
    check(screen.session.loadGeneration(audio::Deck::a) == ready &&
              screen.session.loadGeneration(audio::Deck::b) == 0,
          "favorite click and double-click never request a deck load");
    const auto snapshot = screen.session.snapshot();
    check(!snapshot.decks[0].playRequested && !snapshot.decks[1].playRequested &&
              snapshot.decks[0].positionSeconds == 0. && snapshot.decks[1].positionSeconds == 0.,
          "marking a loaded track does not start or seek either deck");
    captureFavorites(screen);
}

void checkRemoving(Screen &screen, const std::array<library::Id, 2> &ids)
{
    screen.expectStars(1, 2);
    check(screen.star(0) && screen.star(0)->getToggleState(), "favorite survives a new browser");
    screen.openSource("Favoritas de prueba");
    screen.expectStars(1, 3);
    const auto &rows = screen.model.page.rows;
    check(rows[0].id == ids[1] && rows[2].id == ids[1] && rows[0].item != rows[2].item,
          "duplicate playlist rows refer to the same track but different items");
    // JUCE only creates accessibility handlers for components with a native peer.
    screen.browser.addToDesktop(juce::ComponentPeer::windowIsTemporary |
                                juce::ComponentPeer::windowIgnoresKeyPresses);
    auto *control = screen.star(2);
    check(control != nullptr, "duplicate row exposes its favorite button");
    auto *accessible = control->getAccessibilityHandler();
    check(accessible && accessible->getTitle().contains("Pista B") &&
              accessible->getCurrentState().isCheckable() &&
              !accessible->getCurrentState().isChecked() &&
              accessible->getActions().invoke(juce::AccessibilityActionType::toggle) &&
              !control->getToggleState(),
          "accessible toggle requests a change without anticipating the stored state");
    screen.browser.removeFromDesktop();
    screen.expectStars(2, 3);
    check(screen.star(0)->getToggleState() && screen.star(2)->getToggleState(),
          "both duplicates reflect the favorite state of the track");

    screen.openSource("Favoritas");
    screen.expectStars(2, 2);
    screen.table.selectRow(0);
    clickStar(screen, 0);
    screen.expectStars(1, 1);
    check(screen.table.getSelectedRow() == -1 && !screen.button("library-load-a").isEnabled(),
          "removing the selected favorite does not choose another track to load");
    clickStar(screen, 0, 2);
    check(screen.star(0)->getToggleState(), "second click leaves the replacement row starred");
    clickStar(screen, 0);
    screen.expectStars(0, 0);
    check(!screen.button("library-load-b").isEnabled() && screen.table.getSelectedRow() == -1 &&
              screen.session.loadGeneration(audio::Deck::a) == 0 &&
              screen.session.loadGeneration(audio::Deck::b) == 0,
          "removing every favorite leaves both decks idle");
}

void checkTemporary(Screen &screen, const juce::File &folder)
{
    screen.browser.openFolder(folder);
    screen.wait([&] { return screen.table.getNumRows() == 4; }, "show temporal tracks and folder");
    int disabledRows{};
    const auto browseModel = screen.table.getTableListBoxModel();
    for (int row = 0; row < screen.table.getNumRows(); ++row)
    {
        const auto title = browseModel->getCellTooltip(row, ui::BrowserTable::title);
        if (title.contains("Pendiente.wav") || title.contains("Subcarpeta"))
        {
            const auto *star = screen.star(row);
            check(!star || !star->isEnabled(), "unsaved track and folder cannot be favorited");
            ++disabledRows;
        }
    }
    check(disabledRows == 2 && screen.model.sources.total == 2,
          "recognize both non-catalog rows without importing them");
}
} // namespace

void checkFavorites()
{
    checkRecycledCell();
    checkScrolledFavorites();
    const FavoriteFiles files;
    const fixture::SilentFile first(files.root, "Pista A", 48000, 16);
    const fixture::SilentFile second(files.root, "Pista B", 48000, 16);
    const fixture::SilentFile temporary(files.root, "Pendiente", 48000, 16);
    check(files.root.getChildFile("Subcarpeta").createDirectory().wasOk(), "create test subfolder");
    const auto database = files.database();
    const auto ids = seed(database, {first.file, second.file});
    {
        Screen screen(files);
        checkSaving(screen, first.file, ids[0]);
    }
    Screen screen(files);
    checkRemoving(screen, ids);
    checkTemporary(screen, files.root);
}
