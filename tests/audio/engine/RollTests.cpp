#include "audio/engine/Engine.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <thread>

namespace dj::audio
{
namespace
{
constexpr auto kDeck = Deck::a;
constexpr std::uint64_t kGeneration = 19;
const grid::BeatGrid kTiming{12000};

auto source(int rate = 48000) -> std::unique_ptr<Track>
{
    auto track = std::make_unique<Track>();
    track->sampleRateHz = rate;
    track->left.resize(static_cast<std::size_t>(rate) * 6);
    track->right.resize(track->left.size());
    return track;
}

struct RollRig
{
    Engine engine;
    std::vector<float> left, right;

    explicit RollRig(std::unique_ptr<Track> input = source(), int rate = 48000)
    {
        const auto loaded = engine.load(kDeck, std::move(input), {kGeneration});
        REQUIRE(loaded);
        REQUIRE(engine.setCrossfader(0.F));
        REQUIRE(engine.prepare(rate));
    }

    auto render(int frames) -> DeckSnapshot
    {
        left.resize(static_cast<std::size_t>(frames));
        right.resize(left.size());
        engine.render(left.data(), right.data(), frames);
        return engine.snapshot().decks[0];
    }

    void start(unsigned slot = 0, bool once = false, const grid::BeatGrid &grid = kTiming)
    {
        REQUIRE(engine.startRoll(kDeck, kGeneration, slot, grid, once));
    }
};
} // namespace

TEST_CASE("Roll repeats exactly two cycles in accessible mode at every pad length", "[roll]")
{
    CHECK(rollBeats(8) == 0.);
    for (unsigned slot = 0; slot < 8; ++slot)
    {
        CAPTURE(slot);
        const auto length = 750 << slot;
        REQUIRE(rollBeats(slot) == static_cast<double>(length) / 24000.);
        auto track = source();
        track->left[4800] = .75F;
        track->right[4800] = -.75F;
        RollRig rig{std::move(track)};
        REQUIRE(rig.engine.play(kDeck));
        rig.render(4800);
        rig.start(slot, true);
        CHECK_FALSE(rig.engine.snapshot().decks[0].rollSlot);
        const auto state = rig.render(2 * length - 1);
        REQUIRE(state.rollSlot == slot);
        CHECK(rig.left.front() == .75F);
        CHECK(rig.right[static_cast<std::size_t>(length)] == -.75F);
        CHECK(std::ranges::count(rig.left, .75F) == 2);
        const auto done = rig.render(1);
        CHECK_FALSE(done.rollSlot);
        CHECK(done.positionSeconds == Catch::Approx((4800. + 2 * length) / 48000.));
        CHECK(done.state == State::playing);
    }
}

TEST_CASE("A fractional Roll seam preserves the first impulse at 44.1 kHz", "[roll]")
{
    constexpr int rate = 44100, warm = rate / 50;
    constexpr float speed = 1.16F;
    constexpr double period = rate / (64. * speed);
    for (const auto reverse : {false, true})
    {
        auto track = source(rate);
        track->left[rate] = .85F;
        track->right[rate] = -.85F;
        RollRig rig{std::move(track), rate};
        REQUIRE(rig.engine.setPerformance(kDeck, {.speed = speed}));
        const auto travel = static_cast<double>(speed) * warm;
        REQUIRE(rig.engine.seek(kDeck, (rate + .08 + (reverse ? travel : -travel)) / rate));
        REQUIRE(rig.engine.play(kDeck));
        REQUIRE(rig.engine.setReverse(kDeck, reverse));
        rig.render(warm);
        rig.start();
        REQUIRE(rig.render(8000).rollSlot == 0U);
        for (int cycle = 4; cycle < 12; ++cycle)
        {
            const auto index = static_cast<std::size_t>(std::lround(period * cycle));
            CHECK(rig.left[index] > .3F);
            CHECK(rig.left[index] == -rig.right[index]);
        }
    }
}

TEST_CASE("A resampled Roll ends on the precise last frame of the second cycle", "[roll]")
{
    RollRig rig{source(32000), 44100};
    REQUIRE(rig.engine.play(kDeck));
    rig.render(1300);
    rig.start(3, true);
    CHECK(rig.render(11024).rollSlot == 3U);
    CHECK_FALSE(rig.render(1).rollSlot);
}

TEST_CASE("Roll keeps the duration of a full fractional loop with fewer whole samples", "[roll]")
{
    // 689.0625 frames per turn, with only 689 integer indices inside [IN, OUT).
    constexpr auto start = .100002;
    RollRig rig{source(44100), 44100};
    REQUIRE(rig.engine.setPerformance(
        kDeck, {.loopStart = start, .loopEnd = start + 1. / 64., .loop = true}));
    REQUIRE(rig.engine.play(kDeck));
    rig.render(512);
    rig.start(0, true);
    CHECK(rig.render(1378).rollSlot == 0U);
    CHECK_FALSE(rig.render(1).rollSlot);
}

TEST_CASE("Release returns to the moving playhead and fades across a discontinuity", "[roll]")
{
    auto track = source();
    std::fill_n(track->left.begin(), 5550, .75F);
    std::fill(track->left.begin() + 5550, track->left.end(), -.75F);
    RollRig rig{std::move(track)};
    REQUIRE(rig.engine.play(kDeck));
    rig.render(4800);
    rig.start();
    const auto held = rig.render(96000);
    CHECK(held.rollSlot == 0U);
    CHECK(held.positionSeconds == Catch::Approx(2.1));
    CHECK(
        std::ranges::all_of(rig.left, [](float value) { return std::abs(value - .75F) < 1.e-6F; }));
    REQUIRE(rig.engine.stopRoll(kDeck));
    const auto after = rig.render(480);
    CHECK_FALSE(after.rollSlot);
    CHECK(after.positionSeconds == Catch::Approx(2.11));
    CHECK(rig.left.front() > .74F);
    CHECK(rig.left.back() == -.75F);
    for (std::size_t i = 1; i < rig.left.size(); ++i)
        REQUIRE(std::abs(rig.left[i] - rig.left[i - 1]) < .01F);
}

TEST_CASE("Nested Roll crosses either loop edge without reading outside, including Key", "[roll]")
{
    constexpr int in = 12000, out = 24000;
    for (const auto reverse : {false, true})
        for (const auto key : {false, true})
        {
            CAPTURE(reverse, key);
            auto track = source();
            std::ranges::fill(track->left, -.9F);
            std::fill_n(track->left.begin() + in, out - in, .25F);
            std::fill_n(track->left.begin() + in, 3000, .5F);
            RollRig rig{std::move(track)};
            REQUIRE(rig.engine.setPerformance(
                kDeck, {.loopStart = .25, .loopEnd = .5, .loop = true, .keyLock = key}));
            REQUIRE(rig.engine.seek(kDeck, reverse ? .28125 : .46875));
            REQUIRE(rig.engine.play(kDeck));
            REQUIRE(rig.engine.setReverse(kDeck, reverse));
            rig.start(2);
            const auto held = rig.render(4 * (out - in) + 3000);
            CHECK(held.rollSlot == 2U);
            CHECK(held.reversing == reverse);
            CHECK(held.positionSeconds == Catch::Approx(reverse ? .46875 : .28125));
            CHECK(rig.left[600] == (reverse ? .5F : .25F));
            CHECK(rig.left[2100] == (reverse ? .25F : .5F));
            CHECK(rig.left[3600] == rig.left[600]);
            CHECK(std::ranges::all_of(rig.left, [](float v) { return v >= 0.F && v <= .500001F; }));
            REQUIRE(rig.engine.stopRoll(kDeck));
            const auto after = rig.render(12000);
            CHECK_FALSE(after.rollSlot);
            CHECK(after.positionSeconds == Catch::Approx(held.positionSeconds));
            CHECK(after.reversing == reverse);
        }
}

TEST_CASE("Measured Roll wraps in beat coordinates and rejects spans larger than the loop",
          "[roll]")
{
    const grid::BeatGrid grid{12000, 0,
                              std::make_shared<const std::vector<std::int64_t>>(
                                  std::vector<std::int64_t>{0, 24000, 43200, 72000, 96000})};
    RollRig rig;
    REQUIRE(rig.engine.setPerformance(kDeck, {.loopStart = .5, .loopEnd = 1.5, .loop = true}));
    REQUIRE(rig.engine.play(kDeck));
    for (const auto reverse : {false, true})
    {
        REQUIRE(rig.engine.seek(kDeck, reverse ? .7 : 1.2));
        REQUIRE(rig.engine.setReverse(kDeck, reverse));
        rig.start(5, true, grid);
        CHECK(rig.render(47999).rollSlot == 5U);
        CHECK_FALSE(rig.render(1).rollSlot);
    }
    REQUIRE(rig.engine.setPerformance(kDeck, {.loopStart = .5, .loopEnd = .9, .loop = true}));
    rig.start(5, true, grid);
    CHECK(rig.render(38399).rollSlot == 5U);
    CHECK_FALSE(rig.render(1).rollSlot);
    CHECK_FALSE(rig.engine.startRoll(kDeck, kGeneration, 5, kTiming));
    CHECK_FALSE(rig.engine.startRoll(kDeck, kGeneration, 6, grid));
    CHECK_FALSE(rig.render(1).rollSlot);
}

TEST_CASE("Roll slip matches an independent transport through pitch ramps and rate changes",
          "[roll]")
{
    for (const auto reverse : {false, true})
    {
        RollRig rig{source(44100)};
        REQUIRE(rig.engine.load(Deck::b, source(44100), {kGeneration + 1}));
        for (const auto deck : {kDeck, Deck::b})
        {
            REQUIRE(rig.engine.seek(deck, 2.));
            REQUIRE(rig.engine.play(deck));
            REQUIRE(rig.engine.setReverse(deck, reverse));
        }
        rig.render(512);
        rig.start(2);
        for (const auto speed : {.84F, 1.16F, .92F, 1.F})
        {
            for (const auto deck : {kDeck, Deck::b})
                REQUIRE(rig.engine.setPerformance(deck, {.speed = speed, .keyLock = true}));
            for (const auto block : {128, 256, 512, 4096})
            {
                const auto a = rig.render(block);
                const auto b = rig.engine.snapshot().decks[1];
                CHECK(a.rollSlot == 2U);
                CHECK_FALSE(b.rollSlot);
                CHECK(a.positionSeconds == b.positionSeconds);
            }
        }
    }
}

TEST_CASE("Roll starts respect generation and play state and cannot survive transport changes",
          "[roll]")
{
    RollRig rig;
    auto &engine = rig.engine;
    CHECK_FALSE(engine.startRoll(Deck::count, kGeneration, 0, kTiming));
    CHECK_FALSE(engine.stopRoll(Deck::b));
    CHECK_FALSE(engine.startRoll(kDeck, kGeneration, 0, kTiming));
    REQUIRE(engine.play(kDeck));
    rig.render(2000);
    for (const auto bpm : {0, 2999, 30001})
        CHECK_FALSE(engine.startRoll(kDeck, kGeneration, 0, {bpm}));
    CHECK_FALSE(engine.startRoll(kDeck, kGeneration, 8, kTiming));
    rig.start();
    rig.start(4);
    CHECK(rig.render(480).rollSlot == 4U);
    CHECK_FALSE(engine.startRoll(kDeck, kGeneration + 1, 1, kTiming));
    CHECK(rig.render(480).rollSlot == 4U);
    REQUIRE(engine.seek(kDeck, 1.));
    CHECK_FALSE(rig.render(480).rollSlot);
    rig.start();
    REQUIRE(engine.pause(kDeck));
    REQUIRE(engine.play(kDeck));
    CHECK_FALSE(rig.render(480).rollSlot);
    rig.start();
    REQUIRE(engine.updateSpin(kDeck, .5F));
    CHECK_FALSE(rig.render(480).rollSlot);
    CHECK_FALSE(engine.startRoll(kDeck, kGeneration, 0, kTiming));
    REQUIRE(engine.cancelSpin(kDeck));
    rig.render(480);
    rig.start();
    engine.render(nullptr, rig.right.data(), 480);
    CHECK_FALSE(rig.render(480).rollSlot);
    rig.start();
    REQUIRE(engine.load(kDeck, source(), {kGeneration + 1, {}, true}));
    CHECK_FALSE(engine.startRoll(kDeck, kGeneration, 0, kTiming));
    const auto replaced = rig.render(480);
    CHECK_FALSE(replaced.rollSlot);
    CHECK(replaced.state == State::paused);
    CHECK(replaced.loadGeneration == kGeneration + 1);
    REQUIRE(engine.play(kDeck));
    REQUIRE(engine.startRoll(kDeck, kGeneration + 1, 0, kTiming));
    CHECK(rig.render(480).rollSlot == 0U);
    engine.disconnect();
    CHECK_FALSE(engine.snapshot().decks[0].rollSlot);
    CHECK(engine.snapshot().decks[0].state == State::paused);
}

TEST_CASE("Roll cannot outlive its track or a change to the active loop", "[roll]")
{
    RollRig rig;
    REQUIRE(rig.engine.play(kDeck));
    rig.start();
    REQUIRE(rig.engine.setPerformance(kDeck, {.loopStart = 1., .loopEnd = 2., .loop = true}));
    CHECK_FALSE(rig.render(480).rollSlot);
    rig.start();
    CHECK(rig.render(480).rollSlot == 0U);
    REQUIRE(rig.engine.setPerformance(kDeck, {}));
    CHECK_FALSE(rig.render(480).rollSlot);
    REQUIRE(rig.engine.seek(kDeck, 5.99));
    rig.start();
    const auto end = rig.render(960);
    CHECK_FALSE(end.rollSlot);
    CHECK(end.state == State::ended);
    CHECK(end.positionSeconds == 6.);
}

TEST_CASE("Roll release bypasses a full ring and the producer retires measured maps", "[roll]")
{
    RollRig rig;
    REQUIRE(rig.engine.play(kDeck));
    rig.render(480);
    using Frames = std::vector<std::int64_t>;
    std::weak_ptr<const Frames> map;
    {
        const grid::BeatGrid grid{12000, 0,
                                  std::make_shared<const Frames>(Frames{0, 24000, 43200, 72000})};
        map = grid.beatFrames;
        for (unsigned i = 0; i < 32; ++i)
            rig.start(i % 8, false, grid);
        CHECK_FALSE(rig.engine.startRoll(kDeck, kGeneration, 0, grid));
        REQUIRE(rig.engine.stopRoll(kDeck));
    }
    std::thread render([&] { rig.engine.render(rig.left.data(), rig.right.data(), 480); });
    render.join();
    CHECK_FALSE(map.expired());
    CHECK_FALSE(rig.engine.snapshot().decks[0].rollSlot);
    CHECK(map.expired());
    rig.start(2);
    CHECK(rig.render(480).rollSlot == 2U);
    REQUIRE(rig.engine.stopRoll(kDeck));
    rig.start(1);
    CHECK(rig.render(480).rollSlot == 1U);
}
} // namespace dj::audio
