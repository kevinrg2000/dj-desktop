#include "audio/engine/Engine.h"
#include "audio/engine/MasterQueue.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <barrier>
#include <limits>
#include <thread>

namespace dj::audio
{
namespace
{
auto silence(std::size_t length, int rate = 48000) -> std::unique_ptr<Track>
{
    auto track = std::make_unique<Track>();
    track->sampleRateHz = rate;
    track->left.resize(length);
    track->right.resize(length);
    return track;
}
struct Output
{
    std::array<float, MasterBlock::kMaxFrames + 1> left{}, right{}, pflL{}, pflR{};
    void render(Engine &engine, int frames)
    {
        engine.render(left.data(), right.data(), frames, pflL.data(), pflR.data());
    }
    auto same(const MasterBlock &block) const -> bool
    {
        return std::ranges::equal(std::span(left).first(block.frames),
                                  std::span(block.left).first(block.frames)) &&
               std::ranges::equal(std::span(right).first(block.frames),
                                  std::span(block.right).first(block.frames));
    }
};
} // namespace

TEST_CASE("Record the full clock, including all silence, at both rates and each block size")
{
    for (const int rate : {44100, 48000})
        for (const int frames : {128, 256, 512})
        {
            CAPTURE(rate, frames);
            Engine engine;
            Output out;
            auto &rec = engine.recorder();
            REQUIRE(engine.prepare(rate));
            out.render(engine, 37);
            REQUIRE(rec.start(7, rate));
            CHECK(rec.status().state == MasterState::starting);
            MasterBlock block;
            CHECK_FALSE(rec.pop(block));
            const auto count = static_cast<std::size_t>(frames);
            for (std::size_t i = 0; i < 2200; ++i)
            {
                out.render(engine, frames);
                REQUIRE(rec.pop(block));
                REQUIRE(block.session == 7);
                REQUIRE(block.firstFrame == 37 + i * count);
                REQUIRE(block.frames == count);
                REQUIRE(out.same(block));
            }
            CHECK_FALSE(rec.pop(block));
            CHECK(rec.status().rate == rate);
            CHECK(rec.status().state == MasterState::recording);
            CHECK(rec.status().frames == 2200 * count);
            REQUIRE(rec.stop(7));
            CHECK(rec.status().state == MasterState::stopping);
            out.render(engine, frames);
            CHECK(rec.status().state == MasterState::stopped);
            CHECK(rec.status().frames == 2200 * count);
            CHECK_FALSE(rec.pop(block));
            REQUIRE(rec.release(7));
        }
}

TEST_CASE("Control validates generations and routes, including stop before the first callback")
{
    Engine engine;
    auto &rec = engine.recorder();
    CHECK_FALSE(rec.start(1, 48000));
    REQUIRE(engine.prepare(96000));
    CHECK_FALSE(rec.start(1, 96000));
    CHECK(engine.snapshot().connected);
    REQUIRE(engine.prepare(44100));
    CHECK_FALSE(rec.start(1, 48000));
    CHECK_FALSE(rec.start(0, 44100));
    REQUIRE(rec.start(1, 44100));
    CHECK_FALSE(rec.start(2, 44100));
    CHECK_FALSE(rec.stop(2));
    CHECK_FALSE(rec.release(1));
    CHECK(rec.stop(1));
    CHECK(rec.status().state == MasterState::stopped);
    CHECK(rec.status().frames == 0);
    CHECK_FALSE(rec.stop(1));
    CHECK_FALSE(rec.cancel(1));
    CHECK_FALSE(rec.release(2));
    REQUIRE(rec.release(1));
    CHECK(rec.status().state == MasterState::idle);
    CHECK_FALSE(rec.start(1, 44100));
    REQUIRE(rec.start(2, 44100));
    CHECK_FALSE(rec.stop(1));
    REQUIRE(rec.cancel(2));
    CHECK(rec.status().state == MasterState::cancelled);
    REQUIRE(rec.release(2));
    REQUIRE(rec.start(3, 44100));
    engine.disconnect();
    CHECK(rec.status().state == MasterState::disconnected);
    REQUIRE(rec.release(3));
}

TEST_CASE("Disconnection and teardown preserve only whole previously accepted blocks")
{
    for (int mode = 0; mode < 5; ++mode)
    {
        CAPTURE(mode);
        Engine engine;
        Output output;
        auto &rec = engine.recorder();
        REQUIRE(engine.prepare(48000));
        REQUIRE(rec.start(3, 48000));
        output.render(engine, 128);
        if (mode == 0)
            REQUIRE(rec.stop(3));
        if (mode == 1)
            REQUIRE(rec.cancel(3));
        if (mode == 2)
            engine.render(nullptr, output.right.data(), 128);
        if (mode == 3)
            REQUIRE(engine.prepare(48000));
        else
            engine.disconnect();
        const auto expected = mode == 0   ? MasterState::stopped
                              : mode == 1 ? MasterState::cancelled
                                          : MasterState::disconnected;
        CHECK(rec.status().state == expected);
        REQUIRE(engine.prepare(44100));
        output.render(engine, 256);
        CHECK(rec.status().state == expected);
        CHECK(rec.status().rate == 48000);
        CHECK(rec.status().frames == 128);
        CHECK_FALSE(rec.release(3));
        CHECK_FALSE(rec.start(4, 44100));
        MasterBlock block;
        REQUIRE(rec.pop(block));
        CHECK(block.session == 3);
        CHECK(block.frames == 128);
        CHECK_FALSE(rec.pop(block));
        REQUIRE(rec.release(3));
        REQUIRE(rec.start(4, 44100));
        output.render(engine, 256);
        REQUIRE(rec.cancel(4));
        output.render(engine, 128);
        CHECK(rec.status().state == MasterState::cancelled);
        REQUIRE(rec.pop(block));
        CHECK(block.session == 4);
        CHECK(block.firstFrame == 384);
        CHECK(block.frames == 256);
        CHECK_FALSE(rec.pop(block));
        REQUIRE(rec.release(4));
    }
}

TEST_CASE("The master tap follows clipping, ignores PFL and coexists with Compases")
{
    Engine engine;
    Output output;
    auto &rec = engine.recorder();
    REQUIRE(engine.prepare(48000));
    auto a = silence(192000);
    auto b = silence(192000);
    a->left[96000] = 1;
    a->right[96000] = -1;
    b->left[96001] = 0.25F;
    const auto loadedA = engine.load(Deck::a, std::move(a));
    const auto loadedB = engine.load(Deck::b, std::move(b));
    REQUIRE(loadedA);
    REQUIRE(loadedB);
    REQUIRE(engine.play(Deck::a));
    REQUIRE(engine.play(Deck::b));
    REQUIRE(engine.setPerformance(Deck::a, {.gain = 2}));
    REQUIRE(engine.setMonitor(false, true, 0, 1));
    REQUIRE(engine.setCrossfader(0));
    REQUIRE(engine.setMaster(0.75F));
    output.render(engine, 128);
    REQUIRE(engine.armCapture(CaptureSource::master, 0, 12000, 1));
    REQUIRE(rec.start(30, 48000));
    MasterBlock block;
    for (std::size_t n = 128; n < 192000; n += 128)
    {
        output.render(engine, 128);
        REQUIRE(rec.pop(block));
        REQUIRE(output.same(block));
        if (n == 96000)
        {
            CHECK(block.left[0] == 1);
            CHECK(block.right[0] == -1);
            CHECK(output.pflL[1] == 0.25F);
            CHECK(block.left[1] == 0);
        }
    }
    const auto take = engine.takeCapture();
    REQUIRE(take);
    CHECK(take->left.front() == 1);
    CHECK(take->right.front() == -1);
    CHECK(take->left[1] == 0);
    REQUIRE(engine.unload(Deck::a));
    REQUIRE(engine.unload(Deck::b));
    output.render(engine, 512);
    REQUIRE(rec.pop(block));
    CHECK(block.firstFrame == 192000);
    CHECK(block.frames == 512);
    CHECK(rec.status().state == MasterState::recording);
}

TEST_CASE("Full queue never overwrites data or blocks an explicit stop")
{
    for (int mode = 0; mode < 4; ++mode)
    {
        Engine engine;
        Output out;
        auto &rec = engine.recorder();
        REQUIRE(engine.prepare(48000));
        REQUIRE(engine.load(Deck::a, silence(400000)));
        REQUIRE(engine.play(Deck::a));
        REQUIRE(rec.start(8, 48000));
        const int count = mode == 0 ? 64 : 512;
        const auto frames = static_cast<std::size_t>(count);
        const auto n =
            std::min(detail::MasterQueue::kEntries, detail::MasterQueue::kFrames / frames);
        for (std::size_t i = 0; i < n; ++i)
            out.render(engine, count);
        REQUIRE(rec.status().state == MasterState::recording);
        if (mode == 2)
            REQUIRE(rec.stop(8));
        if (mode == 3)
            REQUIRE(rec.cancel(8));
        out.render(engine, count);
        const auto status = rec.status();
        CHECK(status.state == (mode == 2   ? MasterState::stopped
                               : mode == 3 ? MasterState::cancelled
                                           : MasterState::overflow));
        CHECK(status.frames == n * frames);
        CHECK(engine.snapshot().decks[0].state == State::playing);
        CHECK(engine.snapshot().clockFrames == (n + 1) * frames);
        MasterBlock block;
        for (std::size_t i = 0; i < n; ++i)
        {
            REQUIRE(rec.pop(block));
            REQUIRE(block.firstFrame == i * frames);
        }
        CHECK_FALSE(rec.pop(block));
        REQUIRE(rec.release(8));
        REQUIRE(rec.start(9, 48000));
        out.render(engine, 4097);
        CHECK(rec.status().state == MasterState::overflow);
        CHECK(rec.status().frames == 0);
        REQUIRE(rec.release(9));
    }
}

TEST_CASE("Crossing the sample ring boundary retains every control value and rejects clock holes")
{
    auto queue = std::make_unique<detail::MasterQueue>();
    MasterBlock expected, actual;
    std::uint64_t clock = 1'000'000'000'000ULL;
    for (std::size_t b = 0; b < 3000; ++b)
    {
        const auto size = 1 + b * 117 % MasterBlock::kMaxFrames;
        auto l = std::span(expected.left).first(size), r = std::span(expected.right).first(size);
        for (std::size_t i = 0; i < size; ++i)
        {
            l[i] = static_cast<float>(i);
            r[i] = -static_cast<float>(b);
        }
        REQUIRE(queue->push(10, clock, l, r) == MasterState::recording);
        REQUIRE(queue->pop(actual));
        REQUIRE(actual.firstFrame == clock);
        REQUIRE(actual.frames == size);
        REQUIRE(std::ranges::equal(l, std::span(actual.left).first(size)));
        REQUIRE(std::ranges::equal(r, std::span(actual.right).first(size)));
        clock += size;
    }
    CHECK(queue->push(10, clock + 1, expected.left, expected.right) == MasterState::discontinuity);
    CHECK(queue->empty());
    queue = std::make_unique<detail::MasterQueue>();
    CHECK(queue->push(10, std::numeric_limits<std::uint64_t>::max(), expected.left,
                      expected.right) == MasterState::discontinuity);
    CHECK(queue->empty());
}
} // namespace dj::audio
