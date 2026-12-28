#include "BrowserMenuFixture.h"
#include "app/LiveControls.h"
#include "app/Text.h"
#include "ui/DeckView.h"
#include "ui/WaveOverview.h"

#include <cmath>

namespace
{
using namespace dj;
using audio::Deck;
using fixture::check;

struct TransitionFiles
{
    juce::File directory =
        juce::File::getCurrentWorkingDirectory().getNonexistentChildFile("transition-check", {});

    TransitionFiles() { check(directory.createDirectory().wasOk(), "isolated transition folder"); }
    ~TransitionFiles() { directory.deleteRecursively(); }

    auto preferences() const -> juce::File { return directory.getChildFile("output-v1.json"); }
};

struct Rig
{
    explicit Rig(const juce::File &file, std::unique_ptr<audio::test::TestBackend> backend =
                                             std::make_unique<audio::test::TestBackend>())
        : hw(backend->hw), session(std::move(backend), file)
    {
        a.setSize(475, 320);
        b.setSize(475, 320);
    }

    void show(const app::ViewState &view)
    {
        live.update(view);
        a.show(view.engine.decks[0], view.tracks[0], true);
        b.show(view.engine.decks[1], view.tracks[1], true);
    }

    auto tick() -> app::ViewState
    {
        fixture::renderSilentBlock(hw);
        const auto view = session.poll();
        show(view);
        return view;
    }

    auto load(Deck id, const juce::File &file) -> std::uint64_t
    {
        const auto generation = session.load(id, file);
        check(generation != 0, "accept transition test load");
        const auto index = static_cast<std::size_t>(id);
        fixture::waitFor(
            &hw, session,
            [&](const auto &state)
            {
                show(state);
                return state.engine.decks[index].loadGeneration == generation &&
                       live.decks[index].markRequest == 0 && live.decks[index].marksReady;
            },
            "transition test marks restored");
        return generation;
    }

    void waitForSave()
    {
        fixture::waitFor(
            &hw, session,
            [&](const auto &state)
            {
                show(state);
                return !live.decks[0].transitionRequest && !live.decks[1].transitionRequest;
            },
            "transition edits acknowledged");
    }

    auto overview(Deck id) -> ui::WaveOverview &
    {
        auto &view = id == Deck::a ? a : b;
        auto *result = dynamic_cast<ui::WaveOverview *>(view.findChildWithID("wave-overview"));
        check(result != nullptr, "find actual miniature slider");
        return *result;
    }

    const audio::test::Hardware &hw;
    app::Session session;
    app::LiveControls live{session};
    ui::DeckView a{session, Deck::a, live}, b{session, Deck::b, live};
};

#if JUCE_MAC
void contextClick(ui::WaveOverview &overview, float fraction, bool ctrl)
{
    const auto now = juce::Time::getCurrentTime();
    const auto area = overview.getLocalBounds().toFloat().reduced(4.F, 2.F);
    const juce::Point<float> where{area.getX() + area.getWidth() * fraction, area.getCentreY()};
    const auto modifiers =
        ctrl ? juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::leftButtonModifier
             : juce::ModifierKeys::rightButtonModifier;
    const juce::MouseEvent event{juce::Desktop::getInstance().getMainMouseSource(),
                                 where,
                                 juce::ModifierKeys{modifiers},
                                 0,
                                 0,
                                 0,
                                 0,
                                 0,
                                 &overview,
                                 &overview,
                                 now,
                                 where,
                                 now,
                                 1,
                                 false};
    overview.mouseDown(event);
    overview.mouseDrag(event);
    overview.mouseUp(event);
}

void openAtPlayhead(ui::WaveOverview &overview)
{
    check(overview.keyPressed({juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0}),
          "Shift+F10 opens transition menu");
}

void saveWithMenus(Rig &rig)
{
    auto &overview = rig.overview(Deck::a);
    const auto before = rig.tick().engine.decks[0].positionSeconds;
    contextClick(overview, .25F, false);
    check(overview.getValue() == before && rig.tick().engine.decks[0].positionSeconds == before,
          "right mouse down, drag and up cannot seek");
    rig.session.seek(Deck::a, 5.);
    rig.tick();
    fixture::useTrackMenu(true, false);
    check(!rig.live.decks[0].entry && rig.live.decks[0].transitionRequest,
          "edit waits for acknowledgement before showing a marker");
    rig.waitForSave();
    check(rig.live.decks[0].entry == 15. && rig.live.decks[1].entry == 15. &&
              rig.tick().engine.decks[0].positionSeconds == 5.,
          "shared entry uses fixed pointer instant and leaves playback at its current position");

    rig.session.seek(Deck::a, 40.);
    rig.tick();
    openAtPlayhead(overview);
    fixture::useTrackMenu(true, false, 2);
    rig.waitForSave();
    check(rig.live.decks[0].exit == 40. && rig.live.decks[1].exit == 40. &&
              overview.getDescription().contains(app::transitionTime(15.)) &&
              overview.getDescription().contains(app::transitionTime(40.)),
          "keyboard marking uses confirmed position and both times are accessible");

    contextClick(overview, .85F, true);
    auto *popup = juce::Component::getCurrentlyModalComponent();
    check(popup != nullptr, "Control-click opens transition menu");
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("transition-screens");
    check(folder.createDirectory().wasOk(), "transition captures folder");
    fixture::capture(*popup, folder, "menu-marcas-cruzadas");
    fixture::useTrackMenu(false);
    check(rig.tick().engine.decks[0].positionSeconds == 40.,
          "Control-click and Escape preserve the position");
}
#endif

void checkRejections(Rig &rig, std::uint64_t generation)
{
    auto &side = rig.live.decks[0];
    check(!rig.live.editTransitionMark(Deck::a, generation,
                                       {app::TransitionMark::entry, 41., 15., 40.}),
          "reject crossed marks");
    check(!rig.live.editTransitionMark(Deck::a, generation,
                                       {app::TransitionMark::exit, 55., {}, 40.}),
          "reject edits from a stale menu");
    const auto source = side.markSource;
    auto invalid = std::make_shared<library::Track>(*source);
    invalid->rate = 0.;
    side.markSource = invalid;
    check(rig.live.editTransitionMark(Deck::a, generation,
                                      {app::TransitionMark::entry, 11., 15., 40.}),
          "submit a worker-side error");
    rig.waitForSave();
    check(side.entry == 15. && rig.live.decks[1].entry == 15. &&
              rig.live.notice.contains("reintentar"),
          "failed write preserves the confirmed marker on both decks");
    side.markSource = source;
}
} // namespace

void checkTransitionMenu()
{
    TransitionFiles files;
    const fixture::SilentFile first(files.directory, "transition-a", 48000, 16);
    const fixture::SilentFile next(files.directory, "transition-b", 48000, 16);
    {
        Rig rig(files.preferences());
        const auto generation = rig.load(Deck::a, first.file);
        rig.load(Deck::b, first.file);
#if JUCE_MAC
        saveWithMenus(rig);
#else
        check(rig.live.editTransitionMark(Deck::a, generation,
                                          {app::TransitionMark::entry, 15., {}, {}}),
              "save entry");
        rig.waitForSave();
        check(rig.live.editTransitionMark(Deck::a, generation,
                                          {app::TransitionMark::exit, 40., 15., {}}),
              "save exit");
        rig.waitForSave();
#endif
        checkRejections(rig, generation);
#if JUCE_MAC
        openAtPlayhead(rig.overview(Deck::a));
#endif
        const auto replacement = rig.session.load(Deck::a, next.file);
        check(replacement != 0 &&
                  !rig.live.editTransitionMark(Deck::a, generation,
                                               {app::TransitionMark::entry, 3., 15., 40.}),
              "replacement invalidates the menu immediately");
        rig.tick();
#if JUCE_MAC
        fixture::flushMenuChoice();
        check(juce::Component::getCurrentlyModalComponent() == nullptr,
              "loading a new generation dismisses the old menu");
#endif
    }
    {
        Rig reopened(files.preferences());
        const auto generation = reopened.load(Deck::a, first.file);
        auto &side = reopened.live.decks[0];
        check(side.entry == 15. && side.exit == 40., "restore both marks on reopen");
        check(reopened.live.editTransitionMark(Deck::a, generation,
                                               {app::TransitionMark::entry, {}, 15., 40.}),
              "remove only entry");
        reopened.waitForSave();
        check(!side.entry && side.exit == 40., "exit remains after removing entry");
    }
    std::cout << "PASS: transition menus, acknowledgement, mirrored decks and recall" << std::endl;
}
