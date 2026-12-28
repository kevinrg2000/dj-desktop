#include "audio/engine/Engine.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>

namespace dj::audio
{
namespace
{
auto channel(float left, float right, int rate) -> std::unique_ptr<Track>
{
    auto pcm = std::make_unique<Track>();
    pcm->sampleRateHz = rate;
    pcm->left.assign(128000, left);
    pcm->right.assign(128000, right);
    return pcm;
}

struct MixBus
{
    std::array<float, 512> left{}, right{}, cueL{}, cueR{};
    void render(Engine &engine, int frames = 512)
    {
        engine.render(left.data(), right.data(), frames, cueL.data(), cueR.data());
    }
};

void prepareMix(Engine &engine, int rate)
{
    REQUIRE(engine.setMonitor(true, false, 0.F, 1.F));
    REQUIRE(engine.prepare(rate));
    REQUIRE(engine.load(Deck::a, channel(.5F, 0.F, rate)));
    REQUIRE(engine.load(Deck::b, channel(0.F, .5F, rate)));
    REQUIRE(engine.play(Deck::a));
    REQUIRE(engine.play(Deck::b));
}
} // namespace

TEST_CASE("Crossfader curves keep their endpoints, centre and pure cue", "[crossfader]")
{
    const auto rate = GENERATE(44100, 48000);
    const auto curve =
        GENERATE(CrossfaderCurve::linear, CrossfaderCurve::power, CrossfaderCurve::cut);
    Engine engine;
    MixBus bus;
    prepareMix(engine, rate);
    CHECK(engine.snapshot().crossfaderCurve == CrossfaderCurve::linear);
    REQUIRE(engine.setCrossfaderCurve(curve));
    CHECK(engine.snapshot().crossfaderCurve == CrossfaderCurve::linear);
    for (float x : {0.F, .025F, .05F, .25F, .5F, .95F, .975F, 1.F})
    {
        CAPTURE(x);
        REQUIRE(engine.setCrossfader(x));
        bus.render(engine);
        const auto view = engine.snapshot();
        CHECK(view.crossfaderCurve == curve);
        CHECK(view.crossfader == x);
        const auto a = 2.F * bus.left.back(), b = 2.F * bus.right.back();
        CHECK(bus.cueL.back() == .5F);
        CHECK(bus.cueR.back() == 0.F);
        if (curve == CrossfaderCurve::power)
        {
            CHECK(std::abs(a * a + b * b - 1.F) < 1.e-6F);
            CHECK(std::abs(b * b - x) < 1.e-6F);
        }
        else
        {
            const auto slope = curve == CrossfaderCurve::cut ? 20.F : 1.F;
            CHECK(std::abs(a - std::min(1.F, (1.F - x) * slope)) < 1.e-6F);
            CHECK(std::abs(b - std::min(1.F, x * slope)) < 1.e-6F);
        }
    }
    CHECK(!engine.setCrossfaderCurve(std::bit_cast<CrossfaderCurve>(-1)));
    bus.render(engine);
    CHECK(engine.snapshot().crossfaderCurve == curve);
}

TEST_CASE("Curve changes ramp for five milliseconds without moving the fader", "[crossfader]")
{
    const auto rate = GENERATE(44100, 48000);
    Engine engine;
    MixBus bus;
    prepareMix(engine, rate);
    bus.render(engine);
    const auto length = (rate + 100) / 200;
    const auto half = length / 2;
    REQUIRE(engine.setCrossfaderCurve(CrossfaderCurve::cut));
    bus.render(engine, half);
    const auto expected = .25F + .25F * static_cast<float>(half) / static_cast<float>(length);
    CHECK(std::abs(bus.left[static_cast<std::size_t>(half - 1)] - expected) < 3.e-6F);
    CHECK(engine.snapshot().crossfader == .5F);
    REQUIRE(engine.setCrossfaderCurve(CrossfaderCurve::power));
    bus.render(engine);
    const auto end = .5F * std::sqrt(.5F);
    CHECK(std::abs(bus.left.front() - expected) < .001F);
    CHECK(bus.left.back() == end);
    CHECK(bus.right.back() == end);
    CHECK(engine.snapshot().crossfader == .5F);
    REQUIRE(engine.setMonitor(true, false, 1.F, 1.F));
    bus.render(engine);
    CHECK(bus.cueL.back() == end);
    CHECK(bus.cueR.back() == end);
}

TEST_CASE("Power stays constant while the fader travels and reverses", "[crossfader]")
{
    Engine engine;
    MixBus bus;
    REQUIRE(engine.setCrossfader(0.F));
    REQUIRE(engine.setCrossfaderCurve(CrossfaderCurve::power));
    prepareMix(engine, 48000);
    bus.render(engine);
    for (const auto x : {1.F, .25F, 0.F, 1.F})
    {
        REQUIRE(engine.setCrossfader(x));
        bus.render(engine, 128);
        for (std::size_t i = 0; i < 128; ++i)
        {
            const auto power = bus.left[i] * bus.left[i] + bus.right[i] * bus.right[i];
            REQUIRE(std::abs(power - .25F) < 1.e-6F);
        }
    }
}

TEST_CASE("Cut saturates safely in master, REC and capture without clipping the PFL",
          "[crossfader]")
{
    const auto rate = GENERATE(44100, 48000);
    Engine engine;
    MixBus bus;
    REQUIRE(engine.setCrossfaderCurve(CrossfaderCurve::cut));
    REQUIRE(engine.setMonitor(true, false, 0.F, 1.F));
    REQUIRE(engine.prepare(rate));
    for (const auto deck : {Deck::a, Deck::b})
    {
        REQUIRE(engine.load(deck, channel(.75F, -.75F, rate)));
        REQUIRE(engine.play(deck));
    }
    bus.render(engine);
    CHECK(engine.snapshot().peakLeft == 1.5F);
    REQUIRE(engine.armCapture(CaptureSource::master, 512, 20000, 1));
    REQUIRE(engine.recorder().start(1, rate));
    bus.render(engine);
    MasterBlock block;
    REQUIRE(engine.recorder().pop(block));
    REQUIRE(block.frames == 512);
    CHECK(block.left[511] == 1.F);
    CHECK(block.right[511] == -1.F);
    CHECK(bus.cueL.back() == .75F);
    CHECK(bus.cueR.back() == -.75F);
    REQUIRE(engine.recorder().stop(1));
    for (int i = 0; i < 116000; i += 512)
        bus.render(engine);
    const auto take = engine.takeCapture();
    REQUIRE(take);
    CHECK(std::ranges::all_of(take->left, [](float x) { return x == 1.F; }));
    CHECK(std::ranges::all_of(take->right, [](float x) { return x == -1.F; }));
}
} // namespace dj::audio
