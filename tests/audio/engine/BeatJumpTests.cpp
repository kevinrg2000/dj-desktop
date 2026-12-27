#include "audio/engine/Engine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <limits>
#include <thread>

namespace dj::audio
{
namespace
{
constexpr auto kDeck = Deck::a;
constexpr std::uint64_t kGeneration = 7;
const grid::BeatGrid kFixed{12000};

auto silentSource(int rate = 48000) -> std::unique_ptr<Track>
{
    auto track = std::make_unique<Track>();
    track->sampleRateHz = rate;
    track->left.resize(static_cast<std::size_t>(rate) * 6);
    track->right.resize(track->left.size());
    return track;
}

auto measured() -> grid::BeatGrid
{
    using Frames = std::vector<std::int64_t>;
    return {12000, 0, std::make_shared<const Frames>(Frames{0, 24000, 43200, 72000, 96000})};
}

struct JumpRig
{
    Engine engine;
    std::array<float, 480> left{}, right{};

    explicit JumpRig(int rate = 48000)
    {
        REQUIRE(engine.load(kDeck, silentSource(rate), {kGeneration, 0}));
        REQUIRE(engine.prepare(48000));
    }

    void jump(int beats, const grid::BeatGrid &timing = kFixed)
    {
        REQUIRE(engine.beatJump(kDeck, kGeneration, beats, timing));
    }

    auto render() -> DeckSnapshot
    {
        engine.render(left.data(), right.data(), 480);
        return engine.snapshot().decks.front();
    }
};
} // namespace

TEST_CASE("Beat Jump follows earlier commands at the block boundary and preserves reverse speed")
{
    JumpRig rig{44100};
    REQUIRE(rig.engine.setPerformance(kDeck, {.speed = 1.25F}));
    REQUIRE(rig.engine.seek(kDeck, 1.125));
    REQUIRE(rig.engine.play(kDeck));
    REQUIRE(rig.engine.setReverse(kDeck, true));
    rig.jump(4);
    rig.jump(-2);
    rig.jump(1);
    const auto before = rig.engine.snapshot().decks[0];
    CHECK(before.positionSeconds == 0.);
    CHECK(before.commandPending);
    const auto after = rig.render();
    CHECK(after.state == State::playing);
    CHECK(after.reversing);
    CHECK(after.positionSeconds == Catch::Approx(2.625 - .0125));
    rig.jump(-1);
    CHECK(rig.render().positionSeconds == Catch::Approx(after.positionSeconds - .5125));
    CHECK(rig.engine.snapshot().decks[1].state == State::empty);
}

TEST_CASE("Beat Jump preserves fractional phase on measured beats and uses source BPM beyond them")
{
    JumpRig rig;
    const auto timing = measured();
    REQUIRE(rig.engine.seek(kDeck, .25));
    rig.jump(1, timing);
    auto result = rig.render();
    CHECK(result.state == State::paused);
    CHECK(result.positionSeconds == Catch::Approx(.7));
    rig.jump(1, timing);
    CHECK(rig.render().positionSeconds == Catch::Approx(1.2));
    rig.jump(-2, timing);
    CHECK(rig.render().positionSeconds == Catch::Approx(.25));
    rig.jump(4, timing);
    CHECK(rig.render().positionSeconds == Catch::Approx(2.25));
    rig.jump(-8, timing);
    CHECK(rig.render().positionSeconds == 0.);
    rig.jump(8);
    rig.jump(8);
    result = rig.render();
    CHECK(result.positionSeconds == Catch::Approx(result.durationSeconds - 1. / 48000.));
    CHECK(result.state == State::paused);
}

TEST_CASE("Beat Jump wraps in measured beats across both ends of the current loop")
{
    JumpRig rig;
    const auto timing = measured();
    REQUIRE(rig.engine.seek(kDeck, 1.2));
    REQUIRE(rig.engine.setPerformance(kDeck, {.loopStart = .5, .loopEnd = 1.5, .loop = true}));
    rig.jump(1, timing);
    CHECK(rig.render().positionSeconds == Catch::Approx(.7));
    rig.jump(-1, timing);
    const auto position = rig.render().positionSeconds;
    CHECK(position == Catch::Approx(1.2));
    rig.jump(8, timing);
    CHECK(rig.render().positionSeconds == position);
    REQUIRE(rig.engine.seek(kDeck, .9));
    rig.jump(1, timing);
    CHECK(rig.render().positionSeconds == Catch::Approx(.5));
    REQUIRE(rig.engine.returnToLoop(kDeck));
    REQUIRE(rig.engine.play(kDeck));
    REQUIRE(rig.engine.setReverse(kDeck, true));
    rig.jump(-1, timing);
    const auto reverse = rig.render();
    CHECK(reverse.reversing);
    CHECK(reverse.positionSeconds == Catch::Approx(.89));
}

TEST_CASE("Beat Jump applies a fixed tempo consistently when only part of a loop is measured")
{
    JumpRig rig;
    REQUIRE(rig.engine.setPerformance(kDeck, {.loopStart = .75, .loopEnd = 2.25, .loop = true}));
    REQUIRE(rig.engine.seek(kDeck, 1.25));
    rig.jump(-2, measured());
    CHECK(rig.render().positionSeconds == Catch::Approx(1.75));
    rig.jump(1);
    CHECK(rig.render().positionSeconds == Catch::Approx(.75));
}

TEST_CASE("Beat Jump keeps a whole turn at IN even if OUT rounds up")
{
    JumpRig rig;
    REQUIRE(rig.engine.setPerformance(
        kDeck, {.loopStart = 1.25, .loopEnd = std::nextafter(1.75, 2.), .loop = true}));
    REQUIRE(rig.engine.returnToLoop(kDeck));
    rig.jump(1);
    CHECK(rig.render().positionSeconds == 1.25);
    rig.jump(-8);
    CHECK(rig.render().positionSeconds == 1.25);
}

TEST_CASE("Beat Jump does not restart a finished track and can step back into pause")
{
    JumpRig rig;
    REQUIRE(rig.engine.seek(kDeck, 6.));
    rig.jump(1);
    const auto ended = rig.render();
    CHECK(ended.state == State::ended);
    CHECK(ended.positionSeconds == 6.);
    rig.jump(-1);
    const auto returned = rig.render();
    CHECK(returned.state == State::paused);
    CHECK(returned.positionSeconds == 5.5);
}

TEST_CASE("Beat Jump rejects invalid inputs, stale maps and changes during loading")
{
    JumpRig rig;
    CHECK_FALSE(rig.engine.beatJump(Deck::count, kGeneration, 1, kFixed));
    CHECK_FALSE(rig.engine.beatJump(Deck::b, kGeneration, 1, kFixed));
    CHECK_FALSE(rig.engine.beatJump(kDeck, 0, 1, kFixed));
    for (const int beats : {std::numeric_limits<int>::min(), -9, -3, 0, 3, 16})
        CHECK_FALSE(rig.engine.beatJump(kDeck, kGeneration, beats, kFixed));
    for (const int tempo : {0, grid::kMinBpm100 - 1, grid::kMaxBpm100 + 1})
        CHECK_FALSE(rig.engine.beatJump(kDeck, kGeneration, 1, {tempo}));
    rig.jump(1);
    REQUIRE(rig.engine.load(kDeck, silentSource(), {kGeneration + 1}));
    CHECK_FALSE(rig.engine.beatJump(kDeck, kGeneration, 1, kFixed));
    CHECK_FALSE(rig.engine.beatJump(kDeck, kGeneration + 1, 1, kFixed));
    CHECK(rig.render().positionSeconds == 0.);
    CHECK_FALSE(rig.engine.beatJump(kDeck, kGeneration, 1, kFixed));
    CHECK(rig.engine.beatJump(kDeck, kGeneration + 1, 1, kFixed));
}

TEST_CASE("Beat Jump preserves all 32 accepted taps, reserves pause and reclaims maps on control")
{
    JumpRig rig;
    REQUIRE(rig.engine.play(kDeck));
    const auto before = rig.render().positionSeconds;
    REQUIRE(rig.engine.setPerformance(kDeck, {.loopStart = 0., .loopEnd = 1.5, .loop = true}));
    std::weak_ptr<const std::vector<std::int64_t>> map;
    {
        const auto timing = measured();
        map = timing.beatFrames;
        for (int i = 0; i < 32; ++i)
            rig.jump(1, timing);
        CHECK_FALSE(rig.engine.beatJump(kDeck, kGeneration, 1, timing));
    }
    REQUIRE(rig.engine.pause(kDeck));
    std::thread consumer([&] { rig.engine.render(rig.left.data(), rig.right.data(), 480); });
    consumer.join();
    CHECK_FALSE(map.expired());
    const auto result = rig.engine.snapshot().decks[0];
    CHECK(map.expired());
    CHECK_FALSE(result.commandPending);
    CHECK(result.state == State::paused);
    CHECK(result.positionSeconds == Catch::Approx(.9 + before * .6 / .5));
    rig.jump(1, measured());
    CHECK(rig.render().positionSeconds == Catch::Approx(before));
}
} // namespace dj::audio
