#include "audio/dsp/DeckProcessor.h"
#include "audio/engine/Engine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <complex>
#include <limits>
#include <memory>
#include <numbers>
#include <utility>

namespace dj::audio
{
namespace
{
constexpr double kEqRate = 48000.;
constexpr auto kFrameCount = 512;
constexpr float kTwoDbRoot = .9440609F;

struct EqOutput
{
    std::array<float, kFrameCount> left{}, right{}, cueLeft{}, cueRight{};

    void render(Engine &engine)
    {
        engine.render(left.data(), right.data(), kFrameCount, cueLeft.data(), cueRight.data());
    }
};

auto constantTrack(float left, float right) -> std::unique_ptr<Track>
{
    auto track = std::make_unique<Track>();
    track->sampleRateHz = kEqRate;
    track->left.assign(48000, left);
    track->right.assign(48000, right);
    return track;
}

// DFT of a single unit impulse, never connected to an output.
auto response(detail::DeckProcessor &processor, const Performance &settings, double rate, double hz)
    -> double
{
    processor.reset();
    processor.set(detail::prepareParameters(settings, rate), true);
    const auto step = std::polar(1., -2. * std::numbers::pi * hz / rate);
    std::complex<double> sum{};
    std::complex<double> phase{1.};
    double other{};
    for (int i = 0; i < 8192; ++i)
    {
        const auto sample = processor.process({i == 0 ? 1.F : 0.F, 0.F});
        sum += phase * static_cast<double>(sample.left);
        phase *= step;
        other += std::abs(sample.right);
    }
    CHECK(other == 0.);
    return 20. * std::log10(std::max(1.e-12, std::abs(sum)));
}

auto adaptedResponse(double hz, std::size_t band, bool adaptive) -> double
{
    constexpr auto kImpulse = .125F;
    constexpr auto kSamples = 8192;
    Engine engine;
    REQUIRE(engine.prepare(kEqRate));
    REQUIRE(engine.setCrossfader(0));
    engine.setAdaptiveEq(adaptive);
    auto track = constantTrack(0, 0);
    track->left[kFrameCount] = kImpulse;
    track->eqRoots[band] = kTwoDbRoot;
    const auto loaded = engine.load(Deck::a, std::move(track));
    REQUIRE(loaded);
    REQUIRE(engine.play(Deck::a));

    EqOutput bus;
    // Leave room before the impulse for the mixer and transport ramps.
    bus.render(engine);
    const auto step = std::polar(1., -2. * std::numbers::pi * hz / kEqRate);
    std::complex<double> phase{1.}, sum{};
    for (int frame = 0; frame < kSamples; frame += kFrameCount)
    {
        bus.render(engine);
        for (float sample : bus.left)
        {
            sum += phase * static_cast<double>(sample);
            phase *= step;
        }
    }
    return 20. * std::log10(std::abs(sum) / kImpulse);
}
} // namespace

TEST_CASE("DJ EQ rejects its own band while preserving distant bands", "[equalizer]")
{
    for (const auto rate : {44100., 48000.})
    {
        detail::DeckProcessor processor;
        processor.prepare(rate);
        const auto db = [&](Performance p, double hz) { return response(processor, p, rate, hz); };
        CAPTURE(rate);
        CHECK(db({.low = -1}, 60) <= -24.);
        CHECK(db({.low = -1}, 100) <= -18.);
        CHECK(std::abs(db({.low = -1}, 1000)) < .5);
        CHECK(db({.mid = -1}, 1000) <= -18.);
        CHECK(std::abs(db({.mid = -1}, 60)) < .5);
        CHECK(std::abs(db({.mid = -1}, 100)) < 1.);
        CHECK(std::abs(db({.mid = -1}, 6000)) < 1.);
        CHECK(std::abs(db({.mid = -1}, 8000)) < .5);
        CHECK(db({.high = -1}, 8000) <= -18.);
        CHECK(std::abs(db({.high = -1}, 1000)) < .5);
        CHECK(db({.filter = .5F}, 60) <= -24.);
        CHECK(db({.filter = .5F}, 100) <= -20.);
        CHECK(std::abs(db({.filter = .5F}, 4000)) < .4);
        CHECK(db({.filter = -.5F}, 8000) <= -24.);
        CHECK(std::abs(db({.filter = -.5F}, 100)) < .4);
        for (const auto hz : {60., 1000., 8000.})
        {
            auto previous = -200.;
            for (const auto level : {-1.F, -.75F, -.5F, -.25F, 0.F, .25F, .5F, .75F, 1.F})
            {
                Performance p;
                (hz < 300. ? p.low : (hz > 2400. ? p.high : p.mid)) = level;
                const auto value = db(p, hz);
                CHECK(value > previous);
                CHECK(value <= 6.1);
                previous = value;
            }
        }
    }
}

TEST_CASE("Classic EQ curves use the measured 300 and 2400 Hz split", "[equalizer]")
{
    detail::DeckProcessor processor;
    processor.prepare(kEqRate);
    const auto db = [&](Performance p, double hz) { return response(processor, p, kEqRate, hz); };
    CHECK(db({.low = -1}, 200) == Catch::Approx(-14.08).margin(.1));
    CHECK(db({.mid = -1}, 3000) == Catch::Approx(-.65).margin(.1));
    CHECK(db({.high = -1}, 3000) == Catch::Approx(-8.52).margin(.1));

    // The separate filter maintains its two-pole response in both directions.
    CHECK(db({.filter = .5F}, 200) == Catch::Approx(-14.15).margin(.1));
    CHECK(std::abs(db({.filter = .5F}, 3000)) < .05);
    CHECK(std::abs(db({.filter = -.5F}, 200)) < .05);
    CHECK(db({.filter = -.5F}, 3000) == Catch::Approx(-17.35).margin(.1));
}

TEST_CASE("Loaded profile attenuates only the selected band in adaptive mode", "[equalizer]")
{
    constexpr std::array frequencies{60., 1000., 8000.};
    for (std::size_t band = 0; band < frequencies.size(); ++band)
    {
        CAPTURE(band);
        CHECK(std::abs(adaptedResponse(frequencies[band], band, false)) < .001);
        CHECK(adaptedResponse(frequencies[band], band, true) == Catch::Approx(-2.).margin(.02));
        for (std::size_t distant = 0; distant < frequencies.size(); ++distant)
            if (band != distant)
                CHECK(std::abs(adaptedResponse(frequencies[distant], band, true)) < .02);
    }
}

TEST_CASE("Adaptive mode ramps the live deck and isolates the other deck and PFL", "[equalizer]")
{
    constexpr auto kA = .25F;
    constexpr auto kB = .125F;
    const auto trimmedA = kA * std::pow(10.F, -2.F / 20.F);
    Engine engine;
    REQUIRE(engine.prepare(kEqRate));
    REQUIRE(engine.setCrossfader(0));
    REQUIRE(engine.setMonitor(false, true, 0, 1));
    auto programmed = constantTrack(kA, -kA);
    programmed->eqRoots.fill(kTwoDbRoot);
    const auto loaded = engine.load(Deck::a, std::move(programmed));
    REQUIRE(loaded);
    REQUIRE(engine.load(Deck::b, constantTrack(kB, kB)));
    REQUIRE(engine.play(Deck::a));
    REQUIRE(engine.play(Deck::b));
    EqOutput bus;
    bus.render(engine);
    REQUIRE(bus.left.back() == Catch::Approx(kA));
    REQUIRE(bus.cueLeft.back() == Catch::Approx(kB));

    engine.setAdaptiveEq(true);
    CHECK(engine.adaptiveEq());
    bus.render(engine);
    CHECK(bus.left.front() < kA);
    CHECK(bus.left.front() > kA - .001F);
    CHECK(bus.left[119] > trimmedA);
    CHECK(bus.left[239] == Catch::Approx(trimmedA).margin(.00001));
    CHECK(bus.left.back() == Catch::Approx(trimmedA).margin(.00001));
    CHECK(bus.right.back() == Catch::Approx(-trimmedA).margin(.00001));
    CHECK(bus.cueLeft.front() == Catch::Approx(kB));
    CHECK(bus.cueLeft.back() == Catch::Approx(kB));

    REQUIRE(engine.setCrossfader(1));
    REQUIRE(engine.setMonitor(true, false, 0, 1));
    bus.render(engine);
    CHECK(bus.left.back() == Catch::Approx(kB));
    CHECK(bus.right.back() == Catch::Approx(kB));
    CHECK(bus.cueLeft.back() == Catch::Approx(trimmedA).margin(.00001));
    CHECK(bus.cueRight.back() == Catch::Approx(-trimmedA).margin(.00001));

    engine.setAdaptiveEq(false);
    CHECK(!engine.adaptiveEq());
    bus.render(engine);
    CHECK(bus.cueLeft.front() < trimmedA + .001F);
    CHECK(bus.cueLeft[119] < kA);
    CHECK(bus.cueLeft.back() == Catch::Approx(kA));
}

TEST_CASE("Replacing a track clears its adaptive profile and rejects malformed roots",
          "[equalizer]")
{
    Engine engine;
    engine.setAdaptiveEq(true);
    REQUIRE(engine.prepare(kEqRate));
    REQUIRE(engine.setCrossfader(0));
    auto adjusted = constantTrack(.25F, 0);
    adjusted->eqRoots.fill(kTwoDbRoot);
    const auto loaded = engine.load(Deck::a, std::move(adjusted), {.generation = 1});
    REQUIRE(loaded);
    REQUIRE(engine.play(Deck::a));
    EqOutput bus;
    bus.render(engine);
    const auto trimmed = bus.left.back();
    REQUIRE(trimmed < .2F);

    for (const auto invalid : {0.F, .94F, 1.01F, std::numeric_limits<float>::infinity(),
                               std::numeric_limits<float>::quiet_NaN()})
    {
        auto track = constantTrack(.125F, 0);
        track->eqRoots[2] = invalid;
        const auto accepted =
            engine.load(Deck::a, std::move(track), {.generation = 2, .replacePlaying = true});
        CHECK(!accepted);
    }
    bus.render(engine);
    CHECK(engine.snapshot().decks[0].loadGeneration == 1);
    CHECK(bus.left.back() == Catch::Approx(trimmed));

    REQUIRE(
        engine.load(Deck::a, constantTrack(.25F, 0), {.generation = 2, .replacePlaying = true}));
    bus.render(engine);
    CHECK(engine.snapshot().decks[0].state == State::paused);
    REQUIRE(engine.play(Deck::a));
    bus.render(engine);
    CHECK(engine.snapshot().decks[0].loadGeneration == 2);
    CHECK(bus.left.back() == Catch::Approx(.25F));
    CHECK(bus.right.back() == 0.F);
}

TEST_CASE("EQ reset clears both channels and filter history", "[equalizer]")
{
    detail::DeckProcessor processor;
    for (const auto rate : {8000., 44100., 48000., 96000., 192000.})
    {
        processor.prepare(rate);
        for (const auto setting : {-1.F, 1.F, -.1F, .1F, 0.F})
        {
            const Performance p{
                .high = setting, .mid = -setting, .low = setting, .filter = setting};
            processor.set(detail::prepareParameters(p, rate));
            for (int i = 0; i < detail::rampFrames(rate); ++i)
            {
                const auto out = processor.process({.125F, -.125F});
                REQUIRE(std::isfinite(out.left));
                REQUIRE(out.left == -out.right);
            }
            processor.reset();
            const auto quiet = processor.process({});
            CHECK(quiet.left == 0.F);
            CHECK(quiet.right == 0.F);
        }
    }
}
} // namespace dj::audio
