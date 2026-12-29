#include "audio/engine/Engine.h"
#include "audio/engine/Mixer.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <limits>
#include <thread>

namespace dj::audio
{
namespace
{
auto silent(std::size_t frames = 48000, double rate = 48000.0) -> std::unique_ptr<Track>
{
    auto track = std::make_unique<Track>();
    track->sampleRateHz = rate;
    track->left.resize(frames);
    track->right.resize(frames);
    return track;
}

struct Block
{
    std::array<float, 512> left{};
    std::array<float, 512> right{};

    void render(Engine &engine, int frames = 480)
    {
        engine.render(left.data(), right.data(), frames);
    }
};

constexpr auto kNan = std::numeric_limits<double>::quiet_NaN();
constexpr auto kInfinity = std::numeric_limits<float>::infinity();
} // namespace

TEST_CASE("Without a device the decks are editable but always silent")
{
    Engine engine;
    CHECK_FALSE(engine.snapshot().connected);
    CHECK_FALSE(engine.play(Deck::a));
    CHECK_FALSE(engine.pause(Deck::b));
    CHECK_FALSE(engine.seek(Deck::a, 0.0));
    REQUIRE(engine.load(Deck::a, silent()));
    REQUIRE(engine.seek(Deck::a, 0.5));
    REQUIRE(engine.setLevel(Deck::a, 0.45F));
    REQUIRE(engine.setCrossfader(0.75F));
    CHECK_FALSE(engine.play(Deck::a));
    const auto snapshot = engine.snapshot();
    CHECK(snapshot.decks[0].state == State::ready);
    CHECK(snapshot.decks[0].positionSeconds == 0.5);
    CHECK(snapshot.decks[0].level == 0.45F);
    CHECK(snapshot.crossfader == 0.75F);
    Block block;
    block.left.fill(kInfinity);
    block.right.fill(kInfinity);
    block.render(engine, 512);
    CHECK(std::ranges::all_of(block.left, [](float sample) { return sample == 0.0F; }));
    CHECK(std::ranges::all_of(block.right, [](float sample) { return sample == 0.0F; }));
    REQUIRE(engine.unload(Deck::a));
    CHECK(engine.snapshot().decks[0].state == State::empty);
    CHECK(engine.snapshot().clockFrames == 0);
}

TEST_CASE("Invalid buffers, commands and output configurations fail safely")
{
    Engine engine;
    CHECK_FALSE(engine.prepare(kNan));
    CHECK_FALSE(engine.prepare(kInfinity));
    CHECK_FALSE(engine.prepare(-1.0));
    CHECK_FALSE(engine.prepare(1.0e20));
    CHECK_FALSE(engine.load(Deck::a, nullptr));
    CHECK_FALSE(engine.load(Deck::a, silent(0)));
    CHECK_FALSE(engine.load(Deck::a, silent(8, kNan)));
    auto mono = silent(16);
    mono->right.clear();
    const auto acceptedMono = engine.load(Deck::a, std::move(mono));
    CHECK_FALSE(acceptedMono);
    constexpr auto invalidDeck = Deck::count;
    CHECK_FALSE(engine.load(invalidDeck, silent(8)));
    CHECK_FALSE(engine.setLevel(invalidDeck, 1.0F));
    CHECK_FALSE(engine.setLevel(Deck::a, kInfinity));
    CHECK_FALSE(engine.setCrossfader(-1.0F));
    CHECK_FALSE(engine.setCrossfader(std::numeric_limits<float>::quiet_NaN()));
    REQUIRE(engine.prepare(48000.0));
    REQUIRE(engine.load(Deck::b, silent(8)));
    CHECK_FALSE(engine.seek(Deck::b, kNan));
    Block block;
    block.render(engine, 0);
    engine.render(block.left.data(), nullptr, 128);
    engine.render(nullptr, block.right.data(), 128);
    CHECK(engine.snapshot().clockFrames == 0);
}

TEST_CASE("Independent transports advance only on block boundaries")
{
    Engine engine;
    Block block;
    REQUIRE(engine.prepare(48000.0));
    REQUIRE(engine.load(Deck::a, silent()));
    REQUIRE(engine.load(Deck::b, silent(44100, 44100.0)));
    REQUIRE(engine.play(Deck::a));
    REQUIRE(engine.play(Deck::b));
    CHECK_FALSE(engine.unload(Deck::a));
    CHECK(engine.snapshot().decks[0].state == State::empty);
    block.render(engine);
    const auto snapshot = engine.snapshot();
    CHECK(snapshot.clockFrames == 480);
    for (const auto &deck : snapshot.decks)
    {
        CHECK(deck.state == State::playing);
        CHECK(deck.durationSeconds == 1.0);
        CHECK(deck.positionSeconds == Catch::Approx(0.01));
    }
    CHECK_FALSE(engine.load(Deck::b, silent(8)));
    REQUIRE(engine.pause(Deck::a));
    REQUIRE(engine.seek(Deck::b, 0.75));
    block.render(engine);
    CHECK(engine.snapshot().decks[0].positionSeconds == Catch::Approx(0.01));
    CHECK(engine.snapshot().decks[1].positionSeconds == Catch::Approx(0.76));
    REQUIRE(engine.load(Deck::a, silent(24000)));
    CHECK_FALSE(engine.load(Deck::a, silent(24000)));
    block.render(engine);
    CHECK(engine.snapshot().decks[0].durationSeconds == 0.5);
    CHECK(engine.snapshot().decks[1].positionSeconds == Catch::Approx(0.77));
}

TEST_CASE("Pending edits are per deck and never alter the last confirmed state")
{
    Engine engine;
    Block block;
    REQUIRE(engine.load(Deck::a, silent()));
    CHECK_FALSE(engine.snapshot().decks[0].commandPending);
    REQUIRE(engine.prepare(48000.0));
    REQUIRE(engine.load(Deck::a, silent(24000)));
    const auto replacing = engine.snapshot();
    CHECK(replacing.decks[0].commandPending);
    CHECK(replacing.decks[0].durationSeconds == 1.0);
    CHECK_FALSE(replacing.decks[1].commandPending);
    REQUIRE(engine.play(Deck::a));
    REQUIRE(engine.seek(Deck::a, 0.25));
    REQUIRE(engine.pause(Deck::a));
    CHECK(engine.snapshot().decks[0].commandPending);
    CHECK(engine.snapshot().decks[0].state == State::ready);
    block.render(engine);
    const auto loaded = engine.snapshot().decks[0];
    CHECK_FALSE(loaded.commandPending);
    CHECK(loaded.state == State::paused);
    CHECK(loaded.durationSeconds == 0.5);
    CHECK(loaded.positionSeconds == 0.25);
    REQUIRE(engine.unload(Deck::a));
    CHECK(engine.snapshot().decks[0].commandPending);
    CHECK(engine.snapshot().decks[0].state == State::paused);
    block.render(engine);
    CHECK_FALSE(engine.snapshot().decks[0].commandPending);
    CHECK(engine.snapshot().decks[0].state == State::empty);
}

TEST_CASE("Partial final block ends exactly, and play from end restarts")
{
    Engine engine;
    Block block;
    REQUIRE(engine.load(Deck::a, silent(481)));
    REQUIRE(engine.prepare(48000.0));
    REQUIRE(engine.play(Deck::a));
    block.render(engine);
    CHECK(engine.snapshot().decks[0].state == State::playing);
    block.render(engine);
    const auto ended = engine.snapshot().decks[0];
    CHECK(ended.state == State::ended);
    CHECK(ended.positionSeconds == ended.durationSeconds);
    REQUIRE(engine.seek(Deck::a, -1.0));
    block.render(engine);
    CHECK(engine.snapshot().decks[0].positionSeconds == 0.0);
    CHECK(engine.snapshot().decks[0].state == State::paused);
    REQUIRE(engine.seek(Deck::a, 2.0));
    block.render(engine);
    CHECK(engine.snapshot().decks[0].state == State::ended);
    REQUIRE(engine.play(Deck::a));
    block.render(engine, 48);
    CHECK(engine.snapshot().decks[0].positionSeconds == Catch::Approx(0.001));
    CHECK(engine.snapshot().decks[0].state == State::playing);
}

TEST_CASE("A seek one output frame before a resampled end finishes within that frame")
{
    Engine engine;
    Block block;
    REQUIRE(engine.prepare(48000.0));
    REQUIRE(engine.load(Deck::a, silent(44100, 44100.0)));
    REQUIRE(engine.seek(Deck::a, 47999.0 / 48000.0));
    REQUIRE(engine.play(Deck::a));
    block.render(engine, 1);
    const auto deck = engine.snapshot().decks[0];
    CHECK(deck.state == State::ended);
    CHECK(deck.positionSeconds == 1.0);
}

TEST_CASE("Clearing a transition removes both its pending weight and prior value")
{
    detail::Transition transition;
    transition.next({1.0F, 1.0F});
    transition.start(4);
    CHECK(transition.next({}).left == 0.75F);
    transition.silence();
    CHECK(transition.next({}).left == 0.0F);
    transition.start(4);
    CHECK(transition.next({}).right == 0.0F);
}

TEST_CASE("Device changes cancel pending playback without losing position")
{
    Engine engine;
    Block block;
    REQUIRE(engine.prepare(48000.0));
    REQUIRE(engine.load(Deck::a, silent()));
    REQUIRE(engine.play(Deck::a));
    block.render(engine);
    REQUIRE(engine.play(Deck::a));
    engine.disconnect();
    const auto stopped = engine.snapshot();
    CHECK_FALSE(stopped.connected);
    CHECK(stopped.decks[0].state == State::paused);
    CHECK_FALSE(engine.play(Deck::a));
    REQUIRE(engine.prepare(44100.0));
    block.render(engine, 441);
    CHECK(engine.snapshot().decks[0].positionSeconds == stopped.decks[0].positionSeconds);
    REQUIRE(engine.play(Deck::a));
    block.render(engine, 441);
    CHECK(engine.snapshot().decks[0].positionSeconds == Catch::Approx(0.02));
}

TEST_CASE("Transport backpressure rejects excess commands and still coalesces gain")
{
    Engine engine;
    Block block;
    REQUIRE(engine.load(Deck::a, silent()));
    REQUIRE(engine.prepare(48000.0));
    for (int pass = 0; pass < 3; ++pass)
    {
        for (int i = 0; i < 32; ++i)
            REQUIRE(engine.seek(Deck::a, 0.25));
        CHECK_FALSE(engine.play(Deck::a));
        for (int i = 0; i <= 100; ++i)
        {
            REQUIRE(engine.setCrossfader(static_cast<float>(i) / 100.0F));
            REQUIRE(engine.setLevel(Deck::a, 1.0F - static_cast<float>(i) / 100.0F));
        }
        block.render(engine);
        const auto state = engine.snapshot();
        CHECK(state.decks[0].positionSeconds == 0.25);
        CHECK(state.decks[0].state == State::ready);
        CHECK(state.decks[0].level == 0.0F);
        CHECK(state.crossfader == 1.0F);
    }
}

TEST_CASE("Mix coefficients, gain ramps and safety limits meet the contract")
{
    constexpr detail::Stereo a{1.0F, 0.0F};
    constexpr detail::Stereo b{0.0F, 1.0F};
    for (const auto x : {0.0F, 0.25F, 0.5F, 1.0F})
    {
        const auto result = detail::blend(detail::scaled(a, 0.8F), detail::scaled(b, 0.6F), x);
        CHECK(result.left == Catch::Approx((1.0F - x) * 0.8F).margin(1e-6));
        CHECK(result.right == Catch::Approx(x * 0.6F).margin(1e-6));
    }
    CHECK(detail::safeSample(kInfinity) == 0.0F);
    CHECK(detail::safeSample(std::numeric_limits<float>::quiet_NaN()) == 0.0F);
    CHECK(detail::safeSample(-2.0F) == -1.0F);
    CHECK(detail::safeSample(2.0F) == 1.0F);
    detail::Ramp gain{0.0F};
    const auto length = detail::rampFrames(48000.0);
    REQUIRE(length == 240);
    gain.set(1.0F, length);
    for (int i = 1; i <= length; ++i)
    {
        gain.set(1.0F, length);
        CHECK(gain.next() == Catch::Approx(static_cast<double>(i) / length).margin(1e-6));
    }
    CHECK(gain.next() == 1.0F);
}

TEST_CASE("Concurrent control and rendering publish coherent snapshots")
{
    Engine engine;
    REQUIRE(engine.load(Deck::a, silent()));
    REQUIRE(engine.prepare(48000.0));
    REQUIRE(engine.play(Deck::a));
    REQUIRE(engine.load(Deck::b, silent(32)));
    std::atomic<bool> done{};
    std::thread audio(
        [&]
        {
            Block block;
            for (int i = 0; i < 4096; ++i)
                block.render(engine, 8);
            done.store(true);
        });
    bool coherent = true;
    do
    {
        const auto snapshot = engine.snapshot();
        const auto expected = static_cast<double>(snapshot.clockFrames) / 48000.0;
        coherent = coherent && snapshot.decks[0].positionSeconds == expected;
        engine.setCrossfader(0.5F);
        engine.seek(Deck::b, 0.0);
    } while (!done.load());
    audio.join();
    CHECK(coherent);
    CHECK(engine.snapshot().clockFrames == 32768);
}

TEST_CASE("A saturated jog ring cannot strand Cue or pause on either deck")
{
    Engine engine;
    Block block;
    REQUIRE(engine.load(Deck::a, silent()));
    REQUIRE(engine.load(Deck::b, silent()));
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.play(Deck::a));
    REQUIRE(engine.play(Deck::b));
    block.render(engine);
    for (int i = 0; i < 32; ++i)
        REQUIRE(engine.seek(Deck::b, 0.5));
    CHECK_FALSE(engine.seek(Deck::b, 0.75));
    REQUIRE(engine.returnToCue(Deck::a, 0.25));
    REQUIRE(engine.pause(Deck::b));
    CHECK_FALSE(engine.play(Deck::a));
    const auto pending = engine.snapshot();
    CHECK(pending.decks[0].state == State::playing);
    CHECK(pending.decks[0].commandPending);
    CHECK(pending.decks[1].commandPending);
    block.render(engine);
    const auto stopped = engine.snapshot();
    CHECK(stopped.decks[0].state == State::paused);
    CHECK(stopped.decks[0].positionSeconds == 0.25);
    CHECK(stopped.decks[1].state == State::paused);
    CHECK(stopped.decks[1].positionSeconds == 0.5);
    CHECK_FALSE(stopped.decks[0].commandPending);
    CHECK_FALSE(stopped.decks[1].commandPending);
    REQUIRE(engine.play(Deck::a));
    CHECK_FALSE(engine.unload(Deck::a));
    block.render(engine);
    CHECK(engine.snapshot().decks[0].positionSeconds == Catch::Approx(0.26));
}

TEST_CASE("Repeated releases coalesce without losing the return or touching the other deck")
{
    Engine engine;
    Block block;
    REQUIRE(engine.load(Deck::a, silent()));
    REQUIRE(engine.load(Deck::b, silent()));
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.play(Deck::b));
    block.render(engine);
    REQUIRE(engine.play(Deck::a));
    for (int i = 0; i < 31; ++i)
        REQUIRE(engine.seek(Deck::a, 0.8));
    CHECK_FALSE(engine.seek(Deck::b, 0.5));
    for (int i = 1; i <= 100; ++i)
    {
        REQUIRE(engine.returnToCue(Deck::a, static_cast<double>(i) / 200));
        REQUIRE(engine.pause(Deck::a));
    }
    CHECK_FALSE(engine.snapshot().decks[1].commandPending);
    block.render(engine);
    const auto snapshot = engine.snapshot();
    CHECK(snapshot.decks[0].state == State::paused);
    CHECK(snapshot.decks[0].positionSeconds == 0.5);
    CHECK(snapshot.decks[1].state == State::playing);
    CHECK(snapshot.decks[1].positionSeconds == Catch::Approx(0.02));
}

TEST_CASE("A return precedes subsequent play, seek and replacement in the same block")
{
    Engine engine;
    Block block;
    REQUIRE(engine.load(Deck::a, silent()));
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.play(Deck::a));
    REQUIRE(engine.returnToCue(Deck::a, 0.25));
    REQUIRE(engine.play(Deck::a));
    CHECK_FALSE(engine.load(Deck::a, silent(16)));
    block.render(engine);
    CHECK(engine.snapshot().decks[0].state == State::playing);
    CHECK(engine.snapshot().decks[0].positionSeconds == Catch::Approx(0.26));
    REQUIRE(engine.returnToCue(Deck::a, 0.25));
    REQUIRE(engine.seek(Deck::a, 0.5));
    block.render(engine);
    CHECK(engine.snapshot().decks[0].state == State::paused);
    CHECK(engine.snapshot().decks[0].positionSeconds == 0.5);
    REQUIRE(engine.play(Deck::a));
    REQUIRE(engine.returnToCue(Deck::a, 0.95));
    REQUIRE(engine.unload(Deck::a));
    CHECK_FALSE(engine.returnToCue(Deck::a, 0.5));
    REQUIRE(engine.load(Deck::a, silent(24000)));
    REQUIRE(engine.play(Deck::a));
    block.render(engine);
    block.render(engine);
    const auto replaced = engine.snapshot().decks[0];
    CHECK(replaced.state == State::playing);
    CHECK(replaced.durationSeconds == 0.5);
    CHECK(replaced.positionSeconds == Catch::Approx(0.02));
    CHECK_FALSE(replaced.commandPending);
}

TEST_CASE("Return validates the target and survives disconnect without resuming")
{
    Engine engine;
    Block block;
    CHECK_FALSE(engine.returnToCue(Deck::count, 0));
    CHECK_FALSE(engine.returnToCue(Deck::a, 0));
    REQUIRE(engine.load(Deck::a, silent()));
    CHECK_FALSE(engine.returnToCue(Deck::a, kNan));
    CHECK_FALSE(engine.returnToCue(Deck::a, kInfinity));
    REQUIRE(engine.returnToCue(Deck::a, 0.5));
    CHECK(engine.snapshot().decks[0].positionSeconds == 0.5);
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.play(Deck::a));
    block.render(engine);
    REQUIRE(engine.returnToCue(Deck::a, -1));
    CHECK(engine.snapshot().decks[0].commandPending);
    engine.disconnect();
    CHECK_FALSE(engine.snapshot().decks[0].commandPending);
    REQUIRE(engine.prepare(44100));
    block.render(engine);
    CHECK(engine.snapshot().decks[0].positionSeconds == 0);
    CHECK(engine.snapshot().decks[0].state == State::paused);
}

TEST_CASE("Concurrent saturated transport never loses the final Cue release")
{
    Engine engine;
    REQUIRE(engine.load(Deck::a, silent()));
    REQUIRE(engine.load(Deck::b, silent()));
    REQUIRE(engine.prepare(48000));
    std::thread audio(
        [&]
        {
            Block block;
            for (int i = 0; i < 4096; ++i)
                block.render(engine, 8);
        });
    bool accepted = true;
    for (int i = 0; i < 4096; ++i)
    {
        engine.play(Deck::a);
        engine.seek(Deck::b, 0.5);
        accepted = engine.returnToCue(Deck::a, 0.25) && accepted;
        accepted = engine.pause(Deck::b) && accepted;
    }
    audio.join();
    CHECK(accepted);
    Block block;
    block.render(engine);
    const auto stopped = engine.snapshot().decks[0];
    CHECK(stopped.state == State::paused);
    CHECK(stopped.positionSeconds == 0.25);
    CHECK_FALSE(stopped.commandPending);
}

TEST_CASE("A restored generation and its exact source frame become visible in one audio block")
{
    Engine engine;
    Block block;
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.load(Deck::b, silent(), {7}));
    REQUIRE(engine.play(Deck::b));
    REQUIRE(engine.setCrossfader(0.25F));
    REQUIRE(engine.setLevel(Deck::a, 0.75F));
    block.render(engine);
    REQUIRE(engine.load(Deck::a, silent(44100, 44100), {8, 12347}));
    const auto pending = engine.snapshot().decks[0];
    CHECK(pending.commandPending);
    CHECK_FALSE(pending.playRequested);
    CHECK(pending.loadGeneration == 0);
    CHECK(pending.state == State::empty);
    block.render(engine);
    const auto confirmed = engine.snapshot();
    CHECK_FALSE(confirmed.decks[0].commandPending);
    CHECK(confirmed.decks[0].loadGeneration == 8);
    CHECK(confirmed.decks[0].state == State::paused);
    CHECK(confirmed.decks[0].positionSeconds == 12347.0 / 44100);
    CHECK(confirmed.decks[0].level == 0.75F);
    CHECK(confirmed.crossfader == 0.25F);
    CHECK(confirmed.decks[1].state == State::playing);
    CHECK(confirmed.decks[1].loadGeneration == 7);
    CHECK(confirmed.decks[1].positionSeconds == Catch::Approx(0.02));
    block.render(engine);
    CHECK(engine.snapshot().decks[0].positionSeconds == 12347.0 / 44100);
    REQUIRE(engine.play(Deck::a));
    block.render(engine);
    CHECK(engine.snapshot().decks[0].positionSeconds == Catch::Approx(12347.0 / 44100 + 0.01));
}

TEST_CASE("Restore rejects unconfirmed targets, pending edits and a busy ring")
{
    Engine engine;
    Block block;
    CHECK_FALSE(engine.load(Deck::count, silent(8), {9, 0}));
    CHECK_FALSE(engine.load(Deck::a, silent(8), {0, 0}));
    CHECK_FALSE(engine.load(Deck::a, silent(8), {9, 9}));
    REQUIRE(engine.load(Deck::b, silent(), {1}));
    REQUIRE(engine.prepare(48000));
    for (int i = 0; i < 32; ++i)
        REQUIRE(engine.seek(Deck::b, 0.5));
    CHECK_FALSE(engine.load(Deck::a, silent(8), {9, 0}));
    CHECK_FALSE(engine.snapshot().decks[0].commandPending);
    block.render(engine);
    CHECK(engine.snapshot().decks[0].loadGeneration == 0);
    REQUIRE(engine.unload(Deck::a));
    CHECK_FALSE(engine.load(Deck::a, silent(8), {9, 0}));
    block.render(engine);
    REQUIRE(engine.load(Deck::a, silent(), {10}));
    CHECK_FALSE(engine.load(Deck::a, silent(8), {9, 0}));
    block.render(engine);
    CHECK_FALSE(engine.load(Deck::a, silent(8), {9, 0}));
    REQUIRE(engine.play(Deck::a));
    CHECK_FALSE(engine.load(Deck::a, silent(8), {9, 0}));
    block.render(engine);
    CHECK(engine.snapshot().decks[0].loadGeneration == 10);
    CHECK(engine.snapshot().decks[0].state == State::playing);
}

TEST_CASE("Offline restoration at zero and EOF stays paused until explicit playback")
{
    Engine engine;
    Block block;
    REQUIRE(engine.load(Deck::a, silent(), {11, 0}));
    REQUIRE(engine.load(Deck::b, silent(), {12, 48000}));
    const auto restored = engine.snapshot();
    CHECK_FALSE(restored.connected);
    CHECK(restored.decks[0].loadGeneration == 11);
    CHECK(restored.decks[0].state == State::paused);
    CHECK(restored.decks[1].state == State::paused);
    CHECK(restored.decks[1].positionSeconds == 1);
    REQUIRE(engine.prepare(48000));
    block.render(engine);
    CHECK(engine.snapshot().decks[0].positionSeconds == 0);
    CHECK(engine.snapshot().decks[1].positionSeconds == 1);
    REQUIRE(engine.play(Deck::b));
    block.render(engine);
    CHECK(engine.snapshot().decks[1].positionSeconds == Catch::Approx(0.01));
}

TEST_CASE("Cancellation cannot seek or acknowledge a newer manual selection")
{
    Engine engine;
    Block block;
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.load(Deck::a, silent(), {13, 4096}));
    REQUIRE(engine.unload(Deck::a));
    block.render(engine);
    const auto cancelled = engine.snapshot().decks[0];
    CHECK(cancelled.loadGeneration == 0);
    CHECK(cancelled.state == State::empty);
    REQUIRE(engine.load(Deck::a, silent(), {14}));
    block.render(engine);
    block.render(engine);
    const auto manual = engine.snapshot().decks[0];
    CHECK(manual.loadGeneration == 14);
    CHECK(manual.positionSeconds == 0);
    CHECK(manual.state == State::ready);
}
TEST_CASE("Paused slices use native stereo frames and preserve the playhead", "[clips][slice]")
{
    for (const auto rate : {44100, 48000})
    {
        Engine engine;
        Block block;
        const auto length = static_cast<std::size_t>(rate) * 4;
        auto pcm = silent(length + 53, rate);
        pcm->left[53] = .125F;
        pcm->right[53] = -.25F;
        pcm->left.back() = .75F;
        REQUIRE(engine.prepare(48000));
        const auto loaded = engine.load(Deck::a, std::move(pcm), {42, 53});
        REQUIRE(loaded);
        CHECK_FALSE(engine.copyPausedSlice(Deck::a, 42, length));
        block.render(engine);
        const auto start = engine.snapshot().decks[0];
        const auto copy = engine.copyPausedSlice(Deck::a, 42, length);
        REQUIRE(copy);
        REQUIRE(copy->left.size() == length);
        REQUIRE(copy->right.size() == length);
        CHECK(copy->sampleRateHz == rate);
        CHECK(copy->left.front() == .125F);
        CHECK(copy->right.front() == -.25F);
        CHECK(copy->left.back() == .75F);
        CHECK_FALSE(engine.copyPausedSlice(Deck::a, 42, length + 1));
        CHECK_FALSE(engine.copyPausedSlice(Deck::a, 42, 0));
        CHECK_FALSE(engine.copyPausedSlice(Deck::a, 41, length));
        CHECK_FALSE(engine.copyPausedSlice(Deck::count, 42, 1));
        const auto end = engine.snapshot().decks[0];
        CHECK(end.state == State::paused);
        CHECK(end.positionSeconds == start.positionSeconds);
        CHECK_FALSE(end.commandPending);
        REQUIRE(engine.unload(Deck::a));
        CHECK_FALSE(engine.copyPausedSlice(Deck::a, 42, 1));
        block.render(engine);
        CHECK_FALSE(engine.copyPausedSlice(Deck::a, 42, 1));
        CHECK(copy->left.back() == .75F);
    }
}

TEST_CASE("Slice requests reject unconfirmed and unavailable PCM", "[clips][slice]")
{
    Engine engine;
    Block block;
    auto pcm = silent(64);
    pcm->right[63] = kInfinity;
    const auto loaded = engine.load(Deck::a, std::move(pcm), {1});
    REQUIRE(loaded);
    CHECK(engine.copyPausedSlice(Deck::a, 1, 63));
    CHECK_FALSE(engine.copyPausedSlice(Deck::a, 1, 64));
    CHECK_FALSE(engine.copyPausedSlice(Deck::a, 1, 65));
    constexpr auto longest = 32U * 48000U;
    REQUIRE(engine.load(Deck::b, silent(longest + 1), {3}));
    CHECK(engine.copyPausedSlice(Deck::b, 3, 192001));
    CHECK(engine.copyPausedSlice(Deck::b, 3, longest));
    CHECK_FALSE(engine.copyPausedSlice(Deck::b, 3, longest + 1));
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.play(Deck::b));
    CHECK_FALSE(engine.copyPausedSlice(Deck::b, 3, 1));
    block.render(engine);
    CHECK_FALSE(engine.copyPausedSlice(Deck::b, 3, 1));
    REQUIRE(engine.pause(Deck::b));
    CHECK_FALSE(engine.copyPausedSlice(Deck::b, 3, 1));
    block.render(engine);
    REQUIRE(engine.triggerSample(Deck::b, 0, 0., 1.));
    block.render(engine);
    CHECK_FALSE(engine.copyPausedSlice(Deck::b, 3, 1));
    REQUIRE(engine.load(Deck::b, silent(32), {4}));
    CHECK_FALSE(engine.copyPausedSlice(Deck::b, 3, 1));
    CHECK_FALSE(engine.copyPausedSlice(Deck::b, 4, 1));
    block.render(engine);
    CHECK_FALSE(engine.copyPausedSlice(Deck::b, 3, 1));
    CHECK(engine.copyPausedSlice(Deck::b, 4, 32));
    for (int i = 0; i < 32; ++i)
        REQUIRE(engine.seek(Deck::a, 0.));
    CHECK_FALSE(engine.load(Deck::b, silent(10), {5}));
    CHECK(engine.copyPausedSlice(Deck::b, 4, 32));
    CHECK_FALSE(engine.seek(Deck::b, 0.));
    block.render(engine);
    REQUIRE(engine.seek(Deck::b, 32. / 48000.));
    block.render(engine);
    CHECK_FALSE(engine.copyPausedSlice(Deck::b, 4, 1));
}

TEST_CASE("A fixed selection reads native frames while both decks advance", "[clips][slice]")
{
    for (const auto rate : {44100., 48000.})
    {
        Engine engine;
        Block block;
        const auto length = static_cast<std::size_t>(rate) * 32;
        auto source = silent(length + 17, rate);
        source->left[17] = .3125F;
        source->right.back() = -.125F;
        source->right[1] = std::numeric_limits<float>::infinity();
        REQUIRE(engine.prepare(48000));
        const auto loaded = engine.load(Deck::a, std::move(source), {31});
        REQUIRE(loaded);
        REQUIRE(engine.load(Deck::b, silent(), {32}));
        REQUIRE(engine.play(Deck::a));
        REQUIRE(engine.play(Deck::b));
        CHECK_FALSE(engine.copySourceSlice(Deck::a, 31, 17, length));
        block.render(engine);
        const auto before = engine.snapshot().decks;
        const auto take = engine.copySourceSlice(Deck::a, 31, 17, length);
        REQUIRE(take);
        CHECK(take->sampleRateHz == rate);
        REQUIRE(take->left.size() == length);
        CHECK(take->left.front() == .3125F);
        CHECK(take->right.back() == -.125F);
        CHECK_FALSE(engine.copyPausedSlice(Deck::a, 31, 1));
        CHECK_FALSE(engine.copySourceSlice(Deck::a, 31, 1, 1));
        CHECK_FALSE(engine.copySourceSlice(Deck::a, 31, 0, 0));
        CHECK_FALSE(engine.copySourceSlice(Deck::a, 31, 17, length + 1));
        CHECK_FALSE(engine.copySourceSlice(Deck::a, 31, 16, length + 1));
        CHECK_FALSE(engine.copySourceSlice(Deck::a, 31, 18, length));
        CHECK_FALSE(engine.copySourceSlice(Deck::a, 31, UINT64_MAX, 2));
        CHECK_FALSE(engine.copySourceSlice(Deck::count, 31, 0, 1));
        CHECK_FALSE(engine.copySourceSlice(Deck::a, 32, 0, 1));
        block.render(engine);
        const auto after = engine.snapshot().decks;
        for (std::size_t i = 0; i < 2; ++i)
        {
            CHECK(after[i].positionSeconds > before[i].positionSeconds);
            CHECK(after[i].playRequested);
        }
        REQUIRE(engine.load(Deck::a, silent(), {33, {}, true}));
        CHECK_FALSE(engine.copySourceSlice(Deck::a, 31, 17, 1));
        CHECK_FALSE(engine.copySourceSlice(Deck::a, 33, 17, 1));
        block.render(engine);
        CHECK_FALSE(engine.copySourceSlice(Deck::a, 31, 17, 1));
        const auto fresh = engine.copySourceSlice(Deck::a, 33, 17, 1);
        REQUIRE(fresh);
        CHECK(fresh->left.front() == 0.F);
        CHECK(take->left.front() == .3125F);
    }
}

TEST_CASE("Concurrent playback never lends replaced source buffers to Compases", "[clips][slice]")
{
    Engine engine;
    REQUIRE(engine.load(Deck::a, silent(512), {1}));
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.load(Deck::b, silent(), {2}));
    REQUIRE(engine.play(Deck::b));
    std::thread audio(
        [&]
        {
            Block block;
            for (int i = 0; i < 4096; ++i)
                block.render(engine, 8);
        });
    bool valid = true;
    std::uint64_t current = 1;
    for (std::uint64_t next = 3; next < 1000; ++next)
    {
        auto pcm = silent(512);
        pcm->left.front() = static_cast<float>(next) / 1024.F;
        if (engine.load(Deck::a, std::move(pcm), {next}))
            current = next;
        if (const auto fixed = engine.copySourceSlice(Deck::a, current, 0, 512))
            valid &= fixed->left.front() == static_cast<float>(current) / 1024.F;
        if (const auto copy = engine.copyPausedSlice(Deck::a, current, 512))
            valid &= copy->left.front() == static_cast<float>(current) / 1024.F;
    }
    audio.join();
    Block block;
    block.render(engine);
    const auto final = engine.copyPausedSlice(Deck::a, current, 512);
    REQUIRE(final);
    CHECK(final->left.front() == static_cast<float>(current) / 1024.F);
    CHECK(valid);
}
} // namespace dj::audio
