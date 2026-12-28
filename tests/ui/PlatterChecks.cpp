#include "BrowserMenuFixture.h"
#include "SilentCabin.h"
#include "app/LiveControls.h"
#include "features/midi/MidiBindings.h"
#include "features/midi/MixtrackInput.h"
#include "ui/DeckView.h"

#include <algorithm>
#include <cmath>

namespace dj::midi::test
{
void connect(MixtrackInput &);
void inject(MixtrackInput &, const juce::MidiMessage &);
} // namespace dj::midi::test

namespace
{
using namespace dj;
using namespace dj::fixture;
using audio::Deck;
using audio::State;

struct Desk
{
    explicit Desk(std::unique_ptr<audio::test::TestBackend> backend =
                      std::make_unique<audio::test::TestBackend>())
        : hw(backend->hw), session(std::move(backend))
    {
    }
    audio::test::Hardware &hw;
    app::Session session;
    double now{};
    app::LiveControls live{session, [this] { return now; }};
    midi::MidiBindings map;

    void load(Deck id, double bpm, const library::Analysis *cache = nullptr)
    {
        auto track = std::make_unique<audio::Track>();
        track->sampleRateHz = 48000;
        track->left.resize(48000 * 8);
        track->right.resize(track->left.size());
        auto wave =
            wave::analyze(track->left, track->right, 48000, [] { return false; }, bpm, cache);
        check(session.loadMix(id, {std::move(track), wave}, "Silence") != 0, "load silent deck");
        tick();
        check(live.decks[static_cast<std::size_t>(id)].trackReady, "confirmed deck");
    }
    auto tick() -> audio::DeckSnapshot
    {
        renderSilentBlock(hw);
        const auto view = session.poll();
        live.update(view);
        return view.engine.decks[0];
    }
    void note(int channel, int n, bool down)
    {
        midi::Packet packet{{channel, n, true}, down ? 127 : 0, !down};
        auto *action = map.find(packet.address);
        check(action != nullptr, "physical note mapped");
        if (const auto value = action->apply(packet))
            live.dispatchMidi(*action, *value);
    }
    void click(int ch, int n)
    {
        note(ch, n, true);
        note(ch, n, false);
    }
    void turn(int value)
    {
        midi::Packet packet{{1, 6, false}, value};
        auto *action = map.find(packet.address);
        check(action != nullptr, "jog CC mapped");
        live.dispatchMidi(*action, action->apply(packet).value());
    }
};

void progressiveBend(Desk &s)
{
    s.session.play(Deck::a);
    s.tick();
    const auto &deck = s.live.decks[0];
    s.live.dispatch("a.pitch", .75F);
    const auto base = deck.speed();
    s.turn(1);
    const auto first = deck.jogBend;
    check(first > 0 && first <= .0015F, "fine adjustment on one step");
    for (int i = 0; i < 100; ++i)
        s.turn(1);
    check(deck.jogBend == first, "MIDI batch cannot cause an immediate speed jump");
    for (int i = 0; i < 25; ++i)
    {
        const auto prior = deck.jogBend;
        s.now += 10;
        s.turn(8);
        check(deck.jogBend > prior && deck.jogBend <= .03F && deck.jogBend - prior < .007F,
              "progressive bounded acceleration");
    }
    check(s.live.decks[1].jogBend == 0 && deck.jogBend > .02F, "independent decks");
    const auto peak = deck.jogBend;
    s.now += 100;
    s.tick();
    check(deck.jogBend > 0 && deck.jogBend < peak, "no hard reset after 90ms");
    s.now += 650;
    s.tick();
    check(deck.jogBend == 0 && deck.speed() == base, "return to selected pitch");
    s.turn(127);
    check(deck.jogBend == -first, "symmetric backward adjustment");
    s.live.dispatch("a.bendPlus", 1);
    s.now += 700;
    s.tick();
    check(deck.bend == .10F && deck.jogBend == 0, "separate pitch bend button");
    s.live.dispatch("a.bendPlus", 0);
    s.turn(1);
    s.session.pause(Deck::a);
    s.tick();
    check(deck.jogBend == 0 && deck.jogDrive == 0, "pause clears both stages");
    s.live.dispatch("a.pitch", .5F);
}

void verifyBendClock(int rate, int frames)
{
    auto backend = std::make_unique<audio::test::TestBackend>();
    backend->hw.usbBuffers.add(512);
    backend->hw.defaultRate = rate;
    backend->hw.defaultFrames = frames;
    Desk s(std::move(backend));
    s.load(Deck::a, 120);
    s.session.play(Deck::a);
    s.tick();
    std::array<float, 512> left{}, right{};
    std::array<float *, 2> outputs{left.data(), right.data()};
    auto render = [&]
    {
        s.hw.callback->audioDeviceIOCallbackWithContext(nullptr, 0, outputs.data(), 2, frames, {});
        for (const auto *channel : outputs)
            check(std::all_of(channel, channel + frames, [](float v) { return v == 0; }),
                  "jog keeps silence bit-exact");
        return s.session.poll().engine.decks[0].positionSeconds;
    };
    double worst{};
    for (int direction : {1, -1})
    {
        s.turn(direction == 1 ? 1 : 127);
        for (int i = 0; i < 3; ++i)
            render();
        const double start = render();
        const double ratio = (render() - start) * rate / frames;
        const auto error = std::abs(ratio - (1. + direction * .001));
        check(error < .000001, "settled output cursor follows the first step within one ppm");
        worst = std::max(worst, error);
        s.now += 700;
        s.live.updatePlatters();
        for (int i = 0; i < 3; ++i)
            render();
        const double settled = render();
        check(std::abs((render() - settled) * rate / frames - 1.) < .000001,
              "settled output cursor returns to unity");
    }
    s.live.dispatch("a.bendPlus", 1);
    for (const auto &[elapsed, expected] :
         {std::pair{250., 1.0525}, {250., 1.10}, {3000., 1.10}, {0., 1.}})
    {
        if (elapsed == 0.)
            s.live.dispatch("a.bendPlus", 0);
        s.now += elapsed;
        s.live.updatePlatters();
        for (int i = 0; i < 3; ++i)
            render();
        const double from = render();
        const double ratio = (render() - from) * rate / frames;
        check(std::abs(ratio - expected) < .000001, "tempo push follows the actual audio cursor");
    }
    std::cout << "PASS: jog " << rate << "/" << frames << " max speed error ppm=" << worst * 1.e6
              << " stereo silence exact" << std::endl;
}

void scratch(Desk &s)
{
    s.session.seek(Deck::a, 2);
    s.session.play(Deck::a);
    s.session.play(Deck::b);
    const auto pos = s.tick().positionSeconds;
    s.click(1, 7);
    s.note(1, 6, true);
    const auto held = s.tick();
    check(held.state == State::paused && held.positionSeconds == pos,
          "touch freezes without a turn");
    s.live.dispatch("a.touch", 1);
    s.live.dispatch("a.touch", 0);
    check(s.tick().state == State::paused && s.live.decks[0].vinylHeld,
          "screen release cannot end a MIDI hold");
    for (int i = 0; i < 100; ++i)
        s.turn(1);
    const auto moved = s.tick();
    check(std::abs(moved.positionSeconds - pos - 1.2) < 1. / 48000 && !moved.playRequested,
          "jog burst exceeds command capacity without losing ticks");
    s.turn(127);
    check(std::abs(s.tick().positionSeconds - pos - 1.188) < 1. / 48000, "reverse tick");
    check(s.session.snapshot().decks[1].state == State::playing, "B unaffected");
    s.note(1, 6, false);
    check(s.tick().state == State::playing, "release resumes previously playing track");
    s.note(1, 6, true);
    s.turn(1);
    s.note(1, 6, false);
    check(s.tick().state == State::playing, "touch, turn and release before one block");
    s.session.pause(Deck::a);
    s.tick();
    s.note(1, 6, true);
    s.turn(1);
    s.note(1, 6, false);
    check(s.tick().state == State::paused, "release respects initial pause");
    s.session.pause(Deck::b);
    s.tick();
}

void cancellations(Desk &s)
{
    for (const auto *reason : {"seek", "pause", "reset", "focus", "mode", "brake", "end"})
    {
        s.session.seek(Deck::a, 1);
        s.session.play(Deck::a);
        check(s.tick().state == State::playing, "play before cancelled scratch");
        s.note(1, 6, true);
        s.tick();
        const juce::String action(reason);
        if (action == "seek")
            s.session.seek(Deck::a, 4);
        if (action == "pause")
            s.session.pause(Deck::a);
        if (action == "reset")
            s.live.release();
        if (action == "focus")
            s.live.dispatch("a.touchCancel", 1);
        if (action == "mode")
            s.click(1, 7);
        if (action == "brake")
            s.click(1, 4);
        if (action == "end")
            for (int i = 0; i < 12; ++i)
                s.turn(63);
        s.note(1, 6, false);
        const auto state = s.tick();
        check(!state.playRequested && state.state != State::playing, "release must not restart");
        if (action == "seek")
            check(state.positionSeconds == 4, "newer transport edit wins");
        if (action == "mode")
            s.click(1, 7);
    }
    s.session.seek(Deck::a, 2);
    s.session.play(Deck::a);
    s.tick();
    s.note(1, 6, true);
    s.tick();
    check(!s.session.canLoadFromBrowser(Deck::a) && !s.session.eject(Deck::a),
          "vinyl protects deck from replacement");
    s.live.release();
    check(s.session.eject(Deck::a), "eject after cancellation");
    s.tick();
    s.load(Deck::a, 0);
    s.note(1, 6, false);
    check(!s.tick().playRequested && s.live.decks[0].scratch, "retain mode only across loads");
    s.click(1, 7);
    s.session.play(Deck::a);
    s.tick();
    s.note(1, 6, true);
    s.turn(1);
    check(s.tick().state == State::playing && s.live.decks[0].jogBend > 0,
          "scratch off keeps bend");
    s.note(1, 6, false);
    s.session.pause(Deck::a);
    s.tick();
}

void manual(Desk &s)
{
    auto &d = s.live.decks[0];
    check(d.tempo == 0, "no tempo for manual loop");
    s.session.seek(Deck::a, 1);
    s.tick();
    s.note(1, 32, true);
    s.click(5, 52);
    s.session.seek(Deck::a, 1.5);
    s.tick();
    s.click(5, 53);
    s.note(1, 32, false);
    s.tick();
    const auto &loop = d.sound;
    check(loop.loop && loop.loopStart == 1 && loop.loopEnd == 1.5, "manual IN OUT");
    s.click(5, 13);
    s.click(5, 20);
    check(loop.loop && loop.loopEnd == 1.5,
          "invalid automatic pad preserves manual loop without BPM");
    s.session.seek(Deck::a, 1.4);
    s.tick();
    s.click(5, 52);
    check(s.tick().positionSeconds == 1 && loop.loopEnd == 1.25,
          "halve and reposition outside without BPM");
    s.session.play(Deck::a);
    for (int i = 0; i < 110; ++i)
        s.tick();
    const auto t = s.session.snapshot().decks[0];
    check(t.state == State::playing && t.positionSeconds >= 1 && t.positionSeconds < 1.25,
          "engine wraps at new end");
    s.click(5, 53);
    check(loop.loopStart == 1 && loop.loopEnd == 1.5, "real interval doubles");
    for (int i = 0; i < 100; ++i)
        s.tick();
    check(s.tick().positionSeconds > 1.25, "extended part actually plays");
    s.session.pause(Deck::a);
    s.click(5, 64);
    s.tick();
    check(!loop.loop, "loop exit");
}

void shortAutomatic(Desk &s, Deck deck, double tempo)
{
    const auto &d = s.live.decks[static_cast<std::size_t>(deck)];
    const auto channel = deck == Deck::a ? 5 : 6;
    s.session.seek(deck, 1);
    s.tick();
    s.click(channel, 64);
    check(d.sound.loop && std::abs(d.sound.loopEnd - (1 + 240. / tempo)) < 1.e-9,
          "four beats open an automatic loop");
    for (int i = 0; i < 6; ++i)
        s.click(channel, 52);
    check(d.loopBeats == .0625 && std::abs(d.sound.loopEnd - (1 + 3.75 / tempo)) < 1.e-9,
          "automatic 1/16 beat remains active");
    for (int i = 0; i < 3; ++i)
        s.click(channel, 52);
    check(d.loopBeats == .03125 && std::abs(d.sound.loopEnd - (1 + 1.875 / tempo)) < 1.e-9,
          "automatic 1/32 beat and lower bound");
    for (double beats : {.0625, .125, .25})
    {
        s.click(channel, 53);
        check(d.loopBeats == beats && std::abs(d.sound.loopEnd - (1 + beats * 60. / tempo)) < 1.e-9,
              "automatic double returns through 1/16, 1/8 and 1/4");
    }
}

void automatic(Desk &s)
{
    const auto &d = s.live.decks[1];
    shortAutomatic(s, Deck::b, 120);
    for (int i = 0; i < 9; ++i)
        s.click(6, 53);
    check(d.sound.loopEnd == 8 && d.loopBeats == 14, "loop truncated at file boundary");
    s.click(6, 52);
    check(d.loopBeats == 7 && d.sound.loopEnd == 4.5, "half of actual truncated interval");
}

void variableLoop()
{
    Desk desk;
    library::Analysis cache{48000 * 8, 48000, 12000, 0, 0};
    cache.beatFrames = {0, 24000, 48000, 76800, 110400, 148800, 192000, 230400, 268800};
    desk.load(Deck::a, 120., &cache);
    const auto &d = desk.live.decks[0];
    desk.session.seek(Deck::a, 1.3);
    desk.tick();
    desk.click(5, 13);
    desk.click(5, 22);
    const auto matches = [&](double beats, double end)
    {
        return d.sound.loop && std::abs(d.sound.loopStart - 1.3) < 1.e-8 &&
               std::abs(d.sound.loopEnd - end) < 1.e-8 && d.loopBeats == beats;
    };
    check(matches(4., 4.4), "Auto Loop follows the fractional phase on a decelerating map");
    desk.click(5, 52);
    check(matches(2., 2.7), "half uses measured time and keeps IN");
    desk.click(5, 53);
    check(matches(4., 4.4), "double restores the measured end");
    desk.click(5, 26);
    check(matches(.5, 1.6), "fractional pad lands on a measured pulse");
    desk.click(5, 23);
    check(matches(8., 5.3), "fallback beyond the map keeps the nominal pad length");
    desk.click(5, 23);
    check(!d.sound.loop, "pressing the clipped pad exits");
    desk.live.gridTempo(Deck::a, 120.);
    desk.click(5, 22);
    check(matches(4., 3.3), "a manual grid at the same tempo overrides measured timing");
    desk.click(5, 22);
    desk.live.gridTempo(Deck::a, {});
    desk.click(5, 22);
    check(matches(4., 4.4), "reset restores measured timing");
}

constexpr double kPhaseRate = 48000.;
constexpr double kPhaseBlock = 128. / kPhaseRate;
constexpr double kPhaseTolerance = 3. / kPhaseRate;

struct PhaseDesk : Desk
{
    void loadMeasured(Deck id, int bpm100, std::initializer_list<double> seconds,
                      std::size_t downbeat = 0)
    {
        library::Analysis cache{48000 * 8, 48000, bpm100, {}, {}};
        for (const auto time : seconds)
            cache.beatFrames.push_back(std::llround(time * kPhaseRate));
        cache.pulseFrame = cache.beatFrames.front();
        cache.firstBeatFrame = cache.beatFrames.at(downbeat);
        load(id, bpm100 / 100., &cache);
    }

    void loadSlowMap()
    {
        loadMeasured(Deck::a, 12000, {0., .52, 1.02, 1.52, 2.02, 2.67, 3.16, 3.66, 4.14});
    }

    void position(double a, double b, bool playing = true)
    {
        session.seek(Deck::a, a);
        session.seek(Deck::b, b);
        if (playing)
        {
            session.play(Deck::a);
            session.play(Deck::b);
        }
        tick();
    }
};

void measuredPhase(bool measuredReference)
{
    PhaseDesk desk;
    desk.loadSlowMap();
    if (measuredReference)
        desk.loadMeasured(Deck::b, 12000, {.09, .61, 1.11, 1.61, 2.11, 2.76, 3.25, 3.75, 4.23});
    else
    {
        desk.load(Deck::b, 120.);
        desk.live.gridTempo(Deck::b, 120., 0.);
    }
    desk.position(1.62, 1.74);
    const auto masterBefore = desk.session.snapshot().decks[1].positionSeconds;
    desk.click(1, 2);
    const auto follower = desk.tick();
    const auto master = desk.session.snapshot().decks[1];
    const auto offset = measuredReference ? -.09 : .02;
    check(desk.live.decks[0].phaseSynced &&
              std::abs(follower.positionSeconds - master.positionSeconds - offset) <
                  kPhaseTolerance,
          "Sync aligns the measured fraction from either a fixed or a measured reference");
    check(std::abs(master.positionSeconds - masterBefore - kPhaseBlock) < kPhaseTolerance,
          "measured Sync never seeks the reference deck");

    if (!measuredReference)
    {
        for (int i = 0; i < 180; ++i)
            desk.tick();
        check(desk.live.decks[0].sync && !desk.live.decks[0].phaseSynced,
              "phase confirmation clears after natural drift without a second seek");
        check(std::abs(desk.session.snapshot().decks[0].positionSeconds - follower.positionSeconds -
                       180. * kPhaseBlock) < kPhaseTolerance,
              "point Sync does not continuously reposition the follower");
    }
}

void measuredPhaseFallback(double a, bool playing)
{
    PhaseDesk desk;
    desk.loadSlowMap();
    desk.load(Deck::b, 120.);
    desk.live.gridTempo(Deck::b, 120., 0.);
    desk.position(a, 1.74, playing);
    const auto before = desk.session.snapshot();
    desk.click(1, 2);
    const auto follower = desk.tick();
    const auto &controls = desk.live.decks[0];
    check(controls.sync && !controls.phaseSynced,
          "Sync remains BPM-only with incompatible next pulses, missing coverage, or pause");
    const auto expected = before.decks[0].positionSeconds + (playing ? kPhaseBlock : 0.);
    check(std::abs(follower.positionSeconds - expected) < kPhaseTolerance,
          "BPM-only Sync does not seek the follower");
}

void measuredRelativePhase(Deck follower)
{
    PhaseDesk desk;
    constexpr double anchor = .38;
    constexpr double fastPeriod = 18228. / kPhaseRate;
    desk.load(Deck::a, 80.);
    desk.live.gridTempo(Deck::a, 80., .10);
    desk.loadMeasured(Deck::b, 15800,
                      {.02, anchor, anchor + fastPeriod, anchor + 2. * fastPeriod,
                       anchor + 3. * fastPeriod, anchor + 4. * fastPeriod, 2.29},
                      1);
    desk.position(.24, .42);
    const auto i = static_cast<std::size_t>(follower);
    const auto master = 1U - i;
    const auto before = desk.session.snapshot();
    desk.click(static_cast<int>(i) + 1, 2);
    constexpr int blocks = 16;
    for (int n = 0; n < blocks; ++n)
        desk.tick();
    const auto result = desk.session.snapshot();
    const auto &controls = desk.live.decks[i];
    const auto slowPhase = (result.decks[0].positionSeconds - .10) / .75;
    const auto fastPhase = (result.decks[1].positionSeconds - anchor) / (2. * fastPeriod);
    check(controls.sync && controls.phaseSynced && controls.syncRatio == (i == 0 ? .5 : 2.) &&
              std::abs(std::remainder(slowPhase - fastPhase, 1.)) < 2. * kPhaseTolerance,
          "relative Sync uses the second measured pulse as the parity origin in either direction");
    check(std::abs(result.decks[master].positionSeconds - before.decks[master].positionSeconds -
                   blocks * kPhaseBlock) < kPhaseTolerance,
          "relative measured Sync leaves the reference deck untouched");
}

void measuredPhaseTap(Deck tapped)
{
    PhaseDesk desk;
    desk.loadSlowMap();
    desk.loadMeasured(Deck::b, 12000, {.09, .61, 1.11, 1.61, 2.11, 2.76, 3.25, 3.75, 4.23});
    desk.position(1.62, 1.74);
    const auto before = desk.session.snapshot().decks[0].positionSeconds;
    desk.click(1, 2);
    check(desk.live.decks[0].phaseTicket != 0, "measured phase is queued before Tap");
    const auto tap = tapped == Deck::a ? "a.tap" : "b.tap";
    const auto shift = tapped == Deck::a ? "a.shift" : "b.shift";
    for (int i = 0; i < 4; ++i)
    {
        desk.live.dispatch(tap, 1.F);
        desk.now += 500.;
    }
    const auto &controls = desk.live.decks[0];
    const auto after = desk.tick();
    check(desk.live.decks[static_cast<std::size_t>(tapped)].tempo == 120. && controls.sync &&
              !controls.phaseSynced && controls.phaseTicket == 0 &&
              std::abs(after.positionSeconds - before - kPhaseBlock) < kPhaseTolerance,
          "Tap at the same BPM cancels a measured seek on either deck before rendering");
    desk.live.dispatch(shift, 1.F);
    desk.live.dispatch(tap, 1.F);
    desk.live.dispatch(shift, 0.F);
    const auto reset = desk.tick();
    check(controls.sync && !controls.phaseSynced && controls.phaseTicket == 0 &&
              std::abs(reset.positionSeconds - before - 2. * kPhaseBlock) < kPhaseTolerance,
          "Shift Tap restores the measured map without replaying a cancelled phase request");
}

void shortLoopMatrix()
{
    for (const double tempo : {120., 200., 300.})
    {
        Desk desk;
        for (const auto deck : {Deck::a, Deck::b})
        {
            desk.load(deck, tempo);
            // The analyzer is limited to 200 BPM. A manual grid supports up to 300.
            if (tempo > 200.)
                desk.live.gridTempo(deck, tempo);
            shortAutomatic(desk, deck, tempo);
        }
    }
}
void padAndRoute(Desk &s)
{
    s.click(6, 64);
    s.session.seek(Deck::b, 7.5);
    s.tick();
    s.click(6, 64);
    s.session.seek(Deck::b, 7.995);
    s.tick();
    s.click(6, 13);
    s.click(6, 21);
    const auto &active = s.live.decks[1].sound;
    check(active.loop && active.loopStart == 7.5 && active.loopEnd == 8.,
          "rejected pad near EOF keeps active loop");
    s.click(6, 64);
    s.session.seek(Deck::b, 1.);
    s.tick();
    s.live.gridTempo(Deck::b, 100.);
    s.click(6, 13);
    s.click(6, 20);
    const auto &d = s.live.decks[1];
    check(d.activePad(0) && d.loopBeats == 1., "roundoff does not change active loop pad");
    s.click(6, 20);
    check(!d.sound.loop, "same 100 BPM pad exits at non-binary end");
    s.click(6, 20);
    s.live.gridTempo(Deck::b, 150.);
    check(d.loopBeats == 1.5 && !d.activePad(0), "show current beats after grid change");
    s.session.play(Deck::b);
    s.tick();
    s.click(2, 7);
    s.note(2, 6, true);
    s.tick();
    s.hw.callback->audioDeviceStopped();
    (void)s.session.poll();
    s.note(2, 6, false);
    check(!s.session.snapshot().decks[1].playRequested,
          "disconnection before release cannot restart");
}

auto elapsedFrames(Desk &desk, int blocks) -> audio::DeckSnapshot
{
    for (int i = 1; i < blocks; ++i)
        desk.tick();
    return desk.tick();
}

void checkSpinSettles(Desk &desk, int alreadyRendered, int previousLimitMs, int durationMs,
                      double pitch)
{
    constexpr auto kBlockMs = 128. * 1000. / 48000.;
    const auto oldDeadline = static_cast<int>(std::ceil(previousLimitMs / kBlockMs)) + 1;
    const auto finalBlock = static_cast<int>(std::ceil(durationMs / kBlockMs));
    const auto old = elapsedFrames(desk, oldDeadline - alreadyRendered);
    check(old.state == State::playing && old.spinning,
          "platter still spins beyond the previous fixed deadline");
    const auto before = elapsedFrames(desk, finalBlock - oldDeadline - 1);
    check(before.state == State::playing && before.spinning,
          "platter still spins in the last full block before its duration");
    const auto settled = desk.tick();
    check(settled.state == State::playing && !settled.spinning &&
              std::abs(desk.tick().positionSeconds - settled.positionSeconds -
                       kBlockMs * pitch / 1000.) < 1.e-6,
          "platter settles in the block containing its duration and returns to selected pitch");
}

auto releaseFlick(Desk &desk, int direction, double idleMs = 0., bool shift = false) -> double
{
    desk.note(1, 6, true);
    desk.tick();
    if (shift)
        desk.live.dispatch("a.shift", 1);
    for (int i = 0; i < 8; ++i)
    {
        desk.now += 2.5;
        desk.turn(direction == 1 ? 1 : 127);
    }
    if (shift)
        desk.live.dispatch("a.shift", 0);
    const auto position = desk.tick().positionSeconds;
    desk.now += idleMs;
    desk.note(1, 6, false);
    return position;
}

void vinylMomentum()
{
    Desk desk;
    desk.load(Deck::a, 120.);
    desk.load(Deck::b, 120.);
    desk.click(1, 7);
    desk.session.play(Deck::b);
    for (int direction : {1, -1})
    {
        desk.session.seek(Deck::a, 4.);
        desk.session.play(Deck::a);
        desk.tick();
        const auto released = releaseFlick(desk, direction);
        const auto other = desk.session.snapshot().decks[1].positionSeconds;
        const auto early = elapsedFrames(desk, 15);
        const auto travelled = early.positionSeconds - released;
        check(early.state == State::playing, "a valid vinyl release continues playing");
        check(direction > 0 ? travelled > .04 : travelled < 0,
              "vinyl release advances in the direction of the flick");
        check(std::abs(desk.session.snapshot().decks[1].positionSeconds - other - .04) < 1.e-6,
              "vinyl momentum belongs only to the touched deck");
        checkSpinSettles(desk, 15, 660, 910, 1.0);
    }
    const auto idle = releaseFlick(desk, -1, 180.);
    check(std::abs(elapsedFrames(desk, 15).positionSeconds - idle - .04) < 1.e-6,
          "stale movement does not launch the vinyl");
    const auto shifted = releaseFlick(desk, -1, 0, true);
    check(std::abs(elapsedFrames(desk, 15).positionSeconds - shifted - .04) < 1.e-6,
          "shift search does not launch even if Shift is released first");
    desk.session.seek(Deck::a, 7.99);
    desk.tick();
    releaseFlick(desk, 1);
    const auto end = desk.tick();
    check(end.positionSeconds == 8. && !end.playRequested,
          "release at end of source does not replay from the beginning");
}

auto keepSpinning(Desk &desk, int direction, int packets) -> audio::DeckSnapshot
{
    for (int i = 0; i < packets; ++i)
    {
        desk.now += 10;
        desk.turn(direction > 0 ? 3 : 125);
        elapsedFrames(desk, i % 4 == 3 ? 3 : 4);
    }
    return desk.session.snapshot().decks[0];
}

void delayedWheelLaunch()
{
    for (int direction : {-1, 1})
        for (int counts : {0, 1, 2, 3, 4})
        {
            Desk desk;
            desk.load(Deck::a, 120.);
            desk.click(1, 7);
            desk.session.seek(Deck::a, 4.);
            desk.session.play(Deck::a);
            desk.tick();
            desk.note(1, 6, true);
            desk.tick();
            for (int i = 0; i < counts; ++i)
            {
                desk.now += 2.5;
                desk.turn(direction > 0 ? 1 : 127);
            }
            const auto released = desk.tick().positionSeconds;
            desk.note(1, 6, false);
            const auto end = keepSpinning(desk, direction, 70);
            check(end.spinning && (end.positionSeconds - released) * direction > 1.,
                  "wheel packets straddling note-off sustain the throw in both directions");
        }
}

void sustainedVinyl()
{
    Desk desk;
    desk.load(Deck::a, 120.);
    desk.click(1, 7);
    desk.live.dispatch("a.pitch", .75F);
    const auto &deck = desk.live.decks[0];
    const auto base = static_cast<double>(deck.speed());
    for (int direction : {1, -1})
    {
        desk.session.seek(Deck::a, direction > 0 ? 2. : 5.8);
        desk.session.play(Deck::a);
        desk.tick();
        const auto released = releaseFlick(desk, direction);
        const auto releaseTime = desk.now;
        const auto early = keepSpinning(desk, direction, 8).positionSeconds;
        check(direction > 0 ? early - released > .08 * base : early < released,
              "post-release ticks continue the original flick");
        const auto late = keepSpinning(desk, direction, 59).positionSeconds;
        check(desk.now - releaseTime > 650, "run past the spin-down deadline");
        const auto later = keepSpinning(desk, direction, 4);
        const auto distance = later.positionSeconds - late;
        check(later.state == State::playing &&
                  (direction > 0 ? distance > .041 * base : distance < 0),
              "same-sign ticks sustain signed vinyl speed past 650 ms");
        check(deck.jogBend == 0 && deck.jogDrive == 0, "vinyl continuation never applies jog bend");
        checkSpinSettles(desk, 3, 660, 730, base);
    }
}

struct WheelPackets
{
    int counts{}, intervalMs{};
    bool split{};
};

void turnPackets(Desk &desk, WheelPackets packets)
{
    const auto emit = [&](int counts) { desk.turn(counts < 0 ? 128 + counts : counts); };
    const auto first = packets.counts / 2;
    if (packets.split)
        emit(first);
    emit(packets.split ? packets.counts - first : packets.counts);
}

void traceWheel(Desk &desk, WheelPackets packets, int durationMs, double expectedSpeed,
                const char *description)
{
    constexpr auto kBlockSeconds = 128. / 48000.;
    constexpr auto kSettleMs = 100;
    auto position = desk.session.snapshot().decks[0].positionSeconds;
    int rendered = 0;
    const auto intervalMs = packets.intervalMs;
    for (int timeMs = intervalMs; timeMs < durationMs + intervalMs; timeMs += intervalMs)
    {
        const auto time = std::min(timeMs, durationMs);
        desk.now += time - (timeMs - intervalMs);
        if (time == timeMs)
            turnPackets(desk, packets);
        const auto throughBlock = static_cast<int>(std::lround(time / (1000. * kBlockSeconds)));
        const auto blocks = throughBlock - rendered;
        const auto state = elapsedFrames(desk, blocks);
        if (time - blocks * kBlockSeconds * 1000. >= kSettleMs)
        {
            const auto actualSpeed = (state.positionSeconds - position) / (blocks * kBlockSeconds);
            check(state.state == State::playing && state.spinning &&
                      std::abs(actualSpeed - expectedSpeed) <= .04,
                  description);
        }
        position = state.positionSeconds;
        rendered = throughBlock;
    }
}

void prepareWheelTrace(Desk &desk, int direction)
{
    desk.load(Deck::a, 120.);
    desk.click(1, 7);
    desk.session.seek(Deck::a, 4.);
    desk.session.play(Deck::a);
    desk.tick();
    releaseFlick(desk, direction);
    check(desk.tick().spinning, "sustained Scratch trace starts from a launched platter");
}

void measuredVinylSpeed()
{
    for (const auto direction : {-1, 1})
    {
        for (const auto counts : {1, 2, 3})
        {
            Desk desk;
            prepareWheelTrace(desk, direction);
            traceWheel(desk, {direction * counts, 10 * counts}, 500, direction * 1.2,
                       "equivalent MIDI packet rates sustain the same signed Scratch speed");
        }

        Desk desk;
        prepareWheelTrace(desk, direction);
        traceWheel(desk, {direction * 3, 10}, 210, direction * 3.6,
                   "fast wheel motion follows the measured rate");
        traceWheel(desk, {direction, 30}, 300, direction * .4,
                   "slowing the wheel reaches the new Scratch rate within 100 ms");
        traceWheel(desk, {-direction, 30}, 300, -direction * .4,
                   "reversing wheel packets reverses Scratch during the same launch");
    }
}

auto highVinylTrace(int direction, bool split) -> double
{
    Desk desk;
    prepareWheelTrace(desk, direction);
    traceWheel(desk, {direction * 4, 10, split}, 180, direction * 4.8,
               "post-release wheel sustains signed 4.8x speed");
    traceWheel(desk, {direction * 6, 10, split}, 210, direction * 7.2,
               "post-release wheel distinguishes 7.2x from 4.8x in both directions");
    traceWheel(desk, {direction, 30}, 300, direction * .4,
               "the platter follows braking after a run above 7x");
    traceWheel(desk, {-direction, 30}, 300, -direction * .4,
               "braking and then reversing changes the actual direction");
    return desk.session.snapshot().decks[0].positionSeconds;
}

void highVinylSpeed()
{
    for (const auto direction : {-1, 1})
    {
        const auto grouped = highVinylTrace(direction, false);
        const auto split = highVinylTrace(direction, true);
        check(std::abs(grouped - split) < 1.e-6,
              "splitting 4.8x and 7.2x same-time packets preserves displacement");
    }
}

void shortWheelIntervals()
{
    for (int sign : {-1, 1})
    {
        for (double ms : {4.5, 5.})
            for (int packets : {1, 3})
            {
                app::WheelMotion wheel;
                wheel.start(0.);
                for (int i = 1; i <= packets; ++i)
                    wheel.add(3 * sign / packets, ms * i / packets);
                check(std::abs(wheel.launch(ms) - sign * 36. / ms) < .0001,
                      "fast MIDI packets retain observed speed");
            }
        app::WheelMotion wheel;
        wheel.start(0.);
        wheel.add(4 * sign, 10.);
        wheel.add(4 * sign, 140.);
        check(wheel.launch(140.) == 0.F, "gap does not invent velocity");
        wheel.add(4 * sign, 150.);
        check(std::abs(wheel.launch(150.) - sign * 4.8) < .0001,
              "untimed first packet does not double the next interval");
    }
}

void wheelGapDuringSpin()
{
    Desk desk;
    prepareWheelTrace(desk, 1);
    desk.now += 120.;
    check(elapsedFrames(desk, 45).spinning, "Scratch is still audible after the MIDI gap");
    desk.turn(1);
    const auto &deck = desk.live.decks[0];
    check(desk.tick().spinning && deck.jogBend == 0.F && deck.jogDrive == 0.,
          "a packet during a decaying Scratch cannot fall through to pitch bend");
    check(deck.followingWheel && deck.wheel.speed() == 0.F,
          "the first packet after a gap cannot reuse stale wheel velocity");
    traceWheel(desk, {-4, 10}, 220, -4.8,
               "fresh reverse packets recover wheel tracking during a live throw");
}

void wheelLaunchNeedsAnInterval()
{
    Desk desk;
    desk.load(Deck::a, 120.);
    desk.click(1, 7);
    desk.session.seek(Deck::a, 4.);
    desk.session.play(Deck::a);
    desk.tick();

    desk.note(1, 6, true);
    for (int count = 0; count < 3; ++count)
        desk.turn(1);
    desk.note(1, 6, false);
    const auto released = desk.tick();
    check(released.state == State::playing && !released.spinning,
          "touch, wheel counts and release at the same timestamp do not imply velocity");

    desk.now += 10.;
    desk.turn(3);
    check(desk.tick().spinning, "a subsequent measured MIDI interval can launch Scratch");
}

void cancelSustainedVinyl()
{
    constexpr auto kBlockSeconds = 128. / 48000.;
    for (const auto &reason : std::array<juce::String, 4>{"pause", "shift", "mode", "load"})
    {
        Desk desk;
        desk.load(Deck::a, 120.);
        desk.click(1, 7);
        desk.session.seek(Deck::a, 4.);
        desk.session.play(Deck::a);
        desk.tick();
        releaseFlick(desk, -1);
        keepSpinning(desk, -1, 8);
        if (reason == "shift")
        {
            desk.live.dispatch("a.shift", 1);
            desk.turn(1);
            desk.live.dispatch("a.shift", 0);
        }
        else if (reason == "mode")
            desk.click(1, 7);
        else
        {
            desk.session.pause(Deck::a);
            const auto paused = desk.tick();
            check(!paused.playRequested, "pause after a spin does not restart");
            if (reason == "load")
            {
                check(desk.session.eject(Deck::a), "eject after paused spin");
                desk.tick();
                desk.load(Deck::a, 120.);
                check(!desk.session.snapshot().decks[0].playRequested, "replacement stays stopped");
            }
            desk.session.play(Deck::a);
        }
        const auto before = elapsedFrames(desk, 3).positionSeconds;
        check(std::abs(desk.tick().positionSeconds - before - kBlockSeconds) < 1.e-6 &&
                  desk.live.decks[0].jogBend == 0,
              "veto clears spin without reapplying its last movement");
    }
}

auto shiftDistance(Desk &desk, double start, int direction, int ticks, bool separate) -> double
{
    desk.session.seek(Deck::a, start);
    desk.tick();
    desk.now += 250.;
    for (int i = 0; i < (separate ? ticks : 1); ++i)
    {
        desk.live.dispatch("a.shift", 1);
        desk.live.dispatch("a.jog", static_cast<float>(direction * (separate ? 1 : ticks)));
        desk.live.dispatch("a.shift", 0);
    }
    return desk.tick().positionSeconds - start;
}

void progressiveShift()
{
    Desk desk;
    desk.load(Deck::a, 120.);
    const auto fine = shiftDistance(desk, 4., 1, 1, false);
    check(fine >= .022 && fine <= .04, "a single Shift tick moves a small distance");
    const auto forward = shiftDistance(desk, 4., 1, 20, false);
    check(forward > .4 && forward < 1.6 && forward > 20. * fine,
          "sustained Shift motion accelerates within a bounded range");
    const auto split = shiftDistance(desk, 4., 1, 20, true);
    check(std::abs(split - forward) < 1.e-6, "Shift acceleration is independent of packet size");
    const auto backward = shiftDistance(desk, 4., -1, 20, true);
    check(std::abs(forward + backward) < 1.e-6, "Shift search is symmetric");
    desk.live.dispatch("a.shift", 1);
    desk.live.dispatch("a.jog", 1);
    desk.live.dispatch("a.shift", 0);
    check(std::abs(desk.tick().positionSeconds - (4. + backward + fine)) < 1.e-6,
          "changing direction starts with a fine movement");
    desk.session.play(Deck::a);
    desk.tick();
    const auto packet = shiftDistance(desk, 2., 1, 60, false);
    const auto burst = shiftDistance(desk, 2., 1, 60, true);
    check(std::abs(packet - burst) < 1.e-6 && burst > 3.34 && burst < 3.36,
          "Shift seeks while playing coalesce even for a burst larger than the ring");
}

void protectedLoop()
{
    Desk desk;
    desk.load(Deck::a, 120.);
    desk.session.play(Deck::a);
    desk.tick();
    desk.session.pause(Deck::a);
    desk.tick();
    desk.session.seek(Deck::a, 1.);
    desk.tick();
    desk.note(1, 32, true);
    desk.click(5, 52);
    desk.session.seek(Deck::a, 1.375);
    desk.tick();
    desk.click(5, 53);
    desk.note(1, 32, false);
    desk.tick();
    const auto &loop = desk.live.decks[0].sound;
    check(loop.loop && loop.loopStart == 1. && loop.loopEnd == 1.375,
          "manual loop covers a noninteger fraction of the five-second jump");
    desk.session.seek(Deck::a, 1.25);
    desk.tick();
    desk.live.dispatch("a.back5", 1);
    desk.live.dispatch("a.back5", 0);
    const auto backward = desk.tick();
    check(backward.state == State::paused && std::abs(backward.positionSeconds - 1.125) < 1.e-6,
          "minus five seconds wraps inside the loop while paused");
    desk.live.dispatch("a.forward5", 1);
    desk.live.dispatch("a.forward5", 0);
    check(std::abs(desk.tick().positionSeconds - 1.25) < 1.e-6,
          "plus five seconds reverses minus five seconds");
    desk.session.seek(Deck::a, 1.025);
    desk.click(1, 7);
    desk.session.play(Deck::a);
    desk.tick();
    const auto released = releaseFlick(desk, -1);
    check(released >= loop.loopStart && released < loop.loopEnd, "scratch stays inside the loop");
    for (int i = 0; i < 30; ++i)
    {
        const auto playing = desk.tick();
        check(playing.state == State::playing && playing.positionSeconds >= loop.loopStart &&
                  playing.positionSeconds < loop.loopEnd,
              "reverse momentum wraps without escaping the loop");
    }
    desk.click(5, 64);
    desk.session.pause(Deck::a);
    desk.session.seek(Deck::a, .5);
    check(desk.tick().positionSeconds == .5, "explicit loop exit releases transport limits");
}

class TempoMidi
{
  public:
    explicit TempoMidi(Desk &desk) : live(desk.live)
    {
        midi::test::connect(input);
        input.onAction = [this](const auto &action, float value)
        { live.dispatchMidi(action, value); };
    }

    void note(int channel, int number, bool down)
    {
        enqueue(channel, number, down);
        poll();
    }

    void enqueue(int channel, int number, bool down)
    {
        const auto status = (down ? 0x90 : 0x80) + channel - 1;
        midi::test::inject(input, juce::MidiMessage(status, number, down ? 127 : 0));
    }

    void enqueueCC(int channel, int number, int value)
    {
        midi::test::inject(input, juce::MidiMessage::controllerEvent(channel, number, value));
    }

    void poll() { input.poll(); }

  private:
    app::LiveControls &live;
    midi::MixtrackInput input{false};
};

auto scratchPositions(const Desk &desk) -> std::array<double, 2>
{
    const auto snapshot = desk.session.snapshot();
    return {snapshot.decks[0].positionSeconds, snapshot.decks[1].positionSeconds};
}

void prepareDualScratch(Desk &desk, TempoMidi &midi, const std::array<int, 2> &order,
                        bool bothEnabled)
{
    for (const auto channel : order)
    {
        const auto deck = static_cast<Deck>(channel - 1);
        desk.load(deck, 120.);
        desk.session.seek(deck, channel == 1 ? 2. : 5.);
        desk.session.play(deck);
        if (bothEnabled || channel == order[0])
        {
            midi.note(channel, 7, true);
            midi.note(channel, 7, false);
        }
    }
    desk.tick();
}

void checkBothHeld(const Desk &desk, const std::array<double, 2> &origin, const char *description)
{
    const auto snapshot = desk.session.snapshot();
    for (std::size_t i = 0; i < origin.size(); ++i)
        check(desk.live.decks[i].vinylHeld && snapshot.decks[i].state == State::paused &&
                  !snapshot.decks[i].playRequested &&
                  std::abs(snapshot.decks[i].positionSeconds - origin[i]) < 1.e-9,
              description);
}

auto holdBothPlatters(Desk &desk, TempoMidi &midi, const std::array<int, 2> &order, bool burst)
    -> std::array<double, 2>
{
    auto origin = scratchPositions(desk);
    midi.enqueue(order[0], 6, true);
    if (!burst)
    {
        midi.poll();
        desk.tick();
        const auto first = static_cast<std::size_t>(order[0] - 1);
        const auto second = 1U - first;
        const auto snapshot = desk.session.snapshot();
        check(snapshot.decks[first].state == State::paused && desk.live.decks[first].vinylHeld &&
                  snapshot.decks[second].state == State::playing &&
                  !desk.live.decks[second].vinylHeld,
              "the first Scratch touch does not hold the other deck");
        origin[second] = snapshot.decks[second].positionSeconds;
    }
    midi.enqueue(order[1], 6, true);
    midi.poll();
    desk.tick();
    checkBothHeld(desk, origin,
                  "both MIDI touches retain their own deck at its confirmed position");
    return origin;
}

void turnBothPlatters(Desk &desk, TempoMidi &midi, const std::array<int, 2> &order, bool burst,
                      const std::array<double, 2> &origin)
{
    for (int packet = 0; packet < 4; ++packet)
    {
        desk.now += 10.;
        for (const auto channel : order)
        {
            midi.enqueueCC(channel, 6, channel == 1 ? 3 : 125);
            if (!burst)
                midi.poll();
        }
        if (burst)
            midi.poll();
    }
    desk.tick();
    checkBothHeld(desk, {origin[0] + .144, origin[1] - .144},
                  "both wheels change their retained positions by independent signed amounts");
}

void releaseBothPlatters(Desk &desk, TempoMidi &midi, const std::array<int, 2> &order)
{
    const auto first = static_cast<std::size_t>(order[0] - 1);
    const auto second = 1U - first;
    constexpr std::array signs{1., -1.};
    const auto retained = scratchPositions(desk);
    midi.note(order[0], 6, false);
    desk.tick();
    const auto staggered = desk.session.snapshot();
    check(staggered.decks[first].spinning && !desk.live.decks[first].vinylHeld &&
              (staggered.decks[first].positionSeconds - retained[first]) * signs[first] > 0.,
          "the first release launches in its measured direction");
    check(staggered.decks[second].state == State::paused && desk.live.decks[second].vinylHeld &&
              staggered.decks[second].positionSeconds == retained[second],
          "the first release leaves the other deck held in place");

    desk.now += 10.;
    midi.enqueueCC(order[1], 6, order[1] == 1 ? 3 : 125);
    midi.poll();
    desk.tick();
    const auto beforeSecond = scratchPositions(desk);
    check(std::abs(beforeSecond[second] - retained[second] - signs[second] * .036) < 1.e-6,
          "the wheel still held can move while the first release is spinning");
    midi.note(order[1], 6, false);
    desk.tick();
    const auto both = desk.session.snapshot();
    for (std::size_t i = 0; i < signs.size(); ++i)
        check(both.decks[i].state == State::playing && both.decks[i].spinning &&
                  !desk.live.decks[i].vinylHeld &&
                  (both.decks[i].positionSeconds - beforeSecond[i]) * signs[i] > 0.,
              "both released decks sustain independent opposite inertia");

    midi.note(order[0], 7, true);
    midi.note(order[0], 7, false);
    desk.tick();
    const auto cancelled = desk.session.snapshot();
    const auto remainingTravel =
        cancelled.decks[second].positionSeconds - both.decks[second].positionSeconds;
    check(!cancelled.decks[first].spinning && !desk.live.decks[first].scratch &&
              cancelled.decks[second].spinning && desk.live.decks[second].scratch &&
              remainingTravel * signs[second] > 0.,
          "cancelling Scratch on one deck leaves the other deck spinning");
}

void verifyDualScratch(const std::array<int, 2> &order, bool burst)
{
    Desk desk;
    TempoMidi midi(desk);
    prepareDualScratch(desk, midi, order, true);
    const auto origin = holdBothPlatters(desk, midi, order, burst);
    turnBothPlatters(desk, midi, order, burst, origin);
    releaseBothPlatters(desk, midi, order);
}

void verifyScratchAfterTouch(const std::array<int, 2> &order)
{
    Desk desk;
    TempoMidi midi(desk);
    prepareDualScratch(desk, midi, order, false);
    const auto origin = scratchPositions(desk);
    midi.enqueue(order[0], 6, true);
    midi.enqueue(order[1], 6, true);
    midi.enqueue(order[1], 7, true);
    midi.enqueue(order[1], 7, false);
    midi.poll();
    desk.tick();
    checkBothHeld(desk, origin, "enabling Scratch in a touch-first burst retains both decks");

    for (const auto channel : order)
        midi.enqueue(channel, 6, false);
    midi.poll();
    desk.tick();
    const auto released = desk.session.snapshot();
    for (std::size_t i = 0; i < origin.size(); ++i)
        check(released.decks[i].state == State::playing && !desk.live.decks[i].vinylHeld &&
                  !released.decks[i].spinning && released.decks[i].positionSeconds > origin[i],
              "releasing both stationary touches resumes forward playback in both decks");
}

void sustainedReverse(Desk &desk, TempoMidi &midi, int channel)
{
    const auto index = static_cast<std::size_t>(channel - 1);
    const auto other = 1U - index;
    const auto initial = desk.session.snapshot();
    midi.note(channel, 32, true);
    midi.note(channel, 44, true);
    desk.tick();
    check(desk.session.snapshot().decks[index].reversing, "shifted MIDI note starts reverse");
    for (int block = 0; block < 900; ++block)
        desk.tick();
    const auto held = desk.session.snapshot();
    check(held.decks[index].reversing && held.decks[index].state == State::playing &&
              held.decks[index].positionSeconds < initial.decks[index].positionSeconds - 2.,
          "reverse stays active beyond Scratch duration");
    check(!held.decks[other].reversing &&
              held.decks[other].positionSeconds > initial.decks[other].positionSeconds + 2.,
          "reverse leaves the other deck moving forward");
    check(desk.live.decks[index].range == 0 && desk.live.decks[index].pitch == .5,
          "reverse preserves pitch and tempo range");
}

void verifyReverse(int channel, bool releaseShiftFirst)
{
    Desk desk;
    desk.load(Deck::a, 120.);
    desk.load(Deck::b, 120.);
    for (const auto deck : {Deck::a, Deck::b})
    {
        desk.session.seek(deck, 4.);
        desk.session.play(deck);
    }
    desk.tick();
    TempoMidi midi(desk);
    sustainedReverse(desk, midi, channel);
    const auto index = static_cast<std::size_t>(channel - 1);
    if (releaseShiftFirst)
    {
        midi.note(channel, 32, false);
        desk.tick();
        check(desk.session.snapshot().decks[index].reversing,
              "releasing Shift leaves reverse held by minus");
    }
    const auto held = desk.session.snapshot().decks[index].positionSeconds;
    midi.note(channel, releaseShiftFirst ? 12 : 44, false);
    if (!releaseShiftFirst)
        midi.note(channel, 32, false);
    desk.tick();
    const auto resumed = desk.session.snapshot().decks[index];
    check(!resumed.reversing && resumed.state == State::playing && resumed.positionSeconds > held &&
              resumed.positionSeconds < held + .01,
          "releasing minus plays forward from the position reached");
}

void verifyReverseRelease()
{
    Desk desk;
    TempoMidi midi(desk);
    const auto gesture = [&]
    {
        midi.note(1, 32, true);
        midi.note(1, 44, true);
    };
    gesture();
    check(!desk.tick().reversing && desk.session.snapshot().decks[0].state == State::empty,
          "reverse leaves an empty deck idle");
    midi.note(1, 44, false);
    midi.note(1, 32, false);
    desk.load(Deck::a, 120.);
    desk.session.seek(Deck::a, 2.);
    desk.tick();
    gesture();
    const auto paused = desk.tick();
    check(!paused.reversing && paused.positionSeconds == 2. && !paused.playRequested,
          "reverse does not start a paused deck");
    midi.note(1, 44, false);
    midi.note(1, 32, false);
    desk.session.play(Deck::a);
    desk.tick();

    gesture();
    midi.note(1, 44, false);
    midi.note(1, 32, false);
    check(!desk.tick().reversing, "a complete gesture in one MIDI burst leaves no pending reverse");
    gesture();
    check(desk.tick().reversing, "reverse engages before MIDI reset");
    desk.live.release();
    check(!desk.tick().reversing && !desk.live.decks[0].reverseHeld,
          "MIDI reset clears the held effect");
    midi.note(1, 12, false);
    midi.note(1, 32, false);
    midi.note(1, 12, true);
    check(!desk.tick().reversing && desk.live.decks[0].bend == -.04F,
          "minus alone still bends the tempo");
    midi.note(1, 12, false);
    check(desk.live.decks[0].bend == 0.F, "releasing ordinary minus restores tempo");
}

void verifyTempoPlus()
{
    Desk desk;
    desk.load(Deck::a, 120.);
    desk.load(Deck::b, 120.);
    auto &a = desk.live.decks[0];
    auto &b = desk.live.decks[1];
    desk.note(1, 11, true);
    check(a.bend == .005F && b.bend == 0, "light initial push on A only");
    float previous = a.bend;
    for (const auto time : {13., 117., 250., 403., 500.})
    {
        desk.now = time;
        desk.live.updatePlatters();
        check(a.bend > previous && a.bend <= .10F, "progressive plus at irregular times");
        if (time == 250.)
        {
            check(std::abs(a.bend - .0525F) < .000001F, "half-time push");
            desk.note(1, 11, true);
            check(a.bend > .02F, "repeated note does not restart the push");
        }
        previous = a.bend;
    }
    desk.now = 3000;
    desk.tick();
    check(a.bend == .10F && !desk.session.snapshot().decks[0].playRequested,
          "plus plateaus without starting playback");
    desk.live.dispatch("a.pitch", .75F);
    desk.note(1, 11, false);
    check(a.bend == 0 && a.pitch == .75 && std::abs(a.speed() - 1.04F) < .000001F,
          "release uses the current fader position");
    desk.note(2, 11, true);
    desk.note(2, 12, true);
    desk.note(2, 11, false);
    check(b.bend == -.04F, "late plus release preserves ordinary minus");
    desk.note(2, 11, true);
    desk.note(2, 12, false);
    desk.now += 500;
    desk.live.updatePlatters();
    check(b.bend == .10F && a.bend == 0, "late minus release preserves plus on B");
    desk.live.release();
    desk.now += 600;
    desk.live.updatePlatters();
    check(b.bend == 0, "focus loss cancels a held push");
    TempoMidi midi(desk);
    midi.note(2, 32, true);
    midi.note(2, 43, true);
    midi.note(2, 43, false);
    midi.note(2, 32, false);
    check(b.sound.keyLock && b.bend == 0, "shifted plus keeps Key Lock");
    desk.note(2, 11, true);
    check(desk.session.eject(Deck::b), "eject while plus is held");
    desk.tick();
    desk.load(Deck::b, 120.);
    desk.now += 600;
    desk.tick();
    check(b.bend == 0, "push cannot transfer to a new track");
    desk.note(1, 11, true);
    desk.hw.callback->audioDeviceStopped();
    desk.live.update(desk.session.poll());
    check(a.bend == 0, "output loss cancels a held push");
}

struct JumpDeck
{
    explicit JumpDeck(Deck side) : id(side) {}

    Deck id;
    Desk desk;
    TempoMidi midi{desk};
    ui::DeckView view{desk.session, id, desk.live};

    auto index() const -> std::size_t { return static_cast<std::size_t>(id); }

    auto state() const -> const app::DeckControls & { return desk.live.decks[index()]; }

    auto bank() -> ui::DeckPads &
    {
        for (auto *child : view.getChildren())
            if (auto *found = dynamic_cast<ui::DeckPads *>(child))
                return *found;
        throw std::runtime_error("Beat Jump pads in the real deck");
    }

    auto pad(int number) -> juce::TextButton &
    {
        auto *button =
            dynamic_cast<juce::TextButton *>(bank().findChildWithID("pad" + juce::String(number)));
        check(button, "find Beat Jump pad");
        return *button;
    }

    auto mode() -> juce::ComboBox &
    {
        auto *combo = dynamic_cast<juce::ComboBox *>(bank().findChildWithID("mode"));
        check(combo && combo->getNumItems() == 5, "Beat Jump appended to the pad modes");
        return *combo;
    }

    auto tick() -> audio::DeckSnapshot
    {
        desk.tick();
        const auto current = desk.session.poll();
        const auto &snapshot = current.engine.decks[index()];
        view.show(snapshot, current.tracks[index()], true);
        return snapshot;
    }
};

void verifyBeatJumpKeyboard(JumpDeck &deck)
{
    auto &positive = deck.pad(5);
    check(positive.getTitle().contains(juce::String::fromUTF8("Avanzar 1 tiempo")),
          "accessible forward pad name includes the singular distance");
    juce::Component &focusedPad = positive;
    const std::array keys{juce::KeyPress::spaceKey, juce::KeyPress::returnKey};
    for (const auto code : keys)
    {
        const juce::KeyPress key{code, {}, 0};
        const auto before = deck.tick();
        check(focusedPad.keyPressed(key) && focusedPad.keyPressed(key),
              "Space and Return are handled by the jump pad");
        const auto next = deck.tick();
        check(std::abs(next.positionSeconds - before.positionSeconds - .5) < 1.e-8 &&
                  next.state == State::paused && positive.getToggleState(),
              "keyboard repeat gives one jump and lights only the held pad");
        if (code == juce::KeyPress::spaceKey)
        {
            const auto folder =
                juce::File::getCurrentWorkingDirectory().getChildFile("jump-screens");
            check(folder.createDirectory().wasOk(), "held Beat Jump screenshots folder");
            capture(deck.view, folder, deck.id == Deck::a ? "held-A" : "held-B", 2);
        }
        check(focusedPad.keyStateChanged(false), "key release returns the pad to idle");
        check(deck.tick().positionSeconds == next.positionSeconds && !positive.getToggleState(),
              "key release does not jump again");
    }
}

void verifyBeatJumpMidi(JumpDeck &deck)
{
    const auto channel = 5 + static_cast<int>(deck.index());
    const auto before = deck.tick();
    deck.midi.enqueue(channel, 20, true);
    deck.midi.enqueue(channel, 20, true);
    deck.midi.enqueue(channel, 20, false);
    deck.midi.enqueue(channel, 20, true);
    deck.midi.enqueue(channel, 20, false);
    deck.midi.poll();
    const auto next = deck.tick();
    check(std::abs(next.positionSeconds - before.positionSeconds + 1.) < 1.e-8 &&
              next.state == State::paused,
          "duplicate MIDI notes do not jump and two presses accumulate before one block");
    check(!deck.pad(1).getToggleState(), "MIDI release leaves Beat Jump unlit");
}

#if JUCE_MAC
void verifyJumpShortcutsWithoutTempo(JumpDeck &deck)
{
    auto *shortcuts =
        dynamic_cast<juce::TextButton *>(deck.bank().findChildWithID("pad-shortcuts"));
    check(shortcuts && shortcuts->onClick, "transport shortcuts open independently of Beat Jump");
    deck.desk.session.seek(deck.id, 6.);
    deck.tick();
    shortcuts->onClick();
    useTrackMenu(true, false, 3);
    check(std::abs(deck.tick().positionSeconds - 1.) < 1.e-8,
          "the native minus-five-seconds shortcut works with no BPM in Beat Jump mode");
}
#endif

void verifyBeatJumpPads(Deck id)
{
    JumpDeck deck{id};
    deck.view.setSize(350, 363);
    deck.mode().setSelectedId(5, juce::sendNotificationSync);
    deck.tick();
    check(deck.state().mode == app::PadMode::jump && !deck.pad(5).isEnabled(),
          "Beat Jump is discoverable on an empty deck");

    deck.desk.load(id, 0.);
    deck.mode().setSelectedId(1, juce::sendNotificationSync);
    deck.mode().setSelectedId(5, juce::sendNotificationSync);
    deck.tick();
    check(!deck.pad(5).isEnabled() && deck.mode().getTooltip().contains("Rejilla o Tap"),
          "missing BPM disables jumps and explains the recovery");
#if JUCE_MAC
    verifyJumpShortcutsWithoutTempo(deck);
#endif
    deck.desk.live.gridTempo(id, 120.);
    deck.desk.session.play(id);
    deck.desk.session.pause(id);
    deck.desk.session.seek(id, 3.);
    deck.tick();
    check(deck.mode().getText() == "Beat Jump", "approved selector caption");
    constexpr std::array labels{"−1", "−2", "−4", "−8", "+1", "+2", "+4", "+8"};
    for (std::size_t i = 0; i < labels.size(); ++i)
    {
        const auto &pad = deck.pad(static_cast<int>(i + 1));
        check(pad.isEnabled() && pad.getButtonText() == juce::String::fromUTF8(labels[i]) &&
                  pad.getWidth() > 0 && pad.getHeight() > 0,
              "all eight signed pads fit in the compact deck");
    }
    verifyBeatJumpKeyboard(deck);
    verifyBeatJumpMidi(deck);
    if (id == Deck::a)
    {
        const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("jump-screens");
        check(folder.createDirectory().wasOk(), "Beat Jump screenshots folder");
        for (const int width : {350, 493, 770})
        {
            deck.view.setSize(width, 363);
            capture(deck.view, folder, "beat-jump-" + juce::String(width));
        }
    }
}

void verifyBeatJumpGrid()
{
    Desk desk;
    library::Analysis cache{48000 * 8, 48000, 12000, 0, 0};
    cache.beatFrames = {0, 24000, 48000, 76800, 110400, 148800, 192000, 230400, 268800};
    desk.load(Deck::a, 120., &cache);
    desk.session.seek(Deck::a, 1.3);
    desk.tick();
    desk.live.dispatch("a.jump", 1.F);
    desk.click(5, 24);
    check(std::abs(desk.tick().positionSeconds - 1.95) < 1.e-8,
          "the application uses the measured grid and preserves fractional phase");

    desk.session.seek(Deck::a, 1.3);
    desk.tick();
    desk.click(5, 13);
    desk.click(5, 23);
    desk.tick();
    const auto &controls = desk.live.decks[0];
    const auto begin = controls.sound.loopStart, end = controls.sound.loopEnd;
    check(controls.fixedLoopFallback && controls.sound.loop,
          "loop beyond the measured map retains its fixed duration");
    desk.live.dispatch("a.jump", 1.F);
    desk.click(5, 27);
    check(std::abs(desk.tick().positionSeconds - begin) < 1.e-8 &&
              controls.sound.loopStart == begin && controls.sound.loopEnd == end,
          "eight beats wrap exactly once in a fallback loop without editing the interval");
}

struct ReverseLoopRig
{
    static constexpr auto kBlockSeconds = 128. / 48000.;
    int channel;
    std::size_t index;
    Deck deck;
    Desk desk;
    TempoMidi midi{desk};

    explicit ReverseLoopRig(int midiChannel)
        : channel(midiChannel), index(static_cast<std::size_t>(channel - 1)),
          deck(static_cast<Deck>(index))
    {
        for (const auto id : {Deck::a, Deck::b})
        {
            desk.load(id, 120.);
            desk.session.seek(id, 4.);
            desk.session.play(id);
        }
        desk.tick();
    }

    auto controls() const -> const app::DeckControls & { return desk.live.decks[index]; }
    auto position() const -> double { return desk.session.snapshot().decks[index].positionSeconds; }

    auto tick() -> audio::DeckSnapshot
    {
        const auto other = 1U - index;
        const auto previous = desk.session.snapshot().decks[other].positionSeconds;
        desk.tick();
        const auto next = desk.session.snapshot();
        check(next.decks[other].state == State::playing && !next.decks[other].reversing &&
                  std::abs(next.decks[other].positionSeconds - previous - kBlockSeconds) < 1.e-8,
              "reverse and loop edits leave the other deck at its original forward tempo");
        return next.decks[index];
    }

    void loopButton(int number)
    {
        midi.note(channel + 4, number, true);
        midi.note(channel + 4, number, false);
    }

    void expectReverseAtOut()
    {
        const auto snapshot = tick();
        const auto &loop = controls().sound;
        check(loop.loop && snapshot.reversing && snapshot.positionSeconds < loop.loopEnd &&
                  snapshot.positionSeconds >= loop.loopStart &&
                  loop.loopEnd - snapshot.positionSeconds < .01,
              "reverse enters the active loop from just below its exclusive OUT");
    }

    void expectReverseStep(double speed)
    {
        const auto before = position();
        const auto snapshot = tick();
        const auto &loop = controls().sound;
        auto expected = before - speed * kBlockSeconds;
        if (loop.loop && expected < loop.loopStart)
            expected += loop.loopEnd - loop.loopStart;
        check(snapshot.reversing && snapshot.state == State::playing &&
                  std::abs(snapshot.positionSeconds - expected) < 1.e-6,
              "reverse clock keeps moving backwards at the selected speed");
    }

    void accelerate()
    {
        desk.now += 500.;
        desk.live.updatePlatters();
        tick();
        tick();
        check(controls().bend == .10F && controls().pitch == .5,
              "held plus reaches ten percent without moving the fader in reverse");
        expectReverseStep(1.10);
    }
};

void verifyReverseLoopEdits(int channel)
{
    ReverseLoopRig rig(channel);
    auto &midi = rig.midi;
    midi.note(channel, 32, true);
    midi.note(channel, 44, true);
    midi.note(channel, 32, false);
    midi.note(channel, 11, true);
    rig.accelerate();
    const auto anchor = rig.position();
    const auto &loop = rig.controls().sound;
    rig.loopButton(64);
    check(loop.loop && std::abs(loop.loopStart - (anchor - 2.)) < 1.e-9 &&
              std::abs(loop.loopEnd - anchor) < 1.e-9,
          "four beats in reverse capture the interval immediately before the cursor");
    rig.expectReverseAtOut();
    rig.expectReverseStep(1.10);

    check(rig.position() > anchor - 1., "cursor starts outside the upcoming half loop");
    rig.loopButton(52);
    check(std::abs(loop.loopStart - (anchor - 2.)) < 1.e-9 &&
              std::abs(loop.loopEnd - (anchor - 1.)) < 1.e-9,
          "halving preserves IN and moves OUT for a reverse cursor outside the new bounds");
    rig.expectReverseAtOut();
    rig.expectReverseStep(1.10);
    rig.loopButton(53);
    check(std::abs(loop.loopStart - (anchor - 2.)) < 1.e-9 &&
              std::abs(loop.loopEnd - anchor) < 1.e-9,
          "doubling restores the original bounds");
    rig.expectReverseStep(1.10);

    const auto saved = rig.controls().savedLoop;
    rig.loopButton(64);
    check(!loop.loop && saved == std::pair{loop.loopStart, loop.loopEnd},
          "exiting Loop stores the last interval");
    rig.expectReverseStep(1.10);
    midi.note(channel, 32, true);
    rig.loopButton(65);
    midi.note(channel, 32, false);
    check(loop.loop && saved == std::pair{loop.loopStart, loop.loopEnd},
          "Shift Loop recalls exactly the saved interval");
    rig.expectReverseAtOut();
    rig.expectReverseStep(1.10);
    const auto before = rig.position();
    midi.note(channel, 12, false);
    const auto forward = rig.tick();
    check(!forward.reversing && forward.positionSeconds > before && loop.loop,
          "only releasing minus restores forward motion in the same loop");
    midi.note(channel, 11, false);
}

void verifyTruncatedPad(int channel, double availableBeats, bool backwards)
{
    Desk desk;
    const auto deck = static_cast<Deck>(channel - 1);
    const auto &d = desk.live.decks[static_cast<std::size_t>(deck)];
    desk.load(deck, 120.);
    const auto anchor = backwards ? availableBeats / 2. : 8. - availableBeats / 2.;
    desk.session.seek(deck, anchor);
    desk.tick();
    if (backwards)
    {
        desk.session.play(deck);
        desk.note(channel, 32, true);
        desk.note(channel, 12, true);
        desk.note(channel, 32, false);
    }
    desk.click(channel + 4, 13);
    desk.click(channel + 4, 23);
    desk.tick();
    check(d.sound.loop && std::abs(d.loopBeats - availableBeats) < 1.e-8,
          "loop shows its real source length at the track boundary");
    check(d.activePad(3) && !d.activePad(2), "a shortened eight beat loop keeps its own pad");
    desk.click(channel + 4, 23);
    desk.tick();
    check(!d.sound.loop && !d.activePad(3), "same pad exits even after truncation");
    if (backwards)
    {
        check(desk.session.snapshot().decks[static_cast<std::size_t>(deck)].reversing,
              "exiting a shortened pad loop keeps reverse");
        desk.note(channel, 12, false);
    }
    else
    {
        desk.click(channel + 4, 23);
        desk.live.gridTempo(deck, 125.);
        check(!d.activePad(3), "new grid invalidates the clipped pad association");
        desk.live.gridTempo(deck, 120.);
        desk.click(channel + 4, 52);
        check(!d.activePad(3), "manual resize does not retrigger the original pad");
    }
}

void verifyShiftHeldReverseLoop(int channel)
{
    ReverseLoopRig rig(channel);
    auto &midi = rig.midi;
    rig.loopButton(64);
    rig.tick();
    const auto saved = rig.controls().savedLoop;
    check(saved.has_value(), "prepare loop for shifted recall");
    rig.loopButton(64);
    rig.desk.session.seek(rig.deck, 7.);
    check(rig.tick().positionSeconds > saved->second, "seek outside the saved interval");

    midi.enqueue(channel, 32, true);
    midi.enqueue(channel, 44, true);
    midi.enqueue(channel, 43, true);
    midi.enqueue(channel + 4, 65, true);
    midi.enqueue(channel + 4, 65, false);
    midi.poll();
    const auto &controls = rig.controls();
    check(controls.shift && !controls.sound.keyLock && controls.bend == .005F,
          "plus in the same shifted packet batch accelerates reverse without toggling Key");
    check(saved == std::pair{controls.sound.loopStart, controls.sound.loopEnd},
          "shifted packet batch recalls the saved loop");
    rig.expectReverseAtOut();
    rig.accelerate();
    const auto before = rig.position();
    midi.note(channel, 44, false);
    const auto forward = rig.tick();
    check(!forward.reversing && forward.positionSeconds > before && controls.sound.loop,
          "release minus also restores forward motion with Shift and plus still held");
    midi.note(channel, 43, false);
    midi.note(channel, 32, false);
}
void verifyLowerPads(int channel)
{
    Desk desk;
    const auto id = static_cast<Deck>(channel - 1);
    const auto side = static_cast<std::size_t>(id);
    const auto bank = channel + 4;
    const auto &d = desk.live.decks[side];
    const auto snapshot = [&]
    {
        desk.tick();
        return desk.session.snapshot().decks[side];
    };
    desk.load(id, 150.);
    desk.session.seek(id, 1.);
    desk.tick();
    desk.click(bank, 13);
    desk.click(bank, 22);
    constexpr std::array beats{.125, .25, .5, 16., 1., 2., 4., 8.};
    for (std::size_t i = 0; i < beats.size(); ++i)
    {
        desk.session.seek(id, 1. + .7 * (d.sound.loopEnd - 1.));
        desk.tick();
        const auto pad = (i + 4) % 8;
        desk.click(bank, 20 + static_cast<int>(pad));
        const auto after = snapshot();
        check(d.sound.loop && d.sound.loopStart == 1. &&
                  std::abs(d.sound.loopEnd - 1. - beats[i] * .4) < 1.e-8 &&
                  after.positionSeconds >= 1. && after.positionSeconds < d.sound.loopEnd &&
                  d.activePad(pad),
              "changing the loop pad preserves IN even when the cursor falls outside");
    }
    desk.click(bank, 23);
    check(!d.sound.loop, "repeat active pad turns it off");
    desk.session.seek(id, 6.4);
    desk.tick();
    desk.click(bank, 23);
    check(d.activePad(3) && d.loopBeats == 4., "eight beats are clipped to the last four");
    desk.click(bank, 22);
    check(!d.activePad(3) && d.activePad(2) && d.sound.loopStart == 6.4,
          "new pad owns the same interval at EOF");
    desk.click(bank, 22);
    check(!d.sound.loop, "second press exits the new pad at EOF");
    int calls{};
    desk.live.previous = [&](Deck deck)
    {
        if (deck == id)
            ++calls;
    };
    desk.note(channel, 32, true);
    desk.click(bank, 25);
    desk.note(channel, 32, false);
    check(calls == 1 && !d.sound.loop, "shifted previous does not set an automatic loop");

    desk.click(bank, 7);
    const auto level = channel == 1 ? "a.level" : "b.level";
    desk.live.dispatch(level, .41F);
    for (int i = 0; i < 8; ++i)
    {
        desk.note(bank, 20 + i, true);
        check(snapshot().level == app::DeckControls::kCutPads[static_cast<std::size_t>(i)],
              "each held cut changes the fader");
    }
    desk.live.dispatch(level, .38F);
    desk.note(bank, 24, false);
    check(snapshot().level == .75F, "releasing an older held pad preserves latest cut");
    desk.note(bank, 27, false);
    check(snapshot().level == .5F, "release returns to prior held cut");
    desk.click(bank, 11);
    check(snapshot().level == .38F && !d.previousLevel, "mode switch restores latest fader");
    for (int i = 0; i < 8; ++i)
        desk.note(bank, 20 + i, false);
    desk.note(bank, 27, true);
    for (int i = 0; i < 180; ++i)
        check(snapshot().sampleActive[7], "held eighth pad continues across beat boundaries");
    desk.note(bank, 27, false);
    desk.tick();
    check(!snapshot().sampleActive[7] && d.samples[7],
          "release silences sample without erasing its start");
    desk.note(bank, 27, true);
    check(snapshot().sampleActive[7], "held pad retriggers");
    desk.click(bank, 0);
    desk.tick();
    check(!snapshot().sampleActive[7], "changing mode releases sample");
    desk.note(bank, 27, false);
    desk.click(bank, 11);
    desk.note(channel, 32, true);
    desk.click(bank, 27);
    desk.note(channel, 32, false);
    check(!d.samples[7], "shift clears eighth sampler");
}
} // namespace

void checkPlatter()
{
    Desk desk;
    desk.load(Deck::a, 0);
    desk.load(Deck::b, 120);
    for (int rate : {44100, 48000})
        for (int frames : {128, 256, 512})
            verifyBendClock(rate, frames);
    verifyTempoPlus();
    verifyBeatJumpPads(Deck::a);
    verifyBeatJumpPads(Deck::b);
    verifyBeatJumpGrid();
    std::cout << "PASS: eight Beat Jump pads, keyboard and MIDI repeats, decks and loop timing"
              << std::endl;
    std::cout << "PASS: progressive Tempo + on both decks, engine clock, release and resets"
              << std::endl;
    progressiveBend(desk);
    scratch(desk);
    cancellations(desk);
    manual(desk);
    automatic(desk);
    shortLoopMatrix();
    variableLoop();
    measuredPhase(false);
    measuredPhase(true);
    measuredPhaseFallback(2.2, true);
    measuredPhaseFallback(4.8, true);
    measuredPhaseFallback(1.62, false);
    for (const auto side : {Deck::a, Deck::b})
    {
        measuredRelativePhase(side);
        measuredPhaseTap(side);
    }
    std::cout
        << "PASS: measured point Sync, half and double parity, bounded drift and Tap cancellation"
        << std::endl;
    padAndRoute(desk);
    std::cout << "PASS: Mixtrack vinyl hold, release vetoes, manual and automatic loop scaling"
              << std::endl;
    vinylMomentum();
    delayedWheelLaunch();
    sustainedVinyl();
    measuredVinylSpeed();
    highVinylSpeed();
    shortWheelIntervals();
    wheelGapDuringSpin();
    wheelLaunchNeedsAnInterval();
    cancelSustainedVinyl();
    progressiveShift();
    protectedLoop();
    std::cout << "PASS: signed vinyl momentum, progressive Shift search and protected loop seeks"
              << std::endl;
    verifyReverse(1, true);
    verifyReverse(2, false);
    verifyReverseRelease();
    std::cout << "PASS: shifted reverse on both decks, MIDI release and ordinary pitch bend"
              << std::endl;
    for (const auto channel : {1, 2})
    {
        verifyLowerPads(channel);
        verifyReverseLoopEdits(channel);
        verifyShiftHeldReverseLoop(channel);
        for (const auto available : {6.48, 4.})
        {
            verifyTruncatedPad(channel, available, false);
            verifyTruncatedPad(channel, available, true);
        }
    }
    std::cout << "PASS: reverse with Tempo +, loop edits and shifted recall on both decks"
              << std::endl;
    constexpr std::array orders{std::array{1, 2}, std::array{2, 1}};
    for (const auto &order : orders)
        for (const auto burst : {true, false})
            verifyDualScratch(order, burst);
    std::cout << "PASS: independent Scratch holds, opposite turns and MIDI releases on both decks"
              << std::endl;
    for (const auto &order : orders)
        verifyScratchAfterTouch(order);
    std::cout << "PASS: dual Scratch retains both decks when the second touch precedes activation"
              << std::endl;
}
