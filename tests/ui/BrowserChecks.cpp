#include "../audio/devices/TestBackend.h"
#include "BrowserMenuFixture.h"
#include "SilentCabin.h"
#include "app/LiveControls.h"
#include "features/library/TrackBrowser.h"
#include "infrastructure/MediaInfo.h"
#include "infrastructure/catalog/Catalog.h"

#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <thread>

namespace
{
using dj::audio::Deck;
using dj::audio::State;

void expect(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}

struct TestFolder
{
    juce::File file = juce::File::getCurrentWorkingDirectory().getNonexistentChildFile(
        "browser-check", juce::String{});
    TestFolder() { expect(file.createDirectory().wasOk(), "create browser fixture folder"); }
    ~TestFolder() { file.deleteRecursively(); }
};

constexpr int kRate = 48000;
constexpr int kFrames = 8192;

void putSilentWav(const juce::File &file, int frames = kFrames)
{
    juce::FileOutputStream output(file);
    expect(output.openedOk(), "open browser WAV fixture");
    const auto bytes = frames * 2;
    expect(output.write("RIFF", 4) && output.writeInt(bytes + 36) && output.write("WAVEfmt ", 8) &&
               output.writeInt(16) && output.writeShort(1) && output.writeShort(1) &&
               output.writeInt(kRate) && output.writeInt(kRate * 2) && output.writeShort(2) &&
               output.writeShort(16) && output.write("data", 4) && output.writeInt(bytes) &&
               output.writeRepeatedByte(0, static_cast<std::size_t>(bytes)),
           "write silent browser fixture");
}

template <typename Component> auto childOf(dj::ui::TrackBrowser &browser) -> Component &
{
    for (auto *child : browser.getChildren())
    {
        if (auto *result = child->findChildWithID("library-results"))
            if (auto *typed = dynamic_cast<Component *>(result))
                return *typed;
        if (auto *typed = dynamic_cast<Component *>(child))
            return *typed;
    }
    throw std::runtime_error("browser control not found");
}

struct BrowserFixture
{
    std::unique_ptr<dj::audio::test::TestBackend> backend =
        std::make_unique<dj::audio::test::TestBackend>();
    dj::audio::test::Hardware &hardware = backend->hw;
    dj::app::Session session{std::move(backend)};
    dj::ui::TrackBrowser browser{session};

    auto tick() -> dj::app::ViewState
    {
        std::array<float, 128> left{}, right{};
        std::array<float *, 2> channels{left.data(), right.data()};
        expect(hardware.callback != nullptr, "browser test backend open");
        hardware.callback->audioDeviceIOCallbackWithContext(nullptr, 0, channels.data(), 2, 128,
                                                            {});
        const auto silent = [](float value) { return value == 0.0F; };
        expect(std::ranges::all_of(left, silent) && std::ranges::all_of(right, silent),
               "browser test output is silent");
        auto view = session.poll();
        browser.show(view);
        return view;
    }

    void waitFor(const auto &condition, const char *message)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        do
        {
            if (condition(tick()))
                return;
            std::this_thread::yield();
        } while (std::chrono::steady_clock::now() < deadline);
        throw std::runtime_error(message);
    }

    void waitReady(const juce::File &file, int frames = kFrames,
                   std::uint64_t expectedGeneration = 0, Deck deck = Deck::a)
    {
        const auto index = static_cast<std::size_t>(deck);
        waitFor(
            [&](const auto &view)
            {
                return view.engine.decks[index].state == State::ready &&
                       view.engine.decks[index].durationSeconds ==
                           static_cast<double>(frames) / kRate &&
                       !view.tracks[index].loading &&
                       view.tracks[index].name == file.getFileName() &&
                       (expectedGeneration == 0 ||
                        view.tracks[index].generation == expectedGeneration);
            },
            "load browser selection without starting playback");
    }

    auto manualLoad(Deck deck, const juce::File &file) -> std::uint64_t
    {
        const auto generation = session.load(deck, file);
        expect(generation != 0, "manual browser fixture load accepted");
        browser.noteManualLoad(deck, file, generation);
        return generation;
    }
};

void checkDockedDrag()
{
    struct Host final : juce::Component, juce::DragAndDropContainer
    {
    } host;
    const TestFolder folder;
    const auto file = folder.file.getChildFile("Dragged.wav");
    const auto alternate = folder.file.getChildFile("Second.wav");
    putSilentWav(file);
    putSilentWav(alternate);
    BrowserFixture test;
    auto &browser = test.browser;
    host.addAndMakeVisible(browser);
    browser.setDocked(true);
    browser.setSize(960, 185);
    browser.openFolder(folder.file);
    auto &table = childOf<juce::TableListBox>(browser);
    test.waitFor([&](const auto &) { return table.getTableListBoxModel()->getNumRows() == 2; },
                 "find docked drag fixtures");
    juce::SparseSet<int> row;
    row.addRange({0, 1});
    auto &model = *table.getTableListBoxModel();
    const auto begin = [&]
    {
        const auto description = model.getDragSourceDescription(row);
        expect(!description.isVoid(), "docked row is a drag source");
        return juce::DragAndDropTarget::SourceDetails{description, &table, {}};
    };

    auto gesture = begin();
    expect(!browser.trackDrag(Deck::b, {gesture.description, &host, {}}, true),
           "reject drag description from another component");
    expect(browser.trackDrag(Deck::b, gesture, false), "preview a valid destination");
    test.waitReady(alternate, kFrames, test.manualLoad(Deck::b, alternate), Deck::b);
    expect(!browser.trackDrag(Deck::b, gesture, true), "drop rejects a changed deck generation");

    gesture = begin();
    const auto backup = file.getSiblingFile("Original.wav");
    expect(file.moveFileTo(backup), "replace source after first drag check");
    putSilentWav(file);
    expect(!browser.trackDrag(Deck::a, gesture, true), "drop rejects a substituted file");
    expect(test.session.loadGeneration(Deck::a) == 0, "wrong source never queues a load");
    expect(file.deleteFile() && backup.moveFileTo(file), "restore silent drag fixture");

    gesture = begin();
    test.session.play(Deck::b);
    expect(!browser.trackDrag(Deck::b, gesture, false), "drop preview rejects play request");
    expect(browser.trackDrag(Deck::a, gesture, true), "drop queues the validated track");
    expect(!browser.trackDrag(Deck::a, gesture, true), "drop consumes its description");
    test.waitReady(file);
}

void checkHistory()
{
    const TestFolder local, elsewhere;
    const auto first = local.file.getChildFile("Earlier.wav");
    const auto mainCopy = local.file.getChildFile("Same.wav");
    const auto otherCopy = elsewhere.file.getChildFile("Same.wav");
    constexpr int kOtherFrames = 2 * kFrames;
    putSilentWav(first);
    putSilentWav(mainCopy);
    putSilentWav(otherCopy, kOtherFrames);

    BrowserFixture test;
    auto &browser = test.browser;
    auto &list = childOf<juce::ListBox>(browser);
    browser.openFolder(elsewhere.file);
    test.waitFor([&list](const auto &) { return list.getListBoxModel()->getNumRows() == 1; },
                 "select a homonym in an explicit second folder");
    test.waitReady(first, kFrames, test.manualLoad(Deck::a, first));
    const auto mainGeneration = test.manualLoad(Deck::a, mainCopy);
    test.waitReady(mainCopy, kFrames, mainGeneration);

    // Both commands reach the control thread before any callback or view refresh.
    test.session.play(Deck::a);
    browser.load(Deck::a);
    const auto playing = test.tick();
    expect(playing.engine.decks[0].state == State::playing &&
               playing.tracks[0].generation == mainGeneration,
           "reject Play then Load in one update without replacing the playing homonym");
    test.session.pause(Deck::a);
    test.waitFor([](const auto &view) { return view.engine.decks[0].state == State::paused; },
                 "pause protected deck");
    browser.previous(Deck::a);
    test.waitReady(first);

    test.manualLoad(Deck::a, otherCopy);
    test.session.cancel(Deck::a);
    test.waitFor(
        [](const auto &view)
        { return view.engine.decks[0].state == State::empty && view.tracks[0].generation == 0; },
        "wait for explicitly cancelled load");
    browser.previous(Deck::a);
    test.waitReady(mainCopy, kFrames);

    test.manualLoad(Deck::a, otherCopy);
    const auto overriding = test.session.load(Deck::a, mainCopy);
    expect(overriding != 0, "same-name replacement accepted");
    test.waitReady(mainCopy, kFrames, overriding);
    browser.previous(Deck::a);
    test.waitReady(first);

    test.waitReady(mainCopy, kFrames, test.manualLoad(Deck::b, mainCopy), Deck::b);
    test.waitReady(otherCopy, kOtherFrames, test.manualLoad(Deck::b, otherCopy), Deck::b);
    browser.previous(Deck::b);
    test.waitReady(mainCopy, kFrames, 0, Deck::b);
    expect(test.tick().tracks[0].name == first.getFileName(), "deck B history leaves A unchanged");
}
void checkReanalysisPresentation()
{
    using namespace dj;
    using library::ReanalysisState;
    BrowserFixture test;
    auto &browser = test.browser;
    browser.setSize(960, 250);
    auto &model = browser.library();
    model.ready = true;
    model.page.rows.resize(3);
    model.page.total = 3;
    model.notice = "Aviso de prueba";
    auto &job = model.reanalysis;
    job = {.id = 7,
           .state = ReanalysisState::running,
           .current = 21,
           .currentRevision = 5,
           .processed = 24,
           .total = 57,
           .rows = {{22, library::ReanalysisRowState::verified}}};
    browser.setDocked(true);
    auto &table = childOf<juce::TableListBox>(browser);
    auto *rows = dynamic_cast<ui::BrowserTable *>(table.getParentComponent());
    auto *progress = dynamic_cast<juce::Label *>(browser.findChildWithID("library-reanalysis"));
    auto *notice = dynamic_cast<juce::Label *>(browser.findChildWithID("library-notice"));
    expect(rows && progress && notice && progress->isVisible() && notice->isVisible(),
           "dedicated reanalysis footer and library notice are both visible");
    expect(progress->getText() == juce::String::fromUTF8("42 % · 24/57") &&
               progress->getDescription().contains(juce::String::fromUTF8("Reanálisis")) &&
               notice->getText() == "Aviso de prueba" &&
               !notice->getBounds().intersects(progress->getBounds()),
           "compact progress, accessible description and nonoverlapping library notice");
    const auto footer = browser.createComponentSnapshot(browser.getLocalBounds());
    const auto y = progress->getY() - 1;
    expect(footer.getPixelAt(100, y) == ui::style::kDeckA &&
               footer.getPixelAt(800, y) == ui::style::kRule &&
               footer.getPixelAt(100, y - 1) == ui::style::kDeckA &&
               footer.getPixelAt(100, y - 2) != ui::style::kDeckA,
           "fraction uses a two-pixel progress line");
    ui::BrowserRow active{.key = 1,
                          .decks = "AB",
                          .title = "Pista activa",
                          .favorite = true,
                          .trackId = 21,
                          .trackRevision = 5};
    ui::BrowserRow saved{.key = 2, .title = "Pista guardada", .trackId = 22};
    ui::BrowserRow stale{.key = 3,
                         .title = juce::String::fromUTF8("Otra revisión"),
                         .trackId = 21,
                         .trackRevision = 4};
    rows->show({active, saved, stale}, false);
    rows->setReanalysis(&job);
    const auto paint = [&](int row, bool selected)
    {
        juce::Image image(juce::Image::RGB, 150, 28, true);
        juce::Graphics graphics(image);
        table.getTableListBoxModel()->paintRowBackground(graphics, row, 150, 28, selected);
        return image;
    };
    const auto activeInk = paint(0, false);
    const auto savedInk = paint(1, false);
    expect(activeInk.getPixelAt(0, 12) == activeInk.getPixelAt(2, 12) &&
               activeInk.getPixelAt(2, 12) != activeInk.getPixelAt(3, 12) &&
               activeInk.getPixelAt(4, 12) != paint(2, false).getPixelAt(4, 12) &&
               savedInk.getPixelAt(50, 1) != savedInk.getPixelAt(50, 2) &&
               paint(0, true).getPixelAt(4, 12) != activeInk.getPixelAt(4, 12),
           "current row stripe, verified border, stale revision and selected row contrast");
    rows->select(2);
    expect(progress->getText() == juce::String::fromUTF8("42 % · 24/57"),
           "changing selection preserves catalog progress");
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("reanalysis-screens");
    expect(folder.createDirectory().wasOk(), "create reanalysis screenshot folder");
    fixture::capture(browser, folder, "reanalisis-960");
    browser.setSize(1280, 290);
    browser.setDocked(true);
    expect(progress->getText().startsWith(juce::String::fromUTF8("Reanálisis")),
           "wide footer spells out the operation");
    fixture::capture(browser, folder, "reanalisis-1280");
    job.state = ReanalysisState::cancelled;
    browser.setDocked(true);
    expect(progress->getText().contains(juce::String::fromUTF8("cancelado 42 % · 24/57")),
           "cancellation shows actual count");
    job.state = ReanalysisState::completed;
    job.processed = 57;
    job.errors = 2;
    job.incomplete = 3;
    browser.setDocked(true);
    expect(progress->getText().contains(
               juce::String::fromUTF8("100 % · 57/57 · Errores 2 · Incompletas 3")),
           "completion shows count, errors and incomplete outcomes");
    fixture::capture(browser, folder, "reanalisis-terminado");
    job.processed = job.total = job.errors = job.incomplete = 0;
    browser.setDocked(true);
    expect(progress->getText() == "Sin pistas para reanalizar", "no percent for empty batch");
    const TestFolder local;
    browser.openFolder(local.file);
    browser.setDocked(true);
    expect(!progress->isVisible(), "temporary folder excludes catalog reanalysis indicators");
}

#if JUCE_MAC
using dj::fixture::secondaryClick;
using dj::fixture::useTrackMenu;

void inspectMeasurement(juce::TableListBox &table)
{
    using namespace dj;
    expect(table.keyPressed({juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0}),
           "open track options from keyboard");
    auto *popup = juce::Component::getCurrentlyModalComponent();
    expect(popup && popup->keyPressed({juce::KeyPress::upKey, {}, 0}),
           "select last enabled option");
    fixture::useTrackMenu(true, false, 0);
    auto *window =
        dynamic_cast<juce::DialogWindow *>(juce::Component::getCurrentlyModalComponent());
    expect(window && window->getContentComponent(), "show native track details");
    auto &sheet = *window->getContentComponent();
    auto *editor =
        dynamic_cast<juce::TextEditor *>(sheet.findChildWithID("library-analysis-details"));
    expect(editor && editor->isReadOnly() &&
               editor->getText().contains("Analizada por DJ Desktop") &&
               editor->getText().contains("Pad 8") && editor->getText().contains("#0099FF") &&
               editor->getText().contains("Serato") && editor->getText().contains("Entrada") &&
               editor->getText().contains(" dB") &&
               !editor->getText().contains(juce::String::fromUTF8("Â")),
           "details distinguish measurement and embedded pads");
    const auto gallery =
        juce::File::getCurrentWorkingDirectory().getChildFile("reanalysis-screens");
    expect(gallery.createDirectory().wasOk(), "create measurement gallery");
    fixture::capture(sheet, gallery, "datos-de-la-pista");
    window->exitModalState(0);
    fixture::flushMenuChoice();
}

void checkTrackMenu()
{
    using namespace dj;
    const TestFolder folder;
    const auto first = folder.file.getChildFile("01.wav");
    const auto second = folder.file.getChildFile("02.wav");
    const std::filesystem::path database{
        folder.file.getChildFile("menu.sqlite3").getFullPathName().toStdString()};
    {
        library::Catalog catalog(database);
        putSilentWav(first);
        putSilentWav(second);
        const std::array tracks{library::inspect(first.getFullPathName().toStdString(), true),
                                library::inspect(second.getFullPathName().toStdString(), true)};
        expect(catalog.add({tracks.begin(), tracks.end()}) == 2, "seed contextual reanalysis");
        library::Analysis measured{.frames = kFrames, .rate = kRate, .bpm100 = 12000, .key = 0};
        measured.sources = library::AnalysisSources{
            .fileBpm = 12000, .fileKey = 0, .fileEnergy = 7, .cueCount = 1, .preferFile = true};
        measured.sources->cues.resize(8);
        measured.sources->cues[7] = library::FileCue{.012, "Entrada", 0x0099FF};
        for (const auto &track : tracks)
            catalog.saveAnalysis(catalog.find(track.path).value(), measured);
    }
    auto backend = std::make_unique<audio::test::TestBackend>();
    const auto &hardware = backend->hw;
    app::Session session(std::move(backend));
    ui::TrackBrowser browser(session, database);
    browser.setSize(960, 300);
    browser.setDocked(true);
    auto &table = childOf<juce::TableListBox>(browser);
    auto &library = browser.library();
    const auto wait = [&](const auto &condition, const char *failure)
    {
        fixture::waitFor(
            &hardware, session,
            [&](const auto &view)
            {
                browser.show(view);
                return condition();
            },
            failure);
    };
    wait(
        [&]
        {
            return table.getTableListBoxModel()->getNumRows() == 2 && !library.searching &&
                   !library.analyzing;
        },
        "catalog ready for native track menu");
    const auto prior = library.reanalysis.id;
    const auto selected = library.page.rows[1].id;
    table.selectRow(0);
    secondaryClick(table, 1, juce::ModifierKeys::rightButtonModifier);
    expect(table.getSelectedRow() == 1, "secondary click selects the row under the pointer");
    useTrackMenu(false, true);
    inspectMeasurement(table);
    secondaryClick(table, 1, juce::ModifierKeys::rightButtonModifier, true);
    expect(!juce::Component::getCurrentlyModalComponent(),
           "secondary double click does not activate a row");
    secondaryClick(table, 0,
                   juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::leftButtonModifier);
    expect(table.getSelectedRow() == 0, "Control-click selects its own row on Mac");
    table.selectRow(1);
    useTrackMenu(true);
    browser.show(session.poll());
    expect(library.reanalysis.id == prior,
           "menu cancellation and stale target leave analysis unchanged");
    expect(table.keyPressed({juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0}),
           "Shift F10 opens the selected track menu");
    useTrackMenu(true);
    wait([&] { return library.reanalysis.id != prior && library.reanalysis.singleId == selected; },
         "first native menu item starts reanalysis for the selected track only");
    expect(session.loadGeneration(Deck::a) == 0 && session.loadGeneration(Deck::b) == 0,
           "track popup interaction never requests a deck load");
}

void expectFirstMenuAction(const juce::String &title)
{
    const auto *popup = juce::Component::getCurrentlyModalComponent();
    expect(popup != nullptr, "show the native reanalysis menu");
    for (auto *item : popup->getChildren())
        if (const auto *accessible = item->getAccessibilityHandler();
            accessible && accessible->getRole() == juce::AccessibilityRole::menuItem)
        {
            expect(accessible->getTitle() == title, "first menu item matches the selected scope");
            return;
        }
    throw std::runtime_error("missing accessible reanalysis menu item");
}

void chooseAccessibleMenuAction(const juce::String &title)
{
    const auto *popup = juce::Component::getCurrentlyModalComponent();
    expect(popup != nullptr, "show the native Actions menu");
    for (auto *item : popup->getChildren())
        if (const auto *accessible = item->getAccessibilityHandler();
            accessible && accessible->getRole() == juce::AccessibilityRole::menuItem &&
            accessible->getTitle() == title)
        {
            expect(accessible->getActions().invoke(juce::AccessibilityActionType::press),
                   "activate the selected scope from Actions");
            dj::fixture::flushMenuChoice();
            return;
        }
    throw std::runtime_error("missing selection reanalysis action");
}

void checkSelectionRefresh()
{
    using namespace dj;
    ui::BrowserTable browser;
    browser.setSize(800, 220);
    auto *results = dynamic_cast<juce::TableListBox *>(browser.findChildWithID("library-results"));
    expect(results != nullptr, "show the result table");
    auto &table = *results;
    ui::BrowserRow a, b;
    a.key = a.trackId = 1;
    b.key = b.trackId = 2;
    a.markPath = "a.wav";
    b.markPath = "b.wav";
    browser.show({a, b}, false);
    secondaryClick(table, 0, juce::ModifierKeys::leftButtonModifier);
    expect(browser.marks().contains(a.markPath), "mark the first queue entry");
    browser.show({b}, true);
    expect(browser.marks().empty() && browser.selectionKey() == b.key,
           "a removed queue entry cannot remain marked for reanalysis");
    secondaryClick(table, 0, juce::ModifierKeys::leftButtonModifier);
    browser.show({a}, true, false, true);
    expect(browser.marks().contains(b.markPath),
           "temporary folder navigation retains hidden marks");
}

void checkSelectedReanalysis()
{
    using namespace dj;
    const TestFolder folder;
    const std::filesystem::path database{
        folder.file.getChildFile("selection.sqlite3").getFullPathName().toStdString()};
    constexpr int frames = kRate * 2;
    const library::Analysis sentinel{
        .frames = frames, .rate = kRate, .bpm100 = 12300, .key = 2, .gainDb = -5.};
    std::vector<library::Track> tracks;
    {
        library::Catalog catalog(database);
        for (const auto *name : {"01.wav", "02.wav", "03.wav"})
        {
            const auto file = folder.file.getChildFile(name);
            putSilentWav(file, frames);
            tracks.push_back(library::inspect(file.getFullPathName().toStdString(), true));
        }
        expect(catalog.add(tracks) == 3, "seed three tracks for selection reanalysis");
        for (auto &track : tracks)
        {
            const auto record = catalog.find(track.path).value();
            catalog.saveAnalysis(record, sentinel);
            track = catalog.find(track.path).value();
        }
    }
    auto backend = std::make_unique<audio::test::TestBackend>();
    const auto &hardware = backend->hw;
    app::Session session(std::move(backend));
    ui::TrackBrowser browser(session, database);
    browser.setSize(960, 300);
    browser.setDocked(true);
    auto &table = childOf<juce::TableListBox>(browser);
    auto &model = browser.library();
    const auto wait = [&](const auto &condition, const char *message)
    {
        fixture::waitFor(
            &hardware, session,
            [&](const auto &view)
            {
                browser.show(view);
                return condition();
            },
            message);
    };
    wait(
        [&]
        {
            return table.getTableListBoxModel()->getNumRows() == 3 && !model.searching &&
                   !model.analyzing;
        },
        "show all three tracks before selecting a subset");
    const auto first = model.page.rows[0].id;
    const auto second = model.page.rows[1].id;
    const auto witness = model.page.rows[2];
    const auto prior = model.reanalysis.id;
    constexpr auto left = juce::ModifierKeys::leftButtonModifier;
    constexpr auto right = juce::ModifierKeys::rightButtonModifier;
    secondaryClick(table, 0, left);
    secondaryClick(table, 1, left | juce::ModifierKeys::commandModifier);
    secondaryClick(table, 1, right);
    expectFirstMenuAction(juce::String::fromUTF8("Reanalizar selección (2)"));
    useTrackMenu(false);
    secondaryClick(table, 2, right);
    expectFirstMenuAction("Reanalizar esta pista");
    useTrackMenu(false);
    expect(model.reanalysis.id == prior, "dismissing either scope never starts a job");

    secondaryClick(table, 0, left);
    secondaryClick(table, 1, left | juce::ModifierKeys::shiftModifier);
    secondaryClick(table, 0, right);
    expectFirstMenuAction(juce::String::fromUTF8("Reanalizar selección (2)"));
    useTrackMenu(true);
    const auto waitForSelection = [&](auto previous)
    {
        wait(
            [&]
            {
                return model.reanalysis.id != previous &&
                       model.reanalysis.state == library::ReanalysisState::completed &&
                       !model.searching && !model.analyzing;
            },
            "finish reanalysis for the marked selection");
        const auto &job = model.reanalysis;
        expect(job.selection && job.singleId == 0 && job.total == 2 && job.processed == 2 &&
                   job.errors == 0 && job.skipped == 0,
               "report two processed tracks in the selected scope");
        const auto verified = [&job](library::Id id)
        {
            return std::ranges::any_of(
                job.rows, [id](const auto &row)
                { return row.id == id && row.state == library::ReanalysisRowState::verified; });
        };
        expect(job.rows.size() == 2 && verified(first) && verified(second),
               "publish outcomes for both selected tracks and no other track");
        return job.id;
    };
    const auto contextual = waitForSelection(prior);
    const auto rowFor = [&model](library::Id id)
    {
        const auto &rows = model.page.rows;
        const auto position = std::ranges::find(rows, id, &library::Track::id);
        expect(position != rows.end(), "find the selected track after resorting");
        return static_cast<int>(position - rows.begin());
    };
    secondaryClick(table, rowFor(first), left);
    secondaryClick(table, rowFor(second), left | juce::ModifierKeys::commandModifier);
    auto *actions = dynamic_cast<juce::Button *>(browser.findChildWithID("library-track-actions"));
    expect(actions && actions->isVisible() && actions->onClick, "find the docked Actions button");
    actions->onClick();
    chooseAccessibleMenuAction(juce::String::fromUTF8("Reanalizar selección (2)"));
    waitForSelection(contextual);

    const auto temporary = folder.file.getChildFile("04.wav");
    putSilentWav(temporary, frames);
    const auto entry = std::ranges::find(tracks, first, &library::Track::id);
    expect(entry != tracks.end(), "locate the saved member of the mixed selection");
    const auto &saved = *entry;
    browser.filesDropped({juce::String::fromUTF8(saved.path.c_str()), temporary.getFullPathName()},
                         0, 0);
    const auto *notice = browser.findChildWithID("library-notice");
    const auto *progress =
        dynamic_cast<juce::Label *>(browser.findChildWithID("library-reanalysis"));
    expect(notice && progress, "find batch status and selection footer");
    wait(
        [&]
        {
            return !model.searching && table.getTableListBoxModel()->getNumRows() == 2 &&
                   notice->getDescription().contains("2 analizadas");
        },
        "both the saved and temporary track are ready");
    const auto beforeMixed = model.reanalysis.id;
    secondaryClick(table, 0, left);
    secondaryClick(table, 1, left | juce::ModifierKeys::commandModifier);
    secondaryClick(table, 0, right);
    expectFirstMenuAction(juce::String::fromUTF8("Reanalizar selección (2)"));
    const auto gallery =
        juce::File::getCurrentWorkingDirectory().getChildFile("reanalysis-screens");
    expect(gallery.createDirectory().wasOk(), "create group analysis gallery");
    fixture::capture(*juce::Component::getCurrentlyModalComponent(), gallery, "grupo-menu");
    useTrackMenu(true);
    wait(
        [&]
        {
            return model.reanalysis.id != beforeMixed && progress->isVisible() &&
                   progress->getText().contains("2/2");
        },
        "combine the progress of the saved and temporary tracks");
    expect(model.reanalysis.total == 1 && model.reanalysis.processed == 1 &&
               model.reanalysis.rows.size() == 1 && model.reanalysis.rows.front().id == first &&
               !progress->getText().contains("Errores") &&
               !progress->getText().contains("Omitidas"),
           "only the saved member of a mixed selection is written to the library");
    fixture::capture(browser, gallery, "grupo-resultado");
    library::Catalog catalog(database);
    expect(!catalog.find(temporary.getFullPathName().toStdString()),
           "temporary track stays private to this batch");
    const auto untouched = catalog.find(witness.path);
    expect(untouched && untouched->analysis == witness.analysis &&
               untouched->revision == witness.revision && untouched->status == witness.status,
           "preserve the unselected track's stored analysis and identity");
    expect(session.loadGeneration(Deck::a) == 0 && session.loadGeneration(Deck::b) == 0,
           "selection reanalysis leaves both decks unloaded");
    std::cout << "PASS: context menu and Actions both reanalyze only the two selected tracks\n";
}
#endif

void checkProtectedSelection(dj::ui::TrackBrowser &browser, juce::TableListBox &table,
                             dj::app::Session &session)
{
    using namespace dj::ui;
    const auto reason = juce::String("Archivo protegido (DRM)");
    const auto row = table.getSelectedRow();
    auto &model = *table.getTableListBoxModel();
    auto *notice = dynamic_cast<juce::Label *>(browser.findChildWithID("library-notice"));
    expect(notice && notice->isVisible() && notice->getText() == reason &&
               notice->getTitle() == reason && notice->getTooltip().startsWith(reason) &&
               notice->getWidth() >
                   juce::GlyphArrangement::getStringWidthInt(notice->getFont(), reason),
           "DRM reason fits and is available to assistive technology");
    expect(model.getCellTooltip(row, BrowserTable::bpm) == reason &&
               model.getCellTooltip(row, BrowserTable::status) == reason &&
               model.getCellTooltip(row, BrowserTable::key) == juce::String::fromUTF8("—") &&
               model.getCellTooltip(row, BrowserTable::gain) == juce::String::fromUTF8("—") &&
               static_cast<juce::ListBox &>(table).getListBoxModel()->getNameForRow(row).contains(
                   reason),
           "protected BPM and status have descriptive tooltips, and key and gain are unavailable");
    expect(!browser.findChildWithID("library-load-a")->isEnabled() &&
               !browser.findChildWithID("library-load-b")->isEnabled(),
           "protected selection disables both load buttons");
    browser.loadFromController(Deck::a);
    browser.load(Deck::b);
    expect(browser.loadFeedback().contains(reason) && session.loadGeneration(Deck::a) == 0 &&
               session.loadGeneration(Deck::b) == 0,
           "controller and protected load routes explain why the selection cannot load");
}

void checkProtectedBrowser()
{
    using namespace dj;
    const TestFolder temp;
    const auto file = temp.file.getChildFile("ejemplo-silencio.wav");
    putSilentWav(file);
    auto record = library::inspect(file.getFullPathName().toStdString(), true);
    record.status = library::Status::protectedContent;
    const std::filesystem::path database{
        temp.file.getChildFile("drm.sqlite3").getFullPathName().toStdString()};
    {
        library::Catalog catalog(database);
        expect(catalog.add({record}) == 1, "seed synthetic DRM status alongside silent fixture");
        catalog.append(catalog.create("Lista sintética"), catalog.find(record.path)->id);
    }
    app::Session session(std::make_unique<audio::test::TestBackend>());
    ui::TrackBrowser browser(session, database);
    browser.setSize(960, 185);
    browser.setDocked(true);
    auto &table = childOf<juce::TableListBox>(browser);
    const auto wait = [&](const char *label)
    {
        fixture::waitFor(
            nullptr, session,
            [&](const auto &view)
            {
                browser.show(view);
                return table.getSelectedRow() >= 0 &&
                       browser.selectionIssue() == "Archivo protegido (DRM)";
            },
            label);
        checkProtectedSelection(browser, table, session);
    };
    wait("catalog shows protected selection");
    const auto gallery = juce::File::getCurrentWorkingDirectory().getChildFile("drm-screens");
    expect(gallery.createDirectory().wasOk(), "DRM screenshots folder");
    fixture::capture(browser, gallery, "biblioteca-drm-960");
#if JUCE_MAC
    expect(table.keyPressed({juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0}),
           "protected row can open the native context menu");
    auto *menu = juce::Component::getCurrentlyModalComponent();
    expect(menu && menu->getNumChildComponents() >= 3,
           "display the unavailable action and its reason");
    auto *action = menu->getChildComponent(0)->getAccessibilityHandler();
    auto *queueAction = menu->getChildComponent(1)->getAccessibilityHandler();
    auto *reason = menu->getChildComponent(2)->getAccessibilityHandler();
    expect(queueAction &&
               queueAction->getTitle() == juce::String::fromUTF8("Añadir a continuación") &&
               !queueAction->getActions().contains(juce::AccessibilityActionType::press),
           "a protected track cannot be enqueued");
    expect(action && action->getTitle() == "Reanalizar esta pista" &&
               !action->getActions().contains(juce::AccessibilityActionType::press) && reason &&
               reason->getTitle() == "Archivo protegido (DRM)",
           "DRM reanalysis has no activation action and shows the reason");
    useTrackMenu(false);
#endif

    juce::ListBox *sources{};
    for (auto *child : browser.getChildren())
        if (auto *list = dynamic_cast<juce::ListBox *>(child->findChildWithID("library-sources")))
            sources = list;
    expect(sources != nullptr, "library sources visible");
    auto playlist = -1;
    for (int i = 0; i < sources->getListBoxModel()->getNumRows(); ++i)
        if (sources->getListBoxModel()->getNameForRow(i).contains(
                juce::String::fromUTF8("Lista sintética")))
            playlist = i;
    expect(playlist >= 0, "synthetic playlist available");
    sources->selectRow(playlist);
    wait("playlist shows protected selection");
    expect(browser.library().page.rows.front().item > 0, "check the protected playlist reference");

    browser.setSize(1280, 241);
    browser.openFolder(temp.file);
    wait("temporary folder recognises protected status for the same stamped file");
    fixture::capture(browser, gallery, "carpeta-drm-1280");
}

auto seedSuggestions(const std::filesystem::path &database, const juce::File &folder,
                     const juce::File &reference) -> dj::library::Track
{
    using namespace dj::library;
    std::vector<Track> tracks;
    for (int i = 0; i < 102; ++i)
    {
        const auto file = i == 101 ? reference : folder.getChildFile(juce::String(i) + ".wav");
        putSilentWav(file);
        tracks.push_back(inspect(file.getFullPathName().toStdString(), true));
    }
    Catalog catalog(database);
    expect(catalog.add(tracks) == 102, "seed a suggestion beyond row 100 of the catalog");
    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        const auto saved = catalog.find(tracks[i].path);
        expect(saved.has_value(), "catalog fixture available");
        const int tempo = i == 101 ? 12000 : i == 100 ? 12060 : 9500;
        catalog.saveAnalysis(
            *saved, {.frames = kFrames, .rate = kRate, .bpm100 = tempo, .key = i == 100 ? 21 : 0});
    }
    return catalog.find(tracks.back().path).value();
}

void checkSuggestions()
{
    using namespace dj;
    const TestFolder folder;
    const auto reference = folder.file.getChildFile("reference.wav");
    const auto path = folder.file.getChildFile("library.sqlite3").getFullPathName().toStdString();
    const std::filesystem::path database{std::u8string(path.begin(), path.end())};
    const auto expected = seedSuggestions(database, folder.file, reference);
    auto backend = std::make_unique<audio::test::TestBackend>();
    const auto &hardware = backend->hw;
    app::Session session(std::move(backend));
    app::LiveControls live(session);
    ui::TrackBrowser browser(session, database);
    browser.setSize(960, 300);
    browser.setDocked(true);
    auto &model = browser.library();
    auto &table = childOf<juce::TableListBox>(browser);
    model.setLiveControls(live);
    const auto generation = session.load(Deck::a, reference, expected);
    expect(generation != 0, "load suggestion reference in deck A");
    const auto wait = [&](const auto &condition, const char *failure)
    {
        return fixture::waitFor(
            &hardware, session,
            [&](const auto &view)
            {
                live.update(view);
                browser.show(view);
                return condition(view);
            },
            failure);
    };
    wait(
        [&](const auto &view)
        {
            return view.engine.decks[0].loadGeneration == generation && model.canSuggest(Deck::a) &&
                   table.getTableListBoxModel()->getNumRows() == 102 && model.page.offset == 0;
        },
        "complete catalog and deck A reference ready");
    expect(!model.canSuggest(Deck::b) && model.suggest(Deck::a), "suggest from deck A only");
    wait([&](const auto &) { return model.suggestion.ticket != 0 && !model.suggesting; },
         "select recommendation at its global position");
    auto *notice = dynamic_cast<juce::Label *>(browser.findChildWithID("library-notice"));
    constexpr int kCandidateRow = 101;
    expect(model.page.offset == 0 && table.getTableListBoxModel()->getNumRows() == 102 &&
               table.getSelectedRow() == kCandidateRow && notice && model.suggestion.match &&
               model.page.rows.at(kCandidateRow).id == model.suggestion.match->track.id &&
               table.getTableListBoxModel()
                   ->getCellTooltip(kCandidateRow, ui::BrowserTable::title)
                   .contains("Con A") &&
               notice->getText().contains("+0,6 BPM"),
           "show the selected candidate in its original order and explain the BPM difference");
    expect(session.snapshot().decks[0].loadGeneration == generation &&
               !session.snapshot().decks[1].playRequested &&
               session.snapshot().decks[1].state == State::empty,
           "suggestion never loads a deck or starts playback");
    const auto screenshots =
        juce::File::getCurrentWorkingDirectory().getChildFile("suggestion-screens");
    expect(screenshots.createDirectory().wasOk(), "create suggestion screenshot folder");
    fixture::capture(browser, screenshots, "sugerencia-960");
    table.selectRow(0);
    expect(!model.suggestion.ticket && !table.getTableListBoxModel()
                                            ->getCellTooltip(kCandidateRow, ui::BrowserTable::title)
                                            .contains("Con A"),
           "choosing another row clears the suggestion and its prefix");
}
} // namespace

void checkBrowser()
{
    checkHistory();
    checkDockedDrag();
    checkReanalysisPresentation();
    checkProtectedBrowser();
#if JUCE_MAC
    checkTrackMenu();
    checkSelectionRefresh();
    checkSelectedReanalysis();
#endif
    checkSuggestions();
    const TestFolder folder, initial;
    const auto location = folder.file.getChildFile(juce::String::fromUTF8("Música"));
    expect(location.createDirectory().wasOk(), "create accented folder for fragment search");
    const auto first = location.getChildFile("01.wav");
    const auto second = location.getChildFile(juce::String::fromUTF8("02 Ñ.WAV"));
    putSilentWav(first);
    putSilentWav(second);
    expect(location.getChildFile("no-audio.txt").create().wasOk(), "create unsupported fixture");
    putSilentWav(initial.file.getChildFile("discard.wav"));

    BrowserFixture test;
    auto &browser = test.browser;
    auto &list = childOf<juce::ListBox>(browser);
    browser.setSize(960, 50);
    browser.openFolder(initial.file);
    browser.openFolder(location);
    test.waitFor([&list](const auto &) { return list.getListBoxModel()->getNumRows() == 2; },
                 "index only eligible files in the most recent folder");
    expect(!browser.expanded(), "browser begins collapsed");

    browser.browse(1);
    browser.load(Deck::a);
    test.waitReady(second);
    browser.browse(-1);
    test.session.play(Deck::a);
    test.waitFor([](const auto &view) { return view.engine.decks[0].state == State::playing; },
                 "verify playback protection");
    browser.load(Deck::a);
    expect(test.tick().tracks[0].name == second.getFileName(), "do not replace a playing deck");

    test.session.pause(Deck::a);
    test.waitFor([](const auto &view) { return view.engine.decks[0].state == State::paused; },
                 "pause browser test track");
    browser.load(Deck::a);
    test.waitReady(first);
    browser.previous(Deck::a);
    test.waitReady(second);

    browser.pressBrowse();
    expect(browser.expanded(), "browse press expands list");
    browser.setSize(960, 260);
    auto &search = childOf<juce::TextEditor>(browser);
    const auto filter = [&](const char *query)
    {
        search.setText(juce::String::fromUTF8(query), false);
        search.onTextChange();
        return list.getListBoxModel()->getNumRows();
    };
    expect(filter(" ") == 2, "blank query shows all temporary tracks");
    expect(filter("!?_+ 🎵") == 0, "symbol-only query matches no temporary tracks");
    expect(filter("USI,02+missing") == 0, "all fragments must match the same row");
    for (const auto *query : {"\xc3\xb1", "n\xcc\x83", "N/USI 02"})
    {
        expect(filter(query) == 1,
               "temporary search matches Unicode and unordered fragments across fields");
    }
    browser.load(Deck::b);
    test.waitFor(
        [&second](const auto &view)
        {
            return view.engine.decks[1].state == State::ready &&
                   view.tracks[1].name == second.getFileName();
        },
        "load filtered selection in deck B");
    browser.pressBrowse();
    expect(!browser.expanded(), "browse press collapses list");
}
