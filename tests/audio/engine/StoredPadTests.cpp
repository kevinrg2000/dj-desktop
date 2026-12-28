#include "audio/engine/Engine.h"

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
auto padSource(float value, std::size_t frames = 1, int rate = 48000) -> std::unique_ptr<Track>
{
    auto pcm = std::make_unique<Track>();
    pcm->sampleRateHz = rate;
    pcm->left.assign(frames, value);
    pcm->right.assign(frames, -value);
    return pcm;
}

struct PadOutput
{
    std::array<float, 1024> left{}, right{}, cueLeft{}, cueRight{};

    void render(Engine &engine, int frames = 1024)
    {
        engine.render(left.data(), right.data(), frames, cueLeft.data(), cueRight.data());
    }
    auto silent() const -> bool
    {
        const auto zero = [](float x) { return x == 0.F; };
        return std::ranges::all_of(left, zero) && std::ranges::all_of(right, zero) &&
               std::ranges::all_of(cueLeft, zero) && std::ranges::all_of(cueRight, zero);
    }
};
} // namespace

TEST_CASE("A stored pad plays at its own rate on an empty deck through channel and cue",
          "[sampler][stored]")
{
    const auto deck = GENERATE(Deck::a, Deck::b);
    const auto input = GENERATE(44100, 48000);
    const auto output = GENERATE(44100, 48000);
    Engine engine;
    const auto frames = output / 50;
    auto pcm = padSource(.25F, static_cast<std::size_t>(input / 50), input);
    pcm->right[pcm->right.size() / 2] = .75F;
    REQUIRE(engine.installPad(deck, 7, pcm));
    CHECK(!pcm);
    CHECK(!engine.padPending(deck, 7));
    CHECK(!engine.triggerPad(deck, 7, true));
    REQUIRE(engine.setMonitor(deck == Deck::a, deck == Deck::b, 0.F, 1.F));
    REQUIRE(engine.setLevel(deck, .5F));
    REQUIRE(engine.prepare(output));
    PadOutput bus;
    bus.render(engine);
    REQUIRE(bus.silent());
    REQUIRE(engine.triggerPad(deck, 7, true));
    for (int loop = 0; loop < 6; ++loop)
    {
        bus.render(engine, frames);
        const auto mid = static_cast<std::size_t>(frames / 2);
        CHECK(bus.left[mid] == .0625F);
        CHECK(std::abs(bus.right[mid] - .1875F) < 1.e-6F);
        CHECK(bus.cueLeft[mid] == .25F);
        CHECK(std::abs(bus.cueRight[mid] - .75F) < 1.e-6F);
    }
    const auto snapshot = engine.snapshot().decks[static_cast<std::size_t>(deck)];
    CHECK(snapshot.sampleActive[7]);
    CHECK(snapshot.state == State::empty);
    CHECK(snapshot.positionSeconds == 0.);
    REQUIRE(engine.triggerPad(deck, 7, false));
    const auto fade = (output + 100) / 200;
    bus.render(engine, fade - 1);
    CHECK(bus.left[static_cast<std::size_t>(fade - 2)] > 0.F);
    bus.render(engine);
    CHECK(bus.silent());
    CHECK(!engine.snapshot().decks[static_cast<std::size_t>(deck)].sampleActive[7]);
}

TEST_CASE("A stored pad survives load, eject, reconnect and output loss without resuming",
          "[sampler][stored]")
{
    Engine engine;
    PadOutput bus;
    REQUIRE(engine.prepare(48000));
    auto pcm = padSource(.5F);
    REQUIRE(engine.installPad(Deck::a, 3, pcm));
    CHECK(engine.padPending(Deck::a, 3));
    CHECK(!engine.padPending(Deck::b, 3));
    CHECK(!engine.triggerPad(Deck::a, 3, true));
    bus.render(engine);
    REQUIRE(bus.silent());
    CHECK(!engine.padPending(Deck::a, 3));
    for (int change = 0; change < 4; ++change)
    {
        REQUIRE(engine.triggerPad(Deck::a, 3, true));
        bus.render(engine);
        REQUIRE(bus.left.back() == .25F);
        if (change == 0)
            REQUIRE(engine.load(Deck::a, padSource(.75F, 96000)));
        else if (change == 1)
            REQUIRE(engine.unload(Deck::a));
        else if (change == 2)
        {
            engine.disconnect();
            REQUIRE(engine.prepare(44100));
        }
        else
            engine.render(nullptr, bus.right.data(), 512);
        bus.render(engine);
        CHECK(bus.silent());
        CHECK(!engine.snapshot().decks[0].sampleActive[3]);
    }
    REQUIRE(engine.triggerPad(Deck::a, 3, true));
    REQUIRE(engine.triggerPad(Deck::a, 3, false));
    bus.render(engine);
    CHECK(bus.silent());
}

TEST_CASE("Failed pad edits keep the producer's PCM and the old assignment", "[sampler][stored]")
{
    Engine engine;
    PadOutput bus;
    REQUIRE(engine.prepare(48000));
    auto old = padSource(.25F), next = padSource(-.5F);
    const auto *identity = next.get();
    REQUIRE(engine.installPad(Deck::b, 0, old));
    CHECK(!engine.installPad(Deck::b, 0, next));
    bus.render(engine);
    REQUIRE(engine.triggerPad(Deck::b, 0, true));
    CHECK(!engine.installPad(Deck::b, 0, next));
    bus.render(engine);
    CHECK(!engine.installPad(Deck::b, 0, next));
    CHECK(!engine.installPad(Deck::b, 0, old));
    CHECK(bus.left.back() == .125F);
    REQUIRE(engine.triggerPad(Deck::b, 0, false));
    bus.render(engine, 120);
    CHECK(!engine.installPad(Deck::b, 0, next));
    CHECK(identity == next.get());
    bus.render(engine);
    REQUIRE(engine.installPad(Deck::b, 0, next));
    CHECK(!next);
    bus.render(engine);
    REQUIRE(bus.silent());
    REQUIRE(engine.triggerPad(Deck::b, 0, true));
    bus.render(engine);
    CHECK(bus.left.back() == -.25F);
    REQUIRE(engine.triggerPad(Deck::b, 0, false));
    bus.render(engine);
    REQUIRE(engine.installPad(Deck::b, 0, next));
    bus.render(engine);
    CHECK(!engine.triggerPad(Deck::b, 0, true));
    CHECK(bus.silent());
}

TEST_CASE("Stored PCM is bounded and stereo and cannot displace a live deck sample",
          "[sampler][stored]")
{
    Engine engine;
    auto source = padSource(.5F);
    CHECK(!engine.installPad(Deck::count, 0, source));
    CHECK(!engine.installPad(Deck::a, 8, source));
    CHECK(!engine.triggerPad(Deck::count, 0, true));
    CHECK(!engine.triggerPad(Deck::a, 8, false));
    CHECK(!engine.padPending(Deck::count, 0));
    for (int rate : {44100, 48000})
    {
        const auto limit = static_cast<std::size_t>(32 * rate);
        auto full = padSource(.25F, limit, rate);
        REQUIRE(engine.installPad(Deck::b, 4, full));
        auto longPcm = padSource(.25F, limit + 1, rate);
        CHECK(!engine.installPad(Deck::b, 4, longPcm));
        CHECK(longPcm);
    }
    for (auto bad : {0, 1, 2, 3})
    {
        auto invalid = padSource(0.F, bad ? 1 : 0);
        if (bad == 1)
            invalid->sampleRateHz = 96000;
        if (bad == 2)
            invalid->left.push_back(0.F);
        if (bad == 3)
            invalid->right[0] = std::numeric_limits<float>::infinity();
        CHECK(!engine.installPad(Deck::b, 4, invalid));
        CHECK(invalid);
    }
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.load(Deck::a, padSource(.25F, 48000)));
    REQUIRE(engine.triggerSample(Deck::a, 3, 0., .1, true));
    CHECK(!engine.installPad(Deck::a, 3, source));
    PadOutput bus;
    bus.render(engine);
    CHECK(!engine.installPad(Deck::a, 3, source));
    REQUIRE(engine.triggerSample(Deck::a, 3, 0., 0., true));
    bus.render(engine);
    REQUIRE(engine.installPad(Deck::a, 3, source));
}

TEST_CASE("All sixteen stored pads can release against a full transport ring", "[sampler][stored]")
{
    Engine engine;
    PadOutput bus;
    REQUIRE(engine.prepare(48000));
    for (const auto deck : {Deck::a, Deck::b})
        for (unsigned i = 0; i < kSampleSlotCount; ++i)
        {
            auto pcm = padSource(.0625F);
            REQUIRE(engine.installPad(deck, i, pcm));
        }
    bus.render(engine);
    for (const auto deck : {Deck::a, Deck::b})
        for (unsigned i = 0; i < kSampleSlotCount; ++i)
            REQUIRE(engine.triggerPad(deck, i, true));
    bus.render(engine);
    REQUIRE(bus.left.back() == .5F);
    REQUIRE(engine.triggerPad(Deck::b, 3, false));
    bus.render(engine);
    REQUIRE(bus.left.back() == .46875F);
    for (int i = 0; i < 32; ++i)
        REQUIRE(engine.triggerPad(Deck::a, 0, true));
    auto pcm = padSource(.5F);
    CHECK(!engine.installPad(Deck::b, 3, pcm));
    CHECK(pcm);
    CHECK(!engine.triggerPad(Deck::a, 1, true));
    for (const auto deck : {Deck::a, Deck::b})
        for (unsigned i = 0; i < kSampleSlotCount; ++i)
            REQUIRE(engine.triggerPad(deck, i, false));
    bus.render(engine);
    bus.render(engine);
    CHECK(bus.silent());
    for (const auto &deck : engine.snapshot().decks)
        CHECK(std::ranges::count(deck.sampleActive, true) == 0);
    REQUIRE(engine.installPad(Deck::b, 3, pcm));
}

TEST_CASE("Stored pads mix with a running deck and reach the recording", "[sampler][stored]")
{
    Engine engine;
    PadOutput bus;
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.load(Deck::a, padSource(.25F, 48000), {.generation = 42}));
    REQUIRE(engine.play(Deck::a));
    bus.render(engine);
    auto source = padSource(.5F);
    REQUIRE(engine.installPad(Deck::a, 1, source));
    bus.render(engine);
    CHECK(bus.left.back() == .125F);
    REQUIRE(engine.recorder().start(1, 48000));
    REQUIRE(engine.triggerPad(Deck::a, 1, true));
    bus.render(engine, 512);
    MasterBlock block;
    REQUIRE(engine.recorder().pop(block));
    REQUIRE(block.frames == 512);
    CHECK(block.left[511] == .375F);
    CHECK(block.right[511] == -.375F);
    REQUIRE(engine.triggerPad(Deck::a, 1, false));
    bus.render(engine, 512);
    REQUIRE(engine.recorder().pop(block));
    CHECK(block.left[511] == .125F);
    const auto deck = engine.snapshot().decks[0];
    CHECK(deck.loadGeneration == 42);
    CHECK(deck.state == State::playing);
    CHECK(deck.positionSeconds == 3072. / 48000.);
}

TEST_CASE("Concurrent pad swaps reclaim the prior buffer only after render",
          "[sampler][stored][concurrency]")
{
    Engine engine;
    REQUIRE(engine.prepare(48000));
    constexpr int kRounds = 64;
    std::barrier gate(2);
    bool outputValid = true;
    std::thread audio(
        [&]
        {
            PadOutput bus;
            const auto render = [&]
            {
                gate.arrive_and_wait();
                bus.render(engine, 128);
                gate.arrive_and_wait();
                bus.render(engine);
                gate.arrive_and_wait();
            };
            for (int i = 0; i < kRounds; ++i)
            {
                const auto expected = i % 2 ? .125F : -.25F;
                render();
                outputValid &= bus.silent();
                render();
                outputValid &= bus.left.back() == expected && bus.right.back() == -expected;
                render();
                outputValid &= bus.left.back() == 0.F && bus.right.back() == 0.F;
            }
        });
    const auto race = [&](auto action)
    {
        gate.arrive_and_wait();
        const auto accepted = action();
        (void)engine.snapshot();
        gate.arrive_and_wait();
        gate.arrive_and_wait();
        return accepted;
    };
    bool valid = true;
    for (int i = 0; i < kRounds; ++i)
    {
        const auto value = i % 2 ? .25F : -.5F;
        auto source = padSource(value, static_cast<std::size_t>(i + 1));
        valid &= race([&] { return engine.installPad(Deck::a, 2, source); });
        valid &= !source && !engine.padPending(Deck::a, 2);
        valid &= race([&] { return engine.triggerPad(Deck::a, 2, true); });
        valid &= race([&] { return engine.triggerPad(Deck::a, 2, false); });
    }
    audio.join();
    CHECK(valid);
    CHECK(outputValid);
}
} // namespace dj::audio
