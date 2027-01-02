#include "audio/dsp/DeckProcessor.h"
#include "audio/engine/Engine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <thread>

namespace dj::audio
{
namespace
{
constexpr double kRate = 48000;
constexpr auto kInvalid = std::numeric_limits<float>::quiet_NaN();

auto silenceForPerformance() -> std::unique_ptr<Track>
{
    auto source = std::make_unique<Track>();
    source->sampleRateHz = kRate;
    source->left.resize(48000);
    source->right.resize(48000);
    return source;
}

auto filterProbe(bool alternating) -> std::unique_ptr<Track>
{
    auto source = silenceForPerformance();
    for (std::size_t i = 0; i < source->left.size(); ++i)
    {
        source->left[i] = alternating && i % 2 ? -.25F : .25F;
        source->right[i] = -source->left[i];
    }
    return source;
}

struct Bus
{
    std::array<float, 512> left{}, right{}, cueLeft{}, cueRight{};
    void render(Engine &engine, int count = 512)
    {
        engine.render(left.data(), right.data(), count, cueLeft.data(), cueRight.data());
    }
};

auto isConstant(const auto &channel, float value) -> bool
{
    return std::ranges::all_of(channel, [value](float sample)
                               { return std::abs(sample - value) <= 1.e-6F; });
}

void checkEchoActivation(Deck affected, int beats)
{
    Engine engine;
    Bus bus;
    constexpr int kBlock = 512;
    constexpr float kBpm = 120.F;
    const int wait = static_cast<int>(beats * kRate * 60. / kBpm);
    const int throughFade = wait + detail::rampFrames(kRate);
    const auto length = static_cast<std::size_t>(throughFade + 3 * kBlock);
    constexpr detail::Stereo echo{.25F, -.125F}, steady{-.125F, .0625F};
    const auto main = affected == Deck::a ? echo : steady;
    const auto cue = affected == Deck::b ? echo : steady;
    REQUIRE(engine.prepare(kRate));
    for (const auto deck : {Deck::a, Deck::b})
    {
        const auto signal = deck == Deck::a ? main : cue;
        auto track = std::make_unique<Track>();
        track->sampleRateHz = kRate;
        track->left.assign(length, signal.left);
        track->right.assign(length, signal.right);
        const auto loaded = engine.load(deck, std::move(track));
        REQUIRE(loaded);
        REQUIRE(engine.play(deck));
    }
    REQUIRE(engine.setCrossfader(0.F));
    REQUIRE(engine.setLevel(Deck::b, 0.F));
    REQUIRE(engine.setMonitor(false, true, 0.F, 1.F));
    bus.render(engine);
    REQUIRE(engine.setPerformance(affected, {.wet = 1.F,
                                             .beats = static_cast<float>(beats),
                                             .bpm = kBpm,
                                             .effect = Effect::echo,
                                             .fx = true}));
    int rendered = 0;
    while (rendered < throughFade)
    {
        CAPTURE(affected, beats, rendered);
        bus.render(engine);
        CHECK(isConstant(bus.left, main.left));
        CHECK(isConstant(bus.right, main.right));
        CHECK(isConstant(bus.cueLeft, cue.left));
        CHECK(isConstant(bus.cueRight, cue.right));
        rendered += kBlock;
    }
    for (const auto &deck : engine.snapshot().decks)
    {
        CHECK(deck.state == State::playing);
        CHECK(deck.positionSeconds * kRate == Catch::Approx(rendered + kBlock));
    }
}

auto isSilent(const Bus &bus) -> bool
{
    const auto zero = [](float value) { return value == 0.0F; };
    return std::ranges::all_of(bus.left, zero) && std::ranges::all_of(bus.right, zero) &&
           std::ranges::all_of(bus.cueLeft, zero) && std::ranges::all_of(bus.cueRight, zero);
}

constexpr std::array kEffects{Effect::highPass, Effect::lowPass, Effect::flanger,
                              Effect::echo,     Effect::reverb,  Effect::phaser};
} // namespace

TEST_CASE("Echo activation at full wet preserves playing master and pre-fader cue", "[time-fx]")
{
    for (const auto deck : {Deck::a, Deck::b})
        for (const auto beats : {1, 4, 8})
            checkEchoActivation(deck, beats);
}

TEST_CASE("Channel filter stops close both buses without stopping playback", "[filter]")
{
    for (const auto stop : {-1.F, 1.F})
    {
        CAPTURE(stop);
        Engine engine;
        REQUIRE(engine.prepare(kRate));
        REQUIRE(engine.load(Deck::a, filterProbe(stop > 0)));
        REQUIRE(engine.setCrossfader(0));
        REQUIRE(engine.setMonitor(true, false, 0, 1));
        REQUIRE(engine.play(Deck::a));
        Bus bus;
        bus.render(engine);
        REQUIRE_FALSE(isSilent(bus));
        REQUIRE(engine.setPerformance(Deck::a, {.filter = stop * .98F}));
        bus.render(engine);
        CHECK(std::abs(bus.left.back()) > .001F);
        CHECK(std::abs(bus.cueRight.back()) > .001F);
        const auto before = engine.snapshot().decks[0].positionSeconds;
        REQUIRE(engine.setPerformance(Deck::a, {.filter = stop}));
        bus.render(engine, 128);
        CHECK(std::abs(bus.left[0]) > .001F);
        REQUIRE(engine.setPerformance(Deck::a, {.filter = stop}));
        bus.render(engine, 112);
        CHECK(bus.left[111] == 0);
        CHECK(bus.cueRight[111] == 0);
        bus.render(engine);
        CHECK(isSilent(bus));
        CHECK(engine.snapshot().decks[0].positionSeconds > before);
        REQUIRE(engine.setPerformance(Deck::a, {}));
        bus.render(engine);
        CHECK(std::abs(bus.left.back()) == Catch::Approx(.25F).margin(.0001));
        CHECK(std::abs(bus.cueRight.back()) == Catch::Approx(.25F).margin(.0001));
    }
}

TEST_CASE("Closed channel excludes pads and effect tails while the other deck stays live",
          "[filter]")
{
    for (const auto effect : {Effect::echo, Effect::reverb})
    {
        Engine engine;
        REQUIRE(engine.prepare(kRate));
        for (const auto deck : {Deck::a, Deck::b})
        {
            REQUIRE(engine.load(deck, filterProbe(false)));
            REQUIRE(engine.play(deck));
        }
        REQUIRE(engine.setMonitor(false, true, 0, 1));
        REQUIRE(engine.setCrossfader(0));
        Performance p{.filter = -1, .beats = .125F, .effect = effect, .fx = true};
        REQUIRE(engine.setPerformance(Deck::b, p));
        Bus bus;
        bus.render(engine);
        const auto silent = [](float sample) { return sample == 0; };
        CHECK(std::ranges::all_of(bus.cueLeft, silent));
        p.filter = 0;
        REQUIRE(engine.setPerformance(Deck::b, p));
        for (int i = 0; i < 24; ++i)
            bus.render(engine);
        CHECK_FALSE(std::ranges::all_of(bus.cueLeft, silent));
        p.filter = 1;
        REQUIRE(engine.setPerformance(Deck::b, p));
        bus.render(engine);
        REQUIRE(engine.triggerSample(Deck::b, 0, 0, .5));
        for (int i = 0; i < 12; ++i)
        {
            if (i == 6)
                REQUIRE(engine.pause(Deck::b));
            bus.render(engine);
            CHECK(std::ranges::all_of(bus.cueLeft, silent));
            CHECK(std::ranges::all_of(bus.cueRight, silent));
            CHECK(bus.left.back() == Catch::Approx(.25F));
            CHECK(engine.snapshot().decks[1].peak == 0);
        }
    }
}

TEST_CASE("Performance controls reject invalid values without changing playback")
{
    Engine engine;
    CHECK_FALSE(engine.setPerformance(Deck::count, {}));
    CHECK_FALSE(engine.setPerformance(Deck::a, {.gain = kInvalid}));
    CHECK_FALSE(engine.setPerformance(Deck::a, {.gain = 2.1F}));
    CHECK_FALSE(engine.setPerformance(Deck::a, {.low = -1.1F}));
    CHECK_FALSE(engine.setPerformance(Deck::a, {.mid = kInvalid}));
    CHECK_FALSE(engine.setPerformance(Deck::a, {.high = 1.1F}));
    CHECK_FALSE(engine.setPerformance(Deck::a, {.speed = 0.39F}));
    CHECK_FALSE(engine.setPerformance(Deck::a, {.speed = 1.61F}));
    CHECK_FALSE(engine.setPerformance(Deck::a, {.filter = kInvalid}));
    CHECK_FALSE(engine.setPerformance(Deck::a, {.wet = 1.01F}));
    CHECK_FALSE(engine.setPerformance(Deck::a, {.bpm = 0}));
    CHECK_FALSE(engine.setPerformance(Deck::a, {.beats = 9}));
    CHECK_FALSE(engine.setPerformance(Deck::a, {.loopEnd = 0.5, .loop = true}));
    CHECK_FALSE(engine.setMaster(-0.1F));
    CHECK_FALSE(engine.setMonitor(true, true, kInvalid, 1));
    CHECK_FALSE(engine.setMonitor(false, false, 0, 2));
    REQUIRE(engine.load(Deck::a, silenceForPerformance()));
    CHECK_FALSE(engine.setPerformance(Deck::a, {.loopEnd = 1.5, .loop = true}));
    CHECK_FALSE(engine.setPerformance(Deck::a, {.loopStart = -0.5, .loopEnd = 1.0, .loop = true}));
    CHECK_FALSE(engine.setPerformance(Deck::a, {.loopEnd = 0.01 / kRate, .loop = true}));
    CHECK_FALSE(engine.setPerformance(Deck::a, {.loopEnd = kInvalid, .loop = true}));
    REQUIRE(engine.setPerformance(
        Deck::a,
        {.gain = 2, .low = -1, .filter = 1, .speed = 1.6F, .wet = 1, .beats = 8, .bpm = 30}));
    REQUIRE(engine.setPerformance(
        Deck::a, {.gain = 0, .high = 1, .speed = 0.4F, .wet = 0, .beats = 0.0625F, .bpm = 300}));
}

TEST_CASE("Loop boundaries are exclusive and cursor overshoot survives multiple wraps")
{
    Engine engine;
    Bus bus;
    REQUIRE(engine.prepare(kRate));
    REQUIRE(engine.load(Deck::a, silenceForPerformance()));
    REQUIRE(engine.load(Deck::b, silenceForPerformance()));
    Performance loop{
        .speed = 1.5F, .loopStart = 100.0 / kRate, .loopEnd = 107.0 / kRate, .loop = true};
    REQUIRE(engine.setPerformance(Deck::a, loop));
    REQUIRE(engine.seek(Deck::a, loop.loopStart));
    REQUIRE(engine.play(Deck::a));
    REQUIRE(engine.play(Deck::b));
    bus.render(engine, 5);
    CHECK(engine.snapshot().decks[0].positionSeconds * kRate == Catch::Approx(100.5));
    bus.render(engine, 9);
    const auto snapshot = engine.snapshot();
    CHECK(snapshot.decks[0].positionSeconds * kRate == Catch::Approx(100));
    CHECK(snapshot.decks[1].positionSeconds * kRate == Catch::Approx(14));
    REQUIRE(engine.setPerformance(Deck::a, {}));
    bus.render(engine, 240);
    const auto ramped = engine.snapshot().decks[0].positionSeconds * kRate;
    CHECK(ramped == Catch::Approx(399.75).margin(0.002));
    bus.render(engine, 100);
    CHECK(engine.snapshot().decks[0].positionSeconds * kRate == Catch::Approx(ramped + 100));
    CHECK(isSilent(bus));
}

TEST_CASE("Loop ending at EOF stays live across output rates and clears on replacement")
{
    Engine engine;
    Bus bus;
    REQUIRE(engine.load(Deck::a, silenceForPerformance()));
    REQUIRE(engine.setPerformance(Deck::a, {.loopStart = 0.99, .loopEnd = 1.0, .loop = true}));
    REQUIRE(engine.prepare(44100));
    REQUIRE(engine.seek(Deck::a, 0.99));
    REQUIRE(engine.play(Deck::a));
    for (int i = 0; i < 100; ++i)
        bus.render(engine, 441);
    CHECK(engine.snapshot().decks[0].positionSeconds == Catch::Approx(0.99));
    CHECK(engine.snapshot().decks[0].state == State::playing);
    REQUIRE(engine.pause(Deck::a));
    REQUIRE(engine.load(Deck::a, silenceForPerformance()));
    REQUIRE(engine.seek(Deck::a, 0.99));
    REQUIRE(engine.play(Deck::a));
    bus.render(engine, 441);
    CHECK(engine.snapshot().decks[0].state == State::ended);
}

TEST_CASE("Tempo edited in pause affects only newly played frames")
{
    Engine engine;
    Bus bus;
    REQUIRE(engine.prepare(kRate));
    REQUIRE(engine.load(Deck::a, silenceForPerformance()));
    REQUIRE(engine.play(Deck::a));
    bus.render(engine, 512);
    REQUIRE(engine.pause(Deck::a));
    REQUIRE(engine.setPerformance(Deck::a, {.speed = 0.5F}));
    bus.render(engine);
    REQUIRE(engine.play(Deck::a));
    bus.render(engine, 128);
    CHECK(engine.snapshot().decks[0].positionSeconds * kRate == Catch::Approx(576));
}

TEST_CASE("Neutral processing is transparent and complementary EQ bands cancel")
{
    detail::DeckProcessor processor;
    processor.prepare(kRate);
    processor.set(detail::prepareParameters({}, kRate));
    const detail::Stereo coefficients{0.25F, -0.75F};
    auto out = processor.process(coefficients);
    CHECK(out.left == coefficients.left);
    CHECK(out.right == coefficients.right);
    processor.set(detail::prepareParameters({.high = -1, .mid = -1, .low = -1}, kRate));
    for (int i = 0; i < 240; ++i)
        out = processor.process(coefficients);
    CHECK(out.left == Catch::Approx(0).margin(1e-6));
    CHECK(out.right == Catch::Approx(0).margin(1e-6));
    processor.set(detail::prepareParameters({.gain = 2, .filter = 1}, kRate));
    for (int i = 0; i < 1024; ++i)
        out = processor.process(coefficients);
    CHECK(std::abs(out.left) < 1e-5F);
    processor.set(detail::prepareParameters({.gain = 2, .filter = -1}, kRate));
    for (int i = 0; i < 4096; ++i)
        out = processor.process(coefficients);
    CHECK(out.left == Catch::Approx(0.5F).margin(1e-5));
}

TEST_CASE("Each effect has a bounded impulse response and resets without retaining old data")
{
    detail::DeckProcessor processor;
    processor.prepare(kRate);
    for (const auto effect : kEffects)
    {
        CAPTURE(effect);
        processor.set(detail::prepareParameters(
            {.wet = 1, .beats = 0.0625F, .bpm = 300, .effect = effect, .fx = true}, kRate));
        for (int i = 0; i < 512; ++i)
            processor.process({});
        processor.reset();
        const auto initial = processor.process({1.0F, 0.0F});
        const auto echo = effect == Effect::echo;
        CHECK((initial.left == 1.0F) == (echo || effect == Effect::reverb));
        constexpr int kFirstReturn = 600;
        const auto fade = detail::rampFrames(kRate);
        const auto fullyWet = kFirstReturn + fade - 1;
        bool hasTail = false;
        bool bounded = true;
        for (int i = 1; i <= 4096; ++i)
        {
            const auto input = echo && i == fade - 1 ? .25F : echo && i == fullyWet ? .5F : 0.F;
            const auto next = processor.process({input, 0.F});
            hasTail = hasTail || (input == 0.F && next.left != 0.0F);
            bounded = bounded && std::abs(next.left) <= 1.0F && std::abs(next.right) <= 1.0F;
            if (echo && i < kFirstReturn)
                CHECK(next.left == input);
            if (echo && i == kFirstReturn)
                CHECK(next.left == Catch::Approx(1.F / static_cast<float>(fade)));
            if (echo && i == fullyWet)
                CHECK(next.left == Catch::Approx(.25F));
        }
        CHECK(hasTail);
        CHECK(bounded);
        processor.reset();
        CHECK(processor.process({}).left == 0.0F);
    }
    processor.set(detail::prepareParameters({}, kRate));
    for (int i = 0; i < 512; ++i)
        processor.process({});
    CHECK(processor.process({1, 0}).left == 1.0F);
}

TEST_CASE("Monitor coefficients select pre-fader decks independently from master gain")
{
    detail::OutputMix mix;
    mix.set(0, {true, false, 0, 1}, 1);
    const detail::Stereo a{1, 0}, b{0, 1};
    CHECK(mix.master.next() == 0.0F);
    CHECK(mix.cue(a, b, {}).left == 1.0F);
    mix.set(1, {true, true, 0, 1}, 1);
    CHECK(mix.cue(a, b, {}).right == 0.5F);
    mix.set(1, {false, true, 1, 0.5F}, 1);
    CHECK(mix.cue(a, b, a).left == 0.5F);
}

TEST_CASE("Meters retain per-block peaks including headroom above clip")
{
    detail::Peaks peaks;
    peaks.measure({-0.5F, 0}, {0, -0.25F}, {-1.5F, 0.75F});
    peaks.measure({0.1F, 0}, {1, 0}, {0, 0});
    CHECK(peaks.a == 0.5F);
    CHECK(peaks.b == 1.0F);
    CHECK(peaks.left == 1.5F);
    CHECK(peaks.right == 0.75F);
}

TEST_CASE("Silent transport edits settle before the first frame of playback")
{
    detail::OutputMix mix;
    mix.set(0, {false, true, 1, 1}, 240);
    mix.master.next();
    mix.set(0, {false, true, 1, 0}, 0);
    CHECK(mix.master.next() == 0);
    CHECK(mix.cue({}, {1, 1}, {1, 1}).left == 0);
    detail::DeckProcessor processor;
    processor.prepare(kRate);
    processor.set(detail::prepareParameters({.gain = 0}, kRate), true);
    CHECK(processor.process({1, 1}).left == 0);
    processor.set(detail::prepareParameters({.wet = 1, .effect = Effect::echo, .fx = true}, kRate),
                  true);
    CHECK(processor.process({1, 1}).left == 1);
    processor.set(detail::prepareParameters({}, kRate), true);
    CHECK(processor.process({1, 0}).left == 1);
}

TEST_CASE("Key lock keeps the transport independent of the overlap and loop edits")
{
    Engine engine;
    Bus bus;
    REQUIRE(engine.prepare(kRate));
    REQUIRE(engine.load(Deck::b, silenceForPerformance()));
    Performance settings{.speed = 1.25F, .keyLock = true};
    REQUIRE(engine.setPerformance(Deck::b, settings));
    REQUIRE(engine.play(Deck::b));
    for (int i = 0; i < 10; ++i)
        bus.render(engine);
    CHECK(engine.snapshot().decks[1].positionSeconds * kRate == Catch::Approx(6400));
    settings.loopStart = 0.125;
    settings.loopEnd = 0.25;
    settings.loop = true;
    REQUIRE(engine.setPerformance(Deck::b, settings));
    for (int i = 0; i < 10; ++i)
        bus.render(engine);
    CHECK(engine.snapshot().decks[1].positionSeconds * kRate == Catch::Approx(6800));
    settings.loop = false;
    REQUIRE(engine.setPerformance(Deck::b, settings));
    REQUIRE(engine.seek(Deck::b, 0.99));
    bus.render(engine);
    CHECK(engine.snapshot().decks[1].state == State::ended);
    REQUIRE(engine.setPerformance(Deck::b, {}));
    REQUIRE(engine.play(Deck::b));
    bus.render(engine);
    const auto snapshot = engine.snapshot();
    CHECK(snapshot.decks[1].positionSeconds * kRate == Catch::Approx(512));
    CHECK(snapshot.decks[1].peak == 0);
    CHECK(snapshot.peakLeft == 0);
    CHECK(snapshot.peakRight == 0);
    CHECK(isSilent(bus));
}

TEST_CASE("Sample slots play independently, expire and retire on replacement or disconnect")
{
    Engine engine;
    Bus bus;
    REQUIRE(engine.load(Deck::a, silenceForPerformance()));
    CHECK_FALSE(engine.triggerSample(Deck::a, 0, 0, 1));
    REQUIRE(engine.prepare(kRate));
    CHECK_FALSE(engine.triggerSample(Deck::a, 8, 0, 1));
    CHECK_FALSE(engine.triggerSample(Deck::a, 8, 0, 0));
    CHECK_FALSE(engine.triggerSample(Deck::a, std::numeric_limits<unsigned>::max(), 0, 1));
    CHECK_FALSE(engine.triggerSample(Deck::a, 0, 1, 1));
    CHECK_FALSE(engine.triggerSample(Deck::a, 0, 0, -1));
    CHECK_FALSE(engine.triggerSample(Deck::a, 0, kInvalid, 1));
    for (unsigned i = 0; i < kSampleSlotCount; ++i)
        REQUIRE(engine.triggerSample(Deck::a, i, 0, 0.5));
    bus.render(engine);
    const auto first = engine.snapshot().decks[0];
    CHECK(first.positionSeconds == 0.0);
    CHECK(std::ranges::all_of(first.sampleActive, [](bool x) { return x; }));
    REQUIRE(engine.triggerSample(Deck::a, 2, 0, 0));
    REQUIRE(engine.triggerSample(Deck::a, 3, 0.999, 1));
    bus.render(engine);
    const std::array expected{true, true, false, false, true, true, true, true};
    CHECK(engine.snapshot().decks[0].sampleActive == expected);
    REQUIRE(engine.load(Deck::a, silenceForPerformance()));
    bus.render(engine);
    CHECK(std::ranges::none_of(engine.snapshot().decks[0].sampleActive, [](bool x) { return x; }));
    REQUIRE(engine.triggerSample(Deck::a, 7, 0, 1));
    engine.disconnect();
    CHECK_FALSE(engine.snapshot().decks[0].sampleActive[7]);
    CHECK(isSilent(bus));
}

TEST_CASE("Eight sampler voices per deck keep individual gain and bounded master and cue outputs")
{
    Engine engine;
    Bus bus;
    REQUIRE(engine.prepare(kRate));
    REQUIRE(engine.setCrossfader(0.F));
    REQUIRE(engine.setMonitor(false, true, 0.F, 1.F));
    for (const auto deck : {Deck::a, Deck::b})
    {
        REQUIRE(engine.load(deck, filterProbe(false)));
        for (unsigned i = 0; i < 4; ++i)
            REQUIRE(engine.triggerSample(deck, i, 0, .5));
    }
    bus.render(engine);
    for (const auto &deck : engine.snapshot().decks)
        CHECK(deck.peak == 1.F);
    for (const auto deck : {Deck::a, Deck::b})
        for (unsigned i = 4; i < kSampleSlotCount; ++i)
            REQUIRE(engine.triggerSample(deck, i, 0, .5));
    bus.render(engine);
    for (const auto &deck : engine.snapshot().decks)
    {
        CHECK(deck.peak == 2.F);
        CHECK(std::ranges::all_of(deck.sampleActive, [](bool active) { return active; }));
    }
    CHECK(isConstant(bus.left, 1.F));
    CHECK(isConstant(bus.right, -1.F));
    CHECK(isConstant(bus.cueLeft, 1.F));
    CHECK(isConstant(bus.cueRight, -1.F));
    REQUIRE(engine.triggerSample(Deck::a, 7, 0, 0));
    REQUIRE(engine.setMaster(.25F));
    REQUIRE(engine.setMonitor(false, true, 0.F, .25F));
    bus.render(engine);
    const auto snapshot = engine.snapshot();
    CHECK_FALSE(snapshot.decks[0].sampleActive[7]);
    CHECK(snapshot.decks[1].sampleActive[7]);
    CHECK(bus.left.back() == .4375F);
    CHECK(bus.cueLeft.back() == .5F);
}

TEST_CASE("Concurrent deck and monitor edits keep silent output exact")
{
    Engine engine;
    REQUIRE(engine.prepare(kRate));
    REQUIRE(engine.load(Deck::a, silenceForPerformance()));
    REQUIRE(engine.play(Deck::a));
    Bus bus;
    bool silent = true;
    std::thread renderer(
        [&]
        {
            for (int i = 0; i < 200; ++i)
            {
                bus.render(engine);
                silent = silent && isSilent(bus);
            }
        });
    for (const auto effect : kEffects)
    {
        engine.setPerformance(Deck::a, {.filter = -0.75F, .effect = effect, .fx = true});
        engine.setMonitor(true, false, 0.5F, 1.0F);
        engine.setMaster(0.5F);
    }
    renderer.join();
    CHECK(silent);
    engine.disconnect();
    bus.cueLeft.fill(kInvalid);
    bus.render(engine);
    CHECK(isSilent(bus));
}

TEST_CASE("Master scope combines signed stereo extremes without adding a zero baseline")
{
    detail::MasterScope scope;
    scope.reset(400);
    std::array<ScopePoint, 3> points{};
    scope.capture(0.5F, 0.25F);
    CHECK(scope.read(points) == 0);
    scope.capture(0.75F, 0.5F);
    scope.capture(-0.5F, -0.25F);
    scope.capture(-0.75F, -0.5F);
    scope.capture(detail::safeSample(2), detail::safeSample(-2));
    scope.capture(0, 0);
    CHECK(scope.read({}) == 0);
    REQUIRE(scope.read(std::span(points).first(1)) == 1);
    CHECK(points[0].minimum == 0.25F);
    CHECK(points[0].maximum == 0.75F);
    REQUIRE(scope.read(points) == 2);
    CHECK(points[0].minimum == -0.75F);
    CHECK(points[0].maximum == -0.25F);
    CHECK(points[1].minimum == -1);
    CHECK(points[1].maximum == 1);
    CHECK(scope.read(points) == 0);
}

TEST_CASE("Master scope windows cross blocks and reset on device changes")
{
    Engine engine;
    Bus bus;
    std::array<ScopePoint, 8> points{};
    REQUIRE(engine.prepare(44100));
    bus.render(engine, 220);
    CHECK(engine.readScope(points) == 0);
    bus.render(engine, 1);
    REQUIRE(engine.readScope(points) == 1);
    CHECK(points[0].sequence == 1);
    CHECK(points[0].minimum == 0);
    CHECK(points[0].maximum == 0);
    bus.render(engine, 220);
    REQUIRE(engine.readScope(points) == 1);
    CHECK(points[0].sequence == 2);
    bus.render(engine, 350);
    REQUIRE(engine.prepare(kRate));
    bus.render(engine, 239);
    CHECK(engine.readScope(points) == 0);
    bus.render(engine, 241);
    REQUIRE(engine.readScope(points) == 2);
    CHECK(points[0].sequence == 1);
    CHECK(points[1].sequence == 2);
    bus.render(engine);
    engine.disconnect();
    bus.render(engine);
    CHECK(engine.readScope(points) == 0);
}

TEST_CASE("A full scope retains old windows, drops incoming ones and resumes after a read")
{
    detail::MasterScope scope;
    scope.reset(200);
    for (int i = 0; i < 80; ++i)
        scope.capture(static_cast<float>(i) / 128, 1);
    std::array<ScopePoint, 65> points{};
    REQUIRE(scope.read(std::span(points).first(10)) == 10);
    CHECK(points[0].minimum == 0);
    scope.capture(-1, -0.5F);
    REQUIRE(scope.read(points) == 55);
    CHECK(points[0].sequence == 11);
    CHECK(points[53].sequence == 64);
    CHECK(points[54].sequence == 81);
    CHECK(points[0].minimum == 10.0F / 128);
    CHECK(points[53].minimum == 63.0F / 128);
    CHECK(points[54].minimum == -1);
    CHECK(points[54].maximum == -0.5F);
    Engine engine;
    Bus bus;
    REQUIRE(engine.prepare(kRate));
    REQUIRE(engine.load(Deck::a, silenceForPerformance()));
    REQUIRE(engine.play(Deck::a));
    for (int i = 0; i < 100; ++i)
        bus.render(engine, 480);
    CHECK(engine.snapshot().clockFrames == 48000);
    CHECK(engine.snapshot().decks[0].state == State::ended);
    CHECK(isSilent(bus));
    REQUIRE(engine.readScope(points) == 64);
    CHECK(points[63].sequence == 64);
    CHECK(engine.readScope(points) == 0);
    bus.render(engine, 480);
    REQUIRE(engine.readScope(points) == 2);
    CHECK(points[0].sequence == 201);
    CHECK(points[1].sequence == 202);
    CHECK(isSilent(bus));
}

TEST_CASE("Scope reader sees only complete ordered windows during concurrent writes")
{
    detail::MasterScope scope;
    scope.reset(200);
    std::thread producer(
        [&]
        {
            for (int i = 1; i <= 65536; ++i)
            {
                const auto value = static_cast<float>(i) / 65536;
                scope.capture(-value, value);
            }
        });
    float previous = 0;
    bool ordered = true;
    auto drain = [&]
    {
        std::array<ScopePoint, 64> points{};
        const auto count = scope.read(points);
        for (const auto point : std::span(points).first(count))
        {
            ordered = ordered && point.minimum == -point.maximum && point.maximum > previous &&
                      static_cast<float>(point.sequence) == point.maximum * 65536;
            previous = point.maximum;
        }
    };
    for (int i = 0; i < 4096; ++i)
        drain();
    producer.join();
    drain();
    CHECK(ordered);
    CHECK(previous > 0);
}

TEST_CASE("Pause never stores an echo for the next play command", "[time-fx]")
{
    Engine engine;
    Bus bus;
    REQUIRE(engine.prepare(kRate));
    auto source = silenceForPerformance();
    source->left[512] = .5F;
    const auto loaded = engine.load(Deck::a, std::move(source));
    REQUIRE(loaded);
    REQUIRE(engine.setPerformance(Deck::a, {.fx = true}));
    REQUIRE(engine.play(Deck::a));
    bus.render(engine);
    bus.render(engine);
    REQUIRE_FALSE(isSilent(bus));
    REQUIRE(engine.pause(Deck::a));
    bus.render(engine);
    REQUIRE(engine.play(Deck::a));
    for (int i = 0; i < 55; ++i)
    {
        bus.render(engine);
        CHECK(isSilent(bus));
    }
}
TEST_CASE("Time returns survive a closed fader without transmitting new cue audio", "[time-fx]")
{
    for (const auto effect : {Effect::echo, Effect::reverb})
        for (bool cross : {false, true})
            for (bool initial : {false, true})
            {
                CAPTURE(effect, cross, initial);
                Engine engine;
                REQUIRE(engine.prepare(kRate));
                auto track = silenceForPerformance();
                if (initial)
                    track->left[1024] = .5F;
                track->right[3072] = -.5F;
                const auto loaded = engine.load(Deck::a, std::move(track));
                REQUIRE(loaded);
                REQUIRE(engine.setMonitor(true, false, 0, 1));
                REQUIRE(engine.setCrossfader(0));
                REQUIRE(engine.setPerformance(
                    Deck::a, {.wet = .6F, .beats = .25F, .effect = effect, .fx = true}));
                REQUIRE(engine.play(Deck::a));
                Bus bus;
                double publicEnergy{}, privateEnergy{};
                for (int block = 0; block < 60; ++block)
                {
                    if (block == 3)
                        REQUIRE((cross ? engine.setCrossfader(1) : engine.setLevel(Deck::a, 0)));
                    bus.render(engine);
                    if (block < 7)
                        continue;
                    for (std::size_t i = 0; i < bus.left.size(); ++i)
                    {
                        publicEnergy += bus.left[i] * bus.left[i] + bus.right[i] * bus.right[i];
                        privateEnergy += bus.cueRight[i] * bus.cueRight[i];
                    }
                }
                CHECK(privateEnergy > 1.e-6);
                if (initial)
                    CHECK(publicEnergy > 1.e-6);
                else
                    CHECK(publicEnergy == 0.);
            }
}
TEST_CASE("Reopening a full wet echo waits for a fresh public tap", "[time-fx][echo]")
{
    for (const bool cross : {true, false})
    {
        Engine engine;
        REQUIRE(engine.prepare(kRate));
        REQUIRE(engine.load(Deck::a, filterProbe(false)));
        REQUIRE(engine.setCrossfader(cross ? 1.F : 0.F));
        REQUIRE(engine.setLevel(Deck::a, cross ? 1.F : 0.F));
        REQUIRE(engine.setMonitor(true, false, 0, 1));
        REQUIRE(engine.setPerformance(Deck::a, {.wet = 1, .beats = .25F, .fx = true}));
        Bus bus;
        REQUIRE(engine.play(Deck::a));
        for (int i = 0; i < 20; ++i)
        {
            bus.render(engine);
            CHECK(isConstant(bus.left, 0));
        }
        CHECK(bus.cueLeft.back() >= .25F);
        REQUIRE((cross ? engine.setCrossfader(0) : engine.setLevel(Deck::a, 1)));
        bus.render(engine);
        for (int i = 0; i < 10; ++i)
        {
            bus.render(engine);
            CHECK(isConstant(bus.left, .25F));
        }
    }
}
} // namespace dj::audio
