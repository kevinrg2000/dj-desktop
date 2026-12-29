#include "BrowserMenuFixture.h"
#include "SilentCabin.h"
#include "app/ClipJobs.h"
#include "app/ClipStudio.h"
#include "app/LiveControls.h"
#include "features/clips/ClipPanel.h"
#include "infrastructure/ClipStore.h"
#include "ui/Cabin.h"
#include <cmath>
namespace
{
using namespace dj;
using namespace dj::fixture;
using audio::Deck;
using audio::State;
struct Setup
{
    std::unique_ptr<audio::test::TestBackend> backend =
        std::make_unique<audio::test::TestBackend>();
    const audio::test::Hardware &hardware = backend->hw;
    app::Session session{std::move(backend)};
    app::ClipStudio studio;
    explicit Setup(const std::filesystem::path &path) : studio(session, path)
    {
        settle();
        check(studio.ready(), "open clip projects");
    }
    auto tick() -> app::ViewState
    {
        renderSilentBlock(hardware);
        auto v = session.poll();
        studio.update(v);
        return v;
    }
    auto settle() -> app::ViewState
    {
        const auto result = waitFor(
            &hardware, session,
            [this](const auto &view)
            {
                studio.update(view);
                return !studio.busy() && !view.tracks[0].loading && !view.tracks[1].loading &&
                       !view.engine.decks[0].commandPending && !view.engine.decks[1].commandPending;
            },
            "clip worker and engine acknowledgment");
        return result;
    }
};
struct Workspace
{
    juce::File dir =
        juce::File::getCurrentWorkingDirectory().getNonexistentChildFile("clip-test", "");
    Workspace() { check(dir.createDirectory().wasOk(), "temporary clip workspace"); }
    ~Workspace() { dir.deleteRecursively(); }
};
auto button(juce::Component &parent, const char *id) -> juce::Button &
{
    auto *found = dynamic_cast<juce::Button *>(parent.findChildWithID(id));
    check(found != nullptr, id);
    return *found;
}
constexpr int kGridGutter{111}, kGridPadding{3}, kGridRuler{25};
auto gridPoint(const ui::ClipTimeline &timeline, float tick, int lane) -> juce::Point<float>
{
    constexpr int kLanes{4};
    const auto gridWidth = static_cast<float>(timeline.getWidth() - kGridGutter - kGridPadding);
    const auto ticks = timeline.visibleBar() > 0 ? clips::kBar : clips::kEnd;
    const auto height = timeline.getHeight() - kGridRuler;
    const auto top = height * lane / kLanes;
    const auto bottom = height * (lane + 1) / kLanes;
    return {kGridGutter + tick * gridWidth / static_cast<float>(ticks),
            static_cast<float>(kGridRuler) + static_cast<float>(top + bottom) * .5F};
}
void clickClip(ui::ClipTimeline &line, float tick, int lane, int modifiers = 0)
{
    auto &target = static_cast<juce::Component &>(line);
    const auto point = gridPoint(line, tick, lane);
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent event{
        juce::Desktop::getInstance().getMainMouseSource(),
        point,
        juce::ModifierKeys{juce::ModifierKeys::leftButtonModifier | modifiers},
        0,
        0,
        0,
        0,
        0,
        &line,
        &line,
        now,
        point,
        now,
        1,
        false};
    target.mouseDown(event);
    target.mouseUp(event);
}
auto screens() -> juce::File
{
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("clip-screens");
    check(folder.createDirectory().wasOk(), "clip screenshots");
    return folder;
}
void checkSamplerSource(Setup &s, ui::ClipPanel &editor)
{
    s.session.sample(Deck::a, 0, 0, 8);
    const auto v = s.tick();
    check(!v.engine.decks[0].playRequested && v.engine.decks[0].sampleActive[0],
          "sampler runs with paused deck");
    editor.update(v);
    editor.triggerMark();
    check(s.studio.marked(0), "sampler alone allows marking first beat");
    editor.update(s.tick());
    editor.triggerCapture();
    check(s.studio.status().state == audio::CaptureState::waiting, "arm from sampler");
    s.session.sample(Deck::a, 0, 0, 0);
    editor.update(s.settle());
    check(!s.studio.marked(0) && s.studio.project().clips.empty(),
          "stopped sampler invalidates mark and partial take");
}
void checkHalfProgress(ui::ClipPanel &editor)
{
    auto *bar = editor.findChildWithID("clips-progress");
    check(bar && bar->isVisible() && bar->getWidth() > 50, "capture progress visible");
    const auto image = bar->createComponentSnapshot(bar->getLocalBounds());
    const auto centre = image.getHeight() / 2;
    const auto filled = image.getPixelAt(image.getWidth() / 4, centre);
    const auto empty = image.getPixelAt(image.getWidth() * 3 / 4, centre);
    check(filled != empty && image.getPixelAt(image.getWidth() * 48 / 100, centre) == filled &&
              image.getPixelAt(image.getWidth() * 52 / 100, centre) == empty,
          "capture bar matches sample clock at halfway without timer delays");
}
void startCaptureSource(Setup &s, const juce::File &input)
{
    check(s.session.load(Deck::a, input) != 0, "load source for capture completion checks");
    s.settle();
    s.session.play(Deck::a);
    s.tick();
}
void captureThroughFinalBlock(Setup &s, bool stopBeforeFinalBlock = false)
{
    const auto range = s.studio.status();
    check(range.state == audio::CaptureState::waiting && range.end > range.start,
          "capture has a bounded window before rendering");
    const auto limit = range.end - (stopBeforeFinalBlock ? 128U : 0U);
    for (auto clock = range.clock; clock < limit; clock += 128)
        renderSilentBlock(s.hardware);
    check(s.studio.status().state == (stopBeforeFinalBlock ? audio::CaptureState::recording
                                                           : audio::CaptureState::complete),
          "engine reaches capture boundary without a studio update");
}
void checkCancelledCaptures(Setup &s)
{
    using enum audio::CaptureState;
    auto &store = s.studio;
    store.mark(0);
    store.arm(0, 1, "Antes del final");
    captureThroughFinalBlock(s, true);
    store.cancel();
    store.cancel();
    s.settle();
    check(store.project().clips.empty() && store.status().state == idle,
          "repeated cancellation before the final block discards the take once");
}
void checkInterruptedCapture(const std::filesystem::path &path, const juce::File &input)
{
    using enum audio::CaptureState;
    Setup s(path);
    startCaptureSource(s, input);
    auto &store = s.studio;
    store.mark(0);
    store.arm(0, 1, "Salida interrumpida");
    check(store.status().state == waiting, "arm capture before interrupting the route");
    s.hardware.callback->audioDeviceStopped();
    store.update(s.session.poll());
    check(!store.busy() && store.status().state == idle && store.project().clips.empty(),
          "interrupted route cleans up the take without saving it");
}
void checkRecreatedStudio(const std::filesystem::path &path, const juce::File &input)
{
    using enum audio::CaptureState;
    auto backend = std::make_unique<audio::test::TestBackend>();
    const auto &hw = backend->hw;
    app::Session session(std::move(backend));
    check(session.load(Deck::a, input) != 0, "load source for same-session recreation");
    waitFor(
        &hw, session,
        [](const auto &v) { return !v.tracks[0].loading && !v.engine.decks[0].commandPending; },
        "confirm source before closing studio");
    session.play(Deck::a);
    for (int pass = 0; pass < 3; ++pass)
    {
        if (pass == 1)
            renderSilentBlock(hw);
        app::ClipStudio studio(session, path);
        waitFor(
            &hw, session,
            [&](const auto &v)
            {
                studio.update(v);
                return studio.ready() && !studio.busy();
            },
            "open studio on retained session");
        check(studio.status().state == idle && studio.project().clips.empty(),
              "retained session clears abandoned cancellation without rearming");
        studio.mark(0);
        studio.arm(0, 1);
        check(studio.status().state == waiting, "explicit arm after reopening studio");
    }
}
void checkCaptureCompletion(const std::filesystem::path &path, const juce::File &input)
{
    const auto unicode = juce::String::fromUTF8("á");
    const auto maxName = juce::String::repeatedString(unicode, 60);
    {
        Setup s(path);
        startCaptureSource(s, input);
        checkCancelledCaptures(s);
        auto &store = s.studio;
        store.mark(0);
        for (const auto &invalid : {juce::String("Dos\nlineas"), maxName + unicode})
        {
            store.arm(0, 1, invalid);
            check(!store.busy() && store.status().state == audio::CaptureState::idle,
                  "invalid names are rejected before arming capture");
        }
        store.arm(0, 1, maxName);
        captureThroughFinalBlock(s);
        const auto previous = store.notice();
        store.cancel();
        store.cancel();
        check(store.notice() == previous, "late cancellation does not show a cancellation notice");
        s.settle();
        check(store.project().clips.size() == 1 &&
                  store.project().clips.front().name == maxName.toStdString(),
              "late cancellation preserves the completed take with its Unicode name once");
    }
    {
        Setup s(path);
        check(s.studio.project().clips.size() == 1 && s.studio.wave(0),
              "late cancellation preserves take across reopen");
        startCaptureSource(s, input);
        s.studio.mark(0);
        s.studio.arm(0, 1, "Antes de cerrar");
        captureThroughFinalBlock(s);
    }
    Setup reopened(path);
    check(reopened.studio.project().clips.size() == 2 &&
              reopened.studio.project().clips.back().name == "Antes de cerrar" &&
              reopened.studio.wave(1) &&
              reopened.studio.status().state == audio::CaptureState::idle,
          "close before studio update preserves completed take and reopen stays idle");
}
void record(Setup &s, const juce::File &input)
{
    auto &store = s.studio;
    check(s.session.load(Deck::a, input) != 0, "load silent source");
    s.settle();
    store.mark(0);
    check(!store.marked(0), "do not mark stopped deck");
    ui::ClipPanel editor(store, s.session);
    editor.setSize(1280, 510);
    checkSamplerSource(s, editor);
    s.session.play(Deck::a);
    auto view = s.tick();
    check(!s.session.eject(Deck::a), "cannot clear playing deck");
    editor.update(view);
    editor.triggerMark();
    check(store.marked(0), "UI mark 1");
    editor.update(s.tick());
    editor.triggerCapture();
    check(store.busy() && store.status().state == audio::CaptureState::waiting, "UI arm");
    store.cancel();
    s.settle();
    check(store.project().clips.empty(), "cancelled take absent");
    for (int source : {0, 2})
    {
        store.mark(source);
        store.arm(source, 2, source == 0 ? "Origen" : "Mezcla");
        check(store.busy(), "capture active");
        const auto range = store.status();
        check(range.start > range.clock &&
                  range.end - range.start == static_cast<std::uint64_t>(4 * range.rate),
              "two bars at 120");
        if (source == 0)
        {
            const auto frames = range.start - range.clock + (range.end - range.start) / 2;
            for (std::uint64_t offset = 0; offset < frames; offset += 128)
                renderSilentBlock(s.hardware);
            editor.update(s.tick());
            check(store.status().state == audio::CaptureState::recording, "recording state");
            checkHalfProgress(editor);
            capture(editor, screens(), "recording");
        }
        s.settle();
    }
    check(store.project().clips.size() == 2 && store.wave(0) && store.wave(1),
          "two captured takes with waves");
    check(store.project().clips[1].source == 2, "stereo master capture");
    s.session.pause(Deck::a);
    s.settle();
    check(s.session.eject(Deck::a), "eject paused");
    s.settle();
    check(s.session.canRestore(Deck::a), "deck empty after confirmation");
}
void dragPart(Setup &s)
{
    ui::ClipTimeline timeline(s.studio);
    // Ten pixels per tick. Grab eight ticks inside the part.
    timeline.setSize(kGridGutter + 10 * clips::kEnd + kGridPadding, 225);
    timeline.setSnap(1);
    juce::Component &target = timeline;
    const auto stamp = juce::Time::getCurrentTime();
    const auto move = [&](float fromTick, float toTick)
    {
        const auto from = gridPoint(timeline, fromTick, 0);
        const auto event = [&](float tick, bool dragged)
        {
            return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),
                                    gridPoint(timeline, tick, 0),
                                    juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &target,
                                    &target, stamp, from, stamp, 1, dragged);
        };
        target.mouseDown(event(fromTick, false));
        target.mouseDrag(event(toTick, true));
        target.mouseUp(event(toTick, true));
        s.settle();
        return s.studio.project().parts.at(0).start;
    };
    check(move(8, 24) == 16, "drag part from inside");
    check(move(24, 1) == 16, "reject negative starting position");
    check(move(24, 123) == 16, "reject end beyond grid");
    check(move(24, -1) == 16, "reject drop in gutter");
    s.studio.undo();
    s.settle();
    check(s.studio.project().parts.at(0).start == 0, "only valid drag enters undo history");
}
void moveAcrossBars(Setup &s)
{
    auto &model = s.studio;
    check(model.place({0, 0, 12, 8, 4}), "one beat cut from the middle of a take");
    s.settle();
    check(model.place({1, 0, 20, 0, 4}), "neighboring beat");
    s.settle();
    ui::ClipPanel panel(model, s.session);
    panel.setSize(1280, 510);
    panel.update(s.tick());
    auto *snap = dynamic_cast<juce::ComboBox *>(panel.findChildWithID("clips-snap"));
    auto *line = dynamic_cast<ui::ClipTimeline *>(panel.findChildWithID("clips-timeline"));
    check(snap && line, "native snap control and timeline");
    const auto step = [&](int id, int ticks)
    {
        snap->setSelectedId(id, juce::sendNotificationSync);
        check(line->snap() == ticks, "snap maps to sixteenth notes");
    };
    const auto key = [&](int code)
    {
        check(static_cast<juce::Component &>(*line).keyPressed(juce::KeyPress(code)), "move beat");
        panel.update(s.settle());
    };
    step(2, 4);
    clickClip(*line, 12.25F, 0);
    key(juce::KeyPress::rightKey);
    check(line->tick() == 16, "beat four moves to the next downbeat");
    key(juce::KeyPress::rightKey);
    check(line->tick() == 16 && !model.busy(), "neighbor blocks overlap");
    key(juce::KeyPress::downKey);
    step(1, 16);
    key(juce::KeyPress::rightKey);
    step(3, 2);
    key(juce::KeyPress::leftKey);
    step(4, 1);
    key(juce::KeyPress::rightKey);
    check(line->tick() == 31 && line->lane() == 1, "move across bars and lanes including subbeats");
    line->undo();
    panel.update(s.settle());
    check(model.project().parts.at(0).start == 30, "undo one sixteenth");
    line->redo();
    panel.update(s.settle());
    check(model.project().parts.at(0) == clips::Part{0, 1, 31, 8, 4}, "redo retains offset");
}

struct ClipGesture
{
    ui::ClipTimeline &line;
    juce::Point<float> origin;
    juce::Time stamp{juce::Time::getCurrentTime()};

    int modifiers{};

    explicit ClipGesture(ui::ClipTimeline &target)
        : ClipGesture(target, gridPoint(target, 2.5F * clips::kBar, 1))
    {
    }

    ClipGesture(ui::ClipTimeline &target, juce::Point<float> initial, int mods = 0)
        : line(target), origin(initial), modifiers(mods)
    {
        static_cast<juce::Component &>(line).mouseDown(event(origin, false));
    }

    auto point(int bar, int lane) const -> juce::Point<float>
    {
        return gridPoint(line, (static_cast<float>(bar) - .5F) * clips::kBar, lane);
    }

    auto event(juce::Point<float> position, bool moved) -> juce::MouseEvent
    {
        return {juce::Desktop::getInstance().getMainMouseSource(),
                position,
                juce::ModifierKeys{juce::ModifierKeys::leftButtonModifier | modifiers},
                0,
                0,
                0,
                0,
                0,
                &line,
                &line,
                stamp,
                origin,
                stamp,
                1,
                moved};
    }

    void dragTo(int bar, int lane)
    {
        static_cast<juce::Component &>(line).mouseDrag(event(point(bar, lane), true));
    }

    void dropAt(int bar, int lane)
    {
        static_cast<juce::Component &>(line).mouseUp(event(point(bar, lane), true));
    }

    void release() { static_cast<juce::Component &>(line).mouseUp(event(origin, false)); }

    void escape()
    {
        check(static_cast<juce::Component &>(line).keyPressed(
                  juce::KeyPress{juce::KeyPress::escapeKey}),
              "Escape consumes pending clip move");
    }
};
constexpr clips::Part kSourcePart{1, 1, 32, 4, 16}, kMovedPart{1, 1, 64, 4, 16};

auto chooseProject(Setup &s, bool populated) -> int
{
    const auto &all = s.studio.projects();
    const auto found = std::ranges::find_if(
        all, [populated](const auto &project)
        { return populated ? !project.parts.empty() : project.parts.empty(); });
    check(found != all.end(), "find stored project");
    return static_cast<int>(found - all.begin());
}

void rejectClipMoves(Setup &s, ui::ClipPanel &panel, ui::ClipTimeline &line, juce::Label &notice)
{
    const auto initial = s.studio.project().parts;
    const auto revision = s.studio.version();
    auto cancelled = ClipGesture{line};
    cancelled.dragTo(5, 1);
    check(notice.getText().contains("+8 tiempos"), "preview states the beat displacement");
    capture(panel, screens(), "destino-compas-5");
    cancelled.escape();
    cancelled.dropAt(5, 1);
    check(!notice.getText().contains("+8 tiempos"), "Escape clears the pending preview");
    auto occupied = ClipGesture{line};
    occupied.dragTo(6, 0);
    check(notice.getText().containsIgnoreCase("ocupado"),
          "preview identifies the conflicting clip");
    capture(panel, screens(), "destino-ocupado");
    occupied.dropAt(6, 0);
    check(notice.getText().containsIgnoreCase("ocupado"), "drop reports conflict in text");
    auto outside = ClipGesture{line};
    outside.dragTo(9, 1);
    outside.dropAt(9, 1);
    check(notice.getText().contains(tr("no cabe en el patrón")),
          "out-of-bounds drop reports the pattern extent");
    auto focus = ClipGesture{line};
    focus.dragTo(5, 1);
    static_cast<juce::Component &>(line).focusLost(juce::Component::focusChangedDirectly);
    focus.dropAt(5, 1);
    check(s.studio.project().parts == initial && s.studio.version() == revision && !s.studio.busy(),
          "invalid releases and focus cancellation leave placements and history untouched");
    auto stale = ClipGesture{line};
    stale.dragTo(5, 1);
    s.studio.select(chooseProject(s, false));
    stale.dropAt(5, 1);
    panel.update(s.settle());
    check(s.studio.project().parts.empty(),
          "drop after project change does not place in new project");
    s.studio.select(chooseProject(s, true));
    panel.update(s.settle());
    check(s.studio.project().parts == initial, "project change also leaves the source intact");
}

void checkBankDrag(Setup &s, ui::ClipPanel &panel, ui::ClipTimeline &line)
{
    auto *bank = dynamic_cast<juce::ListBox *>(panel.findChildWithID("clips-bank"));
    check(bank && bank->getListBoxModel(), "compact bank exposes its drag source");
    juce::SparseSet<int> row;
    row.addRange({0, 1});
    const auto description = bank->getListBoxModel()->getDragSourceDescription(row);
    auto &target = static_cast<juce::DragAndDropTarget &>(line);
    const juce::DragAndDropTarget::SourceDetails drop{description, bank,
                                                      gridPoint(line, 34.5F, 0).toInt()};
    check(target.isInterestedInDragSource(drop), "recognize a current bank drag");
    target.itemDragMove(drop);
    target.itemDropped(drop);
    panel.update(s.settle());
    check(s.studio.project().parts.back() == clips::Part{0, 0, 32, 0, 32},
          "bank drop uses the snapped position and full take");
    check(!target.isInterestedInDragSource(drop), "ignore a bank drag from another revision");
    line.undo();
    panel.update(s.settle());
    check(s.studio.project().parts.size() == 3 && s.studio.project().parts.at(1) == kMovedPart,
          "undo bank placement leaves the moved occurrence");
}

void moveAtCabinSize(Setup &s, const juce::File &silence)
{
    record(s, silence);
    for (const auto part : {clips::Part{0, 0, 0, 0, 32}, kSourcePart, clips::Part{0, 0, 80, 0, 32}})
    {
        check(s.studio.place(part), "place reference pieces");
        s.settle();
    }
    s.studio.create("Montaje paralelo", 12000);
    s.settle();
    s.studio.select(chooseProject(s, true));
    s.settle();
    ui::ClipPanel panel(s.studio, s.session);
    panel.setSize(960, 430);
    panel.update(s.tick());
    auto *snap = dynamic_cast<juce::ComboBox *>(panel.findChildWithID("clips-snap"));
    auto *line = dynamic_cast<ui::ClipTimeline *>(panel.findChildWithID("clips-timeline"));
    auto *notice = dynamic_cast<juce::Label *>(panel.findChildWithID("clips-notice"));
    check(snap && line && notice && line->getHeight() >= 150, "compact panel exposes four lanes");
    snap->setSelectedId(1, juce::sendNotificationSync);
    capture(panel, screens(), "compas-3");
    rejectClipMoves(s, panel, *line, *notice);
    clickClip(*line, 32.25F, 1);
    auto valid = ClipGesture{*line};
    valid.dragTo(5, 1);
    valid.dropAt(5, 1);
    check(line->tick() == 32, "cursor holds source until edit is persisted");
    panel.update(s.settle());
    check(s.studio.project().parts.at(1) == kMovedPart && line->tick() == 64 && line->lane() == 1,
          "drop moves the reference with its source offset after persistence");
    capture(panel, screens(), "compas-5");
    line->undo();
    panel.update(s.settle());
    check(s.studio.project().parts.at(1) == kSourcePart && !s.studio.canUndo(),
          "only the accepted drag enters history");
    line->redo();
    panel.update(s.settle());
    check(s.studio.project().parts.at(1) == kMovedPart, "redo preserves cut offset and length");
    checkBankDrag(s, panel, *line);
}

void sendMovedBar(Setup &s)
{
    s.studio.select(chooseProject(s, true));
    s.settle();
    check(s.studio.project().parts.at(1) == kMovedPart, "reopen exact moved occurrence");
    s.studio.send(Deck::a, 5, 5);
    auto view = s.settle();
    const auto &loaded = view.engine.decks[0];
    const auto &waveform = view.tracks[0].waveform;
    check(loaded.state == State::paused && !loaded.playRequested && loaded.positionSeconds == 0 &&
              loaded.durationSeconds == 2 && waveform && waveform->bpm == 120,
          "send only bar five to paused empty deck");
    check(waveform->pulseFrame == 0 && waveform->firstBeatFrame == 0 &&
              waveform->beatFrames.empty(),
          "deck A starts with the chosen bar at frame zero on the uniform project grid");
    ui::ClipPanel panel(s.studio, s.session);
    panel.setSize(1280, 360);
    panel.update(view);
    auto *line = dynamic_cast<ui::ClipTimeline *>(panel.findChildWithID("clips-timeline"));
    check(line != nullptr, "timeline visible after reopen");
    clickClip(*line, 64.25F, 1);
    check(button(panel, "clips-remove").isEnabled(), "select saved occurrence to remove");
    button(panel, "clips-remove").onClick();
    view = s.settle();
    check(s.studio.project().parts.size() == 2 && s.studio.project().clips.size() == 2 &&
              view.engine.decks[0].durationSeconds == 2 && s.studio.wave(1),
          "removal keeps both bank takes and the loaded copy");
}

void edits(Setup &s)
{
    auto &model = s.studio;
    check(model.place({0, 0, 0, 0, 32}), "add take to lane");
    s.settle();
    dragPart(s);
    check(!model.place({1, 0, 31, 0, 32}), "reject overlap");
    check(model.place({1, 1, 16, 0, 32}), "allow overlap on second lane");
    s.settle();
    check(model.cut(0, 4, 8), "remove one beat");
    s.settle();
    const auto split = model.project().parts;
    check(split.size() == 3 && split[0].length == 4 && split[1].start == 8 && split[1].offset == 8,
          "gap remains");
    model.undo();
    s.settle();
    check(model.project().parts.size() == 2, "undo gap");
    model.redo();
    s.settle();
    check(model.project().parts == split, "redo gap");
    ui::ClipTimeline grid(model);
    grid.setSize(980, 260);
    grid.setSnap(1);
    clickClip(grid, .25F, 0);
    auto &component = static_cast<juce::Component &>(grid);
    check(component.keyPressed(juce::KeyPress(juce::KeyPress::rightKey)), "keyboard timeline");
    s.settle();
    check(model.project().parts.front().start == 1, "move by a quarter beat");
}
void checkAutoLoop(Setup &s, const app::ViewState &loaded)
{
    app::LiveControls live(s.session);
    live.update(loaded);
    for (auto id : {"b.auto", "b.pad4"})
    {
        live.dispatch(id, 1);
        live.dispatch(id, 0);
    }
    const auto &channel = live.decks[1];
    check(channel.tempo == 120 && channel.sound.loop && channel.sound.loopStart == 0 &&
              channel.sound.loopEnd == 4,
          "eight-beat loop uses project tempo");
    auto deck = s.tick().engine.decks[1];
    check(!deck.playRequested && deck.positionSeconds == 0, "loop waits for explicit play");
    s.session.play(Deck::b);
    for (int i = 0; i < 1499; ++i)
        renderSilentBlock(s.hardware);
    deck = s.session.poll().engine.decks[1];
    check(deck.positionSeconds > 3.99, "approach loop end at 48 kHz");
    renderSilentBlock(s.hardware);
    deck = s.tick().engine.decks[1];
    check(deck.state == State::playing && deck.positionSeconds < .01, "wrap to start on B");
    s.session.pause(Deck::b);
    s.settle();
}
void send(Setup &s)
{
    auto &model = s.studio;
    model.send(Deck::b, 2, 3);
    const auto result = s.settle();
    const auto &deck = result.engine.decks[1];
    const auto &waveform = result.tracks[1].waveform;
    check(deck.state == State::paused && !deck.playRequested && deck.positionSeconds == 0 &&
              deck.durationSeconds == 4 && waveform && waveform->bpm == 120 &&
              !result.tracks[1].source,
          "send two bars in pause with waveform");
    check(waveform->pulseFrame == 0 && waveform->firstBeatFrame == 0 &&
              waveform->beatFrames.empty(),
          "deck B retains the project grid for silent material");
    check(result.tracks[1].name.contains("Montaje 01"), "deck displays the project name");
    checkAutoLoop(s, result);
    const auto previous = result.tracks[1].generation;
    model.send(Deck::b, 1, 1);
    check(!model.busy() && s.session.loadGeneration(Deck::b) == previous, "protect occupied deck");
    check(model.cut(0, 1, 5), "remove moved clip");
    s.settle();
    check(s.session.loadGeneration(Deck::b) == previous && model.project().clips.size() == 2,
          "original and loaded copy independent");
    s.session.play(Deck::b);
    s.tick();
    model.mark(1);
    model.arm(1, 1);
    check(model.busy(), "re-record B");
    s.session.pause(Deck::b);
    s.settle();
    check(model.project().clips.size() == 2, "interruption never creates a partial clip");
    check(s.session.eject(Deck::b), "release B");
    s.settle();
}
void reload(Setup &s, const juce::File &source)
{
    auto &m = s.studio;
    check(m.project().parts.size() == 2 && m.project().clips.size() == 2 && m.wave(0) && m.wave(1),
          "persistent edit and bank");
    check(s.session.canRestore(Deck::a) && s.session.canRestore(Deck::b), "no auto-load");
    m.send(Deck::a, 2, 3);
    check(s.session.load(Deck::a, source) != 0, "manual action during render");
    auto v = s.settle();
    check(v.tracks[0].file == source && v.engine.decks[0].state == State::ready,
          "manual action wins");
    m.create(juce::String::fromUTF8("Edición Ñ"), 12345);
    s.settle();
    check(m.projects().size() == 2 && m.project().bpm100 == 12345 && m.project().clips.empty(),
          "new project");
    m.select(0);
    s.settle();
    check(m.project().clips.size() == 2, "switch back");
}
auto formBody() -> juce::Component &
{
    auto *dialog =
        dynamic_cast<juce::DialogWindow *>(juce::Component::getCurrentlyModalComponent());
    check(dialog && dialog->getContentComponent(), "clip form opened");
    return *dialog->getContentComponent();
}

auto combo(juce::Component &c, const char *id) -> juce::ComboBox &
{
    auto *field = dynamic_cast<juce::ComboBox *>(c.findChildWithID(id));
    check(field != nullptr, id);
    return *field;
}

void changeLevel(ui::ClipTimeline &line, const char *control, int value)
{
    button(line, control).onClick();
    auto &form = formBody();
    auto *slider = dynamic_cast<juce::Slider *>(form.findChildWithID("clips-level-value"));
    check(slider && slider->getMinimum() == 0 && slider->getMaximum() == 100,
          "bounded level control");
    slider->setValue(value, juce::sendNotificationSync);
    button(form, "clips-confirm").onClick();
}

void testBrushGestures(Setup &s, ui::ClipTimeline &line)
{
    line.setBankClip(0);
    line.setSnap(1);
    line.setBar(1);
    check(line.visibleBar() == 1, "show one measure");
    auto start = ClipGesture{line, gridPoint(line, .5F, 3), juce::ModifierKeys::commandModifier};
    auto &target = static_cast<juce::Component &>(line);
    const auto end = gridPoint(line, 3.5F, 3);
    start.modifiers = 0; // Releasing Command mid-drag must preserve the chosen gesture.
    target.mouseDrag(start.event(end, true));
    check(s.studio.project().parts.empty() && !s.studio.busy(), "brush previews before release");
    target.mouseUp(start.event(end, true));
    s.settle();
    line.updateProject(false);
    const std::vector<clips::Part> expected{
        {0, 3, 0, 0, 1}, {0, 3, 1, 0, 1}, {0, 3, 2, 0, 1}, {0, 3, 3, 0, 1}};
    check(s.studio.project().parts == expected, "brush fills all intermediate steps in lane four");
    line.undo();
    s.settle();
    line.updateProject(false);
    check(s.studio.project().parts.empty(), "undo entire brush stroke");
    line.redo();
    s.settle();
    line.updateProject(false);
    check(s.studio.project().parts == expected, "redo stroke");
    auto cancel = ClipGesture{line, gridPoint(line, 4.5F, 3), juce::ModifierKeys::commandModifier};
    target.mouseDrag(cancel.event(gridPoint(line, 6.5F, 3), true));
    cancel.escape();
    cancel.release();
    check(s.studio.project().parts == expected && !s.studio.busy(), "Escape discards brush draft");
    auto existing = ClipGesture{line, gridPoint(line, 2.5F, 3)};
    existing.release();
    check(!s.studio.busy() && line.selected() == 2, "painting on an occupied step only selects it");
    auto cross = ClipGesture{line, gridPoint(line, 4.5F, 3), juce::ModifierKeys::commandModifier};
    target.mouseDrag(cross.event(gridPoint(line, .5F, 3), true));
    target.mouseUp(cross.event(gridPoint(line, .5F, 3), true));
    s.settle();
    line.updateProject(false);
    auto paintedAcross = expected;
    paintedAcross.push_back({0, 3, 4, 0, 1});
    check(s.studio.project().parts == paintedAcross, "painting leaves the occupied steps intact");
    line.undo();
    s.settle();
    line.updateProject(false);
    auto altTap = ClipGesture{line, gridPoint(line, 1.5F, 3), juce::ModifierKeys::altModifier};
    altTap.release();
    check(!s.studio.busy() && s.studio.project().parts == expected, "Option click cannot erase");
    auto abandon = ClipGesture{line, gridPoint(line, 1.5F, 3), juce::ModifierKeys::altModifier};
    target.mouseDrag(abandon.event(end, true));
    abandon.escape();
    target.mouseUp(abandon.event(end, true));
    check(!s.studio.busy() && s.studio.project().parts == expected,
          "Escape cancels the erase draft");
    auto erase = ClipGesture{line, gridPoint(line, 1.5F, 3), juce::ModifierKeys::altModifier};
    target.mouseUp(erase.event(end, true));
    s.settle();
    line.updateProject(false);
    check(s.studio.project().parts == std::vector<clips::Part>{expected.front()},
          "erase stroke only removes the touched occurrences");
}

void testPatternGrid(Setup &s, const juce::File &file)
{
    const auto generation = s.session.load(Deck::a, file);
    check(generation != 0, "load silent grid fixture");
    const auto state = s.settle().engine.decks[0];
    const app::SoundSource slice{Deck::a, generation, state.positionSeconds};
    check(s.studio.saveSound("Step", 1, slice).isEmpty(), "save one silent step from A");
    s.settle();
    ui::ClipTimeline line(s.studio);
    line.setSize(900, 225);
    testBrushGestures(s, line);
    line.setBar(2);
    auto &target = static_cast<juce::Component &>(line);
    check(target.keyPressed(juce::KeyPress{juce::KeyPress::returnKey}), "paint by keyboard");
    s.settle();
    line.updateProject(false);
    check(s.studio.project().parts.back() == clips::Part{0, 3, 16, 0, 1},
          "keyboard painting uses the second bar");
    changeLevel(line, "clips-hit-level", 38);
    s.settle();
    line.updateProject(false);
    changeLevel(line, "clips-lane-level-4", 67);
    s.settle();
    line.updateProject(false);
    button(line, "clips-lane-mute-4").onClick();
    s.settle();
    line.updateProject(false);
    const auto &project = s.studio.project();
    check(project.parts.back().gain == 38 && project.parts.front().gain == 100 &&
              project.levels[3] == 67 && project.muted[3] && !project.muted[2],
          "independent levels and mute for lane four");
    line.undo();
    s.settle();
    check(!s.studio.project().muted[3] && s.studio.project().levels[3] == 67,
          "mute is undoable without changing the stored level");
}

void repeatAndSend(Setup &s)
{
    auto &studio = s.studio;
    check(studio.place({0, 0, 0, 0, 32}), "place two bars");
    ui::ClipPanel editor(studio, s.session);
    editor.setSize(1280, 380);
    editor.update(s.settle());
    auto *timeline = dynamic_cast<ui::ClipTimeline *>(editor.findChildWithID("clips-timeline"));
    check(timeline != nullptr, "timeline before duplication");
    clickClip(*timeline, .25F, 0);
    auto &duplicate = button(editor, "clips-duplicate");
    check(duplicate.isEnabled(), "repeat selected part");
    duplicate.onClick();
    editor.update(s.settle());
    check(timeline && timeline->tick() == 32 && timeline->selected() == 1 &&
              studio.project().parts.back() == clips::Part{0, 0, 32, 0, 32},
          "select the saved adjacent copy");
    button(editor, "clips-undo").onClick();
    editor.update(s.settle());
    check(studio.project().parts.size() == 1, "undo duplicate keeps original");
    button(editor, "clips-redo").onClick();
    editor.update(s.settle());
    check(studio.project().parts.size() == 2, "redo duplicate");
    clickClip(*timeline, .25F, 0);
    duplicate.onClick();
    check(!studio.busy() && studio.project().parts.size() == 2, "reject occupied duplicate");
    button(editor, "clips-send-b").onClick();
    auto &form = formBody();
    auto &first = combo(form, "clips-send-first");
    auto &last = combo(form, "clips-send-last");
    check(first.getSelectedId() == 1 && last.getSelectedId() == 4,
          "limit send to the four occupied bars");
    capture(form, screens(), "envio-cuatro");
    first.setSelectedId(5, juce::sendNotificationSync);
    check(!button(form, "clips-confirm").isEnabled(), "disable reversed range");
    last.setSelectedId(8, juce::sendNotificationSync);
    check(!button(form, "clips-confirm").isEnabled(), "disable empty range");
    first.setSelectedId(1, juce::sendNotificationSync);
    last.setSelectedId(4, juce::sendNotificationSync);
    check(button(form, "clips-confirm").isEnabled(), "enable occupied range");
    button(form, "clips-confirm").onClick();
    auto result = s.settle();
    editor.update(result);
    const auto &dest = result.engine.decks[1];
    check(dest.state == State::paused && dest.durationSeconds == 8. && dest.positionSeconds == 0. &&
              result.tracks[1].waveform && result.tracks[1].waveform->firstBeatFrame == 0 &&
              !button(editor, "clips-send-b").isEnabled() &&
              button(editor, "clips-send-a").isEnabled(),
          "four bars sent to B without autoplay");
    check(s.session.eject(Deck::b), "free deck B");
    s.settle();
    check(studio.cut(0, 0, 32), "remove the first part");
    s.settle();
    check(studio.cut(0, 32, 64), "remove the second part");
    s.settle();
}

void bankSounds(Setup &s, const juce::File &file)
{
    auto &studio = s.studio;
    studio.create("Steps", 12345);
    s.settle();
    const auto g = s.session.load(Deck::a, file);
    check(g != 0, "silent source for paused deck");
    s.settle();
    s.session.seek(Deck::a, 1.25);
    const auto original = s.settle().engine.decks[0];
    app::SoundSource slice{Deck::a, g, original.positionSeconds};
    check(studio.saveSound("Slice", 2, slice).isEmpty(), "extract two steps");
    const auto after = s.settle();
    check(after.engine.decks[0].positionSeconds == original.positionSeconds &&
              after.engine.decks[0].state == original.state && studio.project().clips.size() == 1 &&
              studio.project().clips[0].frames == clips::framesAt(2, 44100, 12345),
          "slice matches requested duration without touching source");
    s.session.seek(Deck::a, 1.5);
    s.settle();
    check(studio.saveSound("Moved", 2, slice).isNotEmpty(), "reject stale position");
    check(studio.saveSound("Invalid", 3, {}).isNotEmpty(), "reject non-step duration");
    check(studio.saveSound("Hit", 1, {}).isEmpty(), "prepare isolated hit offline");
    s.settle();
    check(studio.project().clips.size() == 2 && studio.project().clips.back().ticks() == 1 &&
              studio.wave(1),
          "persist single short hit with waveform");
    ui::ClipTimeline line(studio);
    line.setSnap(1);
    line.addClip(0);
    s.settle();
    line.updateProject(false);
    line.duplicateSelected();
    s.settle();
    line.updateProject(false);
    check(line.tick() == 2 && studio.project().parts.back() == clips::Part{0, 0, 2, 0, 2},
          "duplicate two steps without padding");
    studio.send(Deck::b, 1, 1);
    const auto loaded = s.settle();
    check(loaded.engine.decks[1].state == State::paused && loaded.tracks[1].waveform &&
              loaded.tracks[1].waveform->bpm == 123.45 &&
              loaded.tracks[1].waveform->firstBeatFrame == 0,
          "exact fractional project tempo on B");
    check(loaded.engine.decks[0].positionSeconds == 1.5, "send leaves A unchanged");
}

void prepareThreeTakes(Setup &s, const juce::File &file)
{
    const auto generation = s.session.load(Deck::a, file);
    check(generation != 0, "load silent group fixture");
    const auto state = s.settle().engine.decks[0];
    const app::SoundSource source{Deck::a, generation, state.positionSeconds};
    for (const auto *name : {"Uno", "Dos", "Tres"})
    {
        check(s.studio.saveSound(name, 4, source).isEmpty(), "save silent group take");
        s.settle();
    }
}

void selectTwo(ui::ClipTimeline &line)
{
    const auto command = juce::ModifierKeys::commandModifier;
    clickClip(line, 4.5F, 0);
    clickClip(line, 12.5F, 2, command);
    check(line.selectionCount() == 2 && line.selected() < 0, "Command click adds across lanes");
    clickClip(line, 12.5F, 2, command);
    check(line.selectionCount() == 1 && line.selected() == 0,
          "Command click toggles off the occurrence");
    clickClip(line, 4.5F, 0);
    clickClip(line, 12.5F, 2, juce::ModifierKeys::shiftModifier);
    check(line.selectionCount() == 2, "Shift click selects a time and lane range");
    auto &target = static_cast<juce::Component &>(line);
    clickClip(line, 1.5F, 0);
    check(line.selectionCount() == 0, "empty click clears selection before framing");
    auto box = ClipGesture{line, gridPoint(line, 1.5F, 0)};
    const auto end = gridPoint(line, 17.5F, 2);
    target.mouseDrag(box.event(end, true));
    capture(line, screens(), "marco-seleccion-2-carriles");
    target.mouseUp(box.event(end, true));
    check(line.selectionCount() == 2, "rubberband selects intersected parts only");
}

void duplicateGroup(Setup &s, ui::ClipTimeline &line, const std::vector<clips::Part> &original)
{
    auto &target = static_cast<juce::Component &>(line);
    constexpr auto command = juce::ModifierKeys::commandModifier;
    const auto source = gridPoint(line, 4.5F, 0);
    const auto valid = gridPoint(line, 24.5F, 1);
    const auto busy = gridPoint(line, 20.5F, 1);
    auto blocked = ClipGesture{line, source, command};
    target.mouseDrag(blocked.event(busy, true));
    target.mouseUp(blocked.event(busy, true));
    check(line.selectionCount() == 2 && !s.studio.busy() && s.studio.project().parts == original,
          "collision rejects entire duplicate");
    auto blurred = ClipGesture{line, source, command};
    target.mouseDrag(blurred.event(valid, true));
    target.focusLost(juce::Component::focusChangedDirectly);
    target.mouseUp(blurred.event(valid, true));
    check(line.selectionCount() == 2 && !s.studio.busy() && s.studio.project().parts == original,
          "losing focus discards copy preview");
    auto copy = ClipGesture{line, source, command};
    copy.modifiers = 0;
    target.mouseDrag(copy.event(valid, true));
    capture(line, screens(), "duplicar-grupo-previsualizacion");
    target.mouseUp(copy.event(valid, true));
    s.settle();
    line.updateProject(false);
    auto expected = original;
    expected.push_back({0, 1, 24, 2, 2, 81});
    expected.push_back({1, 3, 32, 1, 2, 53});
    check(s.studio.project().parts == expected && line.selectionCount() == 2,
          "Command drag copies both offsets and selects only appended copies");
}

void checkGroupSelection(Setup &s, const juce::File &file)
{
    prepareThreeTakes(s, file);
    const std::vector<clips::Part> original{
        {0, 0, 4, 2, 2, 81}, {1, 2, 12, 1, 2, 53}, {2, 3, 28, 0, 2}};
    for (const auto &part : original)
    {
        check(s.studio.place(part), "place group reference");
        s.settle();
    }
    ui::ClipTimeline line(s.studio);
    line.setSize(800, 250);
    line.setSnap(4);
    selectTwo(line);
    duplicateGroup(s, line, original);
    auto &target = static_cast<juce::Component &>(line);
    check(target.keyPressed(juce::KeyPress(juce::KeyPress::rightKey)), "step selected group");
    s.settle();
    line.updateProject(false);
    auto moved = s.studio.project().parts;
    check(moved[3] == clips::Part{0, 1, 28, 2, 2, 81} &&
              moved[4] == clips::Part{1, 3, 36, 1, 2, 53},
          "move copies by one shared step");
    target.keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    check(!s.studio.busy() && s.studio.project().parts == moved,
          "reject a lane outside the group bounds");
    target.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey));
    s.settle();
    line.updateProject(false);
    check(s.studio.project().parts == original && s.studio.project().clips.size() == 3,
          "Delete removes selected occurrences and preserves the bank");
    line.undo();
    s.settle();
    line.updateProject(false);
    check(s.studio.project().parts == moved, "undo restores the entire deleted group");
    line.setBar(1);
    check(target.keyPressed(juce::KeyPress{'A', juce::ModifierKeys::commandModifier, 0}) &&
              line.selectionCount() == 5 && line.hiddenSelectionCount() == 3,
          "Command A includes occurrences outside the visible bar");
}

auto bankDialogDetails(juce::Component &form) -> juce::String
{
    auto *details =
        dynamic_cast<juce::TextEditor *>(form.findChildWithID("clips-bank-delete-details"));
    check(details && details->isReadOnly(), "bank dialog exposes accessible read-only names");
    return details->getText();
}

void bankPick(juce::ListBox &bank, int first, int second)
{
    bank.deselectAllRows();
    bank.selectRow(first, false, true);
    bank.selectRow(second, false, false);
    check(bank.getSelectedRows().size() == 2, "select two Bank rows");
}

void confirmUnusedBank(Setup &s, ui::ClipPanel &panel, juce::ListBox &bank)
{
    auto &buttonDelete = button(panel, "clips-bank-delete");
    buttonDelete.onClick();
    auto &cancel = formBody();
    check(bankDialogDetails(cancel).contains("Dos") && bankDialogDetails(cancel).contains("Tres"),
          "bank dialog lists both selected takes");
    button(cancel, "clips-cancel").onClick();
    check(s.studio.project().clips.size() == 3 && bank.getSelectedRows().size() == 2,
          "cancel keeps all bank references and selection");

    buttonDelete.onClick();
    auto &remove = formBody();
    capture(remove, screens(), "banco-borrar-dos-tomas");
    button(remove, "clips-confirm").onClick();
    panel.update(s.settle());
    check(s.studio.project().clips.size() == 1 && s.studio.project().clips.front().name == "Uno" &&
              bank.getSelectedRows().size() == 1 && bank.getSelectedRow() == 0,
          "confirm removes only the unused takes and focuses the surviving row");
    button(panel, "clips-undo").onClick();
    panel.update(s.settle());
    check(s.studio.project().clips.size() == 3 && s.studio.wave(1) && s.studio.wave(2),
          "undo restores both bank references and their waveforms");
}

void checkBankSelection(Setup &s, const juce::File &file)
{
    prepareThreeTakes(s, file);
    auto draft = s.studio.project();
    draft.others.push_back({.id = 4, .title = "Patrón oculto", .parts = {{0, 0, 0, 0, 4}}});
    check(s.studio.edit(std::move(draft)), "save a hidden pattern using the first take");
    s.settle();
    ui::ClipPanel panel(s.studio, s.session);
    panel.setSize(960, 430);
    panel.update(s.tick());
    auto *bank = dynamic_cast<juce::ListBox *>(panel.findChildWithID("clips-bank"));
    check(bank && bank->getSelectedRows().size() > 0, "visible native bank");
    bankPick(*bank, 0, 1);
    auto &component = static_cast<juce::Component &>(*bank);
    check(component.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)),
          "Delete in the bank opens its dialog");
    auto &blocked = formBody();
    const auto details = bankDialogDetails(blocked);
    check(details.contains("Uno") && details.contains("Dos") &&
              details.contains(juce::String::fromUTF8("Patrón oculto")) &&
              !blocked.findChildWithID("clips-confirm"),
          "hidden pattern blocks the entire batch");
    button(blocked, "clips-cancel").onClick();
    check(s.studio.project().clips.size() == 3 && s.studio.project().parts.empty(),
          "blocked Bank delete cannot edit the timeline");
    bankPick(*bank, 1, 2);
    check(component.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)),
          "Return in the bank inserts both takes");
    panel.update(s.settle());
    const std::vector<clips::Part> installed{{1, 0, 0, 0, 4}, {2, 0, 4, 0, 4}};
    check(s.studio.project().parts == installed, "bank insertion follows row order in one lane");
    button(panel, "clips-undo").onClick();
    panel.update(s.settle());
    check(s.studio.project().parts.empty(), "one undo removes the two placements");
    bankPick(*bank, 1, 2);
    confirmUnusedBank(s, panel, *bank);
    auto next = s.studio.project();
    next.parts = {{0, 0, 4, 0, 4}, {2, 0, 12, 0, 4}};
    check(s.studio.edit(std::move(next)), "two separated parts in a single lane");
    panel.update(s.settle());
    auto &line = *dynamic_cast<ui::ClipTimeline *>(panel.findChildWithID("clips-timeline"));
    auto frame = ClipGesture{line, gridPoint(line, 1.5F, 0)};
    static_cast<juce::Component &>(line).mouseUp(frame.event(gridPoint(line, 18.5F, 0), true));
    check(line.selectionCount() == 2, "perfectly horizontal frame has a one-pixel hit area");
    check(s.studio.removeClips(std::array{1}), "remove an unused bank row between two used rows");
    panel.update(s.settle());
    check(line.selectionCount() == 2, "selection follows take ids after the bank shrinks");
    line.undo();
    panel.update(s.settle());
    check(line.selectionCount() == 2, "undo restores bank numbering without losing selection");
    line.redo();
    panel.update(s.settle());
    check(line.selectionCount() == 2, "redo preserves selected occurrences");
    auto extra = s.studio.project();
    extra.parts.push_back({1, 0, 20, 0, 4});
    check(s.studio.edit(std::move(extra)), "add a third occurrence after the selected pair");
    panel.update(s.settle());
    clickClip(line, 12.5F, 0);
    auto erase = ClipGesture{line, gridPoint(line, 4.5F, 0), juce::ModifierKeys::altModifier};
    static_cast<juce::Component &>(line).mouseUp(erase.event(gridPoint(line, 7.5F, 0), true));
    panel.update(s.settle());
    clickClip(line, 20.5F, 0, juce::ModifierKeys::shiftModifier);
    check(line.selectionCount() == 2, "range stays anchored after erasing an earlier occurrence");
    check(s.studio.project().others.front().parts == std::vector<clips::Part>{{0, 0, 0, 0, 4}},
          "bank operations preserve the hidden pattern");
}

auto seedPitchTest(const std::filesystem::path &path) -> std::filesystem::path
{
    clips::ClipStore store(path);
    constexpr int kRate = 48000;
    clips::Project project{"pitch-ui", "Tono", 12000, {}, {}};
    project.clips = {{"manual", "Manual", 0, 1, kRate, 96000},
                     {"grid", "Rejilla", 0, 1, kRate, 92160, 0, true},
                     {"short", "Corta", 0, 1, kRate, 16000, 0, true}};
    std::filesystem::path gridFile;
    for (const auto &clip : project.clips)
    {
        auto file = store.write(
            clip.id, {kRate, std::vector<float>(clip.frames), std::vector<float>(clip.frames)});
        if (clip.id == "grid")
            gridFile = std::move(file);
    }
    store.save(project);
    return gridFile;
}

void checkPitchAvailability(Setup &s, ui::ClipPanel &panel, juce::ListBox &bank)
{
    auto &pitch = button(panel, "clips-preserve-pitch");
    bank.deselectAllRows();
    check(!pitch.isEnabled(), "pitch disabled for empty bank selection");
    bank.selectRow(0);
    check(!pitch.isEnabled(), "pitch disabled for manual takes");
    bankPick(bank, 0, 1);
    check(!pitch.isEnabled(), "pitch disabled for multiple takes");
    bank.selectRow(2);
    pitch.onClick();
    panel.update(s.tick());
    check(!pitch.getToggleState() && !s.studio.busy() &&
              s.studio.notice().contains(juce::String::fromUTF8("esta duración")),
          "unsupported stretch length reports its error without changing the take");
}

void checkPitchSave(Setup &s, ui::ClipPanel &panel, const std::filesystem::path &path)
{
    auto &pitch = button(panel, "clips-preserve-pitch");
    check(pitch.isEnabled() && !pitch.getToggleState(), "eligible takes begin unchecked");
    auto db = library::sql::open(path / "clips.sqlite3");
    library::sql::execute(db.get(), "CREATE TRIGGER pitch_block BEFORE DELETE ON recordings "
                                    "BEGIN SELECT RAISE(ABORT, 'fixture'); END");
    pitch.onClick();
    panel.update(s.settle());
    check(!pitch.getToggleState() && !s.studio.project().clips[1].preservePitch,
          "failed persistence keeps the previous value");
    library::sql::execute(db.get(), "DROP TRIGGER pitch_block");

#if JUCE_MAC
    check(
        static_cast<juce::Component &>(pitch).keyPressed(juce::KeyPress{juce::KeyPress::spaceKey}),
        "Space activates the native pitch control");
    flushMenuChoice();
#else
    pitch.onClick();
#endif
    check(s.studio.savingPitch() && !pitch.getToggleState() &&
              s.studio.notice() == juce::String::fromUTF8("Guardando ajuste de tono…"),
          "the requested pitch value is unpublished during the save");
    const auto version = s.studio.version();
    pitch.onClick();
    check(s.studio.version() == version, "a second click cannot submit during the same save");
    panel.update(s.settle());
    check(pitch.getToggleState() && s.studio.project().clips[1].preservePitch,
          "the verified commit marks the checkbox");
}

void checkPitchHistory(Setup &s, ui::ClipPanel &panel, juce::ListBox &bank)
{
    auto &studio = s.studio;
    auto &pitch = button(panel, "clips-preserve-pitch");
    studio.undo();
    panel.update(s.settle());
    check(studio.project().parts.empty() && bank.getSelectedRow() == 1 && pitch.getToggleState(),
          "undoing placement keeps the tone preference and selected take");
    studio.redo();
    panel.update(s.settle());
    studio.redo();
    panel.update(s.settle());
    check(studio.project().clips.size() == 2 && studio.project().parts.size() == 1 &&
              studio.project().parts.front().clip == 0 && bank.getSelectedRow() == 0 &&
              pitch.getToggleState(),
          "redoing bank removal remaps selection without reverting the tone preference");
}

void checkPreservePitch(const std::filesystem::path &path)
{
    const auto gridFile = seedPitchTest(path);
    {
        Setup s(path);
        ui::ClipPanel panel(s.studio, s.session);
        panel.setSize(960, 430);
        auto *bank = dynamic_cast<juce::ListBox *>(panel.findChildWithID("clips-bank"));
        check(bank != nullptr, "Bank list with native pitch control");
        checkPitchAvailability(s, panel, *bank);
        bank->selectRow(1);
        check(s.studio.place({1, 0, 0, 0, 16}), "place the eligible take on the grid");
        panel.update(s.settle());
        check(s.studio.removeClips(std::array{0}), "remove the manual take before the selection");
        panel.update(s.settle());
        check(bank->getSelectedRow() == 0, "selected take follows bank renumbering");
        s.studio.undo();
        panel.update(s.settle());
        check(bank->getSelectedRow() == 1, "undo keeps the selected take by ID");
        checkPitchSave(s, panel, path);
        checkPitchHistory(s, panel, *bank);
    }
    Setup reopened(path);
    auto &studio = reopened.studio;
    check(studio.project().clips.front().preservePitch, "tone preference survives reopening");
    app::ClipRequest request{app::ClipJob::audition, studio.project(), {}};
    request.bankIndex = 0;
    const auto audition = app::clipTask(path, std::move(request));
    check(audition.error.isEmpty() && audition.rendered.track &&
              audition.rendered.track->left.size() == 92160,
          "Bank PFL uses the original duration after saving the preference");
    check(std::filesystem::remove(gridFile), "remove only the synthetic grid fixture");
    ui::ClipPanel panel(studio, reopened.session);
    auto &pitch = button(panel, "clips-preserve-pitch");
    pitch.onClick();
    panel.update(reopened.settle());
    check(!pitch.isEnabled() && pitch.getToggleState() &&
              pitch.getDescription() == "Toma no disponible",
          "a take lost before saving keeps its previous mark and becomes unavailable");
}

void panel(Setup &s, const std::filesystem::path &db)
{
    const auto folder = screens();
    ui::Cabin cabin(s.session, false, db);
    cabin.setSize(1280, 800);
    auto &toggle = button(cabin, "clips-toggle");
    toggle.onClick();
    ui::ClipPanel *editor = nullptr;
    for (auto *child : cabin.getChildren())
        if (auto *component = dynamic_cast<ui::ClipPanel *>(child))
            editor = component;
    check(editor && editor->isVisible(), "open clip panel");
    auto *bank = dynamic_cast<juce::ListBox *>(editor->findChildWithID("clips-bank"));
    check(bank && bank->getListBoxModel(), "bank model");
    waitFor(
        &s.hardware, s.session,
        [&](const auto &)
        {
            juce::Timer::callPendingTimersSynchronously();
            return button(*editor, "clips-send-a").isEnabled() &&
                   button(*editor, "clips-send-b").isEnabled() &&
                   bank->getListBoxModel()->getNumRows() == 2;
        },
        "visible restored timeline");
    auto *timeline = dynamic_cast<ui::ClipTimeline *>(editor->findChildWithID("clips-timeline"));
    check(timeline != nullptr, "clip timeline is accessible");
    const auto &saved = s.studio.project().parts.front();
    clickClip(*timeline, static_cast<float>(saved.start) + .25F, saved.lane);
    check(timeline->selected() >= 0, "selected saved part");
    for (auto [width, height] : {std::pair{960, 660}, std::pair{1280, 800}, std::pair{1920, 1080}})
    {
        cabin.setSize(width, height);
        check(timeline->getHeight() >= 137 && button(*timeline, "clips-lane-4").getHeight() >= 24,
              "four lanes visible at cabin size");
        const auto &pitch = button(*editor, "clips-preserve-pitch");
        check(pitch.getHeight() >= 26 && pitch.getY() >= bank->getBottom() &&
                  pitch.getBottom() + 4 <= button(*editor, "clips-audition").getY(),
              "Bank pitch checkbox fits above PFL at cabin size");
        capture(cabin, folder, "compases-" + juce::String(width));
    }
    toggle.onClick();
    check(!editor->isVisible(), "return to decks");
}
} // namespace
void checkClips()
{
    Workspace sandbox;
    const auto base = std::filesystem::path(sandbox.dir.getFullPathName().toStdString());
    const auto path = base / "Compases";
    SilentFile silence(sandbox.dir, "Source", 44100, 16);
    checkCaptureCompletion(base / "CaptureCompletion", silence.file);
    checkInterruptedCapture(base / "InterruptedCapture", silence.file);
    checkRecreatedStudio(base / "Recreated", silence.file);
    checkPreservePitch(base / "PreservePitch");
    std::cout << "PASS: Compases capture completion, cancellation, names and teardown" << std::endl;
    {
        Setup s(path);
        record(s, silence.file);
        repeatAndSend(s);
        moveAcrossBars(s);
    }
    {
        Setup s(path);
        check(s.studio.project().parts.at(0) == clips::Part{0, 1, 31, 8, 4},
              "reopen moved beat at exact offset and lane");
        check(s.studio.cut(0, 31, 35), "remove moved occurrence");
        s.settle();
        check(s.studio.cut(0, 20, 24), "remove neighbor");
        s.settle();
        check(s.studio.project().parts.empty() && s.studio.project().clips.size() == 2,
              "removing placements preserves original takes");
        edits(s);
        send(s);
    }
    {
        Setup s(path);
        reload(s, silence.file);
    }
    {
        Setup s(path);
        check(s.studio.projects().size() == 2, "both projects reopen");
        auto index = s.studio.project().clips.empty() ? 1 : 0;
        s.studio.select(index);
        s.settle();
        s.studio.place({0, 0, 48, 0, 32});
        s.settle();
        panel(s, base / "catalog.sqlite");
    }
    {
        Setup s(base / "Gestos");
        moveAtCabinSize(s, silence.file);
    }
    {
        Setup s(base / "Gestos");
        sendMovedBar(s);
    }
    {
        Setup s(base / "ShortSounds");
        bankSounds(s, silence.file);
    }
    {
        Setup s(base / "ShortSounds");
        check(s.studio.project().clips.size() == 2 && s.studio.wave(0) && s.studio.wave(1) &&
                  s.studio.project().parts.size() == 2 &&
                  s.studio.project().clips[0].ticks() == 2 &&
                  s.studio.project().clips[1].ticks() == 1,
              "short bank survives restart");
    }
    {
        Setup s(base / "Grid");
        testPatternGrid(s, silence.file);
    }
    {
        Setup s(base / "Grid");
        const auto &project = s.studio.project();
        check(project.parts.size() == 2 && project.parts.back().gain == 38 &&
                  project.parts.back().lane == 3 && project.levels[3] == 67 && !project.muted[3],
              "restore lane four and independent levels on reopen");
    }
    {
        Setup s(base / "MultiSelection");
        checkGroupSelection(s, silence.file);
    }
    {
        Setup s(base / "BankDeletion");
        checkBankSelection(s, silence.file);
    }
    std::cout << "PASS: Compases duplicate, automatic range, paused deck slice, short bank and "
                 "fractional tempo"
              << std::endl;
    std::cout << "PASS: Compases capture, edit, gap, keyboard, drag rejection, persistence and "
                 "deck handoff"
              << std::endl;
}
