#include "audio/engine/Engine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <barrier>
#include <cmath>
#include <limits>
#include <thread>
#include <utility>

namespace dj::audio
{
namespace
{
constexpr int kRate = 48000;
constexpr int kFade = kRate / 200;

auto sampleSource(int rate = kRate) -> std::unique_ptr<Track>
{
    auto pcm = std::make_unique<Track>();
    pcm->sampleRateHz = rate;
    pcm->left.assign(static_cast<std::size_t>(rate), .25F);
    pcm->right.assign(static_cast<std::size_t>(rate), -.25F);
    return pcm;
}

struct HeldPad
{
    Engine engine;
    std::array<float, 1024> left{}, right{};

    void setup(std::unique_ptr<Track> source = sampleSource())
    {
        REQUIRE(engine.prepare(kRate));
        REQUIRE(engine.setCrossfader(0.F));
        const bool loaded = engine.load(Deck::a, std::move(source));
        REQUIRE(loaded);
        render();
    }

    void render(int frames = 1024) { engine.render(left.data(), right.data(), frames); }
};
} // namespace

TEST_CASE("Held samples loop without gain dips and release across the seam", "[sampler]")
{
    for (const auto sourceRate : {44100, 48000, 88200})
        for (const int offset : {-1, 0, 1})
        {
            CAPTURE(sourceRate, offset);
            HeldPad pad;
            pad.setup(sampleSource(sourceRate));
            REQUIRE(pad.engine.triggerSample(Deck::a, 7, .25, .01, true));
            pad.render();
            pad.render(896 + offset);
            CHECK(std::ranges::all_of(pad.left, [](float l) { return l == .25F; }));
            CHECK(std::ranges::all_of(pad.right, [](float r) { return r == -.25F; }));
            REQUIRE(pad.engine.triggerSample(Deck::a, 7, 0, 0, true));
            pad.render(kFade - 1);
            CHECK(pad.engine.snapshot().decks[0].sampleActive[7]);
            for (std::size_t i = 0; i < kFade - 1; ++i)
            {
                const auto expected = .25F * (1.F - static_cast<float>(i + 1) / kFade);
                REQUIRE(std::abs(pad.left[i] - expected) < 1.e-6F);
                REQUIRE(std::abs(pad.right[i] + expected) < 1.e-6F);
            }
            pad.render(1);
            CHECK(pad.left.front() == 0);
            CHECK_FALSE(pad.engine.snapshot().decks[0].sampleActive[7]);
        }
}

TEST_CASE("Held pads smooth the seam and keep the original sample period", "[sampler]")
{
    HeldPad pad;
    auto pcm = sampleSource();
    for (std::size_t i = 0; i < 960; ++i)
        pcm->left[i] = .75F - 1.5F * static_cast<float>(i) / 959.F;
    pcm->right[480] = .75F;
    pad.setup(std::move(pcm));
    REQUIRE(pad.engine.triggerSample(Deck::a, 7, 0, .02, true));
    for (int cycle = 0; cycle < 5; ++cycle)
    {
        pad.render(960);
        CHECK(pad.right[480] == .75F);
        CHECK(pad.left[959] == -.75F);
        if (cycle == 0)
            continue;
        float previous = -.75F;
        for (std::size_t i = 0; i < kFade; ++i)
        {
            REQUIRE(std::abs(pad.left[i] - previous) < .01F);
            previous = pad.left[i];
        }
    }
}

TEST_CASE("Held interpolation excludes audio beyond the sample end", "[sampler]")
{
    HeldPad pad;
    auto pcm = sampleSource(24000);
    pcm->left[240] = -1.F;
    pad.setup(std::move(pcm));
    REQUIRE(pad.engine.triggerSample(Deck::a, 7, 0, .01, true));
    pad.render();
    CHECK(pad.left[479] == .25F);
    CHECK(pad.left[959] == .25F);
}

TEST_CASE("All held pads release with a full ring and do not restart after reconnect", "[sampler]")
{
    HeldPad pad;
    pad.setup();
    auto &engine = pad.engine;
    CHECK_FALSE(engine.triggerSample(Deck::count, 7, 0, 0, true));
    CHECK_FALSE(engine.triggerSample(Deck::b, 7, 0, 0, true));
    CHECK_FALSE(engine.triggerSample(Deck::a, 8, 0, 0, true));
    REQUIRE(engine.load(Deck::b, sampleSource()));
    for (const auto deck : {Deck::a, Deck::b})
        for (unsigned slot = 0; slot < kSampleSlotCount; ++slot)
            REQUIRE(engine.triggerSample(deck, slot, 0, .01, true));
    pad.render();
    for (unsigned i = 0; i < 32; ++i)
        REQUIRE(engine.seek(Deck::a, 0));
    REQUIRE_FALSE(engine.seek(Deck::a, 0));
    for (const auto deck : {Deck::a, Deck::b})
        for (unsigned slot = 0; slot < kSampleSlotCount; ++slot)
            REQUIRE(engine.triggerSample(deck, slot, 0, 0, true));
    pad.render(kFade);
    for (const auto &deck : engine.snapshot().decks)
    {
        CHECK_FALSE(deck.commandPending);
        CHECK(std::ranges::none_of(deck.sampleActive, [](bool active) { return active; }));
    }
    REQUIRE(engine.triggerSample(Deck::a, 7, 0, .01, true));
    pad.render();
    REQUIRE(engine.triggerSample(Deck::a, 5, 0, .02, true));
    engine.disconnect();
    CHECK_FALSE(engine.triggerSample(Deck::a, 7, 0, .01, true));
    REQUIRE(engine.triggerSample(Deck::a, 7, 0, 0, true));
    REQUIRE(engine.prepare(kRate));
    pad.render();
    CHECK(std::ranges::count(engine.snapshot().decks[0].sampleActive, true) == 0);
    CHECK(std::ranges::count(pad.left, 0.F) == 1024);
}

TEST_CASE("Held pad releases stay ordered across short hits, retriggers and replacement",
          "[sampler]")
{
    HeldPad pad;
    pad.setup();
    auto &engine = pad.engine;
    const auto press = [&] { return engine.triggerSample(Deck::a, 7, 0, 1. / kRate, true); };
    const auto release = [&] { return engine.triggerSample(Deck::a, 7, 0, 0, true); };
    REQUIRE(press());
    REQUIRE(release());
    pad.render();
    CHECK(std::ranges::count(pad.left, 0.F) == 1024);
    REQUIRE(press());
    pad.render();
    CHECK(pad.left.back() == .25F);
    REQUIRE(release());
    REQUIRE(press());
    pad.render();
    CHECK(std::ranges::count(pad.left, .25F) == 1024);
    REQUIRE(release());
    pad.render(kFade / 2);
    CHECK(std::abs(pad.left[kFade / 2 - 1] - .125F) < 1.e-6F);
    REQUIRE(press());
    pad.render();
    CHECK(std::abs(pad.left.front() - .125F) < .001F);
    CHECK(pad.left.back() == .25F);
    REQUIRE(engine.load(Deck::a, sampleSource()));
    pad.render();
    CHECK_FALSE(engine.snapshot().decks[0].sampleActive[7]);
    CHECK(std::ranges::count(pad.left, 0.F) == 1024);
}

TEST_CASE("A redundant pause keeps a newer pad release pending until render", "[sampler]")
{
    HeldPad pad;
    pad.setup();
    auto &engine = pad.engine;
    REQUIRE(engine.triggerSample(Deck::a, 7, 0, .1, true));
    REQUIRE(engine.pause(Deck::a));
    pad.render();
    REQUIRE(engine.snapshot().decks[0].sampleActive[7]);
    REQUIRE(engine.triggerSample(Deck::a, 7, 0, 0, true));
    REQUIRE(engine.pause(Deck::a));
    CHECK(engine.snapshot().decks[0].commandPending);
    pad.render();
    CHECK_FALSE(engine.snapshot().decks[0].commandPending);
    CHECK_FALSE(engine.snapshot().decks[0].sampleActive[7]);
}

TEST_CASE("Concurrent pad releases cannot leave a slot latched after the final block", "[sampler]")
{
    HeldPad pad;
    pad.setup();
    std::barrier checkpoint(2);
    constexpr int kRounds = 64;
    std::thread audio(
        [&]
        {
            for (int round = 0; round < kRounds; ++round)
            {
                checkpoint.arrive_and_wait();
                pad.render(128);
                checkpoint.arrive_and_wait();
                pad.render(kFade);
                checkpoint.arrive_and_wait();
            }
        });
    bool accepted = true, stopped = true;
    for (int round = 0; round < kRounds; ++round)
    {
        checkpoint.arrive_and_wait();
        for (unsigned slot = 0; slot < kSampleSlotCount; ++slot)
            accepted &= pad.engine.triggerSample(Deck::a, slot, 0, .01, true);
        for (unsigned slot = 0; slot < kSampleSlotCount; ++slot)
            accepted &= pad.engine.triggerSample(Deck::a, slot, 0, 0., true);
        checkpoint.arrive_and_wait();
        checkpoint.arrive_and_wait();
        const auto deck = pad.engine.snapshot().decks[0];
        stopped &= !deck.commandPending && std::ranges::count(deck.sampleActive, true) == 0;
    }
    audio.join();
    CHECK(accepted);
    CHECK(stopped);
}

namespace
{
using Sources = std::array<std::unique_ptr<Track>, kSampleSlotCount>;
using Gains = std::array<unsigned, kSampleSlotCount>;
} // namespace

TEST_CASE("Bank activation is all-or-none, including empty slots and wrapping the ring",
          "[sampler][pad-bank]")
{
    HeldPad pad;
    pad.setup();
    auto &engine = pad.engine;
    Sources tracks{};
    Gains gains{50, 100, 100, 100, 100, 100, 100, 0};
    auto old = sampleSource();
    REQUIRE(engine.installPad(Deck::a, 3, old));
    pad.render();
    tracks[0] = sampleSource();
    tracks[7] = sampleSource();
    const auto *first = tracks[0].get();
    CHECK_FALSE(engine.installPadBank(Deck::count, tracks, gains));
    CHECK_FALSE(engine.padBankReady(Deck::count));
    tracks[7]->right.back() = std::numeric_limits<float>::infinity();
    CHECK_FALSE(engine.installPadBank(Deck::a, tracks, gains));
    tracks[7]->right.back() = .25F;
    gains[7] = 101;
    CHECK_FALSE(engine.installPadBank(Deck::a, tracks, gains));
    gains[7] = 0;
    REQUIRE(engine.triggerPad(Deck::a, 3, true));
    CHECK_FALSE(engine.installPadBank(Deck::a, tracks, gains));
    pad.render();
    CHECK(pad.left.back() == .25F);
    CHECK_FALSE(engine.installPadBank(Deck::a, tracks, gains));
    REQUIRE(engine.triggerPad(Deck::a, 3, false));
    pad.render(kFade - 1);
    CHECK_FALSE(engine.installPadBank(Deck::a, tracks, gains));
    pad.render(1);
    for (int i = 0; i < 25; ++i)
        REQUIRE(engine.seek(Deck::a, 0));
    CHECK_FALSE(engine.installPadBank(Deck::a, tracks, gains));
    CHECK(tracks[0].get() == first);
    REQUIRE(tracks[7]);
    pad.render();
    REQUIRE(engine.installPadBank(Deck::a, tracks, gains));
    CHECK_FALSE(tracks[0]);
    CHECK_FALSE(tracks[7]);
    CHECK_FALSE(engine.padBankReady(Deck::a));
    CHECK(engine.padBankReady(Deck::b));
    CHECK_FALSE(engine.setPadLevel(Deck::a, 0, 75));
    CHECK_FALSE(engine.triggerSample(Deck::a, 1, 0., .1, true));
    for (unsigned slot = 0; slot < tracks.size(); ++slot)
    {
        CHECK(engine.padPending(Deck::a, slot));
        CHECK_FALSE(engine.triggerPad(Deck::a, slot, true));
        CHECK(engine.triggerPad(Deck::a, slot, false));
    }
    pad.render();
    REQUIRE(engine.padBankReady(Deck::a));
    CHECK_FALSE(engine.triggerPad(Deck::a, 3, true));
    CHECK_FALSE(engine.setPadLevel(Deck::a, 3, 50));
    REQUIRE(engine.triggerPad(Deck::a, 7, true));
    pad.render();
    CHECK(std::ranges::count(pad.left, 0.F) == 1024);
    CHECK(engine.snapshot().decks[0].sampleActive[7]);
    REQUIRE(engine.triggerPad(Deck::a, 0, true));
    pad.render();
    CHECK(pad.left.back() == .125F);
}

TEST_CASE("A muted pad keeps time, ramps independently and does not trim the next assignment",
          "[sampler][pad-bank]")
{
    HeldPad pad;
    auto &engine = pad.engine;
    Sources tracks{};
    tracks[0] = sampleSource();
    tracks[1] = sampleSource();
    tracks[0]->right[2048] = .75F;
    REQUIRE(engine.installPadBank(Deck::a, tracks, Gains{100, 50}));
    REQUIRE(engine.padBankReady(Deck::a));
    CHECK_FALSE(engine.setPadLevel(Deck::count, 0, 0));
    CHECK_FALSE(engine.setPadLevel(Deck::a, 0, 101));
    CHECK_FALSE(engine.setPadLevel(Deck::a, 8, 0));
    pad.setup();
    REQUIRE(engine.triggerPad(Deck::a, 0, true));
    REQUIRE(engine.triggerPad(Deck::a, 1, true));
    pad.render();
    CHECK(pad.left.back() == .375F);
    for (int i = 0; i < 32; ++i)
        REQUIRE(engine.seek(Deck::a, 0));
    REQUIRE_FALSE(engine.seek(Deck::a, 0));
    REQUIRE(engine.setPadLevel(Deck::a, 0, 0));
    pad.render();
    for (std::size_t i = 0; i < kFade; ++i)
    {
        const auto expected = .375F - .25F * static_cast<float>(i + 1) / kFade;
        REQUIRE(std::abs(pad.left[i] - expected) < 1.e-6F);
    }
    CHECK(pad.left.back() == .125F);
    CHECK(engine.snapshot().decks[0].sampleActive[0]);
    REQUIRE(engine.setPadLevel(Deck::a, 0, 50));
    pad.render();
    CHECK(std::abs(pad.right[0] - (.75F * .5F / kFade - .125F)) < 1.e-6F);
    CHECK(pad.left.back() == .25F);
    REQUIRE(engine.triggerPad(Deck::a, 0, false));
    REQUIRE(engine.triggerPad(Deck::a, 1, false));
    pad.render();
    REQUIRE(engine.triggerSample(Deck::a, 0, 0, .1, true));
    pad.render();
    CHECK(pad.left.back() == .25F);
    REQUIRE(engine.triggerSample(Deck::a, 0, 0, 0, true));
    pad.render();
    auto source = sampleSource();
    REQUIRE(engine.installPad(Deck::a, 0, source));
    pad.render();
    REQUIRE(engine.triggerPad(Deck::a, 0, true));
    pad.render();
    CHECK(pad.left.back() == .25F);
}

TEST_CASE("Concurrent bank changes preserve the other deck and acknowledge the entire bank",
          "[sampler][pad-bank][concurrency]")
{
    HeldPad pad;
    auto &engine = pad.engine;
    auto other = sampleSource();
    REQUIRE(engine.installPad(Deck::b, 0, other));
    REQUIRE(engine.prepare(kRate));
    REQUIRE(engine.triggerPad(Deck::b, 0, true));
    pad.render();
    constexpr int kRounds = 32;
    std::barrier gate(2);
    bool outputValid = true;
    std::thread audio(
        [&]
        {
            for (int i = 0; i < kRounds * 4; ++i)
            {
                gate.arrive_and_wait();
                pad.render(128);
                gate.arrive_and_wait();
                pad.render();
                const auto expected = i % 4 == 1 ? .25F : .125F;
                outputValid &= pad.left.back() == expected && pad.right.back() == -expected;
                gate.arrive_and_wait();
            }
        });
    const auto race = [&](auto action)
    {
        gate.arrive_and_wait();
        const auto accepted = action();
        gate.arrive_and_wait();
        gate.arrive_and_wait();
        return accepted;
    };
    bool valid = true;
    for (unsigned i = 0; i < kRounds; ++i)
    {
        const auto index = i % 8;
        Sources tracks{};
        tracks[index] = sampleSource();
        Gains gains{};
        gains[index] = 100;
        valid &= race([&] { return engine.installPadBank(Deck::a, tracks, gains); });
        valid &= engine.padBankReady(Deck::a) && !tracks[index];
        valid &= race([&] { return engine.triggerPad(Deck::a, index, true); });
        valid &= race([&] { return engine.setPadLevel(Deck::a, index, 0); });
        valid &= race([&] { return engine.triggerPad(Deck::a, index, false); });
    }
    audio.join();
    CHECK(valid);
    CHECK(outputValid);
}
} // namespace dj::audio
