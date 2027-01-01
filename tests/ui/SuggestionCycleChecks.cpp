#include "SilentCabin.h"
#include "app/LiveControls.h"
#include "features/library/TrackBrowser.h"
#include "infrastructure/MediaInfo.h"
#include "infrastructure/catalog/Catalog.h"

namespace
{
using namespace dj;
using fixture::check;

struct ScratchFolder
{
    juce::File folder =
        juce::File::getCurrentWorkingDirectory().getNonexistentChildFile("suggestion-cycle", {});
    ScratchFolder() { check(folder.createDirectory().wasOk(), "create suggestion fixtures"); }
    ~ScratchFolder() { folder.deleteRecursively(); }
};

template <class T> auto control(juce::Component &parent, const char *name) -> T &
{
    auto *found = parent.findChildWithID(name);
    for (auto *child : parent.getChildren())
        if (!found)
            found = child->findChildWithID(name);
    auto *typed = dynamic_cast<T *>(found);
    check(typed != nullptr, "find JUCE suggestion control");
    return *typed;
}

auto seed(const std::filesystem::path &database, const std::array<juce::File, 4> &files)
    -> library::Track
{
    library::Catalog catalog(database);
    std::vector<library::Track> tracks;
    for (const auto &file : files)
        tracks.push_back(library::inspect(file.getFullPathName().toStdString(), true));
    check(catalog.add(tracks) == 4, "store suggestion fixtures");
    constexpr std::array activity{.5, .52, .29, .83};
    constexpr std::array tempi{12000, 12080, 11880, 12200};
    const auto playlist = catalog.create("Selección de prueba");
    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        tracks[i] = catalog.find(tracks[i].path).value();
        catalog.saveAnalysis(tracks[i], {.frames = 2880000,
                                         .rate = 48000,
                                         .bpm100 = tempi[i],
                                         .key = 0,
                                         .energy = activity[i]});
        if (i == 3)
            for (int occurrence = 0; occurrence < 100; ++occurrence)
                catalog.append(playlist, tracks[i].id);
    }
    catalog.append(playlist, tracks[1].id);
    catalog.append(playlist, tracks[2].id);
    return catalog.find(tracks[0].path).value();
}

struct Cycle
{
    std::unique_ptr<audio::test::TestBackend> backend =
        std::make_unique<audio::test::TestBackend>();
    const audio::test::Hardware &hardware = backend->hw;
    app::Session session{std::move(backend)};
    app::LiveControls live{session};
    ui::TrackBrowser browser;
    library::Library &model = browser.library();
    juce::ListBox &origins = control<juce::ListBox>(browser, "library-sources");
    juce::TableListBox &table = control<juce::TableListBox>(browser, "library-results");
    juce::Label &notice = control<juce::Label>(browser, "library-notice");

    explicit Cycle(const std::filesystem::path &path) : browser(session, path)
    {
        model.setLiveControls(live);
        browser.setSize(960, 300);
        browser.setDocked(true);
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

    auto request() -> std::uint64_t
    {
        const auto previous = model.suggestion.ticket;
        check(model.suggest(audio::Deck::a), "request next suggestion");
        check(!model.suggest(audio::Deck::a), "block a duplicate request in flight");
        return previous;
    }

    void checkPendingLoad(const juce::File &fixtureFile)
    {
        const auto &track = model.page.rows.at(0);
        check(model.suggesting && !model.searching && table.getSelectedRow() == 0 &&
                  track.path == fixtureFile.getFullPathName().toStdString() &&
                  track.status == library::Status::available && fixtureFile.existsAsFile(),
              "pending suggestion still displays the valid previous fixture");
        check(session.canLoadFromBrowser(audio::Deck::a) &&
                  session.canLoadFromBrowser(audio::Deck::b),
              "both decks can receive loads before the pending selection is checked");
        const auto reference = session.loadGeneration(audio::Deck::a);
        browser.loadFromController(audio::Deck::b);
        control<juce::Button>(browser, "library-load-a").onClick();
        const auto state = session.poll();
        check(reference != 0 && session.loadGeneration(audio::Deck::a) == reference &&
                  session.loadGeneration(audio::Deck::b) == 0 && !state.tracks[0].loading &&
                  !state.tracks[1].loading && !state.engine.decks[0].commandPending &&
                  !state.engine.decks[1].commandPending,
              "controller and button leave both decks unchanged during a suggestion");
    }

    void expectSuggestion(const juce::File &file, std::size_t index, std::size_t count,
                          int rowIndex, std::uint64_t previous)
    {
        const auto origin = origins.getSelectedRow();
        wait(
            [&]
            {
                return !model.suggesting && previous != model.suggestion.ticket &&
                       model.suggestion.ticket != 0;
            },
            "publish current cycle selection");
        const auto &selected = model.suggestion;
        check(selected.count == count && selected.index == index && selected.match.has_value() &&
                  selected.match->track.path == file.getFullPathName().toStdString() &&
                  model.page.offset == 0 && model.page.total == 102 &&
                  table.getTableListBoxModel()->getNumRows() == 102 &&
                  table.getSelectedRow() == rowIndex && origins.getSelectedRow() == origin,
              "select each distinct suggestion at its position in the complete playlist");
        const auto &row = model.page.rows.at(static_cast<std::size_t>(rowIndex));
        check(row.item == selected.match->track.item, "focus the suggested occurrence");
        const auto fraction = juce::String(index + 1) + "/" + juce::String(count);
        const auto description = notice.getDescription();
        check(notice.getText().contains("BPM"),
              "keep the tempo unit in compact suggestion notices");
        const auto expected = file.getFileName().startsWith("Alfa")   ? "Energía estimada similar"
                              : file.getFileName().startsWith("Beta") ? "Menos energía"
                                                                      : "Más energía";
        check(description.contains(juce::String::fromUTF8(expected)) &&
                  notice.getTooltip().contains(juce::String::fromUTF8(expected)),
              "suggestion explains candidate activity relative to the selected deck");
        const auto tooltip =
            table.getTableListBoxModel()->getCellTooltip(rowIndex, ui::BrowserTable::title);
        if (!description.contains(fraction) || !description.contains("BPM") ||
            !tooltip.contains(fraction))
            throw std::runtime_error(("Missing " + fraction + " in suggestion notice '" +
                                      description + "' or row '" + tooltip + "'")
                                         .toStdString());
    }

    void next(const juce::File &file, std::size_t index, std::size_t count, int rowIndex)
    {
        expectSuggestion(file, index, count, rowIndex, request());
    }
};
} // namespace

void checkSuggestionCycle()
{
    const ScratchFolder fixtureFolder;
    const auto &folder = fixtureFolder.folder;
    const auto database = std::filesystem::path{
        folder.getChildFile("library.sqlite3").getFullPathName().toStdString()};
    const fixture::SilentFile reference(folder, "Referencia", 48000, 16);
    const fixture::SilentFile a(folder, "Alfa", 48000, 16);
    const fixture::SilentFile b(folder, "Beta", 48000, 16);
    const fixture::SilentFile c(folder, "Gamma", 48000, 16);
    const auto stored = seed(database, {reference.file, a.file, b.file, c.file});
    Cycle cycle(database);
    const auto generation = cycle.session.load(audio::Deck::a, reference.file, stored);
    check(generation != 0, "load silent suggestion reference");
    cycle.wait([&] { return cycle.model.canSuggest(audio::Deck::a); }, "prepare suggestion cycle");
    auto *origins = cycle.origins.getListBoxModel();
    int playlist{-1};
    for (int row = 0; row < origins->getNumRows(); ++row)
        if (origins->getNameForRow(row).contains(juce::String::fromUTF8("Selección de prueba")))
            playlist = row;
    check(playlist >= 0, "find suggestion test playlist");
    cycle.origins.selectRow(playlist);
    cycle.wait([&] { return cycle.table.getTableListBoxModel()->getNumRows() == 102; },
               "read the complete playlist with repeated occurrences");

    cycle.table.selectRow(0);
    const auto firstRequest = cycle.request();
    cycle.checkPendingLoad(c.file);
    cycle.expectSuggestion(a.file, 0, 3, 100, firstRequest);
    const auto gallery =
        juce::File::getCurrentWorkingDirectory().getChildFile("suggestion-cycle-screens");
    check(gallery.createDirectory().wasOk(), "create suggestion screenshot directory");
    fixture::capture(cycle.browser, gallery, "sugerencia-primera-960");
    cycle.browser.setSize(1280, 360);
    cycle.next(b.file, 1, 3, 101);
    fixture::capture(cycle.browser, gallery, "sugerencia-segunda-1280");
    cycle.browser.setSize(1920, 540);
    cycle.next(c.file, 2, 3, 0);
    fixture::capture(cycle.browser, gallery, "sugerencia-tercera-1920", 2);
    cycle.next(a.file, 0, 3, 100);
    cycle.table.selectRow(1);
    check(!cycle.model.suggestion.ticket, "manual selection clears cycle");
    cycle.next(a.file, 0, 3, 100);
    check(a.file.deleteFile(), "remove one silent fixture after its recommendation");
    cycle.next(b.file, 0, 2, 101);
    check(b.file.deleteFile(), "remove second silent fixture");
    cycle.next(c.file, 0, 1, 0);
    auto *viewport = cycle.table.getViewport();
    viewport->setViewPosition(viewport->getViewPositionX(), cycle.table.getRowHeight() * 50);
    check(cycle.table.getSelectedRow() == 0 && cycle.table.getComponentForRowNumber(0) == nullptr,
          "scroll the selected candidate out of sight without changing selection");
    cycle.next(c.file, 0, 1, 0);
    check(cycle.table.getComponentForRowNumber(0) != nullptr,
          "suggesting the same candidate brings its row back into view");
    check(cycle.live.setTargetBpm(audio::Deck::a, generation, 12005), "edit reference tempo");
    cycle.wait([&] { return !cycle.model.suggestion.ticket; },
               "a reference tempo change invalidates the active cycle");
    cycle.next(c.file, 0, 1, 0);
    check(c.file.deleteFile(), "remove the last available alternative");
    const auto prior = cycle.model.suggestion.ticket;
    check(cycle.model.suggest(audio::Deck::a), "request a now empty suggestion cycle");
    cycle.wait(
        [&]
        {
            return cycle.model.suggestion.ticket && cycle.model.suggestion.ticket != prior &&
                   !cycle.model.suggesting;
        },
        "publish the empty cycle");
    check(!cycle.model.suggestion.match &&
              cycle.notice.getDescription().contains("Sin sugerencias en esta vista"),
          "explain the view with no verified candidates");
    const auto state = cycle.session.snapshot();
    check(state.decks[0].loadGeneration == generation && !state.decks[0].playRequested &&
              state.decks[1].state == audio::State::empty,
          "cycling suggestions keeps both decks idle");
}
