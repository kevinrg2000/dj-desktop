#include "audio/engine/Engine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <barrier>
#include <cmath>
#include <cstddef>
#include <functional>
#include <memory>
#include <span>
#include <thread>
#include <utility>
#include <vector>

namespace dj::audio
{
namespace
{
struct LoopSource
{
    int rate, begin, frames;
    bool reverse, locked;

    [[nodiscard]] auto track() const -> std::unique_ptr<Track>
    {
        auto source = std::make_unique<Track>();
        source->sampleRateHz = rate;
        source->left.resize(static_cast<std::size_t>(begin + frames + rate / 10), -.5F);
        source->right.resize(source->left.size(), .5F);
        return source;
    }

    [[nodiscard]] auto time(int frame) const -> double { return static_cast<double>(frame) / rate; }

    [[nodiscard]] auto index(int inPlaybackOrder) const -> std::size_t
    {
        return static_cast<std::size_t>(begin +
                                        (reverse ? frames - 1 - inPlaybackOrder : inPlaybackOrder));
    }
};

auto renderLoop(const LoopSource &loop, std::unique_ptr<Track> track, int count)
    -> std::vector<float>
{
    Engine engine;
    constexpr auto deck = Deck::a;
    const auto loaded = engine.load(deck, std::move(track));
    REQUIRE(loaded);
    REQUIRE(engine.setCrossfader(0.F));
    REQUIRE(engine.setPerformance(deck, {.speed = 1.F,
                                         .loopStart = loop.time(loop.begin),
                                         .loopEnd = loop.time(loop.begin + loop.frames),
                                         .loop = true,
                                         .keyLock = loop.locked}));
    REQUIRE(engine.prepare(loop.rate));
    REQUIRE(engine.seek(deck, loop.time(static_cast<int>(loop.index(0)))));
    REQUIRE(engine.play(deck));
    if (loop.reverse)
        REQUIRE(engine.setReverse(deck, true));

    std::vector<float> left(static_cast<std::size_t>(count)), right(left.size());
    for (int rendered = 0; rendered < count; rendered += 256)
        engine.render(left.data() + rendered, right.data() + rendered,
                      std::min(256, count - rendered));
    const auto state = engine.snapshot().decks[0];
    REQUIRE(state.state == State::playing);
    REQUIRE(state.reversing == loop.reverse);
    CHECK(std::ranges::all_of(left, [](float sample) { return std::isfinite(sample); }));
    CHECK(std::ranges::equal(left, right, [](float l, float r) { return l == -r; }));
    return left;
}

void checkAttack(const LoopSource &loop, int location)
{
    const auto &[rate, begin, frames, reverse, locked] = loop;
    CAPTURE(rate, begin, frames, reverse, locked, location);
    auto track = loop.track();
    constexpr float peak = .85F;
    for (int i = 0; i < frames; ++i)
    {
        const auto sample = i == location ? peak : 0.F;
        track->left[loop.index(i)] = sample;
        track->right[loop.index(i)] = -sample;
    }
    const auto warmTurns = (rate / 10 + frames - 1) / frames;
    constexpr int observedTurns = 8;
    const auto output = renderLoop(loop, std::move(track), (warmTurns + observedTurns) * frames);
    for (int turn = warmTurns; turn < warmTurns + observedTurns; ++turn)
    {
        CAPTURE(turn);
        const auto period = std::span{output}.subspan(static_cast<std::size_t>(turn * frames),
                                                      static_cast<std::size_t>(frames));
        const auto attack = static_cast<std::size_t>(location);
        CHECK(period[attack] >= .95F * peak);
        double largestResidue{};
        for (std::size_t i = 0; i < period.size(); ++i)
            if (i != attack)
                largestResidue = std::max(largestResidue, std::abs(static_cast<double>(period[i])));
        CHECK(largestResidue <= 1.e-5);
    }
}

void checkSustainedStep(const LoopSource &loop)
{
    const auto &[rate, begin, frames, reverse, locked] = loop;
    CAPTURE(rate, begin, frames, reverse, locked);
    auto track = loop.track();
    constexpr float first = .2F, last = .7F;
    for (int i = 0; i < frames; ++i)
    {
        const auto sample = i < frames / 2 ? first : last;
        track->left[loop.index(i)] = sample;
        track->right[loop.index(i)] = -sample;
    }
    const auto output = renderLoop(loop, std::move(track), 3 * frames);
    const auto seam = static_cast<std::size_t>(2 * frames);
    const auto settled = seam + static_cast<std::size_t>(rate / 100);
    CHECK(std::abs(output[seam - 1] - last) <= 1.e-5);
    CHECK(output[seam] > first + .9F * (last - first));
    CHECK(output[seam] < last);
    CHECK(std::abs(output[settled] - first) <= 1.e-5);
    CHECK(std::is_sorted(output.begin() + static_cast<std::ptrdiff_t>(seam),
                         output.begin() + static_cast<std::ptrdiff_t>(settled), std::greater{}));
}
} // namespace

TEST_CASE("Loop seam preserves isolated attacks and their following silence", "[loop-seam]")
{
    for (const auto rate : {44100, 48000})
        for (const auto frames : {rate / 80, rate / 10})
            for (const auto reverse : {false, true})
                for (const auto locked : {false, true})
                    for (const auto attack : {0, 1, frames - 2, frames - 1})
                        checkAttack({rate, rate / 10, frames, reverse, locked}, attack);
}

TEST_CASE("Loop seam keeps the crossfade between sustained levels", "[loop-seam]")
{
    for (const auto rate : {44100, 48000})
        for (const auto reverse : {false, true})
            for (const auto locked : {false, true})
                checkSustainedStep({rate, rate / 10, rate / 10, reverse, locked});
}
TEST_CASE("Hot Cue changes loop and position at the same boundary or rejects both", "[hot-loop]")
{
    for (const auto rate : {44100, 48000})
    {
        CAPTURE(rate);
        const LoopSource source{rate, rate / 10, rate / 10, false, false};
        constexpr auto deck = Deck::a;
        Engine engine;
        REQUIRE(engine.load(deck, source.track(), {.generation = 12}));
        REQUIRE(engine.prepare(rate));
        REQUIRE(engine.setPerformance(deck, {.loopStart = .1, .loopEnd = .2, .loop = true}));
        std::array<float, 128> left{}, right{};
        auto block = [&]
        {
            engine.render(left.data(), right.data(), 128);
            return engine.snapshot().decks[0];
        };
        REQUIRE(block().confirmedLoop);
        const LoopBounds moved{.02, .12};
        CHECK_FALSE(engine.recallHotCue(deck, 11, .02, moved));
        CHECK_FALSE(engine.recallHotCue(deck, 12, .02, LoopBounds{.02, .31}));
        CHECK_FALSE(engine.recallHotCue(deck, 12, .02, LoopBounds{.02, .02}));
        CHECK_FALSE(engine.recallHotCue(deck, 12, .03, moved));
        CHECK_FALSE(engine.recallHotCue(deck, 12, -1., {}));
        for (int n = 0; n < 32; ++n)
            REQUIRE(engine.seek(deck, .15));
        CHECK_FALSE(engine.recallHotCue(deck, 12, .02, moved));
        CHECK_FALSE(engine.recallHotCue(deck, 12, .02, {}));
        const auto retained = block();
        REQUIRE(retained.confirmedLoop);
        CHECK(retained.confirmedLoop->start == .1);
        CHECK(std::abs(retained.positionSeconds - .15) < 1.e-8);

        REQUIRE(engine.recallHotCue(deck, 12, .02, moved));
        REQUIRE(engine.play(deck));
        const auto playing = block();
        REQUIRE(playing.confirmedLoop);
        CHECK(std::abs(playing.confirmedLoop->end - .12) < 1.e-8);
        CHECK(std::abs(playing.positionSeconds - .02 - source.time(128)) < 1.e-8);
        REQUIRE(engine.setReverse(deck, true));
        REQUIRE(engine.recallHotCue(deck, 12, .1, LoopBounds{.1, .2}));
        const auto reversed = block();
        REQUIRE(reversed.reversing);
        REQUIRE(reversed.confirmedLoop);
        CHECK(std::abs(reversed.positionSeconds - .2 + source.time(129)) < 1.e-8);
        REQUIRE(engine.recallHotCue(deck, 12, .02, moved));
        REQUIRE(engine.recallHotCue(deck, 12, .23, {}));
        const auto free = block();
        CHECK_FALSE(free.confirmedLoop);
        CHECK(free.state == State::playing);
        CHECK(std::abs(free.positionSeconds - .23 - source.time(128)) < 1.e-8);
    }
}
TEST_CASE("Concurrent Hot Cues publish a paused position and matching interval together",
          "[hot-loop]")
{
    constexpr auto deck = Deck::a;
    const LoopSource source{48000, 4800, 4800, false, false};
    Engine engine;
    REQUIRE(engine.load(deck, source.track(), {.generation = 15, .pausedFrame = 4800}));
    REQUIRE(engine.setPerformance(deck, {.loopStart = .1, .loopEnd = .2, .loop = true}));
    REQUIRE(engine.prepare(source.rate));
    std::barrier sync(2);
    constexpr int iterations = 1000;
    std::thread audio(
        [&]
        {
            std::array<float, 128> left{}, right{};
            for (int n = 0; n < iterations; ++n)
            {
                sync.arrive_and_wait();
                engine.render(left.data(), right.data(), 128);
                sync.arrive_and_wait();
            }
        });
    bool consistent = true;
    for (int n = 0; n < iterations; ++n)
    {
        const auto target = n % 2 == 0 ? .0125 : .1525;
        sync.arrive_and_wait();
        const auto accepted =
            engine.recallHotCue(deck, 15, target, LoopBounds{target, target + .1});
        sync.arrive_and_wait();
        const auto observed = engine.snapshot().decks[0];
        consistent = consistent && accepted && observed.confirmedLoop &&
                     std::abs(observed.positionSeconds - observed.confirmedLoop->start) < 1.e-8 &&
                     observed.state == State::paused;
    }
    audio.join();
    REQUIRE(consistent);
}
} // namespace dj::audio
