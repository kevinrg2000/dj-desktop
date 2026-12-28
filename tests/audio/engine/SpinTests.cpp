#include "audio/dsp/SpinReader.h"
#include "audio/engine/Engine.h"
#include "domain/Vinyl.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace dj::audio
{
namespace
{
auto testTrack(std::size_t frames = 48000) -> std::unique_ptr<Track>
{
    auto track = std::make_unique<Track>();
    track->sampleRateHz = 48000;
    track->left.assign(frames, .25F);
    track->right.assign(frames, -.25F);
    return track;
}

auto block(Engine &engine, int frames) -> DeckSnapshot
{
    std::array<float, 512> l{}, r{};
    engine.render(l.data(), r.data(), frames);
    const auto valid = [](float x) { return std::isfinite(x) && std::abs(x) <= 1.F; };
    REQUIRE(std::ranges::all_of(l, valid));
    REQUIRE(std::ranges::all_of(r, valid));
    return engine.snapshot().decks[0];
}
} // namespace

TEST_CASE("Signed vinyl release settles at nominal pitch across output rates", "[spin]")
{
    for (const auto rate : {44100., 48000.})
        for (const auto frames : {128, 256, 512})
            for (const auto velocity : {-4.F, 3.F})
            {
                Engine engine;
                REQUIRE(engine.prepare(rate));
                REQUIRE(engine.load(Deck::a, testTrack(6 * 48000)));
                REQUIRE(engine.seek(Deck::a, 3.));
                REQUIRE(engine.setPerformance(Deck::a, {.speed = .75F, .keyLock = true}));
                REQUIRE(engine.play(Deck::a, velocity));
                auto position = block(engine, frames).positionSeconds;
                CHECK((position - 3.) * velocity > 0.);
                for (int i = 0; i < (.19 + .15 * std::abs(velocity)) * rate; i += frames)
                    position = block(engine, frames).positionSeconds;
                CHECK(block(engine, frames).positionSeconds ==
                      Catch::Approx(position + frames * .75 / rate));
            }
}

TEST_CASE("Fresh wheel velocity coalesces and cannot start or revive paused decks", "[spin]")
{
    Engine engine;
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.load(Deck::a, testTrack()));
    CHECK_FALSE(engine.updateSpin(Deck::a, -3.F));
    REQUIRE(engine.play(Deck::a));
    REQUIRE(engine.setPerformance(
        Deck::a, {.loopStart = .4, .loopEnd = .40625, .loop = true, .keyLock = true}));
    for (int i = 0; i < 128; ++i)
        REQUIRE(engine.updateSpin(Deck::a, -3.F));
    REQUIRE(engine.updateSpin(Deck::a, 5.F));
    CHECK_FALSE(engine.updateSpin(Deck::a, 12.01F));
    CHECK_FALSE(engine.updateSpin(Deck::a, std::numeric_limits<float>::quiet_NaN()));
    for (int i = 0; i < 180; ++i)
    {
        REQUIRE(engine.updateSpin(Deck::a, -3.F));
        const auto view = block(engine, 256);
        REQUIRE(view.spinning);
        REQUIRE(view.positionSeconds >= .4);
        REQUIRE(view.positionSeconds < .40625);
    }
    REQUIRE(engine.updateSpin(Deck::a, -2.F));
    REQUIRE(engine.cancelSpin(Deck::a));
    CHECK_FALSE(block(engine, 128).spinning);
    REQUIRE(engine.updateSpin(Deck::a, 2.F));
    REQUIRE(engine.pause(Deck::a));
    CHECK_FALSE(engine.updateSpin(Deck::a, 3.F));
    const auto stopped = block(engine, 128);
    CHECK_FALSE(stopped.spinning);
    CHECK(stopped.state == State::paused);
    engine.disconnect();
    CHECK_FALSE(engine.updateSpin(Deck::a, 3.F));
}

TEST_CASE("Spin, pause and seek retain loop boundaries until explicit exit", "[spin]")
{
    Engine engine;
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.load(Deck::a, testTrack()));
    REQUIRE(engine.setPerformance(Deck::a, {.loopStart = .5, .loopEnd = .875, .loop = true}));
    REQUIRE(engine.seek(Deck::a, -4.25));
    CHECK(block(engine, 128).positionSeconds == Catch::Approx(.625));
    REQUIRE(engine.returnToCue(Deck::a, 8.));
    CHECK(block(engine, 128).positionSeconds == Catch::Approx(.5));
    REQUIRE(engine.play(Deck::a, -4.F));
    CHECK(block(engine, 128).positionSeconds > .85);
    REQUIRE(engine.cancelSpin(Deck::a));
    const auto start = block(engine, 128).positionSeconds;
    CHECK(block(engine, 128).positionSeconds == Catch::Approx(start + 128. / 48000));
    REQUIRE(engine.setPerformance(Deck::a,
                                  {.loopStart = 1. - 2. / 48000, .loopEnd = 1., .loop = true}));
    REQUIRE(engine.pause(Deck::a));
    REQUIRE(engine.play(Deck::a, -3.F));
    for (int i = 0; i < 50; ++i)
    {
        const auto t = block(engine, 512);
        CHECK(t.positionSeconds >= 1. - 2. / 48000);
        CHECK(t.positionSeconds < 1.);
        CHECK(t.state == State::playing);
    }
    REQUIRE(engine.setPerformance(Deck::a, {}));
    REQUIRE(engine.returnToCue(Deck::a, .25));
    CHECK(block(engine, 128).positionSeconds == .25);
    REQUIRE(engine.seek(Deck::a, 0.));
    REQUIRE(engine.play(Deck::a, -4.F));
    CHECK(block(engine, 128).positionSeconds > 0.);
    REQUIRE(engine.returnToCue(Deck::a, .999));
    REQUIRE(engine.play(Deck::a, 4.F));
    CHECK(block(engine, 128).state == State::ended);
    CHECK_FALSE(engine.play(Deck::a, 12.01F));
    CHECK_FALSE(engine.play(Deck::a, std::numeric_limits<float>::quiet_NaN()));
}

TEST_CASE("Fractional IN and queued platter edits retain their position", "[spin]")
{
    Engine engine;
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.load(Deck::a, testTrack()));
    constexpr auto begin = .2500125;
    REQUIRE(engine.setPerformance(
        Deck::a, {.loopStart = begin, .loopEnd = begin + .5, .loop = true, .keyLock = true}));
    REQUIRE(engine.returnToCue(Deck::a, begin));
    CHECK(block(engine, 128).positionSeconds == Catch::Approx(begin));
    REQUIRE(engine.play(Deck::a));
    for (int i = 0; i < 60; ++i)
        REQUIRE(engine.jog(Deck::a, begin + i * .001));
    REQUIRE(engine.pause(Deck::a));
    CHECK(block(engine, 128).positionSeconds == Catch::Approx(begin + .059));
    REQUIRE(engine.play(Deck::a));
    REQUIRE(engine.jog(Deck::a, begin));
    const auto position = block(engine, 128).positionSeconds;
    CHECK(position == Catch::Approx(begin + 128. / 48000));
    REQUIRE(engine.pause(Deck::a));
    CHECK(block(engine, 128).positionSeconds == position);
}

TEST_CASE("Spin cancellation survives a full command ring", "[spin]")
{
    Engine engine;
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.load(Deck::a, testTrack()));
    block(engine, 128);
    REQUIRE(engine.returnToCue(Deck::a, .5));
    REQUIRE(engine.play(Deck::a, -4.F));
    for (int i = 0; i < 31; ++i)
        REQUIRE(engine.triggerSample(Deck::a, 0, 0., 0.));
    CHECK_FALSE(engine.seek(Deck::a, .1));
    REQUIRE(engine.cancelSpin(Deck::a));
    CHECK(block(engine, 128).positionSeconds == Catch::Approx(.5 + 128. / 48000));
    CHECK(loopPosition(.2 + 5 * (.6 - .2), .2, .6) == Catch::Approx(.2));
}

TEST_CASE("Only explicit live replacement stops a playing deck on confirmed load", "[spin]")
{
    Engine engine;
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.load(Deck::a, testTrack(), {1}));
    block(engine, 256);
    CHECK_FALSE(engine.load(Deck::a, testTrack(), {2, {}, true}));
    REQUIRE(engine.play(Deck::a));
    CHECK(block(engine, 512).state == State::playing);
    CHECK_FALSE(engine.load(Deck::a, testTrack(), {2}));
    CHECK_FALSE(engine.load(Deck::a, testTrack(), {0, {}, true}));
    CHECK_FALSE(engine.load(Deck::a, testTrack(), {2, 12, true}));
    CHECK_FALSE(engine.load(Deck::a, nullptr, {2, {}, true}));
    CHECK(block(engine, 128).loadGeneration == 1);
    REQUIRE(engine.load(Deck::a, testTrack(), {2, {}, true}));
    CHECK_FALSE(engine.snapshot().decks[0].playRequested);
    CHECK_FALSE(engine.load(Deck::a, testTrack(), {3, {}, true}));
    const auto next = block(engine, 512);
    CHECK(next.loadGeneration == 2);
    CHECK(next.positionSeconds == 0.);
    CHECK(next.state == State::paused);
    CHECK_FALSE(next.playRequested);
}

TEST_CASE("A harder reverse throw travels farther and turns later at every output rate", "[spin]")
{
    for (const auto rate : {44100., 48000., 88200.})
    {
        Engine engine;
        REQUIRE(engine.prepare(rate));
        REQUIRE(engine.load(Deck::a, testTrack(14 * 48000)));
        double lastDistance{}, lastTurn{};
        for (const auto velocity : {-1.2F, -4.F, -4.8F, -7.2F, -12.F})
        {
            CAPTURE(rate, velocity);
            REQUIRE(engine.returnToCue(Deck::a, 13.));
            REQUIRE(engine.play(Deck::a, velocity));
            constexpr int kFrames = 128;
            double minimum = 13., previous = minimum;
            int turn{};
            bool reversed{}, skipped{};
            const auto duration = .19 + .15 * std::abs(static_cast<double>(velocity));
            const auto count = static_cast<int>(std::ceil(rate * duration / kFrames));
            for (int n = 1; n <= count; ++n)
            {
                const auto view = block(engine, kFrames);
                if (view.positionSeconds < minimum)
                {
                    minimum = view.positionSeconds;
                    turn = n;
                    skipped |= reversed;
                }
                reversed |= view.positionSeconds > previous;
                previous = view.positionSeconds;
                if (n < count - 1)
                    REQUIRE(view.spinning);
            }
            const auto settled = block(engine, kFrames);
            CHECK_FALSE(settled.spinning);
            CHECK(settled.positionSeconds == Catch::Approx(previous + kFrames / rate));
            CHECK_FALSE(skipped);
            CHECK(13. - minimum > lastDistance);
            CHECK(turn * kFrames / rate > lastTurn);
            lastDistance = 13. - minimum;
            lastTurn = turn * kFrames / rate;
        }
    }
}

TEST_CASE("Reverse motion at the start of the file restarts smoothly from rest", "[spin]")
{
    Engine engine;
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.load(Deck::a, testTrack()));
    REQUIRE(engine.play(Deck::a, -8.F));
    const auto start = block(engine, 128);
    CHECK(start.spinning);
    CHECK(start.positionSeconds > 0.);
    CHECK(start.positionSeconds < .00001);
    auto previous = start.positionSeconds;
    for (int i = 0; i < 80; ++i)
    {
        const auto view = block(engine, 128);
        REQUIRE(view.positionSeconds > previous);
        REQUIRE(view.positionSeconds - previous <= 128. / 48000 + 1.e-9);
        previous = view.positionSeconds;
    }
    CHECK_FALSE(block(engine, 128).spinning);
}

TEST_CASE("Fast vinyl playback suppresses folded detail without reading outside a loop", "[spin]")
{
    auto source = testTrack();
    for (std::size_t i = 0; i < source->left.size(); ++i)
    {
        const bool inside = i >= 12000 && i < 24000;
        source->left[i] = inside ? .25F : 1.F;
        source->right[i] = i % 2 ? -.5F : .5F;
    }
    const detail::SpinReader reader;
    for (const auto step : {-12., -7.2, -4.8, 4.8, 7.2, 12.})
    {
        CAPTURE(step);
        for (int i = 0; i <= 32; ++i)
        {
            const auto position = 12000. + i * .25;
            const auto edge = reader.read(*source, {12000, 24000}, position, step);
            CHECK(std::abs(edge.left - .25F) < 1.e-5F);
            const auto mid = reader.read(*source, {12000, 24000}, position + 500., step);
            CHECK(std::abs(mid.right) < .001F);
        }
    }
}

TEST_CASE("The wheel compresses extreme packet rates without a four-speed plateau", "[spin]")
{
    CHECK(vinyl::wheelRate(-4.8) == Catch::Approx(-4.8));
    CHECK(vinyl::wheelRate(7.2) == Catch::Approx(7.2));
    CHECK(vinyl::wheelRate(-8.) == -8.F);
    CHECK(vinyl::wheelRate(8.1) > 8.F);
    CHECK(vinyl::wheelRate(24.) > vinyl::wheelRate(12.));
    CHECK(vinyl::wheelRate(240.) < 12.F);
    CHECK(vinyl::wheelRate(-24.) == -vinyl::wheelRate(24.));
    CHECK(vinyl::wheelRate(std::numeric_limits<double>::infinity()) == 0.F);
}

namespace
{
void checkFractionalLoop(int length, bool locked)
{
    CAPTURE(length, locked);
    auto track = testTrack();
    std::fill_n(track->left.begin() + 12001, length, 0.F);
    std::fill_n(track->right.begin() + 12001, length, 0.F);
    Engine engine;
    REQUIRE(engine.prepare(48000));
    const bool loaded = engine.load(Deck::a, std::move(track));
    REQUIRE(loaded);
    constexpr auto begin = 12000.75 / 48000.;
    REQUIRE(!engine.setPerformance(
        Deck::a, {.loopStart = 12000.25 / 48000., .loopEnd = begin, .loop = true}));
    REQUIRE(engine.setPerformance(Deck::a, {.speed = .93F,
                                            .loopStart = begin,
                                            .loopEnd = (12000.75 + length) / 48000.,
                                            .loop = true,
                                            .keyLock = locked}));
    REQUIRE(engine.seek(Deck::a, begin));
    REQUIRE(engine.play(Deck::a, -7.2F));
    std::array<float, 256> left{}, right{};
    constexpr std::array<float, 256> silence{};
    for (int i = 0; i < 270; ++i)
    {
        engine.render(left.data(), right.data(), 256);
        REQUIRE(left == silence);
        REQUIRE(right == silence);
    }
    REQUIRE(!engine.snapshot().decks[0].spinning);
}
} // namespace

TEST_CASE("Fractional vinyl loops exclude outside samples through spin and Key Lock recovery",
          "[spin]")
{
    for (const auto length : {4, 321})
        for (bool locked : {false, true})
            checkFractionalLoop(length, locked);
}

TEST_CASE("Reverse reads the actual stereo samples and releases with the transport ring full",
          "[reverse]")
{
    Engine engine;
    REQUIRE(engine.prepare(48000));
    REQUIRE(!engine.setReverse(Deck::count, true));
    REQUIRE(!engine.setReverse(Deck::a, true));
    auto data = testTrack(96000);
    for (std::size_t i = 0; i < data->left.size(); ++i)
    {
        data->left[i] = static_cast<float>(i % 541) / 1024.F;
        data->right[i] = -static_cast<float>(i % 157) / 512.F;
    }
    const auto loaded = engine.load(Deck::a, std::move(data));
    REQUIRE(loaded);
    REQUIRE(!engine.setReverse(Deck::a, true));
    REQUIRE(engine.setCrossfader(0.F));
    REQUIRE(engine.seek(Deck::a, 1.));
    REQUIRE(engine.play(Deck::a));
    REQUIRE(engine.play(Deck::b) == false);
    block(engine, 512);
    REQUIRE(engine.setReverse(Deck::a, true));
    std::array<float, 512> l{}, r{};
    engine.render(l.data(), r.data(), 512);
    for (std::size_t i = 240; i < l.size(); ++i)
    {
        REQUIRE(l[i] == static_cast<float>((48512 - i) % 541) / 1024.F);
        REQUIRE(r[i] == -static_cast<float>((48512 - i) % 157) / 512.F);
    }
    REQUIRE(engine.snapshot().decks[0].reversing);
    REQUIRE(engine.snapshot().decks[0].positionSeconds == Catch::Approx(1.));
    for (int i = 0; i < 32; ++i)
        REQUIRE(engine.triggerSample(Deck::a, 0, 0., 0.));
    REQUIRE(!engine.triggerSample(Deck::a, 0, 0., 0.));
    REQUIRE(engine.setReverse(Deck::a, false));
    const auto view = block(engine, 512);
    CHECK(!view.reversing);
    CHECK(view.positionSeconds == Catch::Approx(1. + 512. / 48000.));
}

TEST_CASE("Reverse at zero stays silent until release and transport changes disarm it", "[reverse]")
{
    Engine engine;
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.load(Deck::a, testTrack()));
    REQUIRE(engine.play(Deck::a));
    block(engine, 128);
    REQUIRE(engine.setReverse(Deck::a, true));
    CHECK(block(engine, 512).positionSeconds == 0.);
    std::array<float, 512> l{}, r{};
    engine.render(l.data(), r.data(), 512);
    constexpr std::array<float, 512> silence{};
    CHECK(l == silence);
    CHECK(r == silence);
    SECTION("release") { REQUIRE(engine.setReverse(Deck::a, false)); }
    SECTION("pause and play in one block")
    {
        REQUIRE(engine.pause(Deck::a));
        REQUIRE(engine.play(Deck::a));
    }
    SECTION("seek") { REQUIRE(engine.seek(Deck::a, 0.)); }
    SECTION("new track")
    {
        REQUIRE(engine.pause(Deck::a));
        REQUIRE(engine.load(Deck::a, testTrack()));
        REQUIRE(engine.play(Deck::a));
    }
    SECTION("disconnect")
    {
        engine.disconnect();
        REQUIRE(engine.prepare(48000));
        REQUIRE(!engine.snapshot().decks[0].playRequested);
        REQUIRE(engine.play(Deck::a));
    }
    const auto view = block(engine, 128);
    REQUIRE(!view.reversing);
    CHECK(view.positionSeconds == Catch::Approx(128. / 48000.));
}

namespace
{
void reverseLoop(double rate, int frames, bool lock)
{
    Engine engine;
    REQUIRE(engine.prepare(rate));
    auto track = testTrack();
    std::fill_n(track->left.begin() + 12001, 321, 0.F);
    std::fill_n(track->right.begin() + 12001, 321, 0.F);
    const auto loaded = engine.load(Deck::a, std::move(track));
    REQUIRE(loaded);
    constexpr double start = 12000.75 / 48000., end = 12321.75 / 48000.;
    REQUIRE(engine.setPerformance(
        Deck::a,
        {.speed = 1.25F, .loopStart = start, .loopEnd = end, .loop = true, .keyLock = lock}));
    REQUIRE(engine.seek(Deck::a, start));
    REQUIRE(engine.play(Deck::a));
    REQUIRE(engine.setReverse(Deck::a, true));
    std::array<float, 512> l{}, r{};
    constexpr std::array<float, 512> silence{};
    for (int i = 1; i <= 48; ++i)
    {
        engine.render(l.data(), r.data(), frames);
        const auto view = engine.snapshot().decks[0];
        const auto expected = loopPosition(start - 1.25 * i * frames / rate, start, end);
        REQUIRE(view.reversing);
        REQUIRE(view.positionSeconds >= start);
        REQUIRE(view.positionSeconds < end);
        REQUIRE(std::abs(std::remainder(view.positionSeconds - expected, end - start)) < 1.e-9);
        REQUIRE(l == silence);
        REQUIRE(r == silence);
    }
}
} // namespace
TEST_CASE("Sustained reverse follows pitch and never reads across a fractional loop", "[reverse]")
{
    for (double rate : {44100., 48000., 88200.})
        for (int frames : {128, 256, 512})
            for (bool locked : {false, true})
                reverseLoop(rate, frames, locked);
}

TEST_CASE("Jog and reverse in one block respect the last gesture", "[reverse]")
{
    Engine engine;
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.load(Deck::a, testTrack()));
    REQUIRE(engine.play(Deck::a));
    block(engine, 128);
    SECTION("jog then reverse")
    {
        REQUIRE(engine.jog(Deck::a, .5));
        REQUIRE(engine.setReverse(Deck::a, true));
        const auto view = block(engine, 128);
        CHECK(view.reversing);
        CHECK(view.positionSeconds == Catch::Approx(.5 - 128. / 48000.));
    }
    SECTION("reverse then jog")
    {
        REQUIRE(engine.setReverse(Deck::a, true));
        REQUIRE(engine.jog(Deck::a, .5));
        const auto view = block(engine, 128);
        CHECK(!view.reversing);
        CHECK(view.positionSeconds == Catch::Approx(.5 + 128. / 48000.));
    }
    SECTION("stale reverse release after a new spin")
    {
        REQUIRE(engine.setReverse(Deck::a, true));
        block(engine, 32);
        REQUIRE(engine.updateSpin(Deck::a, 2.F));
        REQUIRE(engine.setReverse(Deck::a, false));
        const auto view = block(engine, 32);
        CHECK(!view.reversing);
        CHECK(view.spinning);
    }
}

TEST_CASE("Loop entry respects the direction at its exact place in the command queue", "[reverse]")
{
    Engine engine;
    REQUIRE(engine.prepare(48000));
    REQUIRE_FALSE(engine.returnToLoop(Deck::count));
    REQUIRE_FALSE(engine.returnToLoop(Deck::a));
    REQUIRE(engine.load(Deck::a, testTrack()));
    REQUIRE(engine.seek(Deck::a, .9));
    REQUIRE(engine.setPerformance(Deck::a, {.speed = 1.1F}));
    REQUIRE(engine.play(Deck::a));
    block(engine, 128);
    REQUIRE_FALSE(engine.returnToLoop(Deck::a));
    constexpr double first = 12000.75, past = 32541.75;
    REQUIRE(engine.setPerformance(
        Deck::a,
        {.speed = 1.1F, .loopStart = first / 48000., .loopEnd = past / 48000., .loop = true}));
    REQUIRE(engine.setReverse(Deck::a, true));
    SECTION("same burst") {}
    SECTION("earlier block") { REQUIRE(block(engine, 256).reversing); }
    SECTION("release before recall")
    {
        REQUIRE(engine.setReverse(Deck::a, false));
        REQUIRE(engine.returnToLoop(Deck::a));
        const auto deck = block(engine, 128);
        CHECK_FALSE(deck.reversing);
        CHECK(deck.positionSeconds * 48000. == Catch::Approx(first + 128 * 1.1F));
        return;
    }
    SECTION("manual seek before recall")
    {
        REQUIRE(engine.seek(Deck::a, .5));
        REQUIRE(engine.returnToLoop(Deck::a));
        CHECK_FALSE(block(engine, 128).reversing);
        return;
    }
    SECTION("pause prevents stale reverse")
    {
        REQUIRE(engine.pause(Deck::a));
        REQUIRE(engine.returnToLoop(Deck::a));
        const auto deck = block(engine, 128);
        CHECK_FALSE(deck.reversing);
        CHECK(deck.state == State::paused);
        CHECK(deck.positionSeconds * 48000. == Catch::Approx(first));
        return;
    }
    REQUIRE(engine.returnToLoop(Deck::a));
    const auto deck = block(engine, 128);
    CHECK(deck.reversing);
    CHECK(deck.positionSeconds * 48000. == Catch::Approx(std::floor(past) - 128 * 1.1F));
    REQUIRE(engine.returnToLoop(Deck::a));
    REQUIRE(engine.setReverse(Deck::a, false));
    CHECK_FALSE(block(engine, 128).reversing);
}

TEST_CASE("Full transport cannot trap reverse when a loop entry is rejected", "[reverse]")
{
    Engine engine;
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.load(Deck::a, testTrack()));
    REQUIRE(engine.play(Deck::a));
    REQUIRE(engine.setPerformance(Deck::a, {.loopStart = .1, .loopEnd = .5, .loop = true}));
    REQUIRE(engine.setReverse(Deck::a, true));
    REQUIRE(block(engine, 128).reversing);
    for (int i = 0; i < 32; ++i)
        REQUIRE(engine.returnToLoop(Deck::a));
    REQUIRE_FALSE(engine.returnToLoop(Deck::a));
    REQUIRE(engine.setReverse(Deck::a, false));
    CHECK_FALSE(block(engine, 128).reversing);
}
} // namespace dj::audio
