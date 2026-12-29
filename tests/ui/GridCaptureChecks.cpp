#include "SilentCabin.h"
#include "app/ClipStudio.h"
#include "app/GridStudio.h"
#include "app/Library.h"
#include "features/clips/ClipPanel.h"
#include "features/midi/MixtrackInput.h"
#include <cmath>
#include <limits>

namespace dj::midi::test
{
void connect(MixtrackInput &);
void inject(MixtrackInput &, const juce::MidiMessage &);
} // namespace dj::midi::test

namespace
{
using namespace dj;
using namespace dj::fixture;
using audio::CaptureState;
using audio::Deck;

constexpr int kDeckTempo = 12500;
constexpr int kOutputRate = 48000;
constexpr int kTakeBars = 2;
constexpr std::uint64_t kDeckBarFrames = 92160;
constexpr auto kTakeFrames = kTakeBars * kDeckBarFrames;

struct Rig
{
    std::unique_ptr<audio::test::TestBackend> backend =
        std::make_unique<audio::test::TestBackend>();
    const audio::test::Hardware &hw = backend->hw;
    app::Session session{std::move(backend)};
    app::LiveControls live{session};
    library::Library library;
    app::GridStudio grid{session, live, library};
    app::ClipStudio studio;
    ui::ClipPanel panel{studio, session};

    explicit Rig(const juce::File &folder)
        : library(session, folder.getChildFile("grid.sqlite").getFullPathName().toStdString()),
          studio(session, folder.getChildFile("Takes").getFullPathName().toStdString())
    {
        studio.bindGrid(grid, live);
        panel.setSize(1280, 450);
        wait([&] { return studio.ready(); }, "open capture project");
    }
    void publish(const app::ViewState &view)
    {
        live.update(view);
        library.update(view);
        grid.update(view);
        studio.update(view);
        panel.update(view);
    }
    void wait(const auto &ready, const char *message)
    {
        waitFor(
            &hw, session,
            [&](const auto &view)
            {
                publish(view);
                return ready();
            },
            message);
    }
    auto settled() const -> bool
    {
        const auto view = session.snapshot();
        return !studio.busy() && !view.decks[0].commandPending && !view.decks[1].commandPending;
    }
};

template <typename Control> auto find(ui::ClipPanel &panel, const char *id) -> Control &
{
    auto *control = dynamic_cast<Control *>(panel.findChildWithID(id));
    check(control != nullptr, id);
    return *control;
}

auto selector(ui::ClipPanel &panel, const char *id) -> juce::ComboBox &
{
    return find<juce::ComboBox>(panel, id);
}

void choose(juce::ComboBox &box, int item)
{
    box.setSelectedId(item, juce::sendNotificationSync);
    check(box.getSelectedId() == item, "selected a valid capture setting");
}

void loadWithoutDownbeat(Rig &s, const juce::File &source)
{
    check(s.session.load(Deck::a, source) != 0, "load silence at 48 kHz");
    s.wait([&] { return s.library.ready && s.grid.current().available && s.settled(); },
           "acknowledge silent deck and catalog");
    check(!s.grid.current().applied.firstFrame, "silence has no measured downbeat");
    s.grid.setBpm(kDeckTempo);
    s.grid.apply();
    s.session.play(Deck::a);
    s.wait(
        [&]
        {
            const auto snap = s.session.snapshot();
            return snap.decks[0].state == audio::State::playing && s.settled() &&
                   s.grid.current().applied.bpm100 == kDeckTempo;
        },
        "confirm 125 BPM with no downbeat");
}

void checkManualAndMissingDownbeat(Rig &s)
{
    auto &mode = selector(s.panel, "clips-start-mode");
    auto &mark = find<juce::Button>(s.panel, "clips-mark");
    auto &record = find<juce::Button>(s.panel, "clips-capture");
    check(mode.getSelectedId() == 1 && mark.isVisible() && mark.isEnabled(),
          "Manual is default and can mark while A runs");
    mark.onClick();
    check(s.studio.marked(0), "manual mark works via the button");
    choose(mode, 2);
    check(!mark.isVisible() && !mark.isEnabled() && !record.isEnabled() &&
              s.studio.gridTake(0, kTakeBars).reason.isNotEmpty(),
          "Rejilla cannot use BPM alone or a manual capture mark");
    s.panel.triggerCapture();
    check(s.studio.status().state == CaptureState::idle, "unconfirmed 1 cannot arm");
}

void checkVariableGrid()
{
    app::GridEdit edit;
    edit.rate = kOutputRate;
    edit.frames = 190500;
    edit.applied = {
        12000, 0,
        std::make_shared<const std::vector<std::int64_t>>(std::initializer_list<std::int64_t>{
            0, 24000, 48000, 72000, 96000, 119500, 143000, 166500, 190500})};
    const auto range = edit.nextBars(0., 1);
    check(range && range->begin == 96000 && range->end == 190500,
          "variable grid uses both measured marks up to exact EOF");
    check(!edit.nextBars(96000., 1) && !edit.nextBars(0., 2) && !edit.nextBars(-1., 1) &&
              !edit.nextBars(std::numeric_limits<double>::quiet_NaN(), 1),
          "no extrapolation or invalid position");
    --edit.frames;
    check(!edit.nextBars(95999.9, 1), "one missing frame prevents a partial grid take");
    ++edit.frames;
    edit.applied.firstFrame.reset();
    check(!edit.nextBars(0., 1), "a provisional downbeat cannot arm a take");
    for (const auto misplaced : {110000, 132000})
    {
        edit.applied = {
            12000, 0,
            std::make_shared<const std::vector<std::int64_t>>(std::initializer_list<std::int64_t>{
                0, 21000, 47000, 67000, 88000, misplaced, 110000, 157000, 181000})};
        check(!edit.nextBars(0., 1), "duplicate or descending pulse invalidates both endpoints");
    }
    edit.applied = {12000, 0};
    edit.frames = 864000;
    const auto longest = edit.nextBars(0., 8);
    check(longest && longest->begin == 96000 && longest->end == 864000,
          "eight full bars starting on next downbeat");
}

void applyDownbeat(Rig &s)
{
    s.session.pause(Deck::a);
    s.grid.seek(0);
    s.wait([&] { return s.grid.current().position == 0 && s.settled(); },
           "return to frame zero for downbeat");
    s.grid.mark();
    s.grid.apply();
    s.wait([&] { return s.grid.current().applied.firstFrame == 0 && s.settled(); },
           "confirm a manual downbeat in the track grid");
    s.session.play(Deck::a);
    s.wait([&] { return s.studio.gridTake(0, kTakeBars).reason.isEmpty(); },
           "ready to capture against confirmed grid");
    check(find<juce::Label>(s.panel, "clips-capture-time").getText().contains("3,84 s"),
          "display deck duration to hundredths");
    s.live.decks[0].followPending = true;
    check(s.studio.gridTake(0, kTakeBars).reason.contains("seguir a B"),
          "pending follow excludes a grid capture");
    s.live.decks[0].followPending = false;
    s.live.decks[0].following = true;
    check(s.studio.gridTake(0, kTakeBars).reason.contains("seguir a B"),
          "a follower cannot start a grid take");
    s.live.decks[0].following = false;
    const auto offer = s.studio.gridTake(0, kTakeBars);
    check(std::abs(offer.seconds - 3.84) < 1.e-9 && std::abs(offer.bpm - 125.) < 1.e-9 &&
              s.studio.project().bpm100 == 12000,
          "two bars of deck A last 3.84 seconds in a 120 BPM project");
}

class CaptureMidi
{
  public:
    explicit CaptureMidi(ui::ClipPanel &panel)
    {
        midi::test::connect(input);
        input.onAction = [&panel](const auto &action, float value)
        {
            if (value <= 0)
                return;
            if (action.id == "clipsMark")
                panel.triggerMark();
            if (action.id == "clipsRecord")
                panel.triggerCapture();
        };
        learn("clipsMark", kMark);
        learn("clipsRecord", kRecord);
    }
    void mark() { tap(kMark); }
    void record() { tap(kRecord); }

  private:
    static constexpr int kMark = 101, kRecord = 102;
    midi::MixtrackInput input{false};
    void tap(int note)
    {
        midi::test::inject(input, juce::MidiMessage(0x9e, note, 127));
        midi::test::inject(input, juce::MidiMessage(0x8e, note, 0));
        input.poll();
    }
    void learn(const juce::String &id, int note)
    {
        input.learn(id, midi::Encoding::standard, false);
        midi::test::inject(input, juce::MidiMessage(0x9e, note, 127));
        input.poll();
        check(input.confirm(), "learn capture MIDI action");
        midi::test::inject(input, juce::MidiMessage(0x8e, note, 0));
        input.poll();
    }
};

void screenshots(Rig &s)
{
    const auto folder =
        juce::File::getCurrentWorkingDirectory().getChildFile("capture-grid-screens");
    check(folder.createDirectory().wasOk(), "capture grid screenshots");
    for (const int width : {960, 1280, 1920})
    {
        s.panel.setSize(width, 450);
        const auto &mode = selector(s.panel, "clips-start-mode");
        const auto &record = find<juce::Button>(s.panel, "clips-capture");
        check(mode.isVisible() && mode.getWidth() >= 86 && record.getWidth() >= 150 &&
                  mode.getRight() < record.getX() && record.getRight() <= width,
              "mode and record controls remain visible and separated");
        capture(s.panel, folder, "captura-rejilla-" + juce::String(width), width == 1920 ? 2 : 1);
    }
}

void checkSynchronizedCapture(Rig &s)
{
    CaptureMidi midi(s.panel);
    check(!s.studio.marked(0), "manual mark cleared by repositioning the deck");
    midi.mark();
    check(!s.studio.marked(0), "MIDI mark is inactive in grid mode");
    const auto snap = s.session.snapshot();
    const auto cursor = static_cast<std::uint64_t>(std::llround(snap.decks[0].sourceFrame));
    const auto nextBar = (cursor / kDeckBarFrames + 1) * kDeckBarFrames;
    midi.record();
    const auto armed = s.studio.status();
    check(armed.state == CaptureState::waiting &&
              armed.start == snap.clockFrames + nextBar - cursor &&
              armed.end - armed.start == kTakeFrames,
          "MIDI arms exact capture boundaries against the deck");
    s.publish(s.session.poll());
    check(!selector(s.panel, "clips-source").isEnabled() &&
              !selector(s.panel, "clips-start-mode").isEnabled(),
          "armed take locks source and mode");
    check(find<juce::Label>(s.panel, "clips-capture-state").getText().contains("1 de A") &&
              find<juce::Label>(s.panel, "clips-capture-time").getText().startsWith("En "),
          "show the selected deck and sample-clock countdown");
    screenshots(s);
    midi.record();
    s.wait([&] { return s.settled(); }, "MIDI cancellation acknowledged");
    check(s.studio.project().clips.empty(), "cancelled grid take leaves bank unchanged");

    find<juce::Button>(s.panel, "clips-capture").onClick();
    const auto take = s.studio.status();
    check(take.state == CaptureState::waiting && take.end - take.start == kTakeFrames,
          "capture button uses deck duration");
    for (auto clock = take.clock; clock < take.end; clock += 128)
        renderSilentBlock(s.hw);
    check(s.studio.status().state == CaptureState::complete,
          "capture finishes without a UI update");
    s.panel.triggerCapture();
    s.wait([&] { return s.settled(); }, "persist completed synchronized take");
    const auto &clips = s.studio.project().clips;
    check(clips.size() == 1 && clips[0].synced && clips[0].source == 0 &&
              clips[0].bars == kTakeBars && clips[0].rate == kOutputRate &&
              clips[0].frames == kTakeFrames && s.studio.wave(0),
          "bank keeps one synchronized take and the original stereo duration");
}

void checkMasterRemainsManual(Rig &s)
{
    choose(selector(s.panel, "clips-source"), 3);
    check(!selector(s.panel, "clips-start-mode").isVisible() &&
              find<juce::Button>(s.panel, "clips-mark").isVisible() &&
              s.studio.gridTake(2, 1).reason.isNotEmpty(),
          "master retains only Manual");
    choose(selector(s.panel, "clips-length"), 1);
    s.panel.triggerMark();
    s.panel.triggerCapture();
    const auto master = s.studio.status();
    check(master.state == CaptureState::waiting && master.end - master.start == 96000,
          "master still records to the project tempo");
    s.panel.triggerCapture();
    s.wait([&] { return s.settled(); }, "cancel comparison master take");
}

void reopenAndSend(const juce::File &folder)
{
    Rig s(folder);
    const auto &clips = s.studio.project().clips;
    check(clips.size() == 1 && clips[0].synced && clips[0].frames == kTakeFrames &&
              s.studio.wave(0) && s.studio.status().state == CaptureState::idle,
          "reopened synchronized bank take keeps its duration without auto-start");
    check(s.studio.place({0, 0, 0, 0, kTakeBars * clips::kBar}), "place synchronized take");
    s.wait([&] { return s.settled(); }, "save arrangement");
    s.studio.send(Deck::b, 1, kTakeBars);
    s.wait([&] { return s.settled(); }, "send arrangement to free deck");
    const auto b = s.session.snapshot().decks[1];
    check(b.state == audio::State::paused && b.positionSeconds == 0 &&
              std::abs(b.durationSeconds - 4.) < 1.e-9,
          "arrangement occupies two project bars and loads paused");
}
} // namespace

void checkGridCapture()
{
    checkVariableGrid();
    const auto folder =
        juce::File::getCurrentWorkingDirectory().getNonexistentChildFile("capture-grid-check", "");
    const juce::ScopeGuard cleanup{[&] { folder.deleteRecursively(); }};
    check(folder.createDirectory().wasOk(), "create grid capture workspace");
    const SilentFile source(folder, "grid-source", kOutputRate, 16);
    {
        Rig s(folder);
        loadWithoutDownbeat(s, source.file);
        checkManualAndMissingDownbeat(s);
        applyDownbeat(s);
        checkSynchronizedCapture(s);
        checkMasterRemainsManual(s);
    }
    reopenAndSend(folder);
    std::cout << "PASS: synchronized Compases capture, deck duration, rearm, MIDI, master and bank"
              << std::endl;
}
