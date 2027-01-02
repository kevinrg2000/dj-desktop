#include "../audio/devices/TestBackend.h"
#include "SilentCabin.h"
#include "app/LiveControls.h"
#include "features/library/TrackBrowser.h"
#include "features/midi/MidiBindings.h"
#include "ui/Cabin.h"
#include "ui/DeckView.h"
#include "ui/EffectBar.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <thread>
#include <utility>

namespace
{
using namespace dj;
using audio::Deck;
using audio::State;
using midi::Address;

// Synthetic addresses are learned by the same guide used by the controller.
constexpr Address kDial{12, 1}, kBrowse{12, 2, true}, kLoadA{12, 3, true}, kLoadB{12, 4, true};
constexpr int kRight = 63, kLeft = 65;

void expect(bool condition, const char *description)
{
    if (!condition)
        throw std::runtime_error(description);
}

struct SilentTracks
{
    juce::File directory = juce::File::getCurrentWorkingDirectory().getNonexistentChildFile(
        "live-check", juce::String{});

    SilentTracks() { expect(directory.createDirectory().wasOk(), "create live fixture folder"); }
    ~SilentTracks() { directory.deleteRecursively(); }

    void write() const
    {
        // Mono PCM16 with one second of silence at the simulated device rate.
        constexpr int kBytes = 48000 * 2;
        juce::MemoryOutputStream wav;
        expect(wav.write("RIFF", 4) && wav.writeInt(kBytes + 36) && wav.write("WAVEfmt ", 8) &&
                   wav.writeInt(16) && wav.writeShort(1) && wav.writeShort(1) &&
                   wav.writeInt(48000) && wav.writeInt(kBytes) && wav.writeShort(2) &&
                   wav.writeShort(16) && wav.write("data", 4) && wav.writeInt(kBytes) &&
                   wav.writeRepeatedByte(0, kBytes),
               "build silent live fixture");
        for (const auto *name : {"01.wav", "02.wav"})
            expect(directory.getChildFile(name).replaceWithData(wav.getData(), wav.getDataSize()),
                   "write silent live fixture");
    }
};

struct Rig
{
    std::unique_ptr<audio::test::TestBackend> backend =
        std::make_unique<audio::test::TestBackend>();
    audio::test::Hardware &hardware = backend->hw;
    app::Session session{std::move(backend)};
    double tapTime{};
    app::LiveControls live{session, [this] { return tapTime; }};
    ui::TrackBrowser browser{session};
    midi::MidiBindings bindings;

    Rig()
    {
        browser.setSize(960, 260);
        live.browse = [this](int steps) { browser.browse(steps); };
        live.pressBrowse = [this] { browser.pressBrowse(); };
        live.load = [this](Deck deck) { browser.load(deck); };
        live.previous = [this](Deck deck) { browser.previous(deck); };
        midi::BrowseSetup guide;
        guide.receive({kDial, kRight});
        guide.receive({kDial, kLeft});
        for (const auto button : {kBrowse, kLoadA, kLoadB})
            guide.receive({button, 127});
        expect(guide.commit(bindings), "learn navigation controls");
        int number = 0;
        for (const auto *id :
             {"a.fxHold", "b.fxLock", "b.bendPlus", "phaser", "a.half", "a.double"})
            expect(bindings.assign(id, {{11, ++number, true}}), "learn live button");
        expect(bindings.assign("beats", {{11, 1, false}}), "learn FX encoder");
    }

    void send(Address address, int raw)
    {
        auto *action = bindings.find(address);
        expect(action != nullptr, "missing live MIDI mapping");
        const auto value = action->apply({address, raw, address.note && raw == 0});
        expect(value.has_value(), "unexpected suppressed MIDI event");
        live.dispatchMidi(*action, *value);
    }

    auto mapped(const juce::String &id) -> Address
    {
        auto *action = bindings.byId(id);
        expect(action && action->mapping, "missing live target");
        return action->mapping->address;
    }

    void click(Address button)
    {
        send(button, 127);
        send(button, 0);
    }

    void release()
    {
        bindings.release();
        live.release();
    }

    auto tick() -> app::ViewState
    {
        std::array<float, 128> left{}, right{};
        std::array<float *, 2> channels{left.data(), right.data()};
        expect(hardware.callback != nullptr, "simulated live output open");
        hardware.callback->audioDeviceIOCallbackWithContext(nullptr, 0, channels.data(), 2, 128,
                                                            {});
        const auto silent = [](float sample) { return sample == 0.0F; };
        expect(std::ranges::all_of(left, silent) && std::ranges::all_of(right, silent),
               "live controls must preserve silence");
        auto view = session.poll();
        expect(view.warning.isEmpty(), "unexpected engine rejection in live controls");
        live.update(view);
        browser.show(view);
        return view;
    }

    auto wait(const auto &ready) -> app::ViewState
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        do
        {
            auto view = tick();
            if (ready(view))
                return view;
            std::this_thread::yield();
        } while (std::chrono::steady_clock::now() < deadline);
        throw std::runtime_error("live controller scan or load timed out");
    }
};

void loadTracks(Rig &rig, const juce::File &folder)
{
    rig.browser.openFolder(folder);
    rig.wait(
        [&rig](const auto &)
        {
            for (auto *child : rig.browser.getChildren())
                if (auto *list =
                        dynamic_cast<juce::ListBox *>(child->findChildWithID("library-results")))
                    return list->getListBoxModel()->getNumRows() == 2;
            return false;
        });
    rig.click(kBrowse);
    expect(rig.browser.expanded(), "Browse press opens the track list");
    rig.send(kDial, kRight);
    const auto initial = rig.tick();
    expect(initial.tracks[0].name.isEmpty() && initial.tracks[1].name.isEmpty(),
           "rotating Browse never loads a deck");
    rig.click(kLoadB);
    rig.send(kDial, kLeft);
    rig.click(kLoadA);
    rig.click(kBrowse);
    expect(!rig.browser.expanded(), "Browse press closes the track list");
    const auto ready = rig.wait(
        [](const auto &view)
        {
            return view.engine.decks[0].state == State::ready &&
                   view.engine.decks[1].state == State::ready;
        });
    expect(ready.tracks[0].name == "01.wav" && ready.tracks[1].name == "02.wav",
           "learned Load buttons must respect deck and direction");
}

void protectPlayback(Rig &rig)
{
    rig.send({1, 9}, 64);
    rig.send({1, 9}, 127);
    rig.click({1, 0, true});
    rig.click({2, 0, true});
    const auto before = rig.tick();
    const auto &decks = before.engine.decks;
    expect(decks[0].state == State::playing && decks[1].state == State::playing &&
               std::abs(decks[0].positionSeconds / decks[1].positionSeconds - 1.08) < 0.00001,
           "independent play and pitch must reach the audio clock");
    rig.click(kLoadB);
    rig.send(kDial, kRight);
    rig.click(kLoadA);
    const auto after = rig.tick();
    for (size_t i = 0; i < 2; ++i)
        expect(!after.tracks[i].loading &&
                   after.tracks[i].generation == before.tracks[i].generation &&
                   after.engine.decks[i].state == State::playing &&
                   after.engine.decks[i].positionSeconds > decks[i].positionSeconds,
               "Load must leave a playing deck untouched");
    rig.click({1, 0, true});
    rig.click({2, 4, true});
    const auto paused = rig.tick();
    expect(paused.engine.decks[0].state == State::paused &&
               paused.engine.decks[1].state == State::paused,
           "MIDI play toggle and brake stop their own decks");
}

void mixerAndEffects(Rig &rig)
{
    rig.send({16, 8}, 0);
    rig.send({16, 8}, 127);
    expect(rig.tick().engine.crossfader == .5F && rig.live.waitingAt("cross") == 1.F,
           "large CC jump cannot bypass pickup");
    rig.send({16, 8}, 63);
    rig.send({15, 35}, 127);
    rig.send({1, 28}, 127);
    rig.send({2, 28}, 127);
    rig.send({1, 22}, 64);
    rig.send({1, 23}, 64);
    rig.send({1, 24}, 64);
    rig.send({2, 25}, 64);
    rig.send({2, 26}, 64);
    rig.send({9, 4}, 51);
    rig.send({16, 8}, 0);
    rig.send({15, 35}, 99);
    rig.send({1, 28}, 81);
    rig.send({2, 28}, 112);
    rig.send({1, 22}, 127);
    rig.send({1, 23}, 0);
    rig.send({1, 24}, 63);
    rig.send({2, 25}, 127);
    rig.send({2, 26}, 0);
    rig.send({9, 4}, 127);
    rig.send(rig.mapped("beats"), 127);
    rig.click(rig.mapped("phaser"));
    rig.send(rig.mapped("a.fxHold"), 127);
    rig.click(rig.mapped("b.fxLock"));
    const auto mix = rig.tick().engine;
    const auto &a = rig.live.decks[0].sound;
    const auto &b = rig.live.decks[1].sound;
    expect(mix.crossfader == 0 && mix.decks[0].level == 81.F / 127 &&
               mix.decks[1].level == 112.F / 127 && rig.live.master == 99.F / 127,
           "mapped faders and master");
    expect(a.gain == 2 && a.high == -1 && a.mid == 0 && b.high == 0 && b.low == 1 && b.filter == -1,
           "channel EQ and filter isolation");
    expect(a.fx && b.fx && a.effect == audio::Effect::phaser && b.effect == a.effect &&
               a.wet == 1 && b.wet == 1 && a.beats == 0.5F && b.beats == 0.5F,
           "FX selection, wet and division");
    rig.send({16, 8}, 64);
    rig.click({1, 27, true});
    expect(rig.tick().engine.crossfader == 0.5F && !rig.live.decks[0].pfl &&
               rig.live.notice.isNotEmpty(),
           "centre detent and unavailable PFL on simulated stereo");
}

void releaseGestures(Rig &rig)
{
    rig.click({5, 7, true});
    rig.send({5, 20, true}, 127);
    rig.send({1, 28}, 43);
    rig.send(rig.mapped("b.bendPlus"), 127);
    rig.send({1, 32, true}, 127);
    rig.send({1, 6, true}, 127);
    const auto &a = rig.live.decks[0];
    const auto &b = rig.live.decks[1];
    expect(rig.tick().engine.decks[0].level == 0 && a.pads[0] && b.bend > 0 && a.shift && a.touch,
           "held cut, bend, shift and jog touch");
    rig.release();
    expect(
        rig.tick().engine.decks[0].level == 43.F / 127 && !a.previousLevel && !a.pads[0] &&
            !a.shift && !a.touch && b.bend == 0 && !a.held && !a.sound.fx && b.locked && b.sound.fx,
        "reset releases momentary controls and restores latest fader without cancelling locked FX");
    rig.click(rig.mapped("b.fxLock"));
    expect(!b.sound.fx, "explicit unlock");
}

void checkPads(Rig &rig)
{
    rig.click({5, 0, true});
    rig.click({5, 21, true});
    const auto mark = rig.tick().engine.decks[0].positionSeconds;
    rig.send({1, 6}, 10);
    expect(rig.tick().engine.decks[0].positionSeconds > mark + 0.1, "jog seeks while paused");
    rig.click({5, 21, true});
    expect(std::abs(rig.tick().engine.decks[0].positionSeconds - mark) < 1.0 / 48000,
           "recall hot cue");
    rig.click({5, 11, true});
    rig.send({5, 20, true}, 127);
    expect(rig.tick().engine.decks[0].sampleActive[0], "holding Sampler triggers while paused");
    const auto before = rig.session.loadGeneration(Deck::a);
    rig.click(kLoadA);
    expect(rig.session.loadGeneration(Deck::a) == before, "Load preserves an active sample");
    rig.send({5, 20, true}, 0);
    rig.tick();
    expect(!rig.tick().engine.decks[0].sampleActive[0] && rig.live.decks[0].samples[0],
           "Sampler release stops playback and retains its marker");
    rig.send({1, 32, true}, 127);
    rig.click({5, 20, true});
    rig.send({1, 32, true}, 0);
    rig.tick();
    expect(!rig.tick().engine.decks[0].sampleActive[0] && !rig.live.decks[0].samples[0],
           "Shift clears the sample slot within the 5 ms release ramp");
}

void checkSamplerFocus(Rig &rig)
{
    ui::DeckSurfaceLookAndFeel look(ui::style::deckColour(Deck::a));
    juce::TextButton start, play;
    ui::DeckPads bank(rig.live, Deck::a, start, play, look);
    rig.live.dispatch("a.sampler", 1.F);
    bank.show(true, rig.session.snapshot().decks[0], {});
    auto *pad = bank.findChildWithID("pad8");
    expect(pad && pad->getTitle().contains("Sampler") &&
               pad->keyPressed(juce::KeyPress{juce::KeyPress::spaceKey}),
           "focused pad eight plays the sampler with the keyboard");
    const auto held = rig.tick().engine.decks[0];
    bank.show(true, held, {});
    expect(held.sampleActive[7] && pad->getTitle().endsWith("En reproducción"),
           "sampler pad eight shows playback while held");
    rig.live.chooseBank(Deck::a, 1);
    expect(rig.session.pads().selected(Deck::a) == 0, "held pad blocks bank change");
    rig.live.chooseBank(Deck::b, 2);
    expect(rig.session.pads().selected(Deck::b) == 2, "other deck can switch independently");
    pad->focusLost(juce::Component::focusChangedDirectly);
    rig.tick();
    const auto released = rig.tick().engine.decks[0];
    bank.show(true, released, {});
    expect(!released.sampleActive[7] && pad->getTitle().endsWith("Punto guardado"),
           "losing focus stops sampler playback and keeps the point");
    const auto point = rig.live.decks[0].samples[7];
    rig.live.chooseBank(Deck::a, 1);
    expect(!rig.live.decks[0].samples[7] && rig.session.pads().selected(Deck::a) == 1,
           "temporary point is local to its bank");
    rig.live.chooseBank(Deck::a, 0);
    expect(point && point == rig.live.decks[0].samples[7], "temporary point survives a round trip");
    rig.session.pads().forgetTrack(Deck::a);
    expect(!rig.session.pads().state(Deck::a, 7, 0).position,
           "replacing the deck clears temporary points");
    rig.live.chooseBank(Deck::b, 0);
    rig.live.dispatch("b.hot", 1.F);
}

void checkManualLoop(Rig &rig)
{
    rig.send({1, 32, true}, 127);
    rig.click(rig.mapped("a.half"));
    rig.send({1, 6}, 1);
    rig.tick();
    rig.click(rig.mapped("a.double"));
    rig.send({1, 32, true}, 0);
    const auto &loop = rig.live.decks[0].sound;
    expect(loop.loop && std::abs(loop.loopEnd - loop.loopStart - 0.0258) < 1.0 / 48000,
           "Shift and loop controls set manual in and out points without BPM");
    rig.click({1, 0, true});
    // The first Shift step is 25.8 ms. Play through more than ten wraps.
    for (int block = 0; block < 100; ++block)
        rig.tick();
    const auto deck = rig.session.snapshot().decks[0];
    expect(deck.state == State::playing && deck.positionSeconds >= loop.loopStart &&
               deck.positionSeconds < loop.loopEnd,
           "active manual loop wraps in engine");
    rig.click({5, 64, true});
    rig.click({1, 0, true});
    expect(!loop.loop && rig.tick().engine.decks[0].state == State::paused, "manual loop exit");
}

void checkPickup(Rig &rig)
{
    rig.live.dispatch("a.high", .5F);
    rig.send({1, 23}, 4);
    expect(rig.live.decks[0].sound.high == 0 && rig.live.waitingAt("a.high").has_value(),
           "UI edit rearms the matching knob");
    rig.send({1, 23}, 63);
    rig.send({1, 23}, 127);
    expect(rig.live.decks[0].sound.high == 1 && !rig.live.waitingAt("a.high"),
           "knob follows after pickup");
    rig.live.decks[0].tempo = 120;
    rig.live.decks[1].tempo = 120;
    rig.click({1, 2, true});
    rig.send({1, 9}, 0);
    rig.send({1, 9}, 64);
    rig.send({1, 9}, 64);
    expect(rig.live.decks[0].sync && rig.live.decks[0].pitch == .5F, "pickup preserves Sync");
    rig.live.dispatch("b.pitch", .65F);
    expect(!rig.live.decks[0].sync, "a changed reference invalidates the Sync light");
    rig.live.dispatch("b.pitch", .5F);
    rig.click({1, 2, true});
    rig.send({1, 9}, 64);
    rig.send({1, 9}, 79);
    expect(!rig.live.decks[0].sync && rig.live.decks[0].pitch > .5F, "movement releases Sync");
    rig.release();
    rig.send({1, 23}, 0);
    expect(rig.live.decks[0].sound.high == 1 && rig.live.waitingAt("a.high") == 0.F,
           "reset rearms");
}

void checkFilterPickupEndpoints()
{
    Rig rig;
    for (const auto i : {0U, 1U})
    {
        const auto *id = i == 0 ? "a.filter" : "b.filter";
        const auto address = rig.mapped(id);
        const auto &filter = rig.live.decks[i].sound.filter;
        const auto other = rig.live.decks[1U - i].sound.filter;
        for (const auto end : {0, 127})
        {
            const auto hardware = static_cast<float>(end) / 127.F;
            rig.live.dispatch(id, .5F);
            rig.send(address, end);
            expect(filter == 0.F && rig.live.waitingAt(id) == hardware,
                   "filter pickup ignores a physical endpoint far from the software value");

            rig.live.dispatch(id, (end == 0 ? 1.F : 126.F) / 127.F);
            rig.send(address, end);
            expect(filter == 2.F * hardware - 1.F && !rig.live.waitingAt(id) &&
                       rig.live.decks[1U - i].sound.filter == other,
                   "filter reaches the physical stop on the first matching CC");
            rig.send(address, 64);
            expect(filter == 0.F, "filter follows the next movement after pickup");
        }
    }

    rig.live.dispatch("a.high", 126.F / 127.F);
    const auto high = rig.live.decks[0].sound.high;
    rig.send(rig.mapped("a.high"), 127);
    expect(rig.live.decks[0].sound.high == high && !rig.live.waitingAt("a.high"),
           "other knobs preserve their software value on the first matching CC");
}

void rapidTransport(Rig &rig)
{
    const Address play{1, 0, true}, brake{1, 4, true};
    for (int i = 0; i < 4; ++i)
    {
        rig.click(play);
        expect(rig.session.snapshot().decks[0].playRequested, "Play accepted before render");
        if (i == 2)
            for (int n = 0; n < 31; ++n)
                rig.send({2, 6}, 1);
        rig.click(i == 0 ? play : i == 1 ? Address{1, 1, true} : brake);
        expect(!rig.session.snapshot().decks[0].playRequested, "same-block stop accepted");
        const auto deck = rig.tick().engine.decks[0];
        expect(deck.state != State::playing, "Play toggle, Cue and Brake take effect before audio");
    }
    rig.session.seek(Deck::b, 0);
    rig.tick();
    rig.live.dispatch("cross", .25F);
    const Address inverse{11, 11};
    expect(rig.bindings.assign("cross", {inverse, midi::Encoding::standard, true}),
           "assign inverted CC");
    rig.send(inverse, 127);
    expect(rig.live.pickupMessage.contains("100%") && rig.live.pickupMessage.contains("75%") &&
               rig.live.pickupMessage.contains("Baja"),
           "inverted pickup shows physical travel");
}

void checkCueRelease(Rig &rig)
{
    const Address cue{2, 1, true};
    rig.send(cue, 127);
    expect(rig.tick().engine.decks[1].state == State::playing && rig.live.decks[1].audition,
           "Cue starts a momentary audition");
    rig.release();
    const auto released = rig.tick().engine.decks[1];
    expect(released.state == State::paused && released.positionSeconds == 0 &&
               !rig.live.decks[1].audition,
           "disconnect stops Cue and restores position");
    for (int scenario = 0; scenario < 5; ++scenario)
    {
        rig.send(cue, 127);
        expect(rig.tick().engine.decks[1].state == State::playing, "Cue preview under load");
        for (int event = 0; event < std::min(32, 30 + scenario); ++event)
            rig.send({1, 6}, 1);
        if (scenario == 3)
            rig.click({2, 4, true});
        if (scenario == 4)
            rig.release();
        if (scenario != 4)
            rig.send(cue, 0);
        const auto after = rig.tick().engine.decks[1];
        expect(after.state == State::paused && after.positionSeconds == 0 &&
                   !rig.live.decks[1].audition,
               "release, Brake or reset must return to Cue even when jog filled command queue");
    }
    rig.click(cue);
    expect(rig.tick().engine.decks[1].state == State::paused,
           "Cue released before the next audio block must not leave playback running");
}

void checkTap(Rig &rig, const juce::File &directory)
{
    const Address midiTap{11, 12, true};
    expect(rig.bindings.assign("a.tap", {midiTap}), "assign Tap MIDI");
    auto &a = rig.live.decks[0];
    const auto pulse = [&](bool midi)
    {
        if (midi)
            rig.click(midiTap);
        else
            rig.live.dispatch("a.tap", 1);
        rig.tapTime += 500;
    };
    pulse(false);
    pulse(true);
    expect(!a.lastTap && a.tempo == 0, "reject Tap on an empty deck");
    a.tempo = 100;
    a.pitch = .3F;
    rig.live.decks[1].tempo = 108;
    rig.live.dispatch("a.sync", 1);
    expect(!a.sync && a.pitch == .3F, "reject Sync on empty decks with stale tempo values");
    rig.tapTime = 0;
    loadTracks(rig, directory);
    for (int i = 0; i < 3; ++i)
        pulse(i == 1);
    expect(a.tempo == 0, "three taps leave BPM unknown");
    pulse(true);
    expect(a.tempo == 120 && a.intervals == 3, "four taps establish BPM using clock origin zero");
    rig.live.dispatch("a.shift", 1);
    pulse(true);
    rig.live.dispatch("a.shift", 0);
    expect(a.tempo == 0 && !a.lastTap && a.intervals == 0, "Shift+Tap resets timing and tempo");
    for (int i = 0; i < 4; ++i)
        pulse(false);
    const auto before = rig.session.snapshot().decks[0];
    const auto generation = rig.session.load(Deck::a, directory.getChildFile("02.wav"));
    expect(generation != 0, "replace track between tempo controls updates");
    pulse(true);
    expect(a.intervals == 3, "reject stale Tap before the next view update");
    rig.wait([&](const auto &view)
             { return view.engine.decks[0].loadGeneration == generation && a.trackReady; });
    pulse(false);
    const auto after = rig.session.snapshot().decks[0];
    expect(a.tempo == 0 && a.intervals == 0 && before.positionSeconds == 0 &&
               after.positionSeconds == 0 && !after.playRequested,
           "replacement resets taps and both transports remain at their original position");
}

void checkSyncBounds(Rig &rig)
{
    auto &a = rig.live.decks[0];
    auto &b = rig.live.decks[1];
    a.tempo = 100;
    b.tempo = 100;
    rig.live.dispatch("b.pitch", 1);
    rig.live.dispatch("a.sync", 1);
    expect(a.range == 0 && a.pitch == 1 && a.sync,
           "reference at its physical 8 percent limit keeps the 8 percent target range");
    rig.live.dispatch("b.pitch", .5F);
    for (const auto [range, low, high] :
         {std::array{0., 92., 108.}, std::array{1., 84., 116.}, std::array{2., 50., 150.}})
    {
        for (const auto target : {low, high})
        {
            b.tempo = target;
            a.range = static_cast<int>(range);
            a.sync = false;
            a.pitch = target == low ? 0.0 : 1.0;
            rig.click({1, 2, true});
            expect(a.range == static_cast<int>(range) && a.pitch == (target == low ? 0.F : 1.F) &&
                       a.sync && a.syncRatio == 1.0,
                   "inclusive pitch boundary keeps the selected range and exact endpoint");
        }
    }
    a.range = 0;
    a.sync = false;
    a.pitch = .5;
    b.tempo = std::nextafter(108., 109.);
    rig.live.dispatch("a.sync", 1);
    expect(a.range == 1 && a.sync, "immediately outside 8 percent selects the next range");
    a.sync = false;
    b.tempo = 104;
    rig.live.dispatch("a.sync", 1);
    expect(a.range == 1 && a.sync, "keep a selected wider range when the target fits");
    a.sync = false;
    b.tempo = std::nextafter(84., 83.);
    rig.live.dispatch("a.sync", 1);
    expect(a.range == 2 && a.sync, "immediately outside 16 percent selects the next range");
    for (const auto target : {24.0, 301.0})
    {
        b.tempo = target;
        a.sync = false;
        a.pitch = .3F;
        rig.live.dispatch("a.sync", 1);
        expect(!a.sync && a.range == 2 && a.pitch == .3F, "reject out-of-range pitch unchanged");
    }
}

void checkSyncSelection(Rig &rig)
{
    auto &a = rig.live.decks[0];
    auto &b = rig.live.decks[1];
    const auto check = [&](double reference, double position, double ratio, const char *message)
    {
        a.tempo = 100.0;
        a.range = 2;
        a.sync = false;
        a.pitch = position;
        b.tempo = reference;
        b.pitch = .5;
        rig.click({1, 2, true});
        expect(a.sync && a.syncRatio == ratio &&
                   std::abs(a.effectiveTempo() - reference * ratio) < 1.e-8 &&
                   b.tempo == reference && b.pitch == .5,
               message);
    };
    check(50., .5, 2., "prefer doubling the 50 BPM reference from center");
    check(std::nextafter(50., 49.), .5, 2., "direct below lower boundary falls back to double");
    check(150., .5, .5, "prefer half the 150 BPM reference from center");
    check(150.01, .5, .5, "direct above upper boundary falls back to half");
    check(133., .5, 1., "prefer 133 over 66.5 when initially at 100 BPM");
    check(400.0 / 3.0, .5, 1., "a numerical tie goes to the direct reference");
    check(133., .17, .5, "choose half when already near the half reference");
    a.pitch = .3F;
}

void checkSyncGeneration(Rig &rig, const juce::File &directory)
{
    auto &a = rig.live.decks[0];
    a.sync = false;
    rig.live.decks[1].tempo = 120;
    expect(rig.session.load(Deck::b, directory.getChildFile("01.wav")) != 0,
           "replace reference deck before a new view");
    rig.click({1, 2, true});
    const auto after = rig.session.snapshot();
    expect(a.pitch == .3F && !a.sync && after.decks[0].positionSeconds == 0 &&
               !after.decks[0].playRequested && !after.decks[1].playRequested,
           "reject stale Sync without affecting pitch or transport");
}

void checkRepeatedSyncMidi(Rig &rig)
{
    constexpr Address sync{1, 2, true}, shift{1, 32, true};
    rig.live.gridTempo(Deck::a, 80., 0.);
    rig.live.gridTempo(Deck::b, 158., 0.);
    rig.live.centerPitch(Deck::a);
    const auto &a = rig.live.decks[0];
    const auto referencePitch = rig.live.decks[1].pitch;
    for (int i = 0; i < 2; ++i)
    {
        rig.click(sync);
        rig.tick();
        expect(a.sync && a.syncRatio == .5 && std::abs(a.effectiveTempo() - 79.) < .001,
               "repeated MIDI Sync retains the half-tempo match");
    }
    rig.send(shift, 127);
    rig.click(sync);
    rig.send(shift, 0);
    rig.tick();
    expect(!a.sync && !a.phaseSynced && !a.phaseTicket && a.effectiveTempo() == 80. &&
               rig.live.decks[1].pitch == referencePitch,
           "Shift plus MIDI Sync cancels and centers only the selected deck");
}

template <typename Control> auto effectControl(ui::EffectBar &effects, const char *id) -> Control &
{
    auto *found = dynamic_cast<Control *>(effects.findChildWithID(id));
    expect(found != nullptr, id);
    return *found;
}

void checkWetDryBounds(ui::EffectBar &effects)
{
    constexpr std::array ids{"fx-wet", "fx-wet-b"};
    constexpr std::array holds{"fx-hold-a", "fx-hold-b"};
    for (std::size_t i = 0; i < ids.size(); ++i)
    {
        auto &slider = effectControl<juce::Slider>(effects, ids[i]);
        auto &hold = effectControl<juce::TextButton>(effects, holds[i]);
        expect(slider.isHorizontal() && slider.getWantsKeyboardFocus() &&
                   slider.getExplicitFocusOrder() + 1 == hold.getExplicitFocusOrder(),
               "Wet/Dry keeps its keyboard position before Hold on both decks");
        expect(hold.getX() - slider.getRight() >= 8, "leave space after each Wet/Dry");
        const auto minimum = slider.getPositionOfValue(0.);
        const auto maximum = slider.getPositionOfValue(1.);
        expect(minimum >= 11.F && maximum <= static_cast<float>(slider.getWidth()) - 11.F &&
                   maximum - minimum >= 74.F,
               "keep the entire Wet/Dry thumb visible and preserve its travel at both endpoints");
    }
}

void checkEffectBounds(ui::EffectBar &effects)
{
    checkWetDryBounds(effects);
    const auto &children = effects.getChildren();
    for (const auto *component : children)
    {
        const auto bounds = component->getBounds();
        expect(!bounds.isEmpty() && effects.getLocalBounds().contains(bounds),
               "EQ and both FX control groups fit at every supported width");
        for (const auto *other : children)
            if (component != other)
                expect(!bounds.intersects(other->getBounds()), "EQ and FX do not overlap");
    }
    auto &eq = effectControl<juce::ComboBox>(effects, "eq-mode");
    auto &left = effectControl<juce::TextButton>(effects, "fx-latch-a");
    auto &right = effectControl<juce::ComboBox>(effects, "fx-choice-b");
    expect(left.getRight() < eq.getX() && eq.getRight() < right.getX(),
           "the global EQ sits in the centre between A and B");
}

void checkEqSelector(Rig &rig)
{
    ui::CabinLookAndFeel look;
    ui::EffectBar effects(rig.live);
    effects.setLookAndFeel(&look);
    auto &mode = effectControl<juce::ComboBox>(effects, "eq-mode");
    expect(mode.getWantsKeyboardFocus(), "EQ selector supports keyboard focus");
    expect(mode.getExplicitFocusOrder() == 6, "EQ follows the five deck A effects");
    expect(mode.getNumItems() == 2, "EQ selector has two modes");
    expect(mode.getText() == juce::String::fromUTF8("EQ Clásico"), "EQ defaults to classic");
    for (const auto width : {960, 1280, 1428, 1429, 1920})
    {
        effects.setSize(width, width == 960 ? 35 : 46);
        checkEffectBounds(effects);
    }
    expect(mode.keyPressed(juce::KeyPress{juce::KeyPress::rightKey}), "move EQ with keyboard");
    effects.show();
    expect(mode.getSelectedId() == 2, "redraw preserves pending EQ selection");
    mode.onChange();
    expect(rig.live.adaptiveEq(), "activate adaptive EQ by keyboard");
    effects.show();
    rig.live.setAdaptiveEq(false);
    effects.show();
    expect(mode.getSelectedId() == 1, "reflect change from control state");
}

void checkSharedEffects(ui::EffectBar &effects, Rig &rig)
{
    auto &choiceA = effectControl<juce::ComboBox>(effects, "fx-choice-a");
    auto &choiceB = effectControl<juce::ComboBox>(effects, "fx-choice-b");
    auto &timeA = effectControl<juce::ComboBox>(effects, "fx-beats-a");
    auto &timeB = effectControl<juce::ComboBox>(effects, "fx-beats-b");
    auto &wetA = effectControl<juce::Slider>(effects, "fx-wet");
    auto &wetB = effectControl<juce::Slider>(effects, "fx-wet-b");
    expect(choiceA.getTitle().contains("compartido") && choiceA.getNumItems() == 6 &&
               choiceB.getNumItems() == 6,
           "both menus announce six shared effects");
    rig.click(rig.mapped("phaser"));
    effects.show();
    expect(choiceA.getSelectedId() == 6 && choiceB.getSelectedId() == 6, "MIDI updates both menus");
    choiceB.setSelectedId(5, juce::sendNotificationAsync);
    timeA.setSelectedId(7, juce::sendNotificationAsync);
    effects.show();
    expect(choiceB.getSelectedId() == 5 && timeA.getSelectedId() == 7,
           "redraw keeps pending edits on either side");
    choiceB.onChange();
    timeA.onChange();
    expect(choiceA.getSelectedId() == 5 && timeB.getSelectedId() == 7 &&
               rig.live.decks[0].sound.effect == audio::Effect::reverb &&
               rig.live.decks[1].sound.beats == 4.F,
           "applying an edit mirrors both controls and updates the decks");
    wetB.setValue(.9, juce::sendNotificationSync);
    effects.show();
    expect(juce::approximatelyEqual(wetA.getValue(), wetB.getValue()) &&
               juce::approximatelyEqual(rig.live.decks[0].sound.wet, .9F) &&
               rig.live.decks[0].sound.wet == rig.live.decks[1].sound.wet,
           "Wet/Dry on B updates both decks and both sliders");
}

void checkEffectHolds()
{
    Rig rig;
    ui::EffectBar effects(rig.live);
    effects.setVisible(true);
    auto &hold = effectControl<juce::TextButton>(effects, "fx-hold-a");
    auto &latch = effectControl<juce::TextButton>(effects, "fx-latch-b");
    const auto &a = rig.live.decks[0];
    const auto &b = rig.live.decks[1];
    latch.onClick();
    expect(!a.sound.fx && b.sound.fx && b.locked, "B latch affects only B");
    expect(
        static_cast<juce::Component &>(hold).keyPressed(juce::KeyPress{juce::KeyPress::spaceKey}) &&
            a.sound.fx && a.held,
        "holding by keyboard affects only the intended deck");
    rig.send(rig.mapped("a.fxHold"), 127);
    effects.setVisible(false);
    expect(a.held && b.locked, "hide drops the UI hold while preserving learned MIDI and latch");
    rig.send(rig.mapped("a.fxHold"), 0);
    expect(!a.held && b.locked, "after hiding, MIDI release ends A without ending B");
    checkSharedEffects(effects, rig);
}

void checkCabinEffectHolds(ui::Cabin &cabin, ui::EffectBar &effects)
{
    auto *selector = dynamic_cast<juce::ComboBox *>(cabin.findChildWithID("deck-layout"));
    expect(selector && selector->getSelectedId() == 3, "cabin starts in the Complete view");
    auto &hold = effectControl<juce::TextButton>(effects, "fx-hold-a");
    auto &latch = effectControl<juce::TextButton>(effects, "fx-latch-b");
    juce::Component &holdInput = hold;
    expect(holdInput.keyPressed(juce::KeyPress{juce::KeyPress::spaceKey}),
           "keyboard begins a hold in the cabin");
    latch.onClick();
    selector->setSelectedId(1, juce::sendNotificationSync);
    effects.show();
    expect(selector->getSelectedId() == 1 && hold.getToggleState() && latch.getToggleState(),
           "selecting Basic leaves holds and latches active");
    selector->setSelectedId(3, juce::sendNotificationSync);
    expect(holdInput.keyStateChanged(false), "keyboard releases a cabin hold");
    effects.show();
    expect(!hold.getToggleState() && latch.getToggleState(), "B stays latched after A release");
    latch.onClick();
    effects.show();
}

void captureWetDry(app::Session &session)
{
    ui::Cabin cabin(session, false, ":memory:");
    const auto &children = cabin.getChildren();
    const auto component = std::ranges::find_if(
        children, [](const auto *child) { return dynamic_cast<const ui::EffectBar *>(child); });
    expect(component != children.end(), "find FX row in the cabin");
    auto &effects = static_cast<ui::EffectBar &>(**component);
    auto *slider = dynamic_cast<juce::Slider *>(effects.findChildWithID("fx-wet"));
    expect(slider, "find Wet/Dry in the cabin");
    cabin.setSize(1280, 800);
    checkCabinEffectHolds(cabin, effects);
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("wet-dry-screens");
    expect(folder.createDirectory().wasOk(), "Wet/Dry screenshots folder");
    for (const auto [width, height] :
         {std::pair{960, 660}, std::pair{1280, 800}, std::pair{1920, 1080}})
    {
        cabin.setSize(width, height);
        checkWetDryBounds(effects);
        slider->setValue(1., juce::dontSendNotification);
        fixture::capture(effects, folder, "wet-max-" + juce::String(width));
    }
    slider->setValue(0., juce::dontSendNotification);
    fixture::capture(effects, folder, "wet-min-1920");
}

void checkDeckIndicators(Rig &rig)
{
    ui::DeckView deck(rig.session, Deck::a, rig.live);
    deck.setSize(352, 363);
    auto *detail = dynamic_cast<juce::Label *>(deck.findChildWithID("track-detail"));
    auto *unit = dynamic_cast<juce::Label *>(deck.findChildWithID("tempo-unit"));
    expect(detail && unit && unit->getWidth() == 63 && detail->getWidth() > 150,
           "compact deck reserves space for EQ and Sync indicators");
    juce::TextButton *loop = nullptr;
    for (auto *component : deck.getChildren())
        if (auto *bank = dynamic_cast<ui::DeckPads *>(component))
            loop = dynamic_cast<juce::TextButton *>(bank->findChildWithID("loop"));
    expect(loop, "find accessible Loop control");
    auto state = rig.tick();
    auto &track = state.tracks[0];
    track.detail = juce::String::fromUTF8("Sol · Auto -1,0 dB · WAV PCM 16 · 48 kHz · Mono");
    track.automaticGain = true;
    auto source = std::make_shared<library::Track>();
    source->analysis = library::Analysis{};
    source->analysis->key = 7;
    source->analysis->gainDb = -1.0;
    track.source = source;
    const auto refresh = [&] { deck.show(state.engine.decks[0], track, true); };
    rig.live.setAdaptiveEq(true);
    refresh();
    expect(detail->getText().startsWith("EQ sin datos"), "show missing adaptive EQ profile");
    source->analysis->eqDb = std::array{0.0, 0.0, 0.0};
    refresh();
    expect(detail->getText().startsWith("EQ neutra"), "show measured neutral EQ profile");
    source->analysis->eqDb = std::array{-0.5, -1.0, -2.0};
    refresh();
    expect(detail->getText() == juce::String::fromUTF8("EQ activa · Sol · Auto -1,0 dB") &&
               detail->getTooltip() == detail->getDescription() &&
               detail->getTooltip().contains("WAV PCM 16") &&
               detail->getTooltip().contains(
                   juce::String::fromUTF8("Graves -0,5 dB · Medios -1,0 dB · Agudos -2,0 dB")),
           "compact deck prioritizes EQ, key and gain and exposes complete details");
    const auto loaded = state.engine.decks[0];
    deck.show(audio::DeckSnapshot{}, track, true);
    expect(!detail->getText().startsWith("EQ "), "empty deck does not show stale EQ data");
    deck.setSize(640, 403);
    deck.show(loaded, track, true);
    expect(detail->getText().startsWith("EQ activa") && detail->getText().contains("WAV PCM 16"),
           "roomy deck preserves source format beside the EQ state");
    deck.setSize(352, 363);

    auto &a = rig.live.decks[0];
    a.sync = true;
    a.savedLoop = {{.1, .4}};
    refresh();
    expect(unit->getText() == "Solo BPM" && loop->getTitle().startsWith("Loop guardado") &&
               loop->getTooltip().contains(juce::String::fromUTF8("Mayús + Loop")),
           "display tempo-only sync and saved loop");
    a.phaseSynced = true;
    refresh();
    expect(unit->getText() == juce::String::fromUTF8("BPM · Fase"), "show phase-aligned sync");
    a.sync = a.phaseSynced = false;
    a.savedLoop.reset();
    rig.live.setAdaptiveEq(false);
    refresh();
    expect(unit->getText() == "BPM" && detail->getText() == track.detail &&
               !loop->getTitle().startsWith("Loop guardado"),
           "classic EQ, disabled Sync and no saved loop restore original captions");
}

auto tempoPads(juce::Component &parent) -> ui::DeckPads &
{
    for (auto *child : parent.getChildren())
        if (auto *pads = dynamic_cast<ui::DeckPads *>(child))
            return *pads;
    throw std::runtime_error("missing tempo surface");
}

void checkFineTempoControl(Rig &rig, ui::DeckPads &pads)
{
    auto &a = rig.live.decks[0];
    auto *readout = dynamic_cast<juce::TextButton *>(pads.findChildWithID("pitch-fine-open"));
    auto *slider = dynamic_cast<juce::Slider *>(pads.findChildWithID("pitch"));
    auto *panel = pads.findChildWithID("pitch-fine-panel");
    expect(readout && slider && panel && !panel->isVisible(), "fine tempo starts closed");
    expect(pads.keyPressed({juce::KeyPress::returnKey, {}, 0}, readout) && panel->isVisible(),
           "Return opens fine tempo from the percentage");
    auto *up = dynamic_cast<juce::TextButton *>(panel->findChildWithID("pitch-fine-up"));
    auto *center = dynamic_cast<juce::TextButton *>(panel->findChildWithID("pitch-fine-center"));
    auto *base = dynamic_cast<juce::Label *>(panel->findChildWithID("pitch-fine-base"));
    expect(up && center && base, "fine tempo buttons and base percentage are accessible");
    rig.send({1, 9}, 64);
    up->onClick();
    up->onClick();
    expect(readout->getButtonText() == "+0,02 %" && base->getText() == "+0,02 %" &&
               std::abs(a.speed() - 1.0002F) < .000001F && slider->getValue() == a.pitch,
           "repeated fine clicks preserve both 0.01 percent steps and the exact thumb position");
    const juce::KeyPress down{juce::KeyPress::downKey, juce::ModifierKeys::altModifier, 0};
    expect(pads.keyPressed(down, slider) && pads.keyPressed(down, readout) && a.pitch == .5F,
           "Option or Alt plus Down moves 0.01 percent from slider or percentage focus");
    rig.send({1, 9}, 127);
    expect(a.pitch == .5F && rig.live.waitingAt("a.pitch").has_value(),
           "fine edit rearms physical pickup");
    const juce::KeyPress upArrow{juce::KeyPress::upKey, {}, 0};
    const juce::KeyPress downArrow{juce::KeyPress::downKey, {}, 0};
    const auto atTempo = [&](double bpm) { return std::abs(a.effectiveTempo() - bpm) < 1.e-9; };
    expect(pads.keyPressed(upArrow, slider) && atTempo(128.01),
           "ordinary Up raises the fader by 0.01 BPM");
    expect(pads.keyPressed(downArrow, slider) && a.pitch == .5 &&
               pads.keyPressed(downArrow, slider) && atTempo(127.99),
           "ordinary Down returns to exact center and can step past it");
    slider->setValue(.578, juce::sendNotificationSync);
    expect(a.pitch == .578, "slider edits keep the exact double without coarse rounding");
    const auto tempo = a.effectiveTempo();
    expect(pads.keyPressed(upArrow, slider) && atTempo(tempo + .01),
           "unmodified arrow adjusts by one hundredth of a BPM from a fractional position");
    rig.send(rig.mapped("a.bendPlus"), 127);
    auto *key = dynamic_cast<juce::Button *>(pads.findChildWithID("keyLock"));
    expect(key && key->onClick && key->isEnabled(), "independent key button");
    const auto previousKey = a.sound.keyLock;
    key->onClick();
    expect(a.sound.keyLock != previousKey && a.bend == .005F,
           "screen Key toggles without releasing MIDI tempo plus");
    key->onClick();
    expect(a.sound.keyLock == previousKey && a.bend == .005F, "Key and tempo remain independent");
    center->onClick();
    expect(a.pitch == .5F && a.bend == .005F && base->getText() == "0,00 %" &&
               readout->getButtonText() == "+0,50 %",
           "centering retains temporary bend and distinguishes base and effective tempo");
    rig.send(rig.mapped("a.bendPlus"), 0);
    expect(a.bend == 0, "physical button release restores the current tempo");
    expect(pads.keyPressed({juce::KeyPress::escapeKey, {}, 0}, center) && !panel->isVisible(),
           "Escape closes fine tempo");
    readout->onClick();
    expect(panel->isVisible() && base->getText() == "0,00 %", "click reopens fine tempo");
    rig.live.gridTempo(Deck::a, {}, {});
    expect(a.tempo == 0. && pads.keyPressed(upArrow, slider) &&
               std::abs(a.nominalSpeed() - 1.0001) < 1.e-10,
           "ordinary Up adjusts by 0.01 percentage points when BPM is unknown");
    expect(pads.keyPressed(downArrow, slider) && std::abs(a.pitch - .5) < 1.e-12,
           "ordinary Down restores center without BPM");
    readout->onClick();
}

auto pitchEvent(const fixture::Drag &drag, float dy, int modifiers) -> juce::MouseEvent
{
    return {juce::Desktop::getInstance().getMainMouseSource(),
            drag.start.translated(0.F, dy),
            juce::ModifierKeys{modifiers},
            0,
            0,
            0,
            0,
            0,
            &drag.target,
            &drag.target,
            drag.time,
            drag.start,
            drag.time,
            1,
            dy != 0.F};
}

void checkFineTempoClock(Rig &rig)
{
    rig.session.play(Deck::a);
    rig.session.play(Deck::b);
    for (int i = 0; i < 5; ++i)
        rig.tick();
    const auto start = rig.session.snapshot();
    constexpr int kBlocks = 320;
    for (int i = 0; i < kBlocks; ++i)
        rig.tick();
    const auto end = rig.session.snapshot();
    const auto frames = [&](std::size_t i)
    { return (end.decks[i].positionSeconds - start.decks[i].positionSeconds) * 48000.; };
    constexpr double kFrames = 128. * kBlocks;
    expect(std::abs(frames(0) - kFrames * 127.71 / 128.) < 1. && std::abs(frames(1) - kFrames) < 1.,
           "127.71 BPM reaches the playback clock within one sample and B keeps its speed");
    rig.session.pause(Deck::a);
    rig.session.pause(Deck::b);
    rig.tick();
}

void checkTempoDrag(Rig &rig, ui::DeckView &deck)
{
    constexpr auto kLeft = juce::ModifierKeys::leftButtonModifier;
    constexpr auto kAlt = juce::ModifierKeys::altModifier;
    auto &a = rig.live.decks[0];
    rig.live.gridTempo(Deck::a, 128., 0.);
    const auto prepare = [&]
    {
        expect(rig.live.setTargetBpm(Deck::a, a.generation, 12772),
               "set starting tempo to 127.72 BPM");
        const auto view = rig.tick();
        deck.show(view.engine.decks[0], view.tracks[0], true);
    };
    prepare();
    auto *slider = dynamic_cast<juce::Slider *>(tempoPads(deck).findChildWithID("pitch"));
    expect(slider && slider->isVisible() && slider->isEnabled(), "show ready fader for drag");
    const fixture::Drag drag{*slider};
    const auto atTempo = [&](double bpm) { return std::abs(a.effectiveTempo() - bpm) < 1.e-9; };
    slider->mouseDown(pitchEvent(drag, 0, kLeft));
    expect(atTempo(127.72), "fader press starts from the current tempo without a jump");
    slider->mouseDrag(pitchEvent(drag, 1, kLeft));
    expect(atTempo(127.71), "one point down from 127.72 yields 127.71 BPM");
    checkFineTempoClock(rig);
    slider->mouseDrag(pitchEvent(drag, 10, kLeft));
    expect(atTempo(127.62), "ten points down from 127.72 yield 127.62 BPM");
    slider->mouseDrag(pitchEvent(drag, 0, kLeft));
    expect(atTempo(127.72), "returning to the press point restores the starting tempo");
    slider->mouseDrag(pitchEvent(drag, -28, kLeft));
    expect(a.pitch == .5 && a.effectiveTempo() == 128., "crossing 128 BPM hits the exact center");
    slider->mouseDrag(pitchEvent(drag, -29, kLeft));
    expect(atTempo(128.01), "drag can move past the exact center");
    slider->mouseDrag(pitchEvent(drag, 32, kLeft));
    expect(atTempo(127.40), "last fine point keeps one hundredth BPM resolution");
    slider->mouseDrag(pitchEvent(drag, 33, kLeft));
    expect(a.effectiveTempo() < 127.39 && a.effectiveTempo() > 127.38,
           "acceleration starts continuously after the last fine point");
    slider->mouseDrag(pitchEvent(drag, 100, kLeft));
    const auto accelerated = a.effectiveTempo();
    expect(accelerated < 126.72 && a.pitch > 0.,
           "a longer drag accelerates while staying within the pitch range");
    slider->mouseDrag(pitchEvent(drag, 150, kLeft));
    expect(a.effectiveTempo() < accelerated, "moving further down continues to lower the tempo");
    slider->mouseDrag(pitchEvent(drag, 500, kLeft));
    expect(a.pitch == 0., "long unmodified drag reaches the bottom of the pitch range");
    slider->mouseUp(pitchEvent(drag, 500, 0));
    prepare();
    slider->mouseDown(pitchEvent(drag, 0, kLeft | kAlt));
    slider->mouseDrag(pitchEvent(drag, 500, kLeft));
    expect(atTempo(122.72), "Alt at press keeps the entire drag at 0.01 BPM per point");
    slider->mouseUp(pitchEvent(drag, 500, 0));
    prepare();
    slider->mouseDown(pitchEvent(drag, 0, kLeft));
    rig.live.centerPitch(Deck::a);
    slider->mouseDrag(pitchEvent(drag, 7, kLeft));
    slider->mouseUp(pitchEvent(drag, 7, 0));
    expect(atTempo(128.), "stale drag cannot overwrite a new external pitch");
}

void checkFineTempoStability(app::LiveControls &live)
{
    auto &deck = live.decks[0];
    deck.range = 2;
    live.centerPitch(Deck::a);
    for (int i = 0; i < 5000; ++i)
        live.nudgePitch(Deck::a, 1);
    expect(std::abs(deck.pitch - 1.0) < 1.e-10, "5000 fine steps reach the upper edge at 50%");
    for (int i = 0; i < 5000; ++i)
        live.nudgePitch(Deck::a, -1);
    expect(std::abs(deck.pitch - .5) < 1.e-10 && deck.speed() == 1.F,
           "5000 reverse fine steps restore centered tempo at 50%");
}

void checkFineTempo(const juce::File &directory)
{
    Rig rig;
    loadTracks(rig, directory);
    ui::DeckView deck(rig.session, Deck::a, rig.live);
    deck.setSize(352, 363);
    rig.live.gridTempo(Deck::a, 128., 0.);
    checkFineTempoControl(rig, tempoPads(deck));
    checkTempoDrag(rig, deck);
    for (int range = 0; range < static_cast<int>(app::LiveControls::kRanges.size()); ++range)
    {
        auto &a = rig.live.decks[0];
        a.range = range;
        rig.live.centerPitch(Deck::a);
        rig.live.nudgePitch(Deck::a, -1);
        expect(std::abs(a.speed() - .9999F) < .000001F, "fine adjustment at every tempo range");
        rig.live.nudgePitch(Deck::a, -100000);
        expect(a.pitch == 0.F, "fine adjustment saturates the lower endpoint");
        rig.live.nudgePitch(Deck::a, 100000);
        expect(a.pitch == 1.F, "fine adjustment saturates the upper endpoint");
    }
    checkFineTempoStability(rig.live);
}

void captureFineTempo(app::Session &session)
{
    ui::Cabin cabin(session, false, ":memory:");
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("tempo-screens");
    expect(folder.createDirectory().wasOk(), "fine tempo screenshots folder");
    for (auto *child : cabin.getChildren())
        if (dynamic_cast<ui::DeckView *>(child))
        {
            auto &pads = tempoPads(*child);
            auto *readout = dynamic_cast<juce::Button *>(pads.findChildWithID("pitch-fine-open"));
            auto *panel = pads.findChildWithID("pitch-fine-panel");
            expect(readout && panel, "fine tempo in the real cabin");
            readout->onClick();
            for (const auto [width, height] : {std::pair{960, 660}, std::pair{1280, 800}})
            {
                cabin.setSize(width, height);
                expect(panel->isVisible() && pads.getLocalBounds().contains(panel->getBounds()),
                       "fine tempo popup fits within the deck");
                fixture::capture(cabin, folder, "tempo-fino-" + juce::String(width));
            }
            return;
        }
    throw std::runtime_error("missing cabin decks for fine tempo captures");
}

void checkPhaseSync(const juce::File &directory)
{
    Rig rig;
    loadTracks(rig, directory);
    for (const auto [deck, position] : {std::pair{Deck::a, .18}, std::pair{Deck::b, .28}})
    {
        rig.live.gridTempo(deck, 120.0, 0.0);
        rig.session.seek(deck, position);
        rig.session.play(deck);
    }
    const auto before = rig.tick();
    expect(before.engine.decks[0].state == State::playing &&
               before.engine.decks[1].state == State::playing &&
               std::abs(before.engine.decks[0].positionSeconds -
                        before.engine.decks[1].positionSeconds) > .09,
           "start two synthetic decks with a known phase offset");

    for (const auto withdrawGrid : {false, true})
    {
        rig.click({1, 2, true});
        if (withdrawGrid)
            rig.live.gridTempo(Deck::b, 120., std::nullopt);
        else
        {
            rig.send({1, 32, true}, 127);
            rig.click({1, 2, true});
            rig.send({1, 32, true}, 0);
        }
        const auto cancelled = rig.tick();
        expect(std::abs(cancelled.engine.decks[1].positionSeconds -
                        cancelled.engine.decks[0].positionSeconds - .1) < 1. / 48000.,
               "cancel before next block leaves phase alone");
        if (withdrawGrid)
        {
            rig.click({1, 2, true});
            rig.live.gridTempo(Deck::b, 120., 0.);
        }
    }
    rig.click({1, 2, true});
    rig.tick();
    const auto aligned = rig.tick();
    const auto &a = rig.live.decks[0];
    ui::DeckView deck(rig.session, Deck::a, rig.live);
    deck.setSize(352, 363);
    auto *unit = dynamic_cast<juce::Label *>(deck.findChildWithID("tempo-unit"));
    deck.show(aligned.engine.decks[0], aligned.tracks[0], true);
    expect(a.sync && a.phaseSynced && unit &&
               unit->getText() == juce::String::fromUTF8("BPM · Fase") &&
               std::abs(aligned.engine.decks[0].positionSeconds -
                        aligned.engine.decks[1].positionSeconds) <= 1.0 / 48000.0,
           "Sync aligns phase and displays the confirmed result");

    rig.live.gridTempo(Deck::b, 120.0, std::nullopt);
    const auto fallback = rig.tick();
    deck.show(fallback.engine.decks[0], fallback.tracks[0], true);
    expect(a.sync && !a.phaseSynced && unit->getText() == "Solo BPM",
           "removing the reference grid anchor leaves tempo sync active");
    rig.click({1, 2, true});
    rig.session.seek(Deck::a, .1);
    const auto separate = rig.tick();
    rig.click({1, 2, true});
    rig.tick();
    const auto bpmOnly = rig.tick();
    deck.show(bpmOnly.engine.decks[0], bpmOnly.tracks[0], true);
    expect(a.sync && !a.phaseSynced && unit->getText() == "Solo BPM" &&
               std::abs((bpmOnly.engine.decks[0].positionSeconds -
                         bpmOnly.engine.decks[1].positionSeconds) -
                        (separate.engine.decks[0].positionSeconds -
                         separate.engine.decks[1].positionSeconds)) <= 1.0 / 48000.0,
           "Sync without a grid anchor matches only BPM and does not seek");

    rig.click({1, 2, true});
    rig.live.gridTempo(Deck::b, 120.0, 0.0);
    rig.click({1, 2, true});
    expect(a.sync && a.phaseTicket != 0, "phase request queued before fine tempo input");
    rig.live.nudgePitch(Deck::a, 1);
    const auto manual = rig.tick();
    expect(!a.sync && !a.phaseSynced && a.phaseTicket == 0 &&
               std::abs(manual.engine.decks[0].positionSeconds -
                        manual.engine.decks[1].positionSeconds) > .09,
           "fine tempo leaves Sync and cancels a phase request before it can seek");
}

void checkRelativePhase(const juce::File &directory, Deck follower)
{
    Rig rig;
    loadTracks(rig, directory);
    constexpr std::array tempos{80.0, 158.0};
    constexpr std::array anchors{.1, .05};
    constexpr std::array positions{.27, .48}; // B starts just after its first odd grid pulse.
    for (const auto id : {Deck::a, Deck::b})
    {
        const auto i = static_cast<std::size_t>(id);
        rig.live.gridTempo(id, tempos[i], anchors[i]);
        rig.session.seek(id, positions[i]);
        rig.session.play(id);
    }
    const auto before = rig.tick();
    const auto i = static_cast<std::size_t>(follower);
    const auto other = 1 - i;
    const auto syncAction = follower == Deck::a ? "a.sync" : "b.sync";
    const auto &state = rig.live.decks[i];
    rig.live.dispatch(syncAction, 1);
    rig.tick();
    const auto aligned = rig.tick();
    const auto &voices = aligned.engine.decks;
    const auto slow = (voices[0].positionSeconds - anchors[0]) * tempos[0] / 60.0;
    const auto fast = (voices[1].positionSeconds - anchors[1]) * tempos[1] / 120.0;
    expect(state.sync && state.phaseSynced && state.syncRatio == (i == 0 ? .5 : 2.0) &&
               std::abs(std::remainder(slow - fast, 1.0)) < 3.0 * 160.0 / (60.0 * 48000.0),
           "relative Sync aligns the slow pulse to the even fast grid in either direction");
    expect(std::abs(voices[other].positionSeconds - before.engine.decks[other].positionSeconds -
                    256.0 / 48000.0) < 2.0 / 48000.0,
           "relative Sync leaves the reference deck moving at its original rate");

    ui::DeckView deck(rig.session, follower, rig.live);
    deck.setSize(720, 363);
    auto *unit = dynamic_cast<juce::Label *>(deck.findChildWithID("tempo-unit"));
    auto *value = dynamic_cast<juce::Label *>(deck.findChildWithID("tempo-value"));
    deck.show(voices[i], aligned.tracks[i], true);
    const auto label = [&](const char *slowText, const char *fastText)
    { return juce::String::fromUTF8(i == 0 ? slowText : fastText); };
    expect(unit && value && unit->getText() == label("BPM · Fase ÷2", "BPM · Fase ×2") &&
               value->getText() == label("79.00", "160.00") &&
               unit->getTooltip().contains(
                   label("Mitad del tempo del deck B", "Doble del tempo del deck A")) &&
               unit->getTitle() == value->getDescription(),
           "wide indicator gives effective BPM and a spoken ratio naming the reference deck");
    deck.setSize(352, 363);
    deck.show(voices[i], aligned.tracks[i], true);
    expect(unit->getText() == label("Fase ÷2", "Fase ×2"), "compact ratio fits with phase");
    rig.live.gridTempo(other == 0 ? Deck::a : Deck::b, tempos[other]);
    const auto fallback = rig.tick();
    deck.show(fallback.engine.decks[i], fallback.tracks[i], true);
    expect(state.sync && !state.phaseSynced && unit->getText() == label("BPM ÷2", "BPM ×2"),
           "losing the reference anchor preserves relative tempo only");
    rig.live.nudgePitch(follower, 1);
    const auto manual = rig.tick();
    deck.show(manual.engine.decks[i], manual.tracks[i], true);
    expect(!state.sync && !state.phaseSynced && unit->getText() == "BPM",
           "manual tempo removes the relative Sync indicator");
}

struct EffectiveTempoEditor
{
    Rig rig;
    ui::DeckView deck{rig.session, Deck::a, rig.live};
    juce::Component &value = *deck.findChildWithID("tempo-value");
    juce::TextEditor &editor =
        dynamic_cast<juce::TextEditor &>(*deck.findChildWithID("tempo-editor"));
    app::DeckControls &a = rig.live.decks[0];

    explicit EffectiveTempoEditor(const juce::File &directory)
    {
        deck.setSize(364, 274);
        expect(!value.keyPressed({juce::KeyPress::F2Key, {}, 0}), "no BPM editor on empty deck");
        loadTracks(rig, directory);
        rig.live.gridTempo(Deck::a, 120.0, 0.0);
        rig.live.gridTempo(Deck::b, 120.0, 0.0);
        refresh();
    }

    auto refresh() -> app::ViewState
    {
        const auto view = rig.tick();
        deck.show(view.engine.decks[0], view.tracks[0], true);
        return view;
    }

    void open()
    {
        expect(value.keyPressed({juce::KeyPress::F2Key, {}, 0}) && editor.isVisible(),
               "F2 opens the inline BPM editor");
    }

    void press(int key)
    {
        expect(editor.keyPressed({key, {}, 0}), "editor handles the key in place");
    }

    void set(const juce::String &text)
    {
        if (!editor.isVisible())
            open();
        editor.setText(text, false);
        press(juce::KeyPress::returnKey);
    }
};

void captureTempoEditor(EffectiveTempoEditor &test)
{
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("tempo-screens");
    expect(folder.createDirectory().wasOk(), "effective BPM editor screenshots folder");
    for (const auto dimensions :
         {std::array{960, 364, 274}, std::array{1280, 493, 320}, std::array{1920, 770, 424}})
    {
        test.deck.setSize(dimensions[1], dimensions[2]);
        expect(test.editor.isVisible() && test.editor.getBounds() == test.value.getBounds(),
               "inline BPM editor fits the tempo readout at each cabin width");
        fixture::capture(test.deck, folder, "bpm-editor-deck-" + juce::String(dimensions[0]));
    }
}

void checkTempoEditorGestures(EffectiveTempoEditor &test)
{
    const auto now = juce::Time::getCurrentTime();
    constexpr juce::Point<float> point{4.0F, 4.0F};
    test.value.mouseDoubleClick({juce::Desktop::getInstance().getMainMouseSource(), point,
                                 juce::ModifierKeys::leftButtonModifier, 0.F, 0.F, 0.F, 0.F, 0.F,
                                 &test.value, &test.value, now, point, now, 2, false});
    expect(test.editor.isVisible() && test.editor.getText() == "120,00",
           "double click opens at the current tempo");
    test.press(juce::KeyPress::upKey);
    test.refresh();
    expect(test.editor.getText() == "120,01" && test.a.effectiveTempo() == 120.0,
           "arrow and refresh only modify the draft");
    captureTempoEditor(test);
    test.press(juce::KeyPress::downKey);
    expect(test.editor.getText() == "120,00", "Down removes one draft centesimal BPM");
    test.editor.setText("120,02", false);
    test.press(juce::KeyPress::escapeKey);
    expect(!test.editor.isVisible() && test.a.effectiveTempo() == 120.0, "Escape discards draft");
    test.open();
    test.editor.setText("120,10", false);
    test.editor.focusLost(juce::Component::focusChangedByMouseClick);
    expect(!test.editor.isVisible() && test.a.effectiveTempo() == 120.0,
           "focus loss discards draft");
}

void checkTempoEditorLiveLoop(EffectiveTempoEditor &test)
{
    test.a.loopBeats = .5;
    test.rig.live.dispatch("a.loop", 1);
    test.rig.session.play(Deck::a);
    const auto before = test.refresh();
    const auto begin = test.a.sound.loopStart;
    const auto end = test.a.sound.loopEnd;
    expect(test.a.sound.loop && before.engine.decks[0].state == State::playing,
           "play an active loop before entering effective BPM");
    test.rig.send({1, 9}, 64);
    test.set("121,25");
    const auto updated = test.refresh();
    const auto pitch = test.a.pitch;
    test.rig.send({1, 9}, 0);
    expect(updated.engine.decks[0].state == State::playing && test.a.sound.loop &&
               test.a.sound.loopStart == begin && test.a.sound.loopEnd == end &&
               std::abs(test.a.effectiveTempo() - 121.25) < 1.e-9 && test.a.pitch == pitch &&
               test.rig.live.waitingAt("a.pitch").has_value(),
           "BPM entry preserves the playing loop and rearms physical pickup");
    test.rig.session.pause(Deck::a);
    test.rig.live.dispatch("a.loop", 1);
    test.refresh();
}

void checkEffectiveTempoEditor(const juce::File &directory)
{
    EffectiveTempoEditor test(directory);
    checkTempoEditorGestures(test);
    test.rig.live.dispatch("a.sync", 1);
    expect(test.a.sync, "Sync active before entering effective BPM");
    test.set("120.01");
    expect(!test.editor.isVisible() && std::abs(test.a.effectiveTempo() - 120.01) < 1.e-9 &&
               test.a.tempo == 120.0 && test.a.pulse() == 0.0 && !test.a.sync,
           "Intro applies decimal point and leaves the original grid and tempo intact");
    test.set("120,0.1");
    expect(test.editor.isVisible() && std::abs(test.a.effectiveTempo() - 120.01) < 1.e-9 &&
               test.rig.live.notice.isNotEmpty(),
           "mixed punctuation leaves the draft open with feedback");
    checkTempoEditorLiveLoop(test);
    const std::array limits{"110,40", "129,60", "100,80", "139,20", "60,00", "180,00"};
    for (std::size_t i = 0; i < limits.size(); ++i)
    {
        test.a.range = static_cast<int>(i / 2);
        test.set(limits[i]);
        expect(!test.editor.isVisible() && test.a.pitch == (i % 2 == 0 ? 0.0 : 1.0),
               "BPM entry reaches either endpoint of each selected fader range");
    }
    test.set("180,01");
    expect(test.editor.isVisible() && test.a.pitch == 1.0,
           "unreachable direct target leaves the current pitch unchanged");
    test.editor.setText("120,02", false);
    const auto ticket = test.rig.session.load(Deck::a, directory.getChildFile("02.wav"));
    expect(ticket != 0, "replace track while effective BPM editor is open");
    test.refresh();
    expect(!test.editor.isVisible(), "changing track generation cancels the BPM draft");
}

constexpr std::array kTempoRegressionGrid{96., 87.99};

auto measureLiveTempo(Rig &rig, double expectedA, double expectedB) -> audio::Snapshot
{
    constexpr double kDeviceRate = 48000.;
    app::ViewState view;
    for (int block = 0; block < 12; ++block)
        view = rig.tick();
    const auto start = view.engine;
    for (int block = 0; block < 48; ++block)
        view = rig.tick();
    const auto elapsed =
        static_cast<double>(view.engine.clockFrames - start.clockFrames) / kDeviceRate;
    const std::array expected{expectedA, expectedB};
    for (std::size_t i = 0; i < expected.size(); ++i)
    {
        const auto &end = view.engine.decks[i];
        expect(end.state == State::playing, "both tempo regression decks remain in playback");
        const auto advance = end.positionSeconds - start.decks[i].positionSeconds;
        expect(std::abs(advance * kTempoRegressionGrid[i] / elapsed - expected[i]) < .001,
               "source playhead advance matches the expected musical tempo");
    }
    return view.engine;
}

void checkExactTempoMatching(const juce::File &directory, bool sync)
{
    Rig rig;
    loadTracks(rig, directory);
    rig.live.gridTempo(Deck::a, kTempoRegressionGrid[0]);
    rig.live.gridTempo(Deck::b, kTempoRegressionGrid[1]);
    auto &b = rig.live.decks[1];
    b.range = 1; // The ±8% range cannot reach +9.20%.
    rig.live.nudgePitch(Deck::b, 920);
    auto transient = b;
    transient.bend = .02F;
    transient.jogBend = .01F;
    expect(std::abs(transient.nominalSpeed() - 1.092) < 1.e-9 &&
               std::abs(transient.speed() - 1.122F) < 1.e-6F,
           "temporary bends do not rescale the nominal waveform window");
    rig.session.seek(Deck::a, .10);
    rig.session.seek(Deck::b, .15);
    rig.session.play(Deck::a);
    rig.session.play(Deck::b);
    const auto initial = measureLiveTempo(rig, 96., 96.08508);
    expect(std::abs(b.effectiveTempo() - 96.08508) < 1.e-9,
           "+9.20 percent leaves 87.99 BPM at 96.08508 rather than 96");
    if (sync)
        rig.live.dispatch("b.sync", 1);
    else
        expect(rig.live.setTargetBpm(Deck::b, b.generation, 9600), "apply exact manual 96 BPM");
    const auto matched = measureLiveTempo(rig, 96., 96.);
    expect(std::abs(b.nominalSpeed() * kTempoRegressionGrid[1] - 96.) < 1.e-9,
           "waveform speed follows exact BPM or Sync");
    expect(std::abs(b.effectiveTempo() - 96.) < 1.e-9 && b.sync == sync && !b.phaseSynced,
           "both actions reach 96 BPM and an unanchored grid cannot align phase");
    const auto offset = [](const audio::Snapshot &snapshot)
    {
        return (snapshot.decks[1].positionSeconds * kTempoRegressionGrid[1] -
                snapshot.decks[0].positionSeconds * kTempoRegressionGrid[0]) /
               60.;
    };
    expect(std::abs(offset(matched) - offset(initial)) < .001,
           "an unanchored grid preserves the initial phase offset across a tempo match");
}
} // namespace

void checkLive()
{
    const SilentTracks tracks;
    tracks.write();
    Rig rig;
    loadTracks(rig, tracks.directory);
    checkEqSelector(rig);
    checkEffectHolds();
    captureWetDry(rig.session);
    checkDeckIndicators(rig);
    checkPhaseSync(tracks.directory);
    checkRelativePhase(tracks.directory, Deck::a);
    checkRelativePhase(tracks.directory, Deck::b);
    checkEffectiveTempoEditor(tracks.directory);
    checkExactTempoMatching(tracks.directory, false);
    checkExactTempoMatching(tracks.directory, true);
    checkFineTempo(tracks.directory);
    captureFineTempo(rig.session);
    protectPlayback(rig);
    mixerAndEffects(rig);
    releaseGestures(rig);
    checkPads(rig);
    checkSamplerFocus(rig);
    checkManualLoop(rig);
    checkCueRelease(rig);
    checkPickup(rig);
    checkFilterPickupEndpoints();
    rapidTransport(rig);
    Rig tempo;
    checkTap(tempo, tracks.directory);
    tempo.live.decks[0].tempo = 100;
    checkSyncBounds(tempo);
    checkSyncSelection(tempo);
    checkSyncGeneration(tempo, tracks.directory);
    Rig repeatedSync;
    loadTracks(repeatedSync, tracks.directory);
    checkRepeatedSyncMidi(repeatedSync);
}
