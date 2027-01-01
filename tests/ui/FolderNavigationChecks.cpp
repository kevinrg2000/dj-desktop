#include "SilentCabin.h"
#include "app/LiveControls.h"
#include "features/library/TrackBrowser.h"
#include "features/midi/MixtrackInput.h"
#include "infrastructure/catalog/Catalog.h"

#include <map>

namespace dj::midi::test
{
void connect(MixtrackInput &);
void inject(MixtrackInput &, const juce::MidiMessage &);
} // namespace dj::midi::test

namespace
{
using namespace dj;
using audio::Deck;
using audio::State;
using fixture::check;

auto makeDirectory(const juce::File &directory) -> juce::File
{
    check(directory.createDirectory().wasOk(), "create navigation fixture directory");
    return directory;
}

struct Workspace
{
    const juce::File directory = makeDirectory(
        juce::File::getCurrentWorkingDirectory().getNonexistentChildFile("folder-navigation", {}));
    ~Workspace() { directory.deleteRecursively(); }
};

struct Tree
{
    Workspace workspace;
    const juce::File root = makeDirectory(workspace.directory.getChildFile("Mezcla local"));
    const juce::File folder = makeDirectory(root.getChildFile(juce::String::fromUTF8("Toma 2 Ñ")));
    const juce::File empty = makeDirectory(root.getChildFile("Toma 10"));
    const juce::File other = makeDirectory(workspace.directory.getChildFile("Otra ubicacion"));
    fixture::SilentFile hidden{root, ".Oculta", 48000, 16};
    fixture::SilentFile atRoot{root, "Inicio 01", 48000, 16};
    fixture::SilentFile first{folder, "Pista 02", 48000, 16};
    fixture::SilentFile second{folder, juce::String::fromUTF8("Pista 10 Niño"), 48000, 16};
    fixture::SilentFile latest{other, "Unica", 48000, 16};

    Tree()
    {
#if JUCE_MAC
        check(other.createSymbolicLink(root.getChildFile("alias folder"), false),
              "create a local directory symlink fixture");
        check(latest.file.createSymbolicLink(root.getChildFile("alias.wav"), false),
              "create a local track symlink fixture");
#endif
    }
};

auto findComponent(juce::Component &root, const juce::String &id) -> juce::Component *
{
    if (root.getComponentID() == id)
        return &root;
    for (auto *child : root.getChildren())
        if (auto *match = findComponent(*child, id))
            return match;
    return nullptr;
}

template <typename Control> auto findControl(juce::Component &root, const char *id) -> Control &
{
    auto *control = dynamic_cast<Control *>(findComponent(root, id));
    check(control != nullptr, id);
    return *control;
}

struct Rig
{
    static auto makeBackend(bool connected) -> std::unique_ptr<audio::test::TestBackend>
    {
        auto backend = std::make_unique<audio::test::TestBackend>();
        backend->hw.refuseOpen = !connected;
        return backend;
    }

    std::unique_ptr<audio::test::TestBackend> backend;
    const audio::test::Hardware &hardware;
    app::Session session;
    app::LiveControls live{session};
    midi::MixtrackInput midiInput{false};
    double loadClock{};
    ui::TrackBrowser browser;
    juce::TableListBox &table = findControl<juce::TableListBox>(browser, "library-results");
    juce::FileDragAndDropTarget &destination = browser;

    explicit Rig(bool connected = true, const std::filesystem::path &database = ":memory:")
        : backend(makeBackend(connected)), hardware(backend->hw), session(std::move(backend)),
          browser(session, database, [this] { return loadClock; })
    {
        live.browse = [this](int steps) { browser.browse(steps); };
        live.pressBrowse = [this]
        { browser.pressBrowse(live.decks[0].shift || live.decks[1].shift); };
        live.load = [this](Deck deck) { browser.loadFromController(deck); };
        midiInput.onAction = [this](const midi::Action &action, float value)
        { live.dispatchMidi(action, value); };
        midiInput.onReset = [this]
        {
            browser.cancelLoadConfirmation();
            live.release();
        };
        midi::test::connect(midiInput);
        browser.setDocked(true);
        browser.setSize(1280, 241);
    }

    void send(const juce::MidiMessage &message) { midi::test::inject(midiInput, message); }

    void note(int channel, int number, bool down)
    {
        send(down ? juce::MidiMessage::noteOn(channel, number, juce::uint8{127})
                  : juce::MidiMessage::noteOff(channel, number));
    }

    void press(int number)
    {
        note(16, number, true);
        note(16, number, false);
        midiInput.poll();
    }

    void shiftBrowse(int channel)
    {
        note(channel, 32, true);
        press(6);
        note(channel, 32, false);
        midiInput.poll();
    }

    void browse(int steps, bool shift = false)
    {
        if (shift)
            note(1, 32, true);
        send(
            juce::MidiMessage::controllerEvent(16, shift ? 1 : 0, steps < 0 ? 128 + steps : steps));
        if (shift)
            note(1, 32, false);
        midiInput.poll();
    }

    auto rows() -> int { return table.getTableListBoxModel()->getNumRows(); }

    auto title(int row) -> juce::String
    {
        return row < 0 ? juce::String{}
                       : fixture::trackTitle(table.getTableListBoxModel()->getCellTooltip(
                             row, ui::BrowserTable::title));
    }

    auto selected() -> juce::String { return title(table.getSelectedRow()); }

    auto rowNamed(const juce::String &name) -> int
    {
        for (int row = 0; row < rows(); ++row)
            if (title(row).contains(name))
                return row;
        return -1;
    }

    void wait(const auto &condition, const char *message)
    {
        fixture::waitFor(
            hardware.callback ? &hardware : nullptr, session,
            [&](const auto &view)
            {
                live.update(view);
                browser.show(view);
                return condition(view);
            },
            message);
    }

    void expectList(int count, const juce::String &selection)
    {
        wait([&](const auto &) { return rows() == count && selected().contains(selection); },
             "list switches to the expected location and selection");
        check(table.isVisible(), "temporary location remains navigable");
    }

    void expectLoaded(Deck deck, const juce::File &file, State expected = State::ready)
    {
        const auto index = static_cast<std::size_t>(deck);
        wait(
            [&](const auto &view)
            {
                const auto &transport = view.engine.decks[index];
                return view.tracks[index].file == file && !view.tracks[index].loading &&
                       transport.state == expected && !transport.playRequested &&
                       transport.positionSeconds == 0.0;
            },
            "Load prepares the exact track on the requested deck");
        const auto label = deck == Deck::a ? "Load 1 → A" : "Load 2 → B";
        const auto feedback = browser.loadFeedback();
        check(feedback.contains(juce::String::fromUTF8(label)) &&
                  feedback.contains(file.getFileNameWithoutExtension()) &&
                  feedback.contains("lista en pausa"),
              "successful Load confirms exact track, deck and paused state");
    }

    void drop(const juce::StringArray &files)
    {
        check(destination.isInterestedInFileDrag(files), "recognise a valid filesystem drop");
        destination.filesDropped(files, 10, 10);
    }

    void drop(const juce::File &file) { drop(juce::StringArray{file.getFullPathName()}); }

    void clickRow(int row, bool doubleClick = false)
    {
        check(juce::isPositiveAndBelow(row, rows()), "mouse targets an existing row");
        table.selectRow(row);
        const auto now = juce::Time::getCurrentTime();
        const juce::ModifierKeys modifiers{juce::ModifierKeys::leftButtonModifier};
        const juce::MouseEvent event{juce::Desktop::getInstance().getMainMouseSource(),
                                     {10.F, 12.F},
                                     modifiers,
                                     0.F,
                                     0.F,
                                     0.F,
                                     0.F,
                                     0.F,
                                     &table,
                                     &table,
                                     now,
                                     {10.F, 12.F},
                                     now,
                                     doubleClick ? 2 : 1,
                                     false};
        auto &model = *table.getTableListBoxModel();
        if (doubleClick)
            model.cellDoubleClicked(row, ui::BrowserTable::title, event);
        else
            model.cellClicked(row, ui::BrowserTable::title, event);
    }

    void clickVisibleRow(int row, int modifiers = 0)
    {
        check(juce::isPositiveAndBelow(row, rows()), "pointer targets an existing row");
        table.scrollToEnsureRowIsOnscreen(row);
        auto *component = table.getComponentForRowNumber(row);
        check(component != nullptr, "pointer targets a visible JUCE row component");
        const auto now = juce::Time::getCurrentTime();
        constexpr juce::Point<float> point{60.F, 8.F};
        const juce::MouseEvent click{
            juce::Desktop::getInstance().getMainMouseSource(),
            point,
            juce::ModifierKeys{modifiers | juce::ModifierKeys::leftButtonModifier},
            0.F,
            0.F,
            0.F,
            0.F,
            0.F,
            component,
            component,
            now,
            point,
            now,
            1,
            false};
        const juce::Component::SafePointer target{component};
        component->mouseDown(click);
        check(target != nullptr, "row remains alive throughout the pointer click");
        target->mouseUp(click);
    }

    void sortTitles(bool ascending)
    {
        auto &header = table.getHeader();
        header.setSortColumnId(ui::BrowserTable::title, ascending);
        check(header.getSortColumnId() == ui::BrowserTable::title &&
                  header.isSortedForwards() == ascending,
              "title header reflects the requested sort direction");
        // Forward the asynchronous header notification through the headless model.
        table.getTableListBoxModel()->sortOrderChanged(header.getSortColumnId(),
                                                       header.isSortedForwards());
    }
};

constexpr int kBrowsePress = 7, kLoadA = 2, kLoadB = 3;

void navigateFolders(Rig &rig, const Tree &tree)
{
    rig.drop(tree.root);
    rig.expectList(3, tree.atRoot.file.getFileName());
    check(rig.title(0) == tree.atRoot.file.getFileName() &&
              rig.title(1).contains(tree.folder.getFileName()) &&
              rig.title(2).contains(tree.empty.getFileName()),
          "songs precede the natural directory order");
    rig.browse(1);
    check(rig.selected().contains(tree.folder.getFileName()), "turn from song to folder");
    rig.browse(1);
    check(rig.selected().contains(tree.empty.getFileName()), "turn forward to the next folder");
    rig.browse(-1);
    check(rig.selected().contains(tree.folder.getFileName()), "turn back to the previous folder");
    rig.press(kLoadA);
    check(rig.session.loadGeneration(Deck::a) == 0, "a directory cannot be loaded into a deck");
    check(rig.browser.loadFeedback().contains(juce::String::fromUTF8("Load 1 → A")) &&
              rig.browser.loadFeedback().contains("Pulsa Browse"),
          "Load explains how to open a selected folder");

    rig.press(kBrowsePress);
    rig.expectList(3, tree.first.file.getFileName());
    check(rig.title(1) == tree.second.file.getFileName() && rig.title(2).startsWith("Subir"),
          "subfolder offers return after the songs");
    rig.press(kBrowsePress);
    check(rig.session.loadGeneration(Deck::a) == 0 && rig.session.loadGeneration(Deck::b) == 0,
          "pressing Browse on a track never loads it");

    rig.browse(2);
    check(rig.selected().startsWith("Subir"), "Browse reaches return after the songs");
    rig.press(kBrowsePress);
    rig.expectList(3, tree.folder.getFileName());
    rig.browse(1);
    check(rig.table.keyPressed(juce::KeyPress{juce::KeyPress::returnKey}), "Enter opens a folder");
    rig.expectList(1, "Subir");
    rig.clickRow(0, true);
    rig.expectList(3, tree.empty.getFileName());

    rig.clickRow(1, true);
    rig.expectList(3, tree.first.file.getFileName());
    rig.browse(1, true);
    check(rig.selected().startsWith("Subir"), "Shift advances and clamps at the end");
    rig.clickRow(1);
    check(rig.selected() == tree.second.file.getFileName(), "mouse selects the second song");
}

auto folderRow(Rig &rig, const juce::File &path) -> int
{
    for (int row = 0; row < rig.rows(); ++row)
        if (rig.table.getTableListBoxModel()->getCellTooltip(row, ui::BrowserTable::folder) ==
            path.getFullPathName())
            return row;
    return -1;
}

auto setFolderScroll(Rig &rig, const juce::File &path) -> int
{
    const auto row = folderRow(rig, path);
    check(row >= 2, "choose a folder beyond the first rows");
    rig.table.selectRow(row);
    auto *viewport = rig.table.getViewport();
    const auto position = (row - 1) * rig.table.getRowHeight() - 3;
    viewport->setViewPosition(viewport->getViewPositionX(), position);
    check(viewport->getViewPositionY() == position, "start from a fractional row scroll offset");
    return position;
}

void expectReturnedFolder(Rig &rig, const juce::File &path, int count)
{
    rig.wait(
        [&](const auto &)
        {
            return rig.rows() == count && rig.table.getSelectedRow() >= 0 &&
                   rig.table.getSelectedRow() == folderRow(rig, path);
        },
        "return selects the folder by full path");
    const auto *viewport = rig.table.getViewport();
    const auto y = viewport->getViewPositionY();
    const auto top = rig.table.getSelectedRow() * rig.table.getRowHeight();
    check(y <= top && top + rig.table.getRowHeight() <= y + viewport->getViewHeight(),
          "the selected folder is fully visible");
}

void restoreFolderPosition()
{
    const Workspace box;
    constexpr int count = 28;
    for (int i = 0; i < count; ++i)
        makeDirectory(box.directory.getChildFile("Toma " + juce::String(i)));
    const auto child = box.directory.getChildFile("Toma 14");
    const auto nested = makeDirectory(child.getChildFile(child.getFileName()));
    makeDirectory(box.directory.getChildFile("Oculta por búsqueda"));

    Rig rig;
    rig.drop(box.directory);
    rig.expectList(count + 1, "");
    rig.sortTitles(false);
    auto &search = findControl<juce::TextEditor>(rig.browser, "library-search");
    search.setText(" Toma ", false);
    search.onTextChange();
    const auto position = setFolderScroll(rig, child);
    rig.press(kBrowsePress);
    rig.expectList(2, "Subir");
    rig.clickRow(folderRow(rig, nested), true);
    rig.expectList(1, "Subir");
    rig.press(kBrowsePress);
    expectReturnedFolder(rig, nested, 2);
    rig.clickRow(rig.rowNamed("Subir"), true);
    expectReturnedFolder(rig, child, count);
    check(search.getText() == " Toma " && !rig.table.getHeader().isSortedForwards() &&
              rig.table.getHeader().getSortColumnId() == ui::BrowserTable::title &&
              rig.table.getViewport()->getViewPositionY() == position,
          "return restores the exact filter, descending title order and scroll pixels");

    rig.press(kBrowsePress);
    rig.expectList(2, "Subir");
    constexpr int added = 12;
    for (int i = count; i < count + added; ++i)
        makeDirectory(box.directory.getChildFile("Toma " + juce::String(i)));
    check(rig.table.keyPressed(juce::KeyPress{juce::KeyPress::returnKey}), "Enter goes up");
    expectReturnedFolder(rig, child, count + added);
    check(rig.table.getViewport()->getViewPositionY() > position &&
              rig.session.loadGeneration(Deck::a) == 0 && rig.session.loadGeneration(Deck::b) == 0,
          "a moved row scrolls into view without loading either deck");
    const auto output =
        makeDirectory(juce::File::getCurrentWorkingDirectory().getChildFile("folder-screens"));
    fixture::capture(rig.browser, output, "browser-return-temporary");
}

void restoreBatchPosition()
{
    const Workspace box;
    const auto main = makeDirectory(box.directory.getChildFile("Principal"));
    const auto other = makeDirectory(box.directory.getChildFile("Otro origen"));
    const auto twin = makeDirectory(other.getChildFile("Lote 14"));
    constexpr int count = 28;
    juce::StringArray picked{twin.getFullPathName()};
    for (int i = 0; i < count; ++i)
        picked.add(makeDirectory(main.getChildFile("Lote " + juce::String(i))).getFullPathName());
    const auto child = main.getChildFile("Lote 14");

    Rig rig;
    findControl<juce::Button>(rig.browser, "library-toggle").onClick();
    rig.browser.setSize(1280, 435);
    rig.drop(picked);
    rig.expectList(count + 1, "");
    auto &search = findControl<juce::TextEditor>(rig.browser, "library-search");
    rig.sortTitles(false);
    search.setText("Lote", false);
    search.onTextChange();
    const auto position = setFolderScroll(rig, child);
    rig.press(kBrowsePress);
    rig.expectList(1, "Subir");
    rig.press(kBrowsePress);
    expectReturnedFolder(rig, child, count + 1);
    check(rig.table.getViewport()->getViewPositionY() == position && search.getText() == "Lote",
          "virtual batch restores scroll and text synchronously on return");
    const auto output =
        makeDirectory(juce::File::getCurrentWorkingDirectory().getChildFile("folder-screens"));
    fixture::capture(rig.browser, output, "browser-return-batch");

    rig.press(kBrowsePress);
    rig.expectList(1, "Subir");
    check(child.deleteFile(), "remove the opened empty folder before returning");
    rig.press(kBrowsePress);
    rig.wait([&](const auto &) { return rig.rows() == count && rig.table.getSelectedRow() < 0; },
             "virtual return leaves selection empty if the folder disappears");
    check(folderRow(rig, twin) >= 0 && rig.browser.selectionIssue().isNotEmpty(),
          "the same basename at another path never becomes selected");
    rig.drop(juce::StringArray{picked[1], picked[2]});
    rig.expectList(2, "");
    check(search.getText().isEmpty() && rig.table.getViewport()->getViewPositionY() == 0,
          "a new batch starts without the previous filter or scroll");
}

void sortAndLoad(const Tree &tree)
{
    Rig rig;
    rig.drop(tree.root);
    rig.expectList(3, tree.atRoot.file.getFileName());
    rig.sortTitles(false);
    rig.wait([&](const auto &) { return rig.title(1).contains(tree.empty.getFileName()); },
             "descending title reverses directory order after tracks");
    check(rig.title(0) == tree.atRoot.file.getFileName() &&
              rig.title(2).contains(tree.folder.getFileName()),
          "descending title keeps songs ahead of directories");
    check(rig.selected() == tree.atRoot.file.getFileName(), "root selection survives sort");
    rig.sortTitles(true);
    rig.wait([&](const auto &) { return rig.title(1).contains(tree.folder.getFileName()); },
             "ascending title restores natural directory order");
    rig.clickRow(1, true);
    rig.expectList(3, tree.first.file.getFileName());
    rig.sortTitles(false);
    rig.wait([&](const auto &) { return rig.title(0) == tree.second.file.getFileName(); },
             "descending title reverses the songs");
    check(rig.title(2).startsWith("Subir") && rig.selected() == tree.first.file.getFileName(),
          "sorting retains the exact selection and keeps return after songs");
    rig.press(kLoadA);
    rig.expectLoaded(Deck::a, tree.first.file);
    rig.sortTitles(true);
    rig.wait([&](const auto &) { return rig.title(0) == tree.first.file.getFileName(); },
             "ascending title restores natural song order");
    check(rig.selected() == tree.first.file.getFileName(), "selection survives reversing twice");
    rig.browse(1);
    rig.press(kLoadB);
    rig.expectLoaded(Deck::b, tree.second.file);
    check(rig.session.poll().tracks[0].file == tree.first.file,
          "sorting and loading B leave the previous A track intact");
}

void loadTracks(Rig &rig, const Tree &tree)
{
    rig.press(kLoadB);
    rig.expectLoaded(Deck::b, tree.second.file);
    rig.browse(-1);
    rig.press(kLoadA);
    rig.expectLoaded(Deck::a, tree.first.file);
    const auto aGeneration = rig.session.loadGeneration(Deck::a);
    rig.session.play(Deck::a);
    rig.browse(1);
    rig.press(kLoadA);
    check(rig.browser.loadFeedback().contains("orden anterior"), "Load protects a pending Play");
    rig.wait([](const auto &view) { return view.engine.decks[0].state == State::playing; },
             "simulated A playback starts");
    check(rig.session.loadGeneration(Deck::a) == aGeneration, "Load protects a playing deck");
    rig.session.pause(Deck::a);

    auto &search = findControl<juce::TextEditor>(rig.browser, "library-search");
    search.setText(juce::String::fromUTF8("Nin\xcc\x83o"), false);
    search.onTextChange();
    check(rig.selected() == tree.second.file.getFileName(),
          "Unicode search selects matching track");
    check(rig.title(1).startsWith("Subir"), "filtered subfolder retains its parent action");
    rig.press(kLoadB);
    rig.expectLoaded(Deck::b, tree.second.file);
    check(rig.session.loadGeneration(Deck::a) == aGeneration,
          "Load 2 targets B without replacing A");
}

void checkDrop(Rig &rig, const Tree &tree)
{
    const auto beforeDrop = rig.session.loadGeneration(Deck::a);
    rig.drop(tree.second.file);
    rig.expectList(2, tree.second.file.getFileName());
    check(rig.selected() == tree.second.file.getFileName(), "drop selects the exact track");
    check(rig.session.loadGeneration(Deck::a) == beforeDrop &&
              !rig.session.snapshot().decks[0].playRequested,
          "dropping a song only selects it in the browser");
    rig.press(kLoadA);
    rig.expectLoaded(Deck::a, tree.second.file);

    const auto unsupported = tree.root.getChildFile("not-a-track.txt");
    check(unsupported.create().wasOk(), "create non-audio fixture");
    for (const juce::StringArray &files :
         {juce::StringArray{unsupported.getFullPathName()},
          juce::StringArray{tree.hidden.file.getFullPathName()},
          juce::StringArray{tree.root.getChildFile("missing.wav").getFullPathName()}})
    {
        check(!rig.destination.isInterestedInFileDrag(files), "reject invalid drop");
        rig.destination.filesDropped(files, 10, 10);
        check(rig.selected() == tree.second.file.getFileName(),
              "rejected drop preserves selection");
    }

#if JUCE_MAC
    const juce::StringArray alias{tree.root.getChildFile("alias.wav").getFullPathName()};
    check(!rig.destination.isInterestedInFileDrag(alias), "reject symlink drop");
#endif
    const auto generation = rig.session.loadGeneration(Deck::a);
    rig.drop(tree.root);
    rig.drop(tree.latest.file);
    rig.press(kLoadA);
    check(rig.session.loadGeneration(Deck::a) == generation, "no stale load before folder scan");
    rig.expectList(1, tree.latest.file.getFileName());
    rig.press(kLoadA);
    rig.expectLoaded(Deck::a, tree.latest.file);
}

constexpr int kToggleMark = juce::ModifierKeys::commandModifier;

void checkLooseBatch(const Tree &tree)
{
    Rig rig;
    rig.drop(
        juce::StringArray{tree.atRoot.file.getFullPathName(), tree.second.file.getFullPathName()});
    rig.expectList(2, tree.atRoot.file.getFileName());
    check(rig.title(0) == tree.atRoot.file.getFileName() &&
              rig.title(1) == tree.second.file.getFileName(),
          "a tracks-only batch excludes siblings and directories");
    auto &status = findControl<juce::Label>(rig.browser, "library-notice");
    rig.wait([&](const auto &) { return status.getText() == "2 analizadas"; },
             "both explicit tracks are analyzed");
}

struct MultiDrop
{
    const Tree &tree;
    const juce::File nested = makeDirectory(tree.folder.getChildFile("Subtomas"));
    const fixture::SilentFile deep{nested, "Sin abrir", 48000, 16};
    const fixture::SilentFile sibling{tree.other, "No elegida", 48000, 16};
    const std::filesystem::path database{
        tree.workspace.directory.getChildFile("multi.sqlite3").getFullPathName().toStdString()};

    void drop(Rig &rig) const
    {
        rig.drop(juce::StringArray{tree.root.getFullPathName(), tree.folder.getFullPathName(),
                                   tree.first.file.getFullPathName(),
                                   tree.latest.file.getFullPathName()});
        rig.expectList(4, tree.first.file.getFileName());
        check(rig.title(0) == tree.first.file.getFileName() &&
                  rig.title(1) == tree.latest.file.getFileName() &&
                  rig.title(2).contains(tree.root.getFileName()) &&
                  rig.title(3).contains(tree.folder.getFileName()),
              "batch root shows only the explicit tracks and directories without a parent row");
    }
};

auto marks(Rig &rig) -> const std::map<juce::String, bool> &
{
    auto *wrapper = dynamic_cast<ui::BrowserTable *>(rig.table.getParentComponent());
    check(wrapper != nullptr, "find the temporary table's marked paths");
    return wrapper->marks();
}

void analyzeBatch(Rig &rig)
{
    auto &notice = findControl<juce::Label>(rig.browser, "library-notice");
    rig.wait([&](const auto &) { return notice.getText() == "5 analizadas"; },
             "batch analyzes all descendants once before any folder is opened");
    check(notice.getDescription().contains("5 sin BPM o tono"),
          "the analysis count excludes duplicates, unselected siblings and hidden entries");
    check(rig.browser.library().sources.total == 0,
          "temporary recursive analysis has not stored references");
}

void navigateBatch(Rig &rig, const MultiDrop &batch)
{
    const auto &tree = batch.tree;
    auto &manage = findControl<juce::Button>(rig.browser, "library-manage");
    check(manage.getButtonText() == juce::String::fromUTF8("Guardar lote…"),
          "batch root offers saving the whole batch");
    rig.clickRow(3, true);
    rig.expectList(4, tree.first.file.getFileName());
    check(rig.title(1) == tree.second.file.getFileName() && rig.title(2).startsWith("Subir") &&
              rig.title(3).contains(batch.nested.getFileName()),
          "inside an explicitly dropped folder, return follows songs and precedes directories");
    check(manage.getButtonText() == juce::String::fromUTF8("Guardar carpeta…"),
          "an opened batch folder offers saving that folder");
    rig.clickRow(2, true);
    rig.expectList(4, tree.folder.getFileName());
    check(manage.getButtonText() == juce::String::fromUTF8("Guardar lote…"),
          "return restores the batch root action");
}

void selectFromBatch(Rig &rig, const Tree &tree)
{
    const auto first = tree.first.file.getFullPathName();
    const auto latest = tree.latest.file.getFullPathName();
    const auto directory = tree.folder.getFullPathName();
    check(marks(rig).empty(), "the active row does not mark anything at drop");
    rig.clickVisibleRow(0);
    rig.clickVisibleRow(1, juce::ModifierKeys::shiftModifier);
    const std::map<juce::String, bool> songs{{first, false}, {latest, false}};
    check(marks(rig) == songs, "Shift clicks mark a range of two actual JUCE rows");
    rig.clickVisibleRow(3, kToggleMark);
    const std::map<juce::String, bool> choice{{first, false}, {latest, false}, {directory, true}};
    check(marks(rig) == choice, "Command or Ctrl adds the directory without clearing the songs");
    rig.clickVisibleRow(3, kToggleMark);
    check(marks(rig) == songs, "a second toggle removes only the addressed item");
    rig.clickVisibleRow(3, kToggleMark);

    rig.sortTitles(false);
    rig.wait([&](const auto &) { return rig.title(0) == tree.latest.file.getFileName(); },
             "sort rearranges the batch by title");
    check(marks(rig) == choice, "marks follow paths when rows change order");
    auto &search = findControl<juce::TextEditor>(rig.browser, "library-search");
    search.setText(tree.latest.file.getFileNameWithoutExtension(), false);
    search.onTextChange();
    check(rig.rows() == 1 && marks(rig) == choice, "filtering retains hidden marks");
    search.setText({}, false);
    search.onTextChange();
    rig.expectList(4, tree.latest.file.getFileName());
    rig.clickRow(rig.rowNamed(tree.folder.getFileName()), true);
    rig.expectList(4, ".wav");
    rig.clickVisibleRow(2, kToggleMark);
    check(marks(rig) == choice, "the parent action never becomes marked");
    rig.press(kBrowsePress);
    rig.expectList(4, tree.folder.getFileName());
    check(marks(rig) == choice, "marks survive entering and returning from a batch folder");

    const auto loadRow = rig.rowNamed(tree.first.file.getFileName());
    check(loadRow >= 0, "the exact target track remains visible at the batch root");
    rig.browse(loadRow - rig.table.getSelectedRow());
    check(rig.selected() == tree.first.file.getFileName(), "Browse moves the active row alone");
    rig.press(kLoadA);
    rig.expectLoaded(Deck::a, tree.first.file);
    check(rig.session.loadGeneration(Deck::a) == 1 && rig.session.loadGeneration(Deck::b) == 0 &&
              marks(rig) == choice,
          "Load applies exactly once to the active track and preserves the marks");
}

void answerSaveDialog(juce::Button &save, const juce::String &answer)
{
    check(save.isEnabled() && save.getButtonText() == juce::String::fromUTF8("Guardar selección…"),
          "marked paths are saved through the selection action");
    save.onClick();
    const juce::Component::SafePointer dialog{
        dynamic_cast<juce::DialogWindow *>(juce::Component::getCurrentlyModalComponent())};
    check(dialog != nullptr && dialog->getContentComponent() != nullptr,
          "saving opens a JUCE confirmation sheet");
    for (auto *child : dialog->getContentComponent()->getChildren())
    {
        if (auto *button = dynamic_cast<juce::Button *>(child);
            button && button->getButtonText() == answer)
        {
            button->onClick();
            check(!dialog || !dialog->isCurrentlyModal(), "answer closes the save confirmation");
            if (dialog)
                dialog->setVisible(false);
            return;
        }
    }
    dialog->exitModalState(0);
    if (dialog)
        dialog->setVisible(false);
    check(false, "confirmation exposes the requested action");
}

void saveBatchSelection(Rig &rig)
{
    const auto gallery =
        makeDirectory(juce::File::getCurrentWorkingDirectory().getChildFile("folder-screens"));
    for (const auto size : {juce::Point<int>{1280, 241}, {1920, 356}})
    {
        rig.browser.setSize(size.x, size.y);
        fixture::capture(rig.browser, gallery, "multi-" + juce::String{size.x});
    }
    auto &save = findControl<juce::Button>(rig.browser, "library-append");
    answerSaveDialog(save, "Cancelar");
    check(!rig.browser.library().importing && rig.browser.library().sources.total == 0,
          "cancel leaves the temporary selection out of the catalog");
    answerSaveDialog(save, "Guardar referencias");
    rig.wait(
        [&](const auto &)
        { return rig.browser.library().sources.total == 4 && !rig.browser.library().importing; },
        "confirm stores the marked references once, including folder descendants");
}

void checkMixedBatch(const Tree &tree)
{
    const MultiDrop batch{tree};
    {
        Rig rig(true, batch.database);
        batch.drop(rig);
        analyzeBatch(rig);
        navigateBatch(rig, batch);
        selectFromBatch(rig, tree);
        saveBatchSelection(rig);
    }
    library::Catalog catalog(batch.database);
    check(catalog.sources().total == 4 && catalog.analysisCount() == 4,
          "the subset and its analysis survive reopening SQLite");
    for (const auto *file :
         {&tree.first.file, &tree.second.file, &tree.latest.file, &batch.deep.file})
    {
        const auto saved = catalog.find(file->getFullPathName().toStdString());
        check(saved && saved->analysis && saved->analysisVersion == library::kAnalysisVersion,
              "each explicit or descendant track and measurement was persisted");
    }
    for (const auto *file : {&tree.atRoot.file, &tree.hidden.file, &batch.sibling.file})
        check(!catalog.find(file->getFullPathName().toStdString()).has_value(),
              "unmarked files and loose siblings were excluded");
}

void checkRoots(const Tree &tree)
{
    Rig rig;
    auto &status = findControl<juce::Label>(rig.browser, "library-notice");
    rig.drop(tree.atRoot.file);
    rig.expectList(3, tree.atRoot.file.getFileName());
    rig.wait([&](const auto &) { return status.getText() == "1 analizada"; },
             "one loose song only");
    rig.browse(1);
    rig.press(kBrowsePress);
    rig.expectList(3, tree.first.file.getFileName());
    rig.wait([&](const auto &) { return status.getText() == "2 analizadas"; },
             "explicitly entering a sibling folder starts its analysis");
    rig.browse(2);
    rig.press(kBrowsePress);
    rig.expectList(3, tree.folder.getFileName());
    check(rig.rowNamed("Subir") == -1, "return from a loose file stays within its folder");

    rig.drop(juce::StringArray{tree.folder.getFullPathName(), tree.other.getFullPathName()});
    rig.expectList(2, tree.folder.getFileName());
    rig.wait([&](const auto &) { return status.getText() == "3 analizadas"; },
             "two disjoint roots finish without visiting either");
    rig.clickVisibleRow(0);
    rig.clickVisibleRow(1, kToggleMark);
    check(marks(rig).size() == 2, "both folders can be marked together");
    rig.press(kBrowsePress);
    rig.expectList(2, tree.latest.file.getFileName());
    check(rig.title(1).contains("Lote temporal"), "parent row points at virtual batch");
    rig.browse(1);
    rig.press(kBrowsePress);
    rig.expectList(2, tree.other.getFileName());
    check(rig.rowNamed("Subir") == -1 && rig.rowNamed(tree.atRoot.file.getFileName()) == -1 &&
              marks(rig).size() == 2,
          "no filesystem parent exposed and marks are retained");
    check(rig.table.keyPressed(juce::KeyPress{juce::KeyPress::escapeKey}) && marks(rig).empty(),
          "Escape clears marks");
    check(rig.table.keyPressed(juce::KeyPress{'a', kToggleMark, 0}) && marks(rig).size() == 2,
          "select all marks visible directories");
    rig.drop(tree.folder);
    rig.expectList(2, tree.first.file.getFileName());
    check(marks(rig).empty() && rig.rowNamed("Subir") == -1, "new root resets marks and bounds");
}

void checkPreviewWithoutCatalog(const Tree &tree)
{
    const auto blocked =
        tree.atRoot.file.getChildFile("catalog.sqlite").getFullPathName().toStdString();
    Rig rig(true, std::filesystem::path{blocked});
    rig.wait([&](const auto &) { return rig.browser.library().notice.isNotEmpty(); },
             "catalog failure reported before drop");
    rig.drop(juce::StringArray{tree.folder.getFullPathName(), tree.other.getFullPathName()});
    auto &status = findControl<juce::Label>(rig.browser, "library-notice");
    rig.wait([&](const auto &) { return status.getDescription().contains("3 analizadas"); },
             "preview still completes with unavailable catalog");
    check(!rig.browser.library().ready && !rig.browser.library().searching &&
              !findControl<juce::Button>(rig.browser, "library-manage").isEnabled(),
          "no false persistence when SQLite is unavailable");
}

void browseBoundaries(const Tree &tree)
{
    Rig rig;
    rig.drop(tree.folder);
    rig.expectList(2, tree.first.file.getFileName());
    rig.wait([&](const auto &) { return rig.browser.library().ready; }, "catalog ready at root");
    for (const bool shifted : {false, true})
    {
        rig.browse(1);
        check(rig.selected() == tree.second.file.getFileName(), "turn to second song");
        for (int step = 0; step < 16; ++step)
            rig.browse(step % 2 ? -1 : -12, shifted);
        check(rig.selected() == tree.first.file.getFileName(),
              "repeated reverse stops on first song");
        rig.browse(1);
        check(rig.selected() == tree.second.file.getFileName(),
              "one forward step after reverse burst still selects song two in this folder");
        rig.browse(-1);
    }
    rig.press(kLoadA);
    rig.expectLoaded(Deck::a, tree.first.file);
    rig.browse(1);
    rig.press(kLoadB);
    rig.expectLoaded(Deck::b, tree.second.file);
}

void explicitSources(const Tree &tree)
{
    Rig rig;
    auto &sources = findControl<juce::ListBox>(rig.browser, "library-sources");
    rig.drop(tree.folder);
    rig.expectList(2, tree.first.file.getFileName());
    rig.wait([&](const auto &)
             { return rig.browser.library().ready && sources.getSelectedRow() > 0; },
             "temporary source available");
    const auto temporary = sources.getSelectedRow();
    rig.browse(1);
    rig.shiftBrowse(2);
    rig.browse(-1);
    check(sources.getSelectedRow() != temporary,
          "explicit shifted press lets the dial preview sources");
    rig.press(kLoadA);
    check(rig.session.loadGeneration(Deck::a) == 0, "no stale load from a different source");
    rig.shiftBrowse(1);
    check(sources.getSelectedRow() == temporary && rig.selected() == tree.second.file.getFileName(),
          "cancel source selection restores the original track");
    rig.browse(-1);
    rig.press(kLoadB);
    rig.expectLoaded(Deck::b, tree.first.file);

    rig.drop(tree.root);
    rig.expectList(3, tree.atRoot.file.getFileName());
    rig.browse(1);
    rig.press(kBrowsePress);
    rig.expectList(3, tree.first.file.getFileName());
    rig.browse(1, true);
    check(rig.selected().startsWith("Subir"), "end of subfolder selects return");
    rig.shiftBrowse(1);
    rig.browse(-1);
    check(rig.selected() == tree.second.file.getFileName(),
          "shifted press on return does not leave the subfolder");
    rig.browse(-9, true);
    rig.browse(-1);
    rig.browse(1);
    check(rig.selected() == tree.second.file.getFileName(), "subfolder also clamps at song one");
}

void loadFromCurrentSource(const Tree &tree)
{
    Rig rig;
    rig.drop(tree.first.file);
    rig.expectList(2, tree.first.file.getFileName());
    rig.browse(-1);
    rig.press(kLoadA);
    rig.expectLoaded(Deck::a, tree.first.file);
    check(rig.session.poll().tracks[0].automaticGain && rig.session.automaticGain(),
          "new decks enable automatic gain");
    rig.session.setAutomaticGain(false);
    rig.shiftBrowse(1);
    rig.press(kLoadB);
    rig.expectLoaded(Deck::b, tree.first.file);
    const auto view = rig.session.poll();
    check(view.tracks[0].automaticGain && !view.tracks[1].automaticGain,
          "changing gain mode only applies to subsequent loads");
    check(view.tracks[0].detail.contains("Auto") && view.tracks[1].detail.contains("Manual"),
          "track metadata reflects the active adjustment");
    rig.browse(1);
    rig.press(kLoadB);
    rig.expectLoaded(Deck::b, tree.second.file);
}

void analyzeTemporaryFolder(const Tree &tree)
{
    Rig rig;
    auto &status = findControl<juce::Label>(rig.browser, "library-notice");
    const auto gain = [&](int row)
    { return rig.table.getTableListBoxModel()->getCellTooltip(row, ui::BrowserTable::gain); };

    rig.drop(tree.folder);
    rig.expectList(2, tree.first.file.getFileName());
    rig.clickRow(1);
    rig.wait([&](const auto &) { return status.getText() == "2 analizadas"; },
             "folder completes background analysis");
    check(rig.selected() == tree.second.file.getFileName(), "analysis preserves track selection");
    check(gain(0) == "0,0" && gain(1) == "0,0", "temporary rows show measured gain");
    check(status.getDescription().contains("2 sin BPM o tono"),
          "accessible result explains silence");
    rig.press(kLoadB);
    rig.expectLoaded(Deck::b, tree.second.file);
    rig.browser.library().notice = "Aviso de biblioteca";
    rig.browser.show(rig.session.poll());
    check(status.getText() == "Aviso de biblioteca" &&
              status.getDescription().contains("2 analizadas"),
          "a new library notice takes priority and retains the folder result in the description");

    rig.drop(tree.second.file);
    rig.expectList(2, tree.second.file.getFileName());
    rig.wait([&](const auto &) { return status.getText() == "1 analizada"; },
             "drop analyzes the chosen file");
    check(gain(0) == juce::String::fromUTF8("—") && gain(1) == "0,0",
          "a file drop leaves sibling files unprocessed");
    check(rig.browser.library().sources.total == 0, "temporary analysis creates no references");
}

void temporaryAnalysisErrors()
{
    const Workspace box;
    const auto broken = box.directory.getChildFile("Unreadable.wav");
    check(broken.replaceWithText("Invalid test header"), "write invalid file");
    Rig rig;
    auto &status = findControl<juce::Label>(rig.browser, "library-notice");
    rig.drop(box.directory);
    rig.expectList(1, broken.getFileName());
    rig.wait([&](const auto &) { return status.getText() == "0 listas · 1 error"; },
             "analysis reports a malformed file");
    check(rig.table.getTableListBoxModel()->getCellTooltip(0, ui::BrowserTable::bpm) == "Error",
          "the failed row differs from an analyzed track without tempo");
}

void removedTrack(Rig &rig, const Tree &tree)
{
    const fixture::SilentFile removed(tree.other, "Removed", 48000, 16);
    rig.drop(removed.file);
    rig.expectList(2, removed.file.getFileName());
    const auto generation = rig.session.loadGeneration(Deck::a);
    check(removed.file.deleteFile(), "remove selected fixture before Load");
    rig.press(kLoadA);
    rig.wait([&](const auto &) { return rig.rows() == 1 && rig.table.getSelectedRow() == -1; },
             "a vanished track does not select its neighbour");
    check(rig.browser.selectionIssue().isNotEmpty(), "missing drop has an explanation");
    rig.press(kBrowsePress);
    rig.press(kLoadA);
    check(rig.session.loadGeneration(Deck::a) == generation && rig.table.getSelectedRow() == -1,
          "missing track leaves previous deck intact and stays unselected");
    rig.browse(1);
    check(rig.selected() == tree.latest.file.getFileName(), "turning deliberately selects again");
}

void removedFolder(Rig &rig)
{
    const Workspace box;
    const auto missing = makeDirectory(box.directory.getChildFile("Removed folder"));
    rig.drop(box.directory);
    rig.expectList(1, missing.getFileName());
    check(missing.deleteFile(), "remove empty subfolder before Browse");
    rig.press(kBrowsePress);
    rig.expectList(1, "Subir");
    check(rig.browser.selectionIssue().contains("Carpeta no disponible"),
          "distinguish removed directory from empty directory");
    rig.press(kBrowsePress);
    rig.wait([&](const auto &)
             { return rig.browser.selectionIssue().contains(juce::String::fromUTF8("selección")); },
             "return from missing directory offers a new choice");
}

void loadGuards(Rig &rig, const Tree &tree)
{
    rig.drop(tree.first.file);
    rig.expectList(2, tree.first.file.getFileName());
    const auto previous = rig.session.loadGeneration(Deck::a);
    rig.session.protectPlatter(Deck::a, true);
    rig.press(kLoadA);
    rig.session.protectPlatter(Deck::a, false);
    check(rig.session.loadGeneration(Deck::a) == previous &&
              rig.browser.loadFeedback().contains("Suelta el plato"),
          "Load explains Scratch hold");
    rig.session.sample(Deck::a, 0, 0.0, 0.1);
    rig.press(kLoadA);
    check(rig.session.loadGeneration(Deck::a) == previous &&
              rig.browser.loadFeedback().contains("muestra"),
          "Load explains a pending sample");
    rig.wait(
        [](const auto &view)
        { return !view.engine.decks[0].commandPending && !view.engine.decks[0].sampleActive[0]; },
        "finish the sample");
    rig.drop(tree.first.file);
    rig.press(kLoadA);
    check(rig.session.loadGeneration(Deck::a) == previous &&
              rig.browser.loadFeedback().contains("resultados"),
          "Load explains folder scan and does not queue a stale selection");
}

void loadWithoutOutput(const Tree &tree)
{
    Rig offline(false);
    check(!offline.session.snapshot().connected, "simulate no audio output");
    offline.drop(tree.first.file);
    offline.expectList(2, tree.first.file.getFileName());
    // Raw bytes for the factory Browse and Load controls in the same MIDI poll.
    const auto send = [&offline](juce::uint8 first, juce::uint8 second, juce::uint8 third)
    {
        const std::array bytes{first, second, third};
        offline.send(juce::MidiMessage{bytes.data(), static_cast<int>(bytes.size())});
    };
    send(0xbf, 0x00, 0x01);
    send(0x9f, 0x03, 0x7f);
    send(0x9f, 0x03, 0x7f);
    send(0x9f, 0x03, 0x00);
    offline.midiInput.poll();
    check(offline.session.loadGeneration(Deck::a) == 0 &&
              offline.session.loadGeneration(Deck::b) == 1,
          "Browse followed by a held Load 2 requests a single load in the correct deck");
    check(offline.browser.loadFeedback().contains(juce::String::fromUTF8("Load 2 → B")) &&
              offline.browser.loadFeedback().contains("Cargando"),
          "Load B shows that the request was accepted");
    offline.expectLoaded(Deck::b, tree.second.file);
    offline.press(kLoadA);
    offline.expectLoaded(Deck::a, tree.second.file);
}

void startDoubleLoadFixture(Rig &rig, const Tree &tree)
{
    rig.drop(tree.first.file);
    rig.expectList(2, tree.first.file.getFileName());
    rig.press(kLoadA);
    rig.expectLoaded(Deck::a, tree.first.file);
    rig.session.play(Deck::a);
    rig.wait([&](const auto &) { return rig.session.canReplacePlaying(Deck::a); },
             "start playback and wait for a deck eligible for double Load");
    rig.browse(1);
    check(rig.selected() == tree.second.file.getFileName(), "select the replacement track");
}

void doubleLoadNeedsRelease(const Tree &tree)
{
    Rig rig;
    startDoubleLoadFixture(rig, tree);
    const auto generation = rig.session.loadGeneration(Deck::a);
    rig.note(16, kLoadA, true);
    rig.midiInput.poll();
    rig.note(16, kLoadA, true);
    rig.midiInput.poll();
    check(rig.session.canReplacePlaying(Deck::a) &&
              rig.session.loadGeneration(Deck::a) == generation,
          "two NoteOn packets without a release leave the old track playing");
    rig.note(16, kLoadA, false);
    rig.midiInput.poll();
    rig.loadClock += 600;
    rig.press(kLoadA);
    check(!rig.session.canReplacePlaying(Deck::a) &&
              rig.session.loadGeneration(Deck::a) == generation,
          "the second distinct press at the deadline starts decode and preserves old track info");
    rig.press(kLoadA);
    rig.expectLoaded(Deck::a, tree.second.file, State::paused);
    check(rig.session.loadGeneration(Deck::a) == generation + 1 &&
              rig.session.loadGeneration(Deck::b) == 0,
          "a third press while decoding neither repeats the load nor affects the other deck");
    rig.browser.previous(Deck::a);
    rig.wait([&](const auto &view) { return view.tracks[0].file == tree.first.file; },
             "previous track history advances only after a successful double Load");
}

void doubleLoadInvalidation(const Tree &tree)
{
    Rig rig;
    startDoubleLoadFixture(rig, tree);
    rig.press(kLoadA);
    rig.loadClock += 601;
    rig.press(kLoadA);
    check(rig.session.canReplacePlaying(Deck::a),
          "an expired confirmation needs two fresh presses");

    rig.shiftBrowse(1);
    rig.shiftBrowse(2);
    rig.press(kLoadA);
    check(rig.session.canReplacePlaying(Deck::a), "source preview cancels a pending double Load");
    rig.browse(-1);
    rig.browse(1);
    rig.press(kLoadA);
    check(rig.session.canReplacePlaying(Deck::a),
          "leaving and returning to a row invalidates Load");

    rig.drop(tree.latest.file);
    rig.expectList(1, tree.latest.file.getFileName());
    rig.drop(tree.second.file);
    rig.expectList(2, tree.second.file.getFileName());
    rig.press(kLoadA);
    check(rig.session.canReplacePlaying(Deck::a),
          "leaving and returning to a folder invalidates Load");

    rig.press(kLoadB);
    rig.expectLoaded(Deck::b, tree.second.file);
    rig.press(kLoadA);
    check(rig.session.canReplacePlaying(Deck::a), "an intervening Load on B invalidates Load on A");

    rig.session.seek(Deck::a, 0.5);
    rig.wait([&](const auto &) { return rig.session.canReplacePlaying(Deck::a); },
             "apply an intervening transport edit");
    rig.press(kLoadA);
    check(rig.session.canReplacePlaying(Deck::a), "a transport edit invalidates Load");

    rig.browser.load(Deck::a);
    rig.browser.load(Deck::a);
    check(rig.session.canReplacePlaying(Deck::a), "other load paths remain protected");
}

void doubleLoadOnScreen(const Tree &tree)
{
    Rig rig;
    startDoubleLoadFixture(rig, tree);
    auto &button = findControl<juce::Button>(rig.browser, "library-load-a");
    check(button.isEnabled(), "Cargar A offers confirmation during eligible playback");
    button.onClick();
    check(rig.browser.loadFeedback().contains("Pulsa Load otra vez para reemplazar") &&
              rig.session.canReplacePlaying(Deck::a),
          "first screen click shows the prompt and preserves playback");
    rig.loadClock += 601;
    check(rig.browser.loadFeedback().isEmpty(), "the expired prompt disappears");
    button.onClick();
    rig.press(kLoadA);
    button.onClick();
    check(rig.session.canReplacePlaying(Deck::a), "mixing screen and MIDI does not confirm");
    button.onClick();
    rig.expectLoaded(Deck::a, tree.second.file, State::paused);
}

void doubleLoadDelayedInput(const Tree &tree)
{
    Rig rig;
    startDoubleLoadFixture(rig, tree);
    rig.loadClock = 2000.;
    rig.browser.loadFromController(Deck::a, 1399.);
    check(rig.browser.loadFeedback().isEmpty(),
          "a stale first packet does not arm the confirmation");
    rig.browser.loadFromController(Deck::a, 2001.);
    check(rig.browser.loadFeedback().isEmpty(), "a future packet does not arm the confirmation");

    rig.browser.loadFromController(Deck::a, 1700.);
    rig.browser.loadFromController(Deck::a, 1600.);
    check(rig.browser.loadFeedback().isEmpty(), "an out-of-order packet does not confirm");
    rig.browser.loadFromController(Deck::a, 1700.);
    rig.loadClock = 2301.;
    rig.browser.loadFromController(Deck::a, 2299.);
    check(rig.session.canReplacePlaying(Deck::a), "dispatch after the deadline cannot confirm");
    rig.browser.loadFromController(Deck::a, 2300.);
    rig.expectLoaded(Deck::a, tree.second.file, State::paused);
}

void doubleLoadDecodeFailure(const Tree &tree)
{
    const Workspace workspace;
    const auto corrupt = workspace.directory.getChildFile("Corrupt.wav");
    check(corrupt.replaceWithText("invalid WAV fixture"), "prepare corrupt fixture");
    Rig rig;
    startDoubleLoadFixture(rig, tree);
    const auto generation = rig.session.loadGeneration(Deck::a);
    rig.drop(corrupt);
    rig.expectList(1, corrupt.getFileName());
    rig.press(kLoadA);
    rig.press(kLoadA);
    rig.wait([&](const auto &) { return rig.session.replacementReceipt(Deck::a).generation != 0; },
             "observe replacement decode failure");
    const auto result = rig.session.replacementReceipt(Deck::a);
    const auto view = rig.session.poll();
    check(result.error.isNotEmpty() && rig.browser.loadFeedback().contains(result.error) &&
              view.tracks[0].file == tree.first.file && view.tracks[0].generation == generation &&
              view.tracks[0].error.isEmpty() && view.engine.decks[0].state == State::playing,
          "decode failure explains the error without losing the track or playback");
}

void captureNavigation(Rig &rig, const Tree &tree)
{
    const auto output =
        makeDirectory(juce::File::getCurrentWorkingDirectory().getChildFile("folder-screens"));
    rig.drop(tree.root);
    rig.expectList(3, tree.atRoot.file.getFileName());
    for (const auto size : {juce::Point<int>{960, 185}, {1280, 241}, {1920, 356}})
    {
        rig.browser.setSize(size.x, size.y);
        fixture::capture(rig.browser, output, "browser-folders-" + juce::String{size.x});
    }
    rig.browse(1);
    rig.press(kBrowsePress);
    rig.expectList(3, tree.first.file.getFileName());
    fixture::capture(rig.browser, output, "browser-subfolder");
}
} // namespace

void checkFolderNavigation()
{
    const Tree tree;
    Rig rig;
    navigateFolders(rig, tree);
    restoreFolderPosition();
    restoreBatchPosition();
    loadTracks(rig, tree);
    sortAndLoad(tree);
    checkDrop(rig, tree);
    checkLooseBatch(tree);
    checkMixedBatch(Tree{});
    checkRoots(tree);
    checkPreviewWithoutCatalog(tree);
    std::cout << "PASS: recursive preview, mixed selection, save and reopen, bounded roots and "
                 "offline catalog"
              << std::endl;
    browseBoundaries(tree);
    explicitSources(tree);
    std::cout << "PASS: Browse stays on tracks after reverse bursts, Shift press selects sources"
              << std::endl;
    loadFromCurrentSource(tree);
    analyzeTemporaryFolder(tree);
    temporaryAnalysisErrors();
    removedTrack(rig, tree);
    removedFolder(rig);
    loadGuards(rig, tree);
    loadWithoutOutput(tree);
    doubleLoadNeedsRelease(tree);
    doubleLoadInvalidation(tree);
    doubleLoadOnScreen(tree);
    doubleLoadDelayedInput(tree);
    doubleLoadDecodeFailure(tree);
    rig.wait([&](const auto &) { return rig.browser.library().ready; }, "catalog ready");
    check(rig.browser.library().sources.total == 0 && !rig.browser.library().importing,
          "filesystem navigation does not create catalog references");
    captureNavigation(rig, tree);
    std::cout << "PASS: external drop, hierarchical Browse, MIDI Load A/B and filesystem selection"
              << std::endl;
}
