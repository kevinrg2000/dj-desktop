#include "BrowserMenuFixture.h"
#include "SilentCabin.h"
#include "app/LiveControls.h"
#include "app/OutputPreferences.h"
#include "audio/devices/StereoOutput.h"
#include "features/midi/MidiBindings.h"
#include "ui/DeckPads.h"

#include <algorithm>

#include <chrono>
#include <cmath>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

namespace
{
using namespace dj;
using audio::Deck;
using audio::State;
using fixture::check;

struct MarkFiles
{
    juce::File directory =
        juce::File::getCurrentWorkingDirectory().getNonexistentChildFile("mark-check", {});

    MarkFiles() { check(directory.createDirectory().wasOk(), "create isolated marks folder"); }
    ~MarkFiles() { directory.deleteRecursively(); }

    auto preferences() const -> juce::File { return directory.getChildFile("output-v1.json"); }
};

struct Rig
{
    explicit Rig(const juce::File &preferences, std::unique_ptr<audio::test::TestBackend> backend =
                                                    std::make_unique<audio::test::TestBackend>())
        : hardware(backend->hw), session(std::move(backend), preferences)
    {
    }

    const audio::test::Hardware &hardware;
    app::Session session;
    app::LiveControls live{session};
    midi::MidiBindings bindings;

    auto tick() -> app::ViewState
    {
        fixture::renderSilentBlock(hardware);
        const auto view = session.poll();
        check(view.warning.isEmpty(), "engine accepted the simulated mark action");
        live.update(view);
        return view;
    }

    auto waitForTrack(Deck deck, std::uint64_t generation) -> app::ViewState
    {
        check(generation != 0, "accept track load for mark check");
        const auto i = static_cast<std::size_t>(deck);
        auto view = fixture::waitFor(
            &hardware, session,
            [i, generation](const auto &state)
            {
                const auto &voice = state.engine.decks[i];
                return voice.loadGeneration == generation && !voice.commandPending &&
                       !state.tracks[i].loading;
            },
            "track generation ready for mark check");
        check(view.tracks[i].source && !view.tracks[i].source->identity.empty(),
              "identify the isolated WAV revision");
        live.update(view);
        return view;
    }

    auto wait(Deck deck, std::uint64_t generation) -> app::ViewState
    {
        const auto i = static_cast<std::size_t>(deck);
        auto view = waitForTrack(deck, generation);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (live.decks[i].markRequest != 0 && std::chrono::steady_clock::now() < deadline)
        {
            view = tick();
            std::this_thread::yield();
        }
        check(live.decks[i].markRequest == 0, "timed out waiting for stored track marks");
        return view;
    }

    void press(const juce::String &action)
    {
        live.dispatch(action, 1);
        live.dispatch(action, 0);
    }

    void shifted(const juce::String &shift, const juce::String &action)
    {
        live.dispatch(shift, 1);
        press(action);
        live.dispatch(shift, 0);
    }

    void midiNote(int channel, int note, int value, bool noteOff = false)
    {
        const midi::Packet packet{{channel, note, true}, value, noteOff};
        auto *binding = bindings.find(packet.address);
        check(binding != nullptr, "transport MIDI note is mapped");
        if (const auto event = binding->apply(packet))
            live.dispatchMidi(*binding, *event);
    }

    void clearCue(int channel)
    {
        midiNote(channel, 32, 127);
        midiNote(channel, 1, 127);
        midiNote(channel, 32, 0);
        midiNote(channel, 1, 64, true);
    }

    void seek(Deck deck, double seconds)
    {
        session.seek(deck, seconds);
        checkPosition(tick().engine.decks[static_cast<std::size_t>(deck)], seconds);
    }

    static void checkPosition(const audio::DeckSnapshot &voice, double seconds)
    {
        constexpr auto kTolerance = 1. / 48000.;
        check(std::abs(voice.positionSeconds - seconds) < kTolerance && !voice.playRequested &&
                  voice.state != State::playing,
              "mark action moves to the expected position without playback");
    }
};

void checkShiftCuePaused(Rig &rig)
{
    rig.seek(Deck::a, 4.);
    rig.press("a.cue");
    rig.press("a.pad1");
    rig.seek(Deck::a, 6.);
    rig.seek(Deck::b, 8.);
    rig.press("b.cue");
    const auto &left = rig.live.decks[0];
    const auto &right = rig.live.decks[1];
    check(left.cue == 4. && right.cue == 8., "both decks have independent transport cues");
    for (int i = 0; i < 2; ++i)
    {
        rig.clearCue(1);
        const auto view = rig.tick();
        Rig::checkPosition(view.engine.decks[0], 6.);
        Rig::checkPosition(view.engine.decks[1], 8.);
        check(left.cue == 0. && left.marks[0] == 4. && left.pfl && right.cue == 8.,
              "Shift CUE removes only the transport cue even when repeated");
    }
    rig.session.play(Deck::a);
    rig.tick();
    rig.press("a.cue");
    Rig::checkPosition(rig.tick().engine.decks[0], 0.);
}

void checkShiftCuePlaying(Rig &rig)
{
    rig.seek(Deck::b, 7.);
    rig.shifted("b.shift", "b.half");
    rig.seek(Deck::b, 10.);
    rig.shifted("b.shift", "b.double");
    rig.seek(Deck::b, 9.);
    rig.session.play(Deck::b);
    const auto before = rig.tick().engine.decks[1];
    rig.clearCue(2);
    const auto after = rig.tick().engine.decks[1];
    const auto &right = rig.live.decks[1];
    check(before.playRequested && after.playRequested && after.state == State::playing &&
              std::abs(after.positionSeconds - before.positionSeconds - (128. / 48000.)) < 1.e-8,
          "Shift CUE keeps playback moving by exactly one block within the loop");
    check(right.cue == 0. && right.sound.loop && right.savedLoop == std::pair{7., 10.},
          "Shift CUE clears deck B independently and preserves its loop");
}

void checkShiftCueAudition(Rig &rig)
{
    rig.seek(Deck::a, 3.);
    rig.press("a.cue");
    rig.midiNote(1, 1, 127);
    check(rig.tick().engine.decks[0].playRequested && rig.live.decks[0].audition,
          "CUE down on the existing marker starts temporary playback");
    rig.midiNote(1, 32, 127);
    rig.midiNote(1, 1, 0);
    rig.midiNote(1, 32, 0);
    Rig::checkPosition(rig.tick().engine.decks[0], 3.);
    check(rig.live.decks[0].cue == 3. && !rig.live.decks[0].audition,
          "holding Shift during an audition preserves the return point");
}

void checkTransportCues(const fixture::SilentFile &first, const fixture::SilentFile &second)
{
    MarkFiles files;
    const auto headphoneBackend = []
    {
        auto backend = std::make_unique<audio::test::TestBackend>();
        backend->hw.names.add("Phones");
        return backend;
    };
    {
        audio::Engine engine;
        audio::StereoOutput output(engine, headphoneBackend());
        const audio::OutputSettings choice{"Desk", 48000., 128, 0, false, "Phones"};
        check(output.open(choice).isEmpty() &&
                  app::OutputPreferences(files.preferences()).save(output, choice).isEmpty(),
              "save separate simulated headphones");
    }
    Rig rig(files.preferences(), headphoneBackend());
    rig.clearCue(1);
    check(rig.tick().engine.decks[0].state == State::empty, "Shift CUE on an empty deck is inert");
    rig.wait(Deck::a, rig.session.load(Deck::a, first.file));
    rig.wait(Deck::b, rig.session.load(Deck::b, second.file));
    rig.press("a.pfl");
    checkShiftCuePaused(rig);
    checkShiftCuePlaying(rig);
    checkShiftCueAudition(rig);
    std::cout << "PASS: Shift CUE clears the transport cue in both decks using simulated MIDI\n";
}

void checkLoop(const audio::DeckSnapshot &voice, double start, double end)
{
    check(voice.confirmedLoop && std::abs(voice.confirmedLoop->start - start) < 1.e-8 &&
              std::abs(voice.confirmedLoop->end - end) < 1.e-8,
          "the motor confirms the expected loop boundaries");
}

void startManualLoop(Rig &rig, Deck deck, double start, double end)
{
    const juce::String prefix = deck == Deck::a ? "a." : "b.";
    rig.seek(deck, start);
    rig.shifted(prefix + "shift", prefix + "half");
    rig.seek(deck, end);
    rig.shifted(prefix + "shift", prefix + "double");
    checkLoop(rig.tick().engine.decks[static_cast<std::size_t>(deck)], start, end);
}

void checkPausedLoopHotCue(Rig &rig)
{
    for (const auto &[pad, position] :
         std::array{std::pair{"a.pad1", 3.}, std::pair{"a.pad2", 6.}, std::pair{"a.pad3", 59.},
                    std::pair{"a.pad4", 58.}})
    {
        rig.seek(Deck::a, position);
        rig.press(pad);
    }
    startManualLoop(rig, Deck::a, 5., 7.);
    const auto expectMove = [&rig](const char *pad, double position)
    {
        rig.press(pad);
        const auto voice = rig.tick().engine.decks[0];
        Rig::checkPosition(voice, position);
        checkLoop(voice, position, position + 2.);
    };
    expectMove("a.pad2", 6.);
    expectMove("a.pad1", 3.);
    rig.press("a.pad3");
    const auto rejected = rig.tick().engine.decks[0];
    Rig::checkPosition(rejected, 3.);
    checkLoop(rejected, 3., 5.);
    check(rig.live.notice.contains("Hot Cue"), "a loop beyond the end explains the rejection");
    expectMove("a.pad4", 58.);
    rig.shifted("a.shift", "a.pad3");
    check(!rig.live.decks[0].marks[2], "Shift deletes a mark without moving the active loop");
    rig.press("a.pad3");
    check(rig.live.decks[0].marks[2] == 58., "pressing an empty pad stores the current position");
    checkLoop(rig.tick().engine.decks[0], 58., 60.);
    check(rig.live.decks[0].savedLoop == std::pair{5., 7.},
          "moving a loop leaves the remembered interval intact");
}

void checkPlayingLoopHotCue(Rig &rig)
{
    rig.seek(Deck::b, 11.);
    rig.press("b.pad1");
    startManualLoop(rig, Deck::b, 7., 10.);
    rig.session.play(Deck::b);
    rig.tick();
    const auto midiPad = [&rig]
    {
        rig.midiNote(6, 20, 127);
        rig.midiNote(6, 20, 0);
        return rig.tick().engine;
    };
    const auto moved = midiPad();
    checkLoop(moved.decks[1], 11., 14.);
    constexpr auto kBlockSeconds = 128. / 48000.;
    check(moved.decks[1].state == State::playing &&
              std::abs(moved.decks[1].positionSeconds - 11. - kBlockSeconds) < 1.e-8,
          "MIDI Hot Cue continues playing from the relocated start on the 44.1 kHz source");
    checkLoop(moved.decks[0], 58., 60.);
    rig.live.exitLoopOnHotCue = true;
    checkLoop(rig.tick().engine.decks[1], 11., 14.);
    const auto exited = midiPad();
    check(!exited.decks[1].confirmedLoop && exited.decks[1].state == State::playing &&
              std::abs(exited.decks[1].positionSeconds - 11. - kBlockSeconds) < 1.e-8 &&
              rig.live.decks[1].savedLoop == std::pair{7., 10.},
          "MIDI exits the loop at the Hot Cue without stopping or losing the saved bounds");
    checkLoop(exited.decks[0], 58., 60.);
    rig.press("a.pad1");
    const auto paused = rig.tick().engine.decks[0];
    Rig::checkPosition(paused, 3.);
    check(!paused.confirmedLoop && !rig.live.decks[0].sound.loop,
          "the global Exit mode also applies on deck A and respects its pause");
}

void checkMeasuredLoopHotCue(Rig &rig)
{
    auto &d = rig.live.decks[0];
    rig.live.exitLoopOnHotCue = false;
    const auto beats =
        std::make_shared<const std::vector<std::int64_t>>(std::initializer_list<std::int64_t>{
            0, 24000, 48000, 72000, 96000, 132000, 168000, 204000, 240000});
    d.detectedReady = true;
    d.detected = d.tempo = 120.;
    d.sourceRate = 48000.;
    d.loopBeats = 4.;
    d.measuredGrid = {12000, 0, beats};
    rig.seek(Deck::a, 2.);
    rig.press("a.pad5");
    rig.seek(Deck::a, 20.);
    rig.press("a.pad6");
    rig.seek(Deck::a, 0.);
    rig.press("a.loop");
    checkLoop(rig.tick().engine.decks[0], 0., 2.);
    rig.press("a.pad5");
    const auto measured = rig.tick().engine.decks[0];
    Rig::checkPosition(measured, 2.);
    checkLoop(measured, 2., 5.);
    check(std::abs(d.loopBeats - 4.) < 1.e-8, "the new measured section preserves four beats");
    rig.press("a.pad6");
    const auto fallback = rig.tick().engine.decks[0];
    Rig::checkPosition(fallback, 20.);
    checkLoop(fallback, 20., 22.);
    check(d.fixedLoopFallback, "a cue outside the measured map uses the source BPM");

    rig.press("a.loop");
    rig.tick();
    startManualLoop(rig, Deck::a, 0., 2.);
    rig.press("a.pad5");
    const auto manual = rig.tick().engine.decks[0];
    Rig::checkPosition(manual, 2.);
    checkLoop(manual, 2., 4.);
    check(std::abs(d.loopBeats - 8. / 3.) < 1.e-8,
          "manual loops keep their seconds and report the local number of beats");
}

void checkLoopHotCues(const fixture::SilentFile &first, const fixture::SilentFile &second)
{
    MarkFiles files;
    Rig rig(files.preferences());
    rig.wait(Deck::a, rig.session.load(Deck::a, first.file));
    rig.wait(Deck::b, rig.session.load(Deck::b, second.file));
    checkPausedLoopHotCue(rig);
    checkPlayingLoopHotCue(rig);
    checkMeasuredLoopHotCue(rig);
    std::cout << "PASS: Hot Cue moves or exits an active loop via deck controls or MIDI\n";
}

auto saveMarks(const MarkFiles &files, const juce::File &first, const juce::File &second)
    -> std::shared_ptr<const library::Track>
{
    Rig rig(files.preferences());
    check(!rig.live.adaptiveEq(), "first simulated session uses classic EQ");
    rig.live.setAdaptiveEq(true);
    check(rig.live.adaptiveEq(), "establish adaptive EQ");

    const auto loaded = rig.wait(Deck::a, rig.session.load(Deck::a, first));
    rig.wait(Deck::b, rig.session.load(Deck::b, first));
    rig.seek(Deck::a, 2.);
    rig.press("a.pad1");
    rig.seek(Deck::b, 4.);
    rig.press("b.pad2");
    rig.seek(Deck::a, 3.);
    rig.press("a.pad5");
    rig.seek(Deck::b, 9.);
    rig.press("b.pad8");
    for (const auto &deck : rig.live.decks)
        check(deck.marks[0] == 2. && deck.marks[1] == 4. && deck.marks[4] == 3. &&
                  deck.marks[7] == 9.,
              "decks sharing a source keep pad edits in both rows");

    rig.seek(Deck::a, 5.);
    rig.shifted("a.shift", "a.half");
    rig.seek(Deck::a, 7.);
    rig.shifted("a.shift", "a.double");
    const auto &left = rig.live.decks[0];
    const auto &right = rig.live.decks[1];
    check(left.sound.loop && left.savedLoop == std::pair{5., 7.}, "store manual loop interval");
    check(!right.sound.loop && right.savedLoop == left.savedLoop,
          "remember the loop on both decks with only the chosen deck active");
    rig.press("a.loop");
    rig.tick();

    rig.wait(Deck::b, rig.session.load(Deck::b, second));
    check(!right.marks[0] && !right.marks[1] && !right.marks[4] && !right.marks[7] &&
              !right.savedLoop && !right.sound.loop,
          "a different file starts with independent marks and loop state");
    rig.seek(Deck::b, 11.);
    rig.press("b.pad3");
    return loaded.tracks[0].source;
}

void recoverMarks(const MarkFiles &files, const juce::File &first, const juce::File &second,
                  const library::Track &source)
{
    Rig rig(files.preferences());
    check(rig.live.adaptiveEq(), "new session restores adaptive EQ preference");
    rig.live.setAdaptiveEq(false);
    check(!rig.live.adaptiveEq(), "switch back to classic EQ");

    const auto generation = rig.session.restore(Deck::a, first, 12 * 48000, 48000, source);
    const auto paused = rig.wait(Deck::a, generation);
    check(paused.engine.decks[0].state == State::paused, "restore loaded deck in pause");
    Rig::checkPosition(paused.engine.decks[0], 12.);
    rig.wait(Deck::b, rig.session.load(Deck::b, second));
    const auto &left = rig.live.decks[0];
    const auto &right = rig.live.decks[1];
    check(left.marks[0] == 2. && left.marks[1] == 4. && !left.marks[2] && left.marks[4] == 3. &&
              left.marks[7] == 9. && left.savedLoop == std::pair{5., 7.} && !left.sound.loop,
          "restore stored markers and last loop without activating the loop");
    check(!right.marks[0] && !right.marks[1] && right.marks[2] == 11. && !right.savedLoop,
          "recover a distinct set of marks on the other track");
    rig.press("a.pad2");
    Rig::checkPosition(rig.tick().engine.decks[0], 4.);
    rig.press("a.pad8");
    Rig::checkPosition(rig.tick().engine.decks[0], 9.);
    rig.shifted("a.shift", "a.pad1");
    rig.shifted("a.shift", "a.pad5");
    check(!left.marks[0] && left.marks[1] == 4. && !left.marks[4] && left.marks[7] == 9.,
          "erase one cue per row with Shift and pad");
    rig.shifted("a.shift", "a.loop");
    const auto recalled = rig.tick();
    check(left.sound.loop && left.sound.loopStart == 5. && left.sound.loopEnd == 7.,
          "Shift and Loop activate the remembered interval");
    Rig::checkPosition(recalled.engine.decks[0], 5.);
    Rig::checkPosition(recalled.engine.decks[1], 0.);
}

void editBeforeRestoredMarks(const MarkFiles &files, const juce::File &first,
                             const library::Track &source)
{
    Rig rig(files.preferences());
    const auto generation = rig.session.restore(Deck::a, first, 14 * 48000, 48000, source);
    const auto loaded = rig.waitForTrack(Deck::a, generation);
    Rig::checkPosition(loaded.engine.decks[0], 14.);
    check(rig.live.decks[0].markRequest != 0, "issue the edit before polling the read result");
    rig.press("a.pad2");
    rig.press("a.pad4");
    rig.press("a.pad7");
    check(rig.live.decks[0].marks[3] == 14. && rig.live.decks[0].marks[6] == 14.,
          "new cues in both rows are visible while loading saved marks");
    // Close before polling again. The storage worker drains queued edits on shutdown.
}
auto waitForNamed(Rig &rig, Deck deck) -> app::ViewState
{
    const auto index = static_cast<std::size_t>(deck);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    auto view = rig.tick();
    while (rig.live.decks[index].namedLoopRequest && std::chrono::steady_clock::now() < deadline)
    {
        view = rig.tick();
        std::this_thread::yield();
    }
    check(!rig.live.decks[index].namedLoopRequest && rig.live.decks[index].namedLoopError.isEmpty(),
          "named loop storage finishes successfully");
    return view;
}

void saveNamed(Rig &rig, std::uint64_t generation)
{
    const auto &right = rig.live.decks[1];
    const auto &left = rig.live.decks[0];
    const io::NamedLoop first{"Entrada", 5., 7.}, second{"Corte", 8., 8.25};
    const std::array edits{app::NamedLoopEdit{0, {}, first}, app::NamedLoopEdit{1, {}, second},
                           app::NamedLoopEdit{2, {}, io::NamedLoop{"Inicio", 1., 4.}},
                           app::NamedLoopEdit{3, {}, io::NamedLoop{"Final", 13., 16.}}};
    for (const auto &edit : edits)
    {
        check(rig.live.editNamedLoop(Deck::a, generation, edit), "save each named loop slot");
        check(left.namedLoops[edit.slot] == edit.previous &&
                  !rig.live.editNamedLoop(Deck::b, right.generation, edit),
              "keep persisted UI and serialize concurrent edits from the other deck");
        waitForNamed(rig, Deck::a);
        check(left.namedLoops[edit.slot] == edit.replacement && right.namedLoops == left.namedLoops,
              "publish saved loop to both decks after successful write");
    }
}

void checkNamedRecall(Rig &rig, std::uint64_t generation)
{
    const auto &left = rig.live.decks[0];
    const auto &first = *left.namedLoops[0];
    const auto &shortLoop = *left.namedLoops[1];
    check(!rig.live.currentNamedLoop(Deck::a, generation), "loading keeps saved loops inactive");
    check(rig.live.activateNamedLoop(Deck::a, generation, 0, first).isEmpty() &&
              !rig.live.currentNamedLoop(Deck::a, generation),
          "activation waits for confirmation from the audio block");
    Rig::checkPosition(rig.tick().engine.decks[0], first.start);
    check(rig.live.currentNamedLoop(Deck::a, generation).has_value(),
          "confirmed snapshot exposes the real interval");
    rig.session.play(Deck::a);
    rig.tick();
    rig.midiNote(1, 32, 127);
    rig.live.dispatch("a.bendMinus", 1);
    rig.tick();
    check(rig.live.activateNamedLoop(Deck::a, generation, 1, shortLoop).isEmpty(),
          "activate a fractional loop while reversing");
    const auto reverse = rig.tick().engine.decks[0];
    check(reverse.reversing && reverse.playRequested &&
              reverse.positionSeconds >= shortLoop.start &&
              reverse.positionSeconds < shortLoop.end &&
              reverse.positionSeconds > shortLoop.end - .01,
          "enter the reversed loop from the last source frame without changing playback state");
    check(left.savedLoop == std::pair{5., 7.}, "recall leaves the automatic loop intact");
    rig.live.dispatch("a.bendMinus", 0);
    rig.midiNote(1, 32, 0);
    rig.press("a.play");
    rig.tick();
}

#if JUCE_MAC
auto namedForm() -> juce::DialogWindow &
{
    auto *dialog =
        dynamic_cast<juce::DialogWindow *>(juce::Component::getCurrentlyModalComponent());
    check(dialog && dialog->getContentComponent(), "open named loop native dialog");
    return *dialog;
}

auto findNamed(juce::Component &parent, const char *id) -> juce::Component *
{
    if (parent.getName() == id)
        return &parent;
    if (auto *match = parent.findChildWithID(id))
        return match;
    for (auto *child : parent.getChildren())
        if (auto *match = findNamed(*child, id))
            return match;
    return nullptr;
}

void clickNamed(juce::Component &parent, const char *id)
{
    auto *button = dynamic_cast<juce::Button *>(findNamed(parent, id));
    check(button && button->isEnabled() && static_cast<bool>(button->onClick), id);
    button->onClick();
}

void checkNamedMenu(Rig &rig, const juce::File &replacement)
{
    ui::DeckSurfaceLookAndFeel look{ui::style::kDeckA};
    juce::TextButton start, play;
    ui::DeckPads pads{rig.live, Deck::a, start, play, look};
    pads.setSize(384, 270);
    pads.setVisible(true);
    pads.show(true, rig.tick().engine.decks[0], "Pausa");
    clickNamed(pads, "pad-shortcuts");
    fixture::useTrackMenu(true, false, 5);
    auto &panel = *namedForm().getContentComponent();
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("named-loop-screens");
    check(folder.createDirectory().wasOk(), "named loop screenshots folder");
    fixture::capture(panel, folder, "mis-loops", 2);
    clickNamed(panel, "named-loop-menu-1");
    fixture::useTrackMenu(true, false, 1);
    auto &form = *namedForm().getContentComponent();
    auto *editor = dynamic_cast<juce::TextEditor *>(form.findChildWithID("named-loop-name"));
    check(editor && editor->getText() == "Entrada", "show the saved name when renaming");
    const auto load = rig.session.load(Deck::a, replacement);
    check(load > 0, "start replacing the track with the rename dialog open");
    editor->setText("Entrada obsoleta");
    clickNamed(form, "clips-confirm");
    check(namedForm().getContentComponent() == &form, "reject rename while replacement is pending");
    clickNamed(form, "clips-cancel");
    fixture::flushMenuChoice();
    namedForm().exitModalState(0);
    fixture::flushMenuChoice();
    rig.wait(Deck::a, load);
}
#endif

void checkNamedStorage(const MarkFiles &files, const juce::File &first, const juce::File &second)
{
    {
        Rig rig(files.preferences());
        const auto generation = rig.session.load(Deck::a, first);
        rig.wait(Deck::a, generation);
        rig.wait(Deck::b, rig.session.load(Deck::b, first));
        saveNamed(rig, generation);
    }
    {
        Rig rig(files.preferences());
        const auto generation = rig.session.load(Deck::a, first);
        rig.wait(Deck::a, generation);
        const auto &left = rig.live.decks[0];
        check(
            std::ranges::all_of(left.namedLoops, [](const auto &slot) { return slot.has_value(); }),
            "four named loops survive reopen");
        checkNamedRecall(rig, generation);
#if JUCE_MAC
        checkNamedMenu(rig, second);
#endif
        const auto reloaded = rig.session.load(Deck::a, first);
        rig.wait(Deck::a, reloaded);
        const auto original = left.namedLoops[0];
        check(original && original->name == "Entrada", "stale form did not change the stored name");
        rig.shifted("a.shift", "a.loop");
        rig.tick();
        check(rig.live.editNamedLoop(Deck::a, reloaded, {0, original, {}}), "delete saved name");
        waitForNamed(rig, Deck::a);
        check(!left.namedLoops[0] && left.savedLoop == std::pair{5., 7.} &&
                  rig.live.currentNamedLoop(Deck::a, reloaded).has_value() && left.marks[1] == 4.,
              "deletion keeps the active transport loop, last automatic loop and cues");
    }
    std::cout
        << "PASS: four named loops, confirmed activation in reverse, stale edits and reopen\n";
}
} // namespace

void checkMarks()
{
    MarkFiles files;
    const fixture::SilentFile first(files.directory, "marks-a", 48000, 16);
    const fixture::SilentFile second(files.directory, "marks-b", 44100, 16);
    checkTransportCues(first, second);
    checkLoopHotCues(first, second);
    const auto source = saveMarks(files, first.file, second.file);
    recoverMarks(files, first.file, second.file, *source);
    checkNamedStorage(files, first.file, second.file);
    editBeforeRestoredMarks(files, first.file, *source);

    Rig reopened(files.preferences());
    check(!reopened.live.adaptiveEq(), "new session also remembers the switch to classic EQ");
    const auto loaded = reopened.wait(Deck::a, reopened.session.load(Deck::a, first.file));
    const auto &left = reopened.live.decks[0];
    check(!left.marks[0] && left.marks[1] == 4. && left.marks[3] == 14. && !left.marks[4] &&
              left.marks[6] == 14. && left.marks[7] == 9. && left.savedLoop == std::pair{5., 7.} &&
              !left.sound.loop,
          "the early cue and prior cue removal survive close alongside the other stored marks");
    Rig::checkPosition(loaded.engine.decks[0], 0.);
    std::cout << "PASS: local hot cues, remembered loops, and EQ mode across simulated sessions\n";
}
