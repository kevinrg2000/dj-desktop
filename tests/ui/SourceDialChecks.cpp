#include "SilentCabin.h"
#include "features/library/TrackBrowser.h"
#include "infrastructure/MediaInfo.h"
#include "infrastructure/catalog/Catalog.h"

namespace
{
using dj::audio::Deck;
using dj::audio::State;
using dj::fixture::check;
using dj::fixture::SilentFile;

struct Workspace
{
    juce::File folder = juce::File::getCurrentWorkingDirectory().getNonexistentChildFile(
        "source-dial", juce::String{});
    Workspace() { check(folder.createDirectory().wasOk(), "create source dial workspace"); }
    ~Workspace() { folder.deleteRecursively(); }
};

template <typename Control>
auto findControl(juce::Component &component, const juce::String &id) -> Control *
{
    if (component.getComponentID() == id)
        return dynamic_cast<Control *>(&component);
    for (auto *child : component.getChildren())
        if (auto *found = findControl<Control>(*child, id))
            return found;
    return nullptr;
}

void seed(const std::filesystem::path &path, const juce::File &track)
{
    dj::library::Catalog catalog(path);
    const auto reference = dj::library::inspect(track.getFullPathName().toStdString(), true);
    check(reference.status == dj::library::Status::available, "silent track is indexable");
    check(catalog.add({reference}) == 1, "add one reference to catalog");
    check(catalog.create("Preparación") > 0, "add playlist between sidebar headings");
}

struct Rig
{
    std::unique_ptr<dj::audio::test::TestBackend> backend =
        std::make_unique<dj::audio::test::TestBackend>();
    const dj::audio::test::Hardware &hardware = backend->hw;
    dj::app::Session session{std::move(backend)};
    dj::ui::TrackBrowser browser;

    explicit Rig(const std::filesystem::path &path) : browser(session, path)
    {
        browser.setDocked(true);
        browser.setSize(1280, 241);
    }

    auto wait(const auto &condition, const char *description) -> dj::app::ViewState
    {
        return dj::fixture::waitFor(
            &hardware, session,
            [&](const auto &view)
            {
                browser.show(view);
                return condition(view);
            },
            description);
    }
};

void selectSavedFolder(Rig &rig, juce::ListBox &sources, juce::TableListBox &table,
                       const juce::File &folder)
{
    const auto selected = [&]
    { return sources.getListBoxModel()->getNameForRow(sources.getSelectedRow()); };
    rig.browser.browse(-1);
    rig.browser.browse(-100);
    rig.browser.browse(1);
    check(selected().startsWith("Todas"), "turning through first song keeps catalog selected");
    rig.browser.pressBrowse(true);
    check(selected().startsWith("Todas"), "shifted press picks current sidebar source");
    rig.browser.browse(1);
    check(selected().startsWith("Favoritas"), "one source per dial step");
    rig.browser.browse(1);
    check(selected().startsWith(juce::String::fromUTF8("A continuación")),
          "queue appears after favorites on the source dial");
    rig.browser.browse(1);
    check(selected().startsWith("Por revisar"), "issues follow the queue");
    rig.browser.browse(1);
    check(selected().startsWith("Historial") && !rig.browser.library().activeHistory(),
          "history follows issues and browsing never opts in");
    rig.browser.browse(1);
    check(selected().startsWith(juce::String::fromUTF8("Preparación")),
          "dial skips playlist heading");
    rig.browser.browse(1);
    check(selected().startsWith(folder.getFileName()), "dial skips folder heading");
    rig.browser.browse(-1);
    check(selected().startsWith(juce::String::fromUTF8("Preparación")), "reverse skips headings");
    rig.browser.browse(200);
    check(selected().startsWith(folder.getFileName()), "large step clamps at last source");
    check(table.getTableListBoxModel()->getNumRows() == 1,
          "source cursor has not changed the catalog page");
    rig.browser.load(Deck::a);
    check(rig.session.loadGeneration(Deck::a) == 0,
          "load cannot act on old page while browsing sources");
    rig.browser.pressBrowse();
}

void checkSavedFolderFlow(Rig &rig, juce::ListBox &sources, juce::TableListBox &table,
                          const juce::File &folder, const juce::File &onlyLocal)
{
    selectSavedFolder(rig, sources, table, folder);
    rig.wait([&](const auto &) { return table.getTableListBoxModel()->getNumRows() == 2; },
             "one Browse press explores saved folder, including unindexed tracks");
    const auto openRow = sources.getSelectedRow();
    const auto openLabel = [&] { return sources.getListBoxModel()->getNameForRow(openRow); };
    check(openLabel().startsWith(folder.getFileName()) && openLabel().endsWith(", carpeta abierta"),
          "opening a saved path highlights its folder instead of the temporary alias");
    const auto output = juce::File::getCurrentWorkingDirectory().getChildFile("folder-screens");
    check(output.createDirectory().wasOk(), "open folder gallery");
    dj::fixture::capture(rig.browser, output, "carpeta-activa");
    const auto catalogCount = rig.browser.library().sources.total;
    check(catalogCount == 1, "opening folder leaves catalog references intact");
    check(rig.session.loadGeneration(Deck::a) == 0 && rig.session.loadGeneration(Deck::b) == 0,
          "navigation alone has not loaded either deck");
    rig.browser.browse(1);
    rig.browser.pressBrowse();
    check(dj::fixture::trackTitle(table.getTableListBoxModel()->getCellTooltip(
              table.getSelectedRow(), dj::ui::BrowserTable::title)) == onlyLocal.getFileName(),
          "Browse press on a track leaves it selected");
    check(rig.session.loadGeneration(Deck::b) == 0, "Browse press on a track leaves deck empty");
    rig.browser.load(Deck::b);
    rig.wait(
        [&](const auto &view)
        {
            return view.engine.decks[1].state == State::ready && view.tracks[1].file == onlyLocal &&
                   !view.engine.decks[1].playRequested;
        },
        "Load B accepts the unindexed track without playing it");
    rig.browser.browse(-1);
    rig.browser.browse(-1);
    rig.browser.browse(-5);
    rig.browser.browse(1);
    check(table.getSelectedRow() == 1,
          "saved folder stays in tracks after reversing past row zero");
    rig.browser.pressBrowse(true);
    rig.browser.browse(-6);
    check(sources.getListBoxModel()->getNameForRow(sources.getSelectedRow()).startsWith("Todas"),
          "explicit source selection reaches catalog without filesystem ascent");
    check(openLabel().endsWith(", carpeta abierta") && openRow != sources.getSelectedRow(),
          "browsing sources preserves the actual open folder");
    const auto catalogRow = sources.getSelectedRow();
    sources.getListBoxModel()->returnKeyPressed(catalogRow);
    rig.wait([&](const auto &) { return table.getTableListBoxModel()->getNumRows() == 1; },
             "Return on sidebar selection restores catalog");
    check(rig.browser.library().sources.total == catalogCount, "temporary file never imported");
}
void checkPreparationRows()
{
    using Table = dj::ui::BrowserTable;
    const Workspace box;
    const SilentFile first(box.folder, "01 First", 48000, 16);
    const SilentFile second(box.folder, "02 Second", 48000, 16);
    const SilentFile last(box.folder, "03 Unknown", 48000, 16);
    const auto utf8 = box.folder.getChildFile("test.sqlite3").getFullPathName().toStdString();
    const std::filesystem::path db{std::u8string(utf8.begin(), utf8.end())};
    {
        dj::library::Catalog catalog(db);
        const auto seedRow = [&](const juce::File &file, int bpm, int key, double gain)
        {
            const auto path = file.getFullPathName().toStdString();
            check(catalog.add({dj::library::inspect(path, true)}) == 1, "add a silent reference");
            dj::library::Analysis data;
            data.frames = 48000 * 60;
            data.rate = 48000;
            data.bpm100 = bpm;
            data.key = key;
            data.gainDb = gain;
            catalog.saveAnalysis(catalog.find(path).value(), data);
        };
        seedRow(first.file, 12800, 21, -2.3);
        seedRow(second.file, 9600, 0, 1.2);
        seedRow(last.file, 0, -1, 0.);
    }
    Rig rig(db);
    auto *table = findControl<juce::TableListBox>(rig.browser, "library-results");
    check(table != nullptr, "actual preparation table");
    auto &header = table->getHeader();
    auto &model = *table->getTableListBoxModel();
    const auto cell = [&](int row, int column) { return model.getCellTooltip(row, column); };
    rig.wait([&](const auto &)
             { return model.getNumRows() == 3 && !rig.browser.library().analyzing; },
             "stored analysis visible");
    check(header.getSortColumnId() == Table::bpm && header.isSortedForwards() &&
              cell(0, Table::bpm) == "96,00" && cell(1, Table::bpm) == "128,00",
          "default numerical BPM ascending");
    check(cell(1, Table::key) == "La m" && cell(0, Table::gain) == "+1,2" &&
              cell(1, Table::gain) == "-2,3",
          "tone and signed gain values");
    table->selectRow(1);
    const auto order = [&](int column, bool ascending, int index)
    {
        header.setSortColumnId(column, ascending);
        model.sortOrderChanged(column, ascending);
        rig.wait(
            [&](const auto &)
            {
                return !rig.browser.library().searching && table->getSelectedRow() == index &&
                       cell(index, Table::key) == "La m";
            },
            "sort preserves selected track");
    };
    check(header.keyPressed(juce::KeyPress{juce::KeyPress::rightKey}) &&
              header.keyPressed(juce::KeyPress{juce::KeyPress::returnKey}) &&
              header.getSortColumnId() == Table::title,
          "keyboard selects and activates a header");
    model.sortOrderChanged(header.getSortColumnId(), header.isSortedForwards());
    rig.wait([&](const auto &)
             { return !rig.browser.library().searching && table->getSelectedRow() == 0; },
             "keyboard sort preserves selected song");
    check(header.keyPressed(juce::KeyPress{juce::KeyPress::spaceKey}) && !header.isSortedForwards(),
          "space reverses the selected header");
    model.sortOrderChanged(header.getSortColumnId(), header.isSortedForwards());
    rig.wait([&](const auto &)
             { return !rig.browser.library().searching && table->getSelectedRow() == 2; },
             "reversed keyboard sort preserves song");
    order(Table::bpm, false, 0);
    check(cell(2, Table::bpm) == juce::String::fromUTF8("—"), "missing tempo last either way");
    order(Table::key, true, 1);
    order(Table::gain, true, 0);
    order(Table::bpm, true, 1);
    rig.browser.load(Deck::a);
    rig.wait([&](const auto &v)
             { return v.tracks[0].file == first.file && v.engine.decks[0].state == State::ready; },
             "Load uses the sorted track identity");
    const auto output = juce::File::getCurrentWorkingDirectory().getChildFile("folder-screens");
    check(output.createDirectory().wasOk(), "screens folder");
    for (const auto size : {juce::Point<int>{960, 185}, {1280, 241}, {1920, 356}})
    {
        rig.browser.setSize(size.x, size.y);
        dj::fixture::capture(rig.browser, output, "sorted-" + juce::String(size.x));
    }
}
} // namespace

void checkSourceDial()
{
    checkPreparationRows();
    const Workspace box;
    const auto folder = box.folder.getChildFile("Carpeta USB");
    check(folder.createDirectory().wasOk(), "create folder listed in catalog");
    const SilentFile indexed(folder, juce::String::fromUTF8("01 Catálogo"), 48000, 16);
    const SilentFile onlyLocal(folder, "02 Pista local", 48000, 16);
    const auto utf8 = box.folder.getChildFile("test.sqlite3").getFullPathName().toStdString();
    const std::filesystem::path db{std::u8string(utf8.begin(), utf8.end())};
    seed(db, indexed.file);

    Rig rig(db);
    auto *sources = findControl<juce::ListBox>(rig.browser, "library-sources");
    auto *table = findControl<juce::TableListBox>(rig.browser, "library-results");
    check(sources && table, "find actual library controls");
    rig.wait(
        [&](const auto &)
        {
            return rig.browser.library().ready &&
                   table->getTableListBoxModel()->getNumRows() == 1 &&
                   sources->getListBoxModel()->getNumRows() == 9 &&
                   sources->getListBoxModel()->getNameForRow(2).startsWith(
                       juce::String::fromUTF8("A continuación"));
        },
        "prepare catalog and saved origins");
    checkSavedFolderFlow(rig, *sources, *table, folder, onlyLocal.file);
    std::cout << "PASS: Browse source dial, saved folder exploration, Return and explicit Load B\n";
}
