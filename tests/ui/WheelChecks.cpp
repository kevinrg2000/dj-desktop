#include "SilentCabin.h"
#include "app/LiveControls.h"
#include "features/library/TrackBrowser.h"
#include "infrastructure/MediaInfo.h"
#include "infrastructure/catalog/Catalog.h"
#include "ui/Cabin.h"

namespace
{
using namespace dj;
using fixture::check;

template <class Component> auto find(juce::Component &parent, const juce::String &id) -> Component &
{
    const auto visit = [&](const auto &self, juce::Component &component) -> juce::Component *
    {
        if (component.getComponentID() == id)
            return &component;
        for (auto *child : component.getChildren())
            if (auto *match = self(self, *child))
                return match;
        return nullptr;
    };
    auto *result = dynamic_cast<Component *>(visit(visit, parent));
    check(result != nullptr, "find JUCE fifths control");
    return *result;
}

struct WheelFixture
{
    juce::File directory = juce::File::getCurrentWorkingDirectory().getNonexistentChildFile(
        "fifths-wheel-fixture", {});
    WheelFixture() { check(directory.createDirectory().wasOk(), "create fifths fixtures"); }
    ~WheelFixture() { directory.deleteRecursively(); }
};

struct Seeds
{
    library::Track major;
    library::Id list{}, history{};
};

auto seed(const std::filesystem::path &path, const std::array<juce::File, 3> &files) -> Seeds
{
    library::Catalog catalog(path);
    std::vector<library::Track> tracks;
    for (const auto &file : files)
        tracks.push_back(library::inspect(file.getFullPathName().toStdString(), true));
    check(catalog.add(tracks) == 3, "store local fifths fixtures");
    constexpr std::array keys{0, 21, -1};
    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        tracks[i] = catalog.find(tracks[i].path).value();
        catalog.saveAnalysis(tracks[i],
                             {.frames = 2880000, .rate = 48000, .bpm100 = 12000, .key = keys[i]});
    }
    const auto list = catalog.create("Prueba de quintas");
    const auto history = catalog.startHistory(1000);
    for (int i = 0; i < 101; ++i)
        catalog.append(list, tracks[0].id);
    for (const auto &track : tracks)
        catalog.append(list, track.id);
    catalog.appendHistory(history, {tracks[0].id, tracks[0].revision}, 0, 2000);
    catalog.appendHistory(history, {tracks[0].id, tracks[0].revision}, 1, 3000);
    catalog.appendHistory(history, {tracks[2].id, tracks[2].revision}, 1, 4000);
    return {catalog.find(tracks[0].path).value(), list, history};
}

struct Rig
{
    std::unique_ptr<audio::test::TestBackend> backend =
        std::make_unique<audio::test::TestBackend>();
    const audio::test::Hardware &hardware = backend->hw;
    app::Session session{std::move(backend)};
    app::LiveControls live{session};
    ui::TrackBrowser browser;
    library::Library &model = browser.library();
    juce::TableListBox &table = find<juce::TableListBox>(browser, "library-results");
    juce::ListBox &origins = find<juce::ListBox>(browser, "library-sources");
    juce::TextEditor &search = find<juce::TextEditor>(browser, "library-search");
    ui::FifthsWheel &wheel = find<ui::FifthsWheel>(browser, "library-fifths-wheel");

    explicit Rig(const std::filesystem::path &database) : browser(session, database)
    {
        model.setLiveControls(live);
        browser.setSize(960, 570);
        browser.setDocked(true);
    }

    auto key(int tone) -> juce::Button &
    {
        return find<juce::Button>(wheel, "library-fifths-key-" + juce::String(tone));
    }

    void wait(const auto &condition, const char *action)
    {
        fixture::waitFor(
            &hardware, session,
            [&](const auto &view)
            {
                live.update(view);
                browser.show(view);
                return !model.searching && condition();
            },
            action);
    }

    void source(const juce::String &name)
    {
        auto *data = origins.getListBoxModel();
        for (int row = 0; row < data->getNumRows(); ++row)
        {
            if (data->getNameForRow(row).contains(name))
            {
                origins.selectRow(row);
                return;
            }
        }
        throw std::runtime_error("find fifths source");
    }
};

void checkToneColumn(const Rig &rig)
{
    const auto &header = rig.table.getHeader();
    const auto index = header.getIndexOfColumnId(ui::BrowserTable::key, true);
    check(index >= 0 && header.getColumnPosition(index).getRight() <= rig.table.getWidth(),
          "show the entire tone column alongside the fifths wheel");
}

void checkPlacement(Rig &rig)
{
    checkToneColumn(rig);
    check(ui::toneName(1) == juce::String::fromUTF8("Re♭ mayor") &&
              ui::toneName(22) == juce::String::fromUTF8("Si♭ menor") &&
              ui::toneName(15) == juce::String::fromUTF8("Re♯ menor") &&
              ui::toneName(20) == juce::String::fromUTF8("Sol♯ menor"),
          "spell tonalities as drawn in the approved fifths diagram");
    for (int note = 0; note < 24; ++note)
    {
        const auto position = library::fifthsPosition(note);
        check(position && library::keyAtFifthsPosition(*position) == note,
              "all twenty-four fifths positions invert");
        auto &sector = rig.key(note);
        const auto centre = sector.getBounds().getCentre();
        check(rig.wheel.getComponentAt(centre) == &sector &&
                  sector.getTitle().startsWith(ui::toneName(note)),
              "JUCE wedge is identifiable and clickable near its centre");
    }
    check(!library::fifthsPosition(-1) && !library::fifthsPosition(24),
          "invalid key never maps to Do mayor");
    juce::Component &top = rig.key(0);
    check(top.keyPressed(juce::KeyPress{juce::KeyPress::rightKey}) &&
              rig.key(7).getWantsKeyboardFocus(),
          "keyboard walks clockwise by fifths");
    juce::Component &next = rig.key(7);
    check(next.keyPressed(juce::KeyPress{juce::KeyPress::downKey}) &&
              rig.key(16).getWantsKeyboardFocus(),
          "keyboard changes to the relative minor");
}

void checkCatalogue(Rig &rig)
{
    rig.source("Prueba de quintas");
    rig.wait(
        [&]
        {
            return rig.model.page.total == 104 && rig.model.page.offset == 0 &&
                   rig.table.getTableListBoxModel()->getNumRows() == 104;
        },
        "load every occurrence of the playlist");
    find<juce::Button>(rig.browser, "library-fifths-toggle").onClick();
    check(!rig.browser.expanded(), "opening Quintas leaves the dock in place");
    find<juce::Button>(rig.browser, "library-toggle").onClick();
    rig.wait([&] { return rig.model.page.tones.keys[0] == 102; },
             "count every playlist occurrence");
    checkPlacement(rig);
    rig.table.selectRow(99);
    rig.browser.browse(2);
    check(rig.table.getSelectedRow() == 101 && !rig.model.searching,
          "browse to a repeated track beyond row 100");
    const auto occurrence = rig.model.page.rows.at(101).item;
    check(occurrence != rig.model.page.rows[100].item &&
              rig.model.page.rows[101].id == rig.model.page.rows[100].id,
          "distinguish adjacent occurrences of the same title");
    juce::Component &minor = rig.key(21);
    check(minor.keyPressed(juce::KeyPress{juce::KeyPress::returnKey}),
          "activate a fifths sector with Return");
    rig.wait([&] { return rig.model.page.total == 1; }, "filter only the exact relative minor");
    check(rig.key(21).getToggleState() && rig.model.page.tones.keys[0] == 102,
          "retain full origin counts after filtering");
    auto &selected = find<juce::Label>(rig.wheel, "library-fifths-selection");
    check(selected.getText() == ui::toneName(21), "show focused song in wheel centre");
    check(!find<juce::Button>(rig.browser, "library-item-up").isVisible(),
          "filtered list omits reorder action");
    rig.browser.keyPressed(juce::KeyPress{juce::KeyPress::escapeKey});
    rig.wait([&] { return rig.model.page.offset == 0 && rig.model.page.total == 104; },
             "clearing tone restores the whole playlist");
    check(rig.table.getSelectedRow() == 101 && rig.model.page.rows.at(101).item == occurrence,
          "clearing tone restores the exact repeated occurrence");

    auto &header = rig.table.getHeader();
    header.setSortColumnId(ui::BrowserTable::title, false);
    // Deliver the asynchronous header event in the headless fixture.
    rig.table.getTableListBoxModel()->sortOrderChanged(header.getSortColumnId(),
                                                       header.isSortedForwards());
    rig.wait([&] { return rig.table.getSelectedRow() == 103; },
             "sort moves the selected occurrence without losing its identity");
    check(rig.model.page.rows.at(103).item == occurrence, "sort retains the exact duplicate");

    rig.search.setText("Alfa", false);
    rig.search.onTextChange();
    rig.wait([&] { return rig.model.page.total == 1 && rig.model.page.tones.keys[0] == 1; },
             "the global search counts Alfa once across repeated playlist occurrences");
    const auto selectedOrigin = [&]
    { return rig.origins.getListBoxModel()->getNameForRow(rig.origins.getSelectedRow()); };
    check(selectedOrigin().startsWith("Todas") && rig.model.page.rows.at(0).item == 0,
          "search from a playlist switches to the global catalog");
    juce::Component &empty = rig.key(7);
    check(empty.keyPressed(juce::KeyPress{juce::KeyPress::spaceKey}),
          "activate a zero-count fifths sector with Space");
    rig.wait([&] { return rig.model.page.total == 0; }, "zero-count wedge filters to no results");
    rig.search.setText("ALFA", false);
    rig.search.onTextChange();
    rig.wait([&] { return rig.model.page.total == 0 && rig.model.page.tones.keys[0] == 1; },
             "changing global search text preserves the active tone filter");
    check(rig.key(7).getToggleState(), "the same fifths sector remains selected");
    find<juce::Button>(rig.wheel, "library-fifths-all").onClick();
    rig.wait([&] { return rig.model.page.total == 1; }, "all tones preserve search text");
    check(rig.search.getText() == "ALFA" && rig.table.getTableListBoxModel()->getNumRows() == 1,
          "clearing tone leaves the search and all of its rows intact");
    rig.search.setText({}, false);
    rig.search.onTextChange();
    rig.wait([&] { return rig.model.page.total == 104 && rig.model.page.tones.keys[0] == 102; },
             "clearing global search restores every playlist occurrence");
    check(selectedOrigin().startsWith("Prueba de quintas") && rig.table.getSelectedRow() == 103 &&
              rig.model.page.rows.at(103).item == occurrence,
          "restoring the sorted playlist selects the exact original occurrence");
    for (const int width : {1100, 1120, 1199, 1280, 960})
    {
        rig.browser.setSize(width, 570);
        const auto &manage = find<juce::Button>(rig.browser, "library-manage");
        check(manage.isVisible() && manage.getWidth() >= 128 && rig.search.getWidth() >= 76,
              "playlist management and search fit together with fifths open");
    }
    rig.table.deselectAllRows();
    rig.search.setText("Alfa", false);
    rig.search.onTextChange();
    rig.wait([&] { return rig.model.page.total == 1; }, "search without an initial selection");
    rig.search.setText({}, false);
    rig.search.onTextChange();
    rig.wait([&] { return rig.model.page.total == 104; }, "restore the playlist without a target");
    const auto generation = rig.session.loadGeneration(audio::Deck::a);
    rig.browser.load(audio::Deck::a);
    check(rig.table.getSelectedRow() == -1 &&
              rig.session.loadGeneration(audio::Deck::a) == generation,
          "missing return identity cannot arm Load on the first playlist item");
    rig.source("Historial");
    rig.wait([&] { return rig.model.page.total == 3; }, "switch to stored play history");
    checkToneColumn(rig);
    check(rig.table.getHeader().getColumnWidth(ui::BrowserTable::historyTime) >= 78,
          "full history timestamp fits beside the tone column");
    rig.search.setText("Alfa", false);
    rig.search.onTextChange();
    rig.wait([&] { return rig.model.page.total == 2; }, "filter history by text");
    const auto &sessionSelector = find<juce::Button>(rig.browser, "library-history-session");
    check(sessionSelector.isVisible() && sessionSelector.getButtonText().startsWith("2 ") &&
              sessionSelector.getTitle().startsWith("2 "),
          "history selector exposes the filtered count instead of all three entries");
    const auto &history = find<juce::Button>(rig.browser, "library-history-toggle");
    check(history.isVisible() && history.getWidth() >= 157,
          "session history control fits with fifths at minimum width");
    rig.search.clear();
    rig.search.onTextChange();
    rig.wait([&] { return rig.model.page.total == 3; }, "restore all history rows");
    check(rig.model.page.tones.keys[0] == 2 && rig.model.page.tones.unknown == 1,
          "count repeated history appearances and unknown key separately");
    find<juce::Button>(rig.wheel, "library-fifths-unknown").onClick();
    rig.wait([&] { return rig.model.page.total == 1; }, "filter history by unknown key");
    check(sessionSelector.getButtonText().startsWith("1 "), "history count follows tone filters");
    rig.source("Todas");
    rig.wait([&] { return rig.model.page.total == 1 && rig.model.page.tones.keys[21] == 1; },
             "carry the selected tone to a new origin");
    find<juce::Button>(rig.wheel, "library-fifths-all").onClick();
    rig.wait([&] { return rig.model.page.total == 3; }, "clear and count all catalogue tracks");
}

void checkDecks(Rig &rig, const Seeds &seeds, const juce::File &file)
{
    auto &status = find<juce::Label>(rig.wheel, "library-fifths-deck-b");
    check(status.getText().contains(juce::String::fromUTF8("Vacío")) &&
              !rig.key(0).getTitle().contains("Deck B"),
          "an empty deck has no effective tone or fallback marker");
    const auto a = rig.session.load(audio::Deck::a, file, seeds.major);
    const auto b = rig.session.load(audio::Deck::b, file, seeds.major);
    check(a && b, "load fixture into both real deck models");
    rig.wait(
        [&]
        {
            return rig.key(0).getTitle().contains("Deck A") &&
                   rig.key(0).getTitle().contains("Deck B");
        },
        "show independent markers in same sector");
    if (rig.live.decks[1].sound.keyLock)
    {
        rig.live.dispatch("b.keyLock", 1.F);
        rig.live.dispatch("b.keyLock", 0.F);
    }
    rig.live.dispatch("b.pitch", .875F);
    rig.wait([&] { return rig.key(1).getTitle().contains("Deck B"); },
             "move effective deck key up one semitone");
    rig.live.dispatch("b.pitch", .625F);
    rig.wait([&] { return status.getText().contains("Entre tonos"); }, "mark uncertain pitch");
    check(!rig.key(0).getTitle().contains("Deck B") && !rig.key(1).getTitle().contains("Deck B"),
          "do not mark an exact sector for uncertain pitch");
    rig.live.dispatch("b.keyLock", 1.F);
    rig.live.dispatch("b.keyLock", 0.F);
    rig.wait([&] { return rig.key(0).getTitle().contains("Deck B"); }, "respect key lock");
    rig.browser.setDeckColours({4, 2});
    const auto after = rig.session.snapshot();
    check(after.decks[0].loadGeneration == a && after.decks[1].loadGeneration == b &&
              !after.decks[0].playRequested && !after.decks[1].playRequested &&
              after.decks[0].positionSeconds == 0. && after.decks[1].positionSeconds == 0.,
          "wheel and theme exploration leave transport unchanged");
}

void checkTemporary(Rig &rig, const juce::File &directory)
{
    rig.browser.openFolder(directory);
    rig.wait([&]
             { return rig.table.getNumRows() == 3 && rig.key(0).getTitle().contains("1 pista"); },
             "read tonal counts only for the temporary folder");
    rig.key(21).onClick();
    rig.wait([&] { return rig.table.getNumRows() == 1; }, "filter temporary tracks by exact tone");
    rig.search.setText("Alfa", false);
    rig.search.onTextChange();
    rig.wait([&] { return rig.table.getNumRows() == 0; },
             "combine text and tone in temporary scope");
    find<juce::Button>(rig.wheel, "library-fifths-all").onClick();
    rig.wait([&] { return rig.table.getNumRows() == 1; }, "return to temporary text results");
}

void checkDockedWheel(Rig &rig, const std::filesystem::path &path, const juce::File &gallery)
{
    ui::Cabin cabin(rig.session, false, path);
    auto &wheel = find<ui::FifthsWheel>(cabin, "library-fifths-wheel");
    auto &browser = dynamic_cast<ui::TrackBrowser &>(*wheel.getParentComponent());
    auto &toggle = find<juce::Button>(browser, "library-fifths-toggle");
    auto &table = find<juce::TableListBox>(browser, "library-results");
    auto &expand = find<juce::Button>(browser, "library-toggle");
    const auto parts = std::array{
        &find<juce::Component>(cabin, "deck-a"),
        &find<juce::Component>(cabin, "deck-b"),
        find<juce::Component>(cabin, "crossfader").getParentComponent(),
        &find<juce::Component>(cabin, "wave-detail-a"),
        &find<juce::Component>(cabin, "wave-detail-b"),
    };
    const auto wait = [&](const auto &condition, const char *name)
    {
        fixture::waitFor(
            &rig.hardware, rig.session,
            [&](const auto &view)
            {
                browser.show(view);
                return !browser.library().searching && condition();
            },
            name);
    };
    cabin.setSize(960, 660);
    wait([&] { return table.getNumRows() == 3; }, "dock shows all three fifths fixtures");
    for (const auto &[width, height] : {std::pair{960, 660}, {1280, 800}, {1920, 1080}})
    {
        cabin.setSize(width, height);
        const auto layout = [&](auto *part)
        { return cabin.getLocalArea(part, part->getLocalBounds()); };
        std::array<juce::Rectangle<int>, parts.size()> original{};
        std::ranges::transform(parts, original.begin(), layout);
        const auto name = "quintas-cabina-" + juce::String(width);
        const auto scale = width == 1920 ? 2 : 1;
        fixture::capture(cabin, gallery, name + "-cerrado", scale);
        toggle.onClick();
        wait([&] { return table.getNumRows() == 3; }, "settle the dock while the wheel is open");
        check(wheel.isVisible() && !browser.expanded() &&
                  layout(&wheel).getRight() == layout(&table).getX(),
              "show the wheel inside the dock beside the table");
        for (std::size_t i = 0; i < parts.size(); ++i)
            check(parts[i]->isVisible() && layout(parts[i]) == original[i],
                  "opening Quintas retains deck, mixer and waveform bounds");
        for (int tone = 0; tone < 24; ++tone)
        {
            auto &sector = find<juce::Button>(wheel, "library-fifths-key-" + juce::String(tone));
            const auto centre = sector.getBounds().getCentre();
            check(wheel.getComponentAt(centre) == &sector &&
                      wheel.getLocalBounds().contains(centre),
                  "all wheel sectors are clickable in the short dock");
        }
        fixture::capture(cabin, gallery, name + "-abierto", scale);
        toggle.onClick();
        check(!wheel.isVisible() && !browser.expanded(), "close only Quintas");
    }

    rig.session.play(audio::Deck::a);
    wait([&] { return rig.session.snapshot().decks[0].playRequested; },
         "start the silent track before filtering");
    const auto playingFrom = rig.session.snapshot().decks[0].positionSeconds;
    toggle.onClick();
    find<juce::Button>(wheel, "library-fifths-key-21").onClick();
    wait([&] { return table.getNumRows() == 1; }, "filter the dock by the exact tone");
    const auto playing = rig.session.snapshot().decks[0];
    check(playing.state == audio::State::playing && playing.positionSeconds > playingFrom,
          "filtering through Quintas leaves the playing deck running");
    rig.session.pause(audio::Deck::a);
    fixture::renderSilentBlock(rig.hardware);
    expand.onClick();
    check(browser.expanded() && wheel.isVisible(), "allow manual expansion from the open wheel");
    expand.onClick();
    check(!browser.expanded() && wheel.isVisible() && table.getNumRows() == 1,
          "restoring the cabin keeps the wheel and its filter");
    find<juce::Button>(wheel, "library-fifths-all").onClick();
    wait([&] { return table.getNumRows() == 3; }, "clear tone without expanding the library");
    std::cout << "PASS: Fifths wheel in the dock keeps the cabin visible and its bounds fixed\n";
}
} // namespace

void checkFifthsWheel()
{
    const WheelFixture isolated;
    const fixture::SilentFile major(isolated.directory, "Alfa", 48000, 16);
    const fixture::SilentFile minor(isolated.directory, "Beta", 48000, 16);
    const fixture::SilentFile unknown(isolated.directory, "Gamma", 48000, 16);
    const auto path =
        isolated.directory.getChildFile("catalog.sqlite3").getFullPathName().toStdString();
    const auto seeds = seed(path, {major.file, minor.file, unknown.file});
    Rig rig(path);
    rig.wait([&] { return rig.model.ready; }, "open fifths catalogue");
    checkCatalogue(rig);
    checkDecks(rig, seeds, major.file);
    const auto mark = juce::String::fromUTF8("Analizada por DJ Desktop");
    auto *rows = rig.table.getTableListBoxModel();
    check(rows && rig.table.getListBoxModel()->getNameForRow(1).contains(mark) &&
              rows->getCellTooltip(1, ui::BrowserTable::title).contains(mark),
          "measurement is accessible by name and tooltip after reopening");
    rig.browser.setDeckColours({});
    rig.table.selectRow(1);
    check(find<juce::Label>(rig.wheel, "library-fifths-selection").getText() == ui::toneName(21),
          "capture the current tonal selection in the default palette");
    const auto gallery =
        juce::File::getCurrentWorkingDirectory().getChildFile("fifths-wheel-screens");
    check(gallery.createDirectory().wasOk(), "create fifths screenshots");
    checkDockedWheel(rig, path, gallery);
    fixture::capture(rig.browser, gallery, "quintas-960");
    rig.browser.setSize(960, 494);
    fixture::capture(rig.browser, gallery, "quintas-compacta");
    rig.browser.setSize(1280, 690);
    fixture::capture(rig.browser, gallery, "quintas-1280");
    rig.browser.setSize(1920, 920);
    fixture::capture(rig.browser, gallery, "quintas-1920", 2);
    const WheelFixture separate;
    const fixture::SilentFile outside(separate.directory, "Outside", 48000, 16);
    rig.browser.openFolder(separate.directory);
    rig.wait(
        [&]
        {
            return rig.table.getNumRows() == 1 &&
                   rig.table.getListBoxModel()->getNameForRow(0).contains("Outside");
        },
        "open a separate folder without saving it");
    rig.table.selectRow(0);
    rig.search.setText("lfa", false);
    rig.search.onTextChange();
    rig.wait(
        [&]
        {
            return rig.model.page.total == 1 && rig.table.getNumRows() == 1 &&
                   rig.table.getListBoxModel()->getNameForRow(0).contains("Alfa");
        },
        "search for an internal fragment outside the current folder");
    fixture::capture(rig.browser, gallery, "busqueda-global");
    rig.search.setText({}, false);
    rig.search.onTextChange();
    rig.wait(
        [&]
        {
            return rig.model.sources.total == 3 && rig.table.getSelectedRow() == 0 &&
                   rig.table.getListBoxModel()->getNameForRow(0).contains("Outside");
        },
        "restore the unsaved folder and its selection without importing the file");
    checkTemporary(rig, isolated.directory);
}
