#include "audio/engine/Engine.h"
#include "audio/engine/PlayHistory.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <barrier>
#include <cmath>
#include <limits>
#include <thread>

namespace dj::audio
{
namespace
{
auto historyPcm(int rate, float signal = .5F) -> std::unique_ptr<Track>
{
    auto track = std::make_unique<Track>();
    track->sampleRateHz = rate;
    track->left.assign(static_cast<std::size_t>(rate), 0.F);
    track->right.assign(track->left.size(), signal);
    return track;
}

void repeatTrack(Engine &engine, Deck deck, int rate, std::uint64_t generation, float value = .5F)
{
    REQUIRE(engine.load(deck, historyPcm(rate, value), {generation}));
    Performance loop;
    loop.loop = true;
    loop.loopEnd = 1.;
    REQUIRE(engine.setPerformance(deck, loop));
    REQUIRE(engine.play(deck));
}

struct HistoryBus
{
    std::array<float, 512> left{}, right{}, cueL{}, cueR{};

    void advance(Engine &engine, int frames)
    {
        while (frames > 0)
        {
            const auto n = std::min(frames, 512);
            engine.render(left.data(), right.data(), n, cueL.data(), cueR.data());
            frames -= n;
        }
    }
};

void contribute(detail::PlayHistory &history, std::uint64_t generation)
{
    // A ten-frame test clock exercises the queue independently of transport DSP.
    const auto start = generation * 100;
    history.begin(start, 10., {generation, 0});
    for (std::uint64_t i = 0; i < 100; ++i)
        history.count(Deck::a, start + i, {.5F, 0.F}, 1.F);
}
} // namespace

TEST_CASE("History ignores private repeats even after reopening the fader", "[history][time-fx]")
{
    constexpr int rate = 8000;
    HistoryBus bus;
    Engine engine;
    REQUIRE(engine.prepare(rate));
    REQUIRE(engine.setLevel(Deck::a, 0));
    REQUIRE(engine.setCrossfader(0));
    REQUIRE(engine.setMonitor(true, false, 0, 1));
    bus.advance(engine, 512);
    auto track = historyPcm(rate);
    track->right.resize(12 * rate, .5F);
    track->right.resize(32 * rate, 0.F);
    track->left.resize(track->right.size());
    const auto loaded = engine.load(Deck::a, std::move(track), {42});
    REQUIRE(loaded);
    REQUIRE(engine.setPerformance(Deck::a, {.wet = .6F, .beats = 8, .bpm = 30, .fx = true}));
    REQUIRE(engine.play(Deck::a));
    engine.setHistorySession(1);
    bus.advance(engine, 14 * rate);
    REQUIRE(engine.setLevel(Deck::a, 1));
    bus.advance(engine, 13 * rate);
    CHECK(bus.cueR[0] > 0.F);
    CHECK(bus.right[0] == 0.F);
    HistoryEvent event;
    CHECK_FALSE(engine.popHistory(event));
}

TEST_CASE("Nine seconds, a minute in pure cue and a final second confirm only one appearance",
          "[history]")
{
    const auto rate = GENERATE(44100, 48000);
    Engine engine;
    HistoryBus bus;
    HistoryEvent event;
    REQUIRE(engine.setMonitor(true, false, 0, 1));
    REQUIRE(engine.prepare(rate));
    repeatTrack(engine, Deck::a, rate, 11);
    bus.advance(engine, rate * 10);
    CHECK(!engine.popHistory(event));
    engine.setHistorySession(7);
    CHECK(engine.snapshot().historySession == 0);
    bus.advance(engine, rate * 9);
    CHECK(engine.snapshot().historySession == 7);
    REQUIRE(engine.pause(Deck::a));
    REQUIRE(engine.setCrossfader(1.F));
    bus.advance(engine, 512);
    REQUIRE(engine.play(Deck::a));
    bus.advance(engine, rate * 60);
    CHECK(bus.right[0] == 0.F);
    CHECK(bus.cueR[0] == .5F);
    CHECK(!engine.popHistory(event));
    REQUIRE(engine.pause(Deck::a));
    REQUIRE(engine.setCrossfader(0.F));
    bus.advance(engine, 512);
    REQUIRE(engine.play(Deck::a));
    bus.advance(engine, rate - 1);
    CHECK(!engine.popHistory(event));
    bus.advance(engine, 1);
    REQUIRE(engine.popHistory(event));
    CHECK(event.session == 7);
    CHECK(event.deck == Deck::a);
    CHECK(event.loadGeneration == 11);
    CHECK(event.firstFrame == static_cast<std::uint64_t>(10 * rate));
    CHECK(event.firstSeconds == 0.);
    CHECK(event.sampleRateHz == rate);
    bus.advance(engine, rate * 10);
    CHECK(!engine.popHistory(event));
    CHECK(!engine.historyOverflowed());
}

TEST_CASE("History excludes the muted channel, a silent transport, pads and public preview",
          "[history]")
{
    Engine engine;
    HistoryBus bus;
    HistoryEvent event;
    constexpr int rate = 48000;
    REQUIRE(engine.setLevel(Deck::a, 0.F));
    REQUIRE(engine.prepare(rate));
    engine.setHistorySession(10);
    repeatTrack(engine, Deck::a, rate, 12);
    repeatTrack(engine, Deck::b, rate, 13, 0.F);
    auto pad = historyPcm(rate, .25F);
    REQUIRE(engine.installPad(Deck::b, 3, pad));
    bus.advance(engine, 512);
    REQUIRE(engine.triggerPad(Deck::b, 3, true));
    REQUIRE(engine.previewClip(historyPcm(rate, .125F), true, false, PreviewRoute::master));
    bus.advance(engine, 10 * rate);
    REQUIRE(bus.right[0] > 0.F);
    CHECK(!engine.popHistory(event));
    REQUIRE(engine.setMaster(0.F));
    bus.advance(engine, 512);
    REQUIRE(engine.setLevel(Deck::a, 1.F));
    bus.advance(engine, 10 * rate);
    CHECK(!engine.popHistory(event));
    CHECK(bus.right[0] == 0.F);
    REQUIRE(engine.setMaster(1.F));
    const auto first = engine.snapshot().clockFrames;
    bus.advance(engine, 10 * rate);
    REQUIRE(engine.popHistory(event));
    CHECK(event.firstFrame == first);
    CHECK(event.loadGeneration == 12);
    CHECK(!engine.popHistory(event));
}

TEST_CASE("Both decks, rapid reload and stop preserve all queued confirmations", "[history]")
{
    const auto rate = GENERATE(44100, 48000);
    Engine engine;
    HistoryBus bus;
    HistoryEvent event;
    REQUIRE(engine.setCrossfaderCurve(CrossfaderCurve::cut));
    REQUIRE(engine.prepare(rate));
    engine.setHistorySession(5);
    repeatTrack(engine, Deck::a, rate, 41);
    repeatTrack(engine, Deck::b, rate, 42);
    bus.advance(engine, 10 * rate);
    REQUIRE(engine.pause(Deck::a));
    repeatTrack(engine, Deck::a, rate, 43);
    bus.advance(engine, 10 * rate);
    engine.setHistorySession(0);
    bus.advance(engine, 128);
    CHECK(engine.snapshot().historySession == 0);
    engine.disconnect();
    for (const auto generation : {41U, 42U, 43U})
    {
        REQUIRE(engine.popHistory(event));
        CHECK(event.session == 5);
        CHECK(event.loadGeneration == generation);
        CHECK(event.deck == (generation == 42 ? Deck::b : Deck::a));
        CHECK(event.firstSeconds == (generation == 43 ? 10. : 0.));
    }
    CHECK(!engine.popHistory(event));
}

TEST_CASE("A session change resets partial credit while rate changes preserve elapsed time",
          "[history]")
{
    Engine engine;
    HistoryBus bus;
    HistoryEvent event;
    REQUIRE(engine.prepare(44100));
    repeatTrack(engine, Deck::a, 44100, 8);
    engine.setHistorySession(3);
    bus.advance(engine, 9 * 44100);
    engine.setHistorySession(0);
    bus.advance(engine, 44100);
    REQUIRE(engine.pause(Deck::a));
    engine.setHistorySession(4);
    bus.advance(engine, 44100);
    REQUIRE(engine.play(Deck::a));
    bus.advance(engine, 4 * 44100);
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.play(Deck::a));
    bus.advance(engine, 6 * 48000 - 1);
    CHECK(!engine.popHistory(event));
    bus.advance(engine, 1);
    REQUIRE(engine.popHistory(event));
    CHECK(event.session == 4);
    CHECK(event.firstFrame == 11 * 44100);
    CHECK(event.firstSeconds == 1.);
    CHECK(event.sampleRateHz == 44100.);
    engine.setHistorySession(0);
    engine.disconnect();
    CHECK(engine.snapshot().historySession == 0);
    CHECK(!engine.popHistory(event));
}

TEST_CASE("The history gate uses the final contribution and tolerates nonfinite input", "[history]")
{
    detail::PlayHistory history;
    HistoryEvent event;
    history.request(1);
    history.begin(1000, 10., {12, 0});
    for (std::uint64_t i = 1000; i < 1200; ++i)
    {
        history.count(Deck::a, i, {std::numeric_limits<float>::infinity(), .0001F}, .05F);
        history.count(Deck::b, i, {1.F, 1.F}, 1.F);
    }
    CHECK(!history.pop(event));
    for (std::uint64_t i = 1200; i < 1300; ++i)
        history.count(Deck::a, i, {.0001F, 0.F}, .2F);
    REQUIRE(history.pop(event));
    CHECK(event.firstFrame == 1200);
    CHECK(event.firstSeconds == 20.);
}

TEST_CASE("History backpressure preserves queued events and latches an explicit failure",
          "[history]")
{
    detail::PlayHistory history;
    history.request(9);
    for (unsigned generation = 1; generation <= 64; ++generation)
        contribute(history, generation);
    REQUIRE(!history.overflowed());
    contribute(history, 65);
    REQUIRE(history.overflowed());
    REQUIRE(!history.listening());
    HistoryEvent event;
    for (unsigned generation = 1; generation <= 64; ++generation)
    {
        REQUIRE(history.pop(event));
        CHECK(event.loadGeneration == generation);
    }
    contribute(history, 66);
    CHECK(!history.pop(event));
    history.request(0);
    history.begin(6700, 10., {});
    CHECK(history.overflowed());
    history.request(10);
    contribute(history, 68);
    CHECK(!history.overflowed());
    REQUIRE(history.pop(event));
    CHECK(event.session == 10);
    CHECK(event.loadGeneration == 68);
}

TEST_CASE("Concurrent history draining retains every acknowledged generation",
          "[history][concurrency]")
{
    detail::PlayHistory history;
    history.request(1);
    std::barrier fence(2);
    constexpr unsigned kRounds = 64;
    std::thread audio(
        [&]
        {
            for (unsigned round = 0; round < kRounds; ++round)
            {
                fence.arrive_and_wait();
                for (unsigned i = 1; i <= 32; ++i)
                    contribute(history, round * 32 + i);
                fence.arrive_and_wait();
            }
        });
    unsigned consumed = 0;
    bool ordered = true;
    const auto drain = [&]
    {
        HistoryEvent event;
        while (history.pop(event))
        {
            ++consumed;
            ordered &= event.loadGeneration == consumed && event.session == 1;
        }
    };
    for (unsigned round = 0; round < kRounds; ++round)
    {
        fence.arrive_and_wait();
        drain();
        fence.arrive_and_wait();
        drain();
    }
    audio.join();
    CHECK(ordered);
    CHECK(consumed == kRounds * 32);
    CHECK(!history.overflowed());
}
} // namespace dj::audio
