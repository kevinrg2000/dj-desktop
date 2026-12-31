#include "SilentCabin.h"
#include "app/ClipStudio.h"
#include "features/clips/ClipPanel.h"
#include "infrastructure/ClipStore.h"
#include "ui/Cabin.h"

namespace
{
using namespace dj;
using namespace dj::fixture;

struct Workspace
{
    juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getNonexistentChildFile("dj-piano-check", {});
    Workspace() { check(dir.createDirectory().wasOk(), "create isolated piano test directory"); }
    ~Workspace() { dir.deleteRecursively(); }
};

void seed(const std::filesystem::path &path)
{
    clips::ClipStore store(path);
    constexpr int rate = 48000;
    clips::Project project{"piano-ui", "Compases de prueba", 12000, {}, {}};
    project.patternId = 2;
    project.title = "Variación";
    project.sequence = {2};
    const auto frames = clips::framesAt(4, rate, project.bpm100);
    project.clips = {
        {"long", "Toma larga", 0, 1, rate, frames, 4},
        {"short", "Toma corta", 0, 1, rate, clips::framesAt(1, rate, project.bpm100), 1}};
    project.parts = {{0, 1, 18, 0, 2, 100, 0}};
    for (const auto &clip : project.clips)
        store.write(clip.id,
                    {rate, std::vector<float>(clip.frames), std::vector<float>(clip.frames)});
    store.save(project);
}

template <typename Type> auto control(juce::Component &parent, const char *id) -> Type &
{
    auto *child = dynamic_cast<Type *>(parent.findChildWithID(id));
    check(child != nullptr, id);
    return *child;
}

void press(juce::Component &parent, const char *id)
{
    auto &button = control<juce::TextButton>(parent, id);
    check(button.isEnabled(), id);
    button.onClick();
}

auto event(juce::Component &target, juce::Point<float> where, juce::Point<float> origin,
           bool dragged, int extra = 0) -> juce::MouseEvent
{
    const auto now = juce::Time::getCurrentTime();
    return {juce::Desktop::getInstance().getMainMouseSource(),
            where,
            juce::ModifierKeys{juce::ModifierKeys::leftButtonModifier | extra},
            0,
            0,
            0,
            0,
            0,
            &target,
            &target,
            now,
            origin,
            now,
            1,
            dragged};
}

struct Fixture
{
    std::unique_ptr<audio::test::TestBackend> backend =
        std::make_unique<audio::test::TestBackend>();
    const audio::test::Hardware &hardware = backend->hw;
    app::Session session{std::move(backend)};
    app::ClipStudio studio;
    ui::ClipPanel panel;

    explicit Fixture(const std::filesystem::path &path)
        : studio(session, path), panel(studio, session)
    {
        panel.setSize(960, 396);
        settle();
    }

    void settle()
    {
        const auto state = waitFor(
            &hardware, session,
            [this](const auto &view)
            {
                studio.update(view);
                return studio.ready() && !studio.busy() && !view.tracks[0].loading &&
                       !view.tracks[1].loading;
            },
            "settle piano job");
        panel.update(state);
    }

    auto score() -> juce::Component &
    {
        auto &piano = control<ui::PianoEditor>(panel, "clips-piano-editor");
        auto *grid = control<juce::Viewport>(piano, "clips-piano-scroll").getViewedComponent();
        check(grid != nullptr, "piano viewport score");
        return *grid;
    }
};

void selectSecondLane(ui::ClipPanel &panel, ui::ClipTimeline &timeline)
{
    timeline.setBar(2);
    const auto width = static_cast<float>(timeline.getWidth() - 114);
    const auto height = static_cast<float>(timeline.getHeight() - 25);
    const juce::Point<float> position{111.F + width * 2.5F / 16.F, 25.F + height * 1.5F / 4.F};
    const auto click = event(timeline, position, position, false);
    static_cast<juce::Component &>(timeline).mouseDown(click);
    static_cast<juce::Component &>(timeline).mouseUp(click);
    check(timeline.selected() >= 0 && timeline.lane() == 1, "select second lane occurrence");
    press(panel, "clips-open-piano");
}

void checkLayout(const std::filesystem::path &base)
{
    seed(base / "Compases");
    auto backend = std::make_unique<audio::test::TestBackend>();
    const auto &hardware = backend->hw;
    app::Session session(std::move(backend));
    ui::Cabin cabin(session, false, base / "catalog.sqlite");
    cabin.setSize(960, 660);
    press(cabin, "clips-toggle");
    auto &panel = control<ui::ClipPanel>(cabin, "clips-panel");
    waitFor(
        &hardware, session,
        [&](const auto &)
        {
            juce::Timer::callPendingTimersSynchronously();
            return control<juce::TextButton>(panel, "clips-open-piano").isEnabled();
        },
        "open piano in complete cabin");
    selectSecondLane(panel, control<ui::ClipTimeline>(panel, "clips-timeline"));
    auto &piano = control<ui::PianoEditor>(panel, "clips-piano-editor");
    auto &scroll = control<juce::Viewport>(piano, "clips-piano-scroll");
    auto &root = control<juce::ComboBox>(piano, "clips-piano-root");
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("piano-screens");
    check(folder.createDirectory().wasOk(), "piano screenshots directory");
    for (const auto [width, height] :
         {std::pair{960, 660}, std::pair{1280, 800}, std::pair{1920, 1080}})
    {
        cabin.setSize(width, height);
        check(scroll.getWidth() >= 550 && scroll.getHeight() >= 145 &&
                  root.getBottom() <= piano.getHeight(),
              "piano and reference fit the cabin at all approved sizes");
        check(control<juce::TextButton>(panel, "clips-pfl").isVisible() &&
                  control<juce::TextButton>(panel, "clips-send-a").isVisible() &&
                  piano.selected().has_value(),
              "selected note, playback and send are visible from piano");
        capture(cabin, folder, "piano-" + juce::String(width), width == 1920 ? 2 : 1);
    }
}

void checkPreviewRoutes(Fixture &test)
{
    auto &route = control<juce::ComboBox>(test.panel, "clips-preview-destination");
    auto &play = control<juce::TextButton>(test.panel, "clips-pfl");
    auto choose = [&](int id)
    {
        route.setSelectedId(id, juce::dontSendNotification);
        route.onChange();
        test.settle();
    };
    choose(2);
    check(test.studio.previewAvailable(audio::PreviewRoute::master) && play.isEnabled() &&
              play.getButtonText().contains("Play") && !test.studio.previewing(),
          "available Master route shows Play without playing automatically");
    choose(1);
    check(route.getSelectedId() == 1 && !test.studio.previewing(),
          "return to PFL without starting playback");
}

void checkSelectionLimits(const std::filesystem::path &base)
{
    seed(base);
    Fixture test(base);
    auto &timeline = control<ui::ClipTimeline>(test.panel, "clips-timeline");
    auto &piano = control<ui::PianoEditor>(test.panel, "clips-piano-editor");
    selectSecondLane(test.panel, timeline);
    press(piano, "clips-piano-overview");
    timeline.setBar(1);
    press(test.panel, "clips-open-piano");
    auto &score = test.score();
    check(!piano.selected() && !control<juce::TextButton>(piano, "clips-piano-remove").isEnabled(),
          "opening an empty bar clears offscreen piano selection");
    check(score.keyPressed({juce::KeyPress::deleteKey, {}, 0}) && !test.studio.busy() &&
              test.studio.project().parts.size() == 1,
          "delete on an empty bar cannot remove a note from another bar");
    press(piano, "clips-piano-overview");
    selectSecondLane(test.panel, timeline);
    check(score.getDescription().contains("Carril 2") &&
              score.getDescription().contains("Toma larga") &&
              score.getDescription().contains("Nota seleccionada"),
          "accessible description identifies lane, selection, and source");
    check(score.keyPressed({'D', juce::ModifierKeys{juce::ModifierKeys::commandModifier}, 0}),
          "duplicate adjacent note");
    test.settle();
    press(piano, "clips-piano-overview");
    selectSecondLane(test.panel, timeline);
    check(test.studio.project().parts.size() == 2 &&
              control<juce::ComboBox>(piano, "clips-piano-duration").getNumItems() == 2,
          "duration stops at the next note on this lane");
}

void checkGestures(Fixture &test)
{
    auto &score = test.score();
    const auto input = [&](int key, int mods = 0)
    { check(score.keyPressed({key, juce::ModifierKeys{mods}, 0}), "piano keyboard shortcut"); };
    const auto step = static_cast<float>(score.getWidth() - 84) / 16.F;
    const juce::Point<float> start{84.F + 2.5F * step, 12.F * 25.F + 12.F};
    const auto nearRight = juce::Point<float>{84.F + 4.F * step - 2.F, start.y};
    score.mouseDown(event(score, nearRight, nearRight, false));
    score.mouseDrag(event(score, nearRight.translated(step, 0), nearRight, true));
    input(juce::KeyPress::escapeKey);
    score.mouseUp(event(score, nearRight.translated(step, 0), nearRight, true));
    check(!test.studio.busy() && test.studio.project().parts.front().length == 2,
          "Esc cancels right-edge drag before persistence");
    score.mouseDown(event(score, nearRight, nearRight, false));
    score.mouseDrag(event(score, nearRight.translated(step, 0), nearRight, true));
    score.mouseUp(event(score, nearRight.translated(step, 0), nearRight, true));
    test.settle();
    check(test.studio.project().parts.front().length == 3, "right-edge drag extends note");
    input(juce::KeyPress::upKey);
    test.settle();
    check(test.studio.project().parts.front().semitones == 1, "move note by one semitone");
    input(juce::KeyPress::rightKey, juce::ModifierKeys::shiftModifier);
    test.settle();
    check(test.studio.project().parts.front().length == 4, "keyboard extends note");
    input(juce::KeyPress::rightKey, juce::ModifierKeys::shiftModifier);
    check(!test.studio.busy(), "reject duration beyond the take");
    input(juce::KeyPress::deleteKey);
    test.settle();
    check(test.studio.project().parts.empty() && test.studio.project().clips.size() == 2,
          "delete note preserves both takes");
    press(control<ui::PianoEditor>(test.panel, "clips-piano-editor"), "clips-piano-undo");
    test.settle();
    check(test.studio.project().parts.front() == clips::Part{0, 1, 18, 0, 4, 100, 1},
          "undo restores duration and pitch");
}

void checkTrimAndCopy(Fixture &test)
{
    auto &score = test.score();
    const auto step = static_cast<float>(score.getWidth() - 84) / 16.F;
    const juce::Point<float> start{84.F + 2.F * step + 2.F, 11.F * 25.F + 12.F};
    const auto trimmed = start.translated(step, 0.F);
    score.mouseDown(event(score, start, start, false, juce::ModifierKeys::altModifier));
    score.mouseDrag(event(score, trimmed, start, true, juce::ModifierKeys::altModifier));
    score.mouseUp(event(score, trimmed, start, true));
    test.settle();
    check(test.studio.project().parts.front() == clips::Part{0, 1, 19, 1, 3, 100, 1},
          "left trim preserves pitch and advances the source offset");
    const auto copy = trimmed.translated(3.F * step, 0.F);
    score.mouseDown(event(score, trimmed, trimmed, false, juce::ModifierKeys::commandModifier));
    score.mouseDrag(event(score, copy, trimmed, true, juce::ModifierKeys::commandModifier));
    score.mouseUp(event(score, copy, trimmed, true));
    test.settle();
    check(test.studio.project().parts.size() == 2 &&
              test.studio.project().parts.back() == clips::Part{0, 1, 22, 1, 3, 100, 1},
          "copy keeps source offset and pitch and lands before the next bar");
}

void checkBankAndRename(Fixture &test)
{
    auto &piano = control<ui::PianoEditor>(test.panel, "clips-piano-editor");
    press(piano, "clips-piano-lane-4");
    auto &name = control<juce::TextEditor>(piano, "clips-piano-name");
    name.setText("Pulso");
    name.onTextChange();
    press(piano, "clips-piano-rename");
    test.settle();
    check(test.studio.project().laneNames[3] == "Pulso", "rename selected lane");
    auto &take = control<juce::ComboBox>(piano, "clips-piano-take");
    take.setSelectedId(2, juce::dontSendNotification);
    take.onChange();
    auto &root = control<juce::ComboBox>(piano, "clips-piano-root");
    root.setSelectedId(66, juce::dontSendNotification);
    root.onChange();
    test.settle();
    check(test.studio.project().clips[1].rootNote == 65, "save explicit Bank reference");
    press(piano, "clips-piano-centre");
    auto &score = test.score();
    check(score.keyPressed({juce::KeyPress::returnKey, {}, 0}), "Enter places Bank take");
    test.settle();
    check(std::ranges::any_of(test.studio.project().parts, [](const auto &part)
                              { return part == clips::Part{1, 3, 16, 0, 1, 100, 0}; }),
          "place short take at reference with unchanged timing");
    auto &duration = control<juce::ComboBox>(piano, "clips-piano-duration");
    check(!duration.isEnabled() && duration.getSelectedId() == 1, "show the one-step limit");
}
} // namespace

void checkPiano()
{
    Workspace sandbox;
    const auto path = std::filesystem::path(sandbox.dir.getFullPathName().toStdString());
    checkLayout(path / "Visual");
    checkSelectionLimits(path / "Selection");
    seed(path / "Actions");
    Fixture test(path / "Actions");
    auto &timeline = control<ui::ClipTimeline>(test.panel, "clips-timeline");
    selectSecondLane(test.panel, timeline);
    auto &piano = control<ui::PianoEditor>(test.panel, "clips-piano-editor");
    check(piano.bar() == 2 && piano.lane() == 1 && piano.selected().has_value(),
          "opening piano preserves the lane, bar, and selection");
    press(piano, "clips-piano-overview");
    check(timeline.isVisible() && timeline.visibleBar() == 2 && timeline.selected() >= 0 &&
              test.studio.project().patternId == 2,
          "return to montage preserves the pattern and selection");
    press(test.panel, "clips-open-piano");
    check(control<juce::Label>(test.panel, "clips-notice").getText().contains("Arrastra"),
          "piano shows the gesture hint without capture instructions");
    checkPreviewRoutes(test);
    checkGestures(test);
    checkTrimAndCopy(test);
    checkBankAndRename(test);
    press(piano, "clips-piano-overview");
    check(control<juce::TextButton>(timeline, "clips-lane-4").getButtonText() == "Pulso" &&
              timeline.lane() == 3,
          "renamed lane stays visible in the montage");
    std::cout << "PASS: native piano layout, cursor, gestures, reference and undo" << std::endl;
}
