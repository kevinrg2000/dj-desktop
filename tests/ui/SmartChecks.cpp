#include "BrowserMenuFixture.h"
#include "features/library/TrackBrowser.h"
#include "infrastructure/MediaInfo.h"
#include "infrastructure/catalog/Catalog.h"

namespace
{
using namespace dj;
using fixture::check;

struct PreparationFolder
{
    juce::File folder =
        juce::File::getCurrentWorkingDirectory().getNonexistentChildFile("preparation-check", {});
    PreparationFolder() { check(folder.createDirectory().wasOk(), "create preparation directory"); }
    ~PreparationFolder() { folder.deleteRecursively(); }
};

template <class T> auto control(juce::Component &owner, const char *id) -> T &
{
    auto *match = owner.findChildWithID(id);
    for (auto *child : owner.getChildren())
        if (!match)
            match = child->findChildWithID(id);
    auto *found = dynamic_cast<T *>(match);
    check(found != nullptr, id);
    return *found;
}

void stampDiagnosticSignal(const juce::File &file)
{
    // Numeric wideband data goes only to the simulated backend. No physical device or music.
    juce::FileOutputStream output(file);
    check(output.openedOk() && output.setPosition(44), "open PCM fixture payload");
    std::array<short, 1024> block{};
    std::uint32_t state = 197U;
    for (auto &sample : block)
    {
        state = state * 1664525U + 1013904223U;
        sample = static_cast<short>(static_cast<int>(state & 32767U) - 16383);
    }
    for (int remaining = 48000 * 60; remaining > 0;)
    {
        const auto used = std::min(remaining, static_cast<int>(block.size()));
        for (int index = 0; index < used; ++index)
            check(output.writeShort(block[static_cast<std::size_t>(index)]),
                  "write diagnostic PCM");
        remaining -= used;
    }
    output.flush();
}

auto renderDiagnostic(const audio::test::Hardware &hardware) -> bool
{
    check(hardware.callback != nullptr, "attached memory backend");
    std::array<float, 128> left{}, right{};
    std::array<float *, 2> buffers{left.data(), right.data()};
    hardware.callback->audioDeviceIOCallbackWithContext(nullptr, 0, buffers.data(), 2, 128, {});
    return std::ranges::any_of(left, [](float sample) { return std::abs(sample) > .001F; });
}

struct Preparation
{
    std::unique_ptr<audio::test::TestBackend> backend =
        std::make_unique<audio::test::TestBackend>();
    const audio::test::Hardware &hardware = backend->hw;
    app::Session session{std::move(backend)};
    ui::TrackBrowser browser;
    library::Library &model = browser.library();
    bool diagnostic{};

    explicit Preparation(const std::filesystem::path &db) : browser(session, db)
    {
        browser.setSize(1280, 400);
        browser.setDocked(true);
        wait([&] { return model.ready && model.sources.total == 3; }, "prepare saved library");
    }

    void wait(const auto &condition, const char *action)
    {
        fixture::waitFor(
            nullptr, session,
            [&](const auto &view)
            {
                if (diagnostic)
                    renderDiagnostic(hardware);
                else
                    fixture::renderSilentBlock(hardware);
                juce::Timer::callPendingTimersSynchronously();
                browser.show(view);
                return !model.searching && condition();
            },
            action);
    }

    void source(const juce::String &name)
    {
        auto &list = control<juce::ListBox>(browser, "library-sources");
        for (int index = 0; index < list.getListBoxModel()->getNumRows(); ++index)
            if (list.getListBoxModel()->getNameForRow(index).startsWith(name))
                return list.selectRow(index);
        check(false, "find preparation source");
    }
};

void seed(const std::filesystem::path &db, const std::array<juce::File, 3> &files)
{
    library::Catalog catalog(db);
    for (std::size_t i = 0; i < files.size(); ++i)
    {
        const auto track = library::inspect(files[i].getFullPathName().toStdString(), true);
        check(catalog.add({track}) == 1, "save silent preparation reference");
        const auto saved = catalog.find(track.path).value();
        constexpr std::array tempos{11800, 12400, 12401};
        catalog.saveAnalysis(saved,
                             {.frames = 2880000, .rate = 48000, .bpm100 = tempos[i], .key = 0});
        if (i == 0)
        {
            const auto session =
                catalog.startHistory(juce::Time::getCurrentTime().toMilliseconds());
            catalog.appendHistory(session, {saved.id, saved.revision}, 0,
                                  juce::Time::getCurrentTime().toMilliseconds());
        }
    }
}

#if JUCE_MAC
void set(juce::Component &form, const char *id, const juce::String &text)
{
    auto &field = control<juce::TextEditor>(form, id);
    field.setText(text, false);
    field.onTextChange();
}

void smart(Preparation &test, const juce::File &gallery)
{
    control<juce::Button>(test.browser, "library-filters").onClick();
    fixture::useTrackMenu(true, false, 6);
    auto *window =
        dynamic_cast<juce::DialogWindow *>(juce::Component::getCurrentlyModalComponent());
    check(window && window->getContentComponent(), "open smart rule editor from Filters");
    auto &form = *window->getContentComponent();
    set(form, "library-smart-name", "Apertura");
    set(form, "library-smart-min-bpm", "118,00");
    set(form, "library-smart-max-bpm", "124.00");
    auto &feedback = control<juce::Label>(form, "library-smart-feedback");
    test.wait([&] { return feedback.getText() == "2 coincidencias"; }, "count inclusive rule");
    fixture::capture(form, gallery, "smart-list-rule");
    control<juce::Button>(form, "library-smart-save").onClick();
    auto &cancel = control<juce::Button>(form, "library-smart-cancel");
    check(!cancel.isEnabled() &&
              (!window->getCloseButton() || !window->getCloseButton()->isEnabled()),
          "cannot cancel an already submitted write");
    cancel.onClick();
    check(window->isCurrentlyModal(false), "keep editor until the catalog acknowledges the write");
    test.wait([&] { return test.model.sources.smartLists.size() == 1; }, "save dynamic source");
    test.source("Apertura");
    test.wait([&] { return test.model.page.total == 2; }, "open dynamic results");
    check(test.model.page.rows.front().analysis->bpm100 == 11800 &&
              test.model.page.rows.back().analysis->bpm100 == 12400,
          "dynamic results ordered by BPM");
}
#endif

void playDiagnostic(Preparation &test, const juce::File &file)
{
    const auto load = test.session.load(audio::Deck::a, file);
    check(load != 0, "load diagnostic catalog fixture");
    fixture::waitFor(
        &test.hardware, test.session,
        [&](const auto &view)
        {
            test.browser.show(view);
            const auto &track = view.tracks[0];
            const auto &voice = view.engine.decks[0];
            return voice.loadGeneration == load && !voice.commandPending && !track.loading &&
                   track.generation == load && track.source;
        },
        "remember loaded reference before rendering history");
    test.diagnostic = true;
    test.session.setCrossfader(0.F);
    test.session.play(audio::Deck::a);
}

void renderBlocks(const Preparation &test, int count)
{
    bool heard = false;
    for (int block = 0; block < count; ++block)
        heard |= renderDiagnostic(test.hardware);
    check(heard, "numeric data reaches simulated master buffers");
}

void history(Preparation &test, const juce::File &gallery, const juce::File &signal)
{
    test.source("Historial");
    test.wait([&] { return test.model.page.total == 1 && test.model.page.rows.front().playedAt; },
              "reopen historical occurrence with timestamp");
    check(!test.model.activeHistory() && test.session.snapshot().historySession == 0,
          "history requires opt-in after reopening");
    fixture::capture(test.browser, gallery, "history-saved-session");
    auto &toggle = control<juce::Button>(test.browser, "library-history-toggle");
    toggle.onClick();
    test.wait(
        [&]
        {
            return test.model.activeHistory() > 0 && test.model.page.total == 0 &&
                   test.session.snapshot().historySession > 0;
        },
        "enable a separate history session");
    check(test.model.sources.history.size() == 2 && test.model.sources.history.front().count == 0,
          "activating history does not insert past or silent tracks");
    playDiagnostic(test, signal);
    renderBlocks(test, 3375); // 9 s at the fake device's 48 kHz / 128 frames.
    test.wait([&] { return test.model.page.total == 0; }, "no entry before ten seconds");
    renderBlocks(test, 470); // Pass the threshold without a consumer/UI poll.
    toggle.onClick();
    test.wait(
        [&]
        {
            return !test.model.activeHistory() && !test.session.snapshot().historySession &&
                   test.model.page.total == 1;
        },
        "stop flushes a confirmed pending event");
    const auto &entry = test.model.page.rows.front();
    check(entry.path == signal.getFullPathName().toStdString() && entry.playedDeck == 0 &&
              entry.playedAt >= test.model.sources.history.front().startedAt &&
              test.session.snapshot().decks[0].playRequested,
          "save the identity and first master timestamp without interrupting playback");
}

void closeHistory(const std::filesystem::path &db, const juce::File &signal)
{
    {
        Preparation test(db);
        test.source("Historial");
        control<juce::Button>(test.browser, "library-history-toggle").onClick();
        test.wait(
            [&]
            { return test.session.snapshot().historySession > 0 && test.model.page.total == 0; },
            "open a history to validate close-and-drain");
        playDiagnostic(test, signal);
        renderBlocks(test, 3850);
        // Do not poll the event before destroying the browser.
    }
    library::Catalog reopened(db);
    const auto sessions = reopened.sources().history;
    check(sessions.size() == 3 && sessions.front().count == 1,
          "close before UI polling still persists the confirmed history event");
}
} // namespace

void checkPreparation()
{
    PreparationFolder local;
    const auto db = std::filesystem::path{
        local.folder.getChildFile("catalog.sqlite3").getFullPathName().toStdString()};
    const fixture::SilentFile a(local.folder, "Alfa", 48000, 16);
    const fixture::SilentFile b(local.folder, "Beta", 48000, 16);
    const fixture::SilentFile c(local.folder, "Gamma", 48000, 16);
    stampDiagnosticSignal(a.file);
    seed(db, {a.file, b.file, c.file});
    const auto gallery =
        juce::File::getCurrentWorkingDirectory().getChildFile("preparation-screens");
    check(gallery.createDirectory().wasOk(), "create preparation gallery");
    {
        Preparation test(db);
#if JUCE_MAC
        smart(test, gallery);
#endif
        const auto state = test.session.snapshot();
        check(!state.decks[0].loadGeneration && !state.decks[1].loadGeneration,
              "preparation views leave both decks empty");
        history(test, gallery, a.file);
    }
    closeHistory(db, a.file);
    Preparation clearing(db);
    clearing.source("Historial");
    clearing.model.startHistory();
    clearing.wait([&] { return clearing.session.snapshot().historySession > 0; },
                  "activate before clearing the catalog");
    clearing.model.clear();
    clearing.wait(
        [&]
        {
            return !clearing.session.snapshot().historySession && !clearing.model.activeHistory() &&
                   clearing.model.sources.total == 0 && clearing.model.sources.smartLists.empty() &&
                   clearing.model.sources.history.empty();
        },
        "clear removes sessions and rules and stops the audio history");
    check(a.file.existsAsFile(), "clear keeps source media");
}
