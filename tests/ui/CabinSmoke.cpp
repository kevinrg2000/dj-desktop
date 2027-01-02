#include "../audio/devices/TestBackend.h"
#include "SilentCabin.h"
#include "app/Session.h"
#include "app/Text.h"
#include "ui/Cabin.h"
#include "ui/OutputPanel.h"

#include <chrono>
#include <iostream>
#include <thread>

void checkOutputPanel();
void checkBrowser();
void checkFavorites();
void checkQueue();
void checkSuggestionCycle();
void checkRoll();
void checkFollowTempo();
void checkLibrary();
void checkClips();
void checkGridCapture();
void checkFifthsWheel();
void checkPiano();
void checkImportedCues();
void checkBankHistory();
void checkStudio();
void checkTrim();
void checkEffectMemories();
void checkEffectPanel();
void checkGrid();
void checkMaster();
void checkMidi();
void checkLive();
void checkMarks();
void checkCurves();
void checkDeckLayouts();
void checkWaveReferences();
void checkTransitionMenu();
void checkPreparation();
void checkPlatter();
void checkGestures();
void checkFolderNavigation();
void checkSourceDial();

namespace
{
using namespace dj;
using namespace std::chrono_literals;
using audio::Deck;
using audio::State;

using namespace dj::fixture;

auto control(juce::Component &root, const juce::String &id) -> juce::Component *
{
    if (root.getComponentID() == id)
        return &root;
    for (auto *child : root.getChildren())
        if (auto *found = control(*child, id))
            return found;
    return nullptr;
}

template <typename Control> auto byOrder(juce::Component &root, int order) -> Control &
{
    for (auto *child : root.getChildren())
    {
        if (child->getExplicitFocusOrder() == order)
            if (auto *found = dynamic_cast<Control *>(child))
                return *found;
    }
    throw std::runtime_error("Missing control or drag target in keyboard order");
}

void checkStalePause()
{
    auto backend = std::make_unique<audio::test::TestBackend>();
    const auto &hw = backend->hw;
    app::Session session(std::move(backend));
    const SilentFile file(juce::File::getCurrentWorkingDirectory(), tr("Último bloque"), 48000, 16);
    ui::Cabin cabin(session);
    auto &target = byOrder<juce::FileDragAndDropTarget>(cabin, 4);
    target.filesDropped({file.file.getFullPathName()}, 0, 0);
    const auto ready = waitFor(
        &hw, session, [](const auto &view) { return view.engine.decks[0].state == State::ready; },
        "simulated file drop");
    session.seek(Deck::a, ready.engine.decks[0].durationSeconds - 256.0 / 48000.0);
    session.play(Deck::a);
    renderSilentBlock(hw);
    const auto playing = session.poll();
    auto &deck = byOrder<ui::DeckView>(cabin, 4);
    deck.show(playing.engine.decks[0], playing.tracks[0], true);
    auto *pause = dynamic_cast<juce::Button *>(control(deck, "pause"));
    check(pause && pause->isEnabled(), "pause shown during final block");
    renderSilentBlock(hw);
    check(session.poll().engine.decks[0].state == State::ended, "track reached end");
    pause->onClick();
    renderSilentBlock(hw);
    check(session.poll().engine.decks[0].state == State::ended, "stale pause never restarts");

    // A physical press can span both the last audio block and a UI refresh.
    session.seek(Deck::a, ready.engine.decks[0].durationSeconds - 256.0 / 48000.0);
    session.play(Deck::a);
    renderSilentBlock(hw);
    const auto before = session.poll();
    deck.show(before.engine.decks[0], before.tracks[0], true);
    check(before.engine.decks[0].state == State::playing, "playing before mouse down");
    const auto stamp = juce::Time::getCurrentTime();
    const juce::MouseEvent click(juce::Desktop::getInstance().getMainMouseSource(), {9, 9},
                                 juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, pause,
                                 pause, stamp, {9, 9}, stamp, 1, false);
    auto &button = static_cast<juce::Component &>(*pause);
    button.mouseDown(click);
    renderSilentBlock(hw);
    const auto held = session.poll();
    deck.show(held.engine.decks[0], held.tracks[0], true);
    check(held.engine.decks[0].state == State::paused, "pause on press");
    button.mouseUp(click);
    renderSilentBlock(hw);
    check(session.poll().engine.decks[0].state == State::paused, "release never restarts");
}

void checkStaleSeekAndSampleLoading()
{
    auto backend = std::make_unique<audio::test::TestBackend>();
    const auto &hw = backend->hw;
    app::Session session(std::move(backend));
    const auto folder = juce::File::getCurrentWorkingDirectory();
    const SilentFile original(folder, "seek-original", 48000, 16);
    const SilentFile replacement(folder, "seek-replacement", 44100, 16);
    ui::Cabin cabin(session);
    auto &deck = byOrder<ui::DeckView>(cabin, 4);
    auto &seek = byOrder<juce::Slider>(deck, 2);
    auto &load = byOrder<juce::Button>(deck, 1);
    auto &drop = static_cast<juce::FileDragAndDropTarget &>(deck);
    const auto show = [&deck](const app::ViewState &view)
    { deck.show(view.engine.decks[0], view.tracks[0], view.engine.connected); };
    const auto replace = [&hw, &session](const juce::File &file)
    {
        const auto generation = session.load(Deck::a, file);
        check(generation != 0, "replacement accepted");
        return waitFor(
            &hw, session,
            [generation](const auto &view)
            {
                return view.tracks[0].generation == generation &&
                       view.engine.decks[0].state == State::ready;
            },
            "replacement ready");
    };
    for (const auto refreshBeforeRelease : {false, true})
    {
        show(replace(original.file));
        check(seek.isEnabled(), "seek available for original track");
        seek.onDragStart();
        seek.setValue(23.0, juce::sendNotificationSync);
        const auto current = replace(replacement.file);
        if (refreshBeforeRelease)
            show(current);
        seek.onDragEnd();
        renderSilentBlock(hw);
        check(session.poll().engine.decks[0].positionSeconds == 0.0,
              "old drag target cannot seek the replacement");
    }
    show(session.poll());
    seek.onDragStart();
    seek.setValue(3.0, juce::sendNotificationSync);
    seek.onDragEnd();
    renderSilentBlock(hw);
    check(session.poll().engine.decks[0].positionSeconds == 3.0, "current drag can seek");
    session.sample(Deck::a, 0, 0.0, 1.0);
    check(session.load(Deck::a, original.file) == 0, "queued sample rejects replacement");
    renderSilentBlock(hw);
    const auto sampling = session.poll();
    check(sampling.engine.decks[0].sampleActive[0], "sample slot active");
    check(!drop.isInterestedInFileDrag({original.file.getFullPathName()}),
          "live sample blocks file drop before repaint");
    show(sampling);
    check(!load.isEnabled(), "load disabled during sample");
}

void exerciseOutput(const juce::File &folder)
{
    audio::Engine engine;
    audio::StereoOutput output(engine);
    const auto active = output.settings();
    check(!active.name.isEmpty(), "default route");
    ui::OutputPanel panel(output);
    capture(panel, folder, "output");
    auto &refresh = byOrder<juce::Button>(panel, 2);
    auto &disconnect = byOrder<juce::Button>(panel, 7);
    auto &cancel = byOrder<juce::Button>(panel, 8);
    auto &confirm = byOrder<juce::Button>(panel, 9);
    check(!confirm.isEnabled(), "no changes to apply");
    refresh.onClick();
    check(output.settings() == active && !confirm.isEnabled(), "refresh preserves route");
    disconnect.onClick();
    check(output.settings() == active && confirm.isEnabled(), "confirm before disconnect");
    disconnect.onClick();
    cancel.onClick();
    check(output.settings() == active && !confirm.isEnabled(), "keep route");
    disconnect.onClick();
    confirm.onClick();
    check(!engine.snapshot().connected, "confirmed disconnect");
    ui::OutputPanel offline(output);
    capture(offline, folder, "offline");
    auto &device = byOrder<juce::ComboBox>(offline, 1);
    auto &connect = byOrder<juce::Button>(offline, 9);
    check(!connect.isEnabled() && device.getSelectedId() == 0, "no automatic fallback");
    for (int i = 0; i < device.getNumItems(); ++i)
        if (device.getItemText(i) == active.name)
            device.setSelectedItemIndex(i, juce::sendNotificationSync);
    auto &pair = byOrder<juce::ComboBox>(offline, 3);
    pair.setSelectedId(active.firstChannel + 1, juce::sendNotificationSync);
    const auto options = output.capabilities(active.name);
    auto &rate = byOrder<juce::ComboBox>(offline, 4);
    auto &frames = byOrder<juce::ComboBox>(offline, 5);
    rate.setSelectedId(options.rates.indexOf(active.rate) + 1, juce::sendNotificationSync);
    frames.setSelectedId(options.buffers.indexOf(active.frames) + 1, juce::sendNotificationSync);
    check(connect.isEnabled(), "explicit route selection");
    connect.onClick();
    check(output.settings() == active && engine.snapshot().connected, "explicit reconnect");
}

void exercise(app::Session &session, const juce::File &folder,
              const audio::test::Hardware *hardware = nullptr)
{
    const auto screenshots = hardware ? juce::File{} : folder;
    const SilentFile a(folder, tr("Prueba A · silencio"), 44100, 16);
    const SilentFile b(folder, tr("Prueba B · silencio"), 48000, 24);
    ui::Cabin dropTarget(session);
    dropTarget.setSize(1280, 800);
    auto &left = byOrder<juce::FileDragAndDropTarget>(dropTarget, 4);
    auto &right = byOrder<juce::FileDragAndDropTarget>(dropTarget, 6);
    const juce::StringArray first{a.file.getFullPathName()};
    const juce::StringArray second{b.file.getFullPathName()};
    check(!left.isInterestedInFileDrag({first[0], second[0]}), "reject multiple files per deck");
    check(left.isInterestedInFileDrag(first) && right.isInterestedInFileDrag(second), "drop WAV");
    left.filesDropped(first, 0, 0);
    right.filesDropped(second, 0, 0);
    waitFor(
        hardware, session,
        [](const auto &view)
        {
            return view.engine.decks[0].state == State::ready &&
                   view.engine.decks[1].state == State::ready;
        },
        "load both WAV files");
    session.seek(Deck::a, 26.0);
    session.seek(Deck::b, 18.0);
    session.setLevel(Deck::a, 0.85F);
    session.setLevel(Deck::b, 0.65F);
    session.play(Deck::b);
    waitFor(
        hardware, session,
        [](const auto &view) { return view.engine.decks[1].positionSeconds > 18.01; }, "play B");
    session.pause(Deck::b);
    session.play(Deck::a);
    const auto view = waitFor(
        hardware, session,
        [](const auto &v)
        {
            return v.engine.decks[0].positionSeconds > 26.02 &&
                   v.engine.decks[1].state == State::paused;
        },
        "pause B and play A");
    check(view.engine.decks[0].level == 0.85F && view.engine.decks[1].level == 0.65F, "levels");
    ui::Cabin cabin(session);
    cabin.setSize(1280, 800);
    capture(cabin, screenshots, "mix");
    cabin.setSize(1920, 1080);
    capture(cabin, screenshots, "mix-large");
    auto *cross = dynamic_cast<juce::Slider *>(control(cabin, "crossfader"));
    check(cross && cross->getValue() == 0.5, "centered crossfader");
    check(cross->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)), "keyboard mix right");
    check(cross->getValue() > 0.5, "keyboard adjusted mix");
    check(cross->keyPressed(juce::KeyPress(juce::KeyPress::leftKey)), "keyboard mix left");
    check(cross->getValue() == 0.5, "keyboard centered mix");
    auto &playing = byOrder<juce::FileDragAndDropTarget>(cabin, 4);
    check(!playing.isInterestedInFileDrag(second), "reject drop during playback");
    cross->setValue(0.25, juce::sendNotificationSync);
    waitFor(
        hardware, session, [](const auto &v) { return v.engine.crossfader == 0.25F; },
        "UI crossfader");
    auto *pause = dynamic_cast<juce::Button *>(control(cabin, "pause"));
    check(pause && pause->isEnabled(), "enabled pause control");
    check(
        static_cast<juce::Component &>(*pause).keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)),
        "pause with space");
    waitFor(
        hardware, session, [](const auto &v) { return v.engine.decks[0].state == State::paused; },
        "pause A");
    session.seek(Deck::b, 60.0);
    waitFor(
        hardware, session, [](const auto &v) { return v.engine.decks[1].state == State::ended; },
        "seek to end");
    session.load(Deck::a, folder.getNonexistentChildFile("Missing", ".wav"));
    waitFor(
        hardware, session, [](const auto &v) { return v.tracks[0].error.isNotEmpty(); },
        "missing file");
    ui::Cabin error(session);
    error.setSize(960, 660);
    capture(error, screenshots, "missing");
}
} // namespace

auto main(int argc, char **argv) -> int
{
    try
    {
        juce::ScopedJuceInitialiser_GUI runtime;
        if (argc == 2 && std::string_view(argv[1]) == "--simulated")
        {
            checkOutputPanel();
            checkMidi();
            checkBrowser();
            checkFavorites();
            checkQueue();
            checkRoll();
            checkFollowTempo();
            checkSuggestionCycle();
            checkLibrary();
            checkClips();
            checkGridCapture();
            checkFifthsWheel();
            checkPiano();
            checkImportedCues();
            checkBankHistory();
            checkStudio();
            checkTrim();
            checkEffectMemories();
            checkEffectPanel();
            checkGrid();
            checkMaster();
            checkLive();
            checkMarks();
            checkCurves();
            checkDeckLayouts();
            checkWaveReferences();
            checkTransitionMenu();
            checkPreparation();
            checkPlatter();
            checkGestures();
            checkFolderNavigation();
            checkSourceDial();
            checkStalePause();
            checkStaleSeekAndSampleLoading();
            auto type = std::make_unique<audio::test::TestBackend>();
            const auto &hw = type->hw;
            app::Session simulated(std::move(type));
            exercise(simulated, juce::File::getCurrentWorkingDirectory(), &hw);
            std::cout << "PASS: simulated output selection, hot-plug and manual recovery"
                      << std::endl;
            return 0;
        }
        if (argc != 2 || std::string_view(argv[1]) != "--hardware")
            return 1;
        const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("build/ui-check");
        check(folder.createDirectory().wasOk(), "prepare local test directory");
        exerciseOutput(folder);
        app::Session session;
        const auto initial = session.poll();
        std::cout << initial.route << std::endl;
        check(initial.engine.connected, "No active stereo device");
        check(initial.engine.crossfader == 0.5F, "engine starts centered");
        ui::Cabin empty(session);
        empty.setSize(1280, 800);
        capture(empty, folder, "empty");
        exercise(session, folder);
        std::cout << "PASS: two silent WAVs, transport, UI, faders, seek and recovery" << std::endl;
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << "FAILED: " << error.what() << std::endl;
        return 1;
    }
}
