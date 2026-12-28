#include "audio/engine/Engine.h"
#include "audio/engine/MasterQueue.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <barrier>
#include <thread>

namespace dj::audio
{
TEST_CASE("Concurrent producer and consumer wrap both rings without tearing or early reuse")
{
    auto queue = std::make_unique<detail::MasterQueue>();
    std::barrier checkpoint(2);
    constexpr std::size_t kBatches = 64, kBlocks = 128, kCount = 257;
    bool produced = true, received = true;
    std::thread writer(
        [&]
        {
            MasterBlock block;
            std::size_t next = 0;
            for (std::size_t i = 0; i < kBatches; ++i)
            {
                checkpoint.arrive_and_wait();
                auto read = [&]()
                {
                    while (queue->pop(block))
                    {
                        const auto all = [next](const auto &plane, float sign)
                        {
                            return std::ranges::all_of(
                                std::span(plane).first(kCount), [next, sign](float value)
                                { return value == sign * static_cast<float>(next); });
                        };
                        received = received && block.firstFrame == next * kCount &&
                                   block.session == 99 && block.frames == kCount &&
                                   all(block.left, 1) && all(block.right, -1);
                        ++next;
                    }
                };
                read();
                checkpoint.arrive_and_wait();
                read();
                checkpoint.arrive_and_wait();
            }
            received = received && next == kBatches * kBlocks;
        });
    std::array<float, kCount> left{}, right{};
    std::size_t n = 0;
    for (std::size_t i = 0; i < kBatches; ++i)
    {
        checkpoint.arrive_and_wait();
        for (std::size_t j = 0; j < kBlocks; ++j)
        {
            left.fill(static_cast<float>(n));
            right.fill(-static_cast<float>(n));
            produced =
                queue->push(99, n * kCount, left, right) == MasterState::recording && produced;
            ++n;
        }
        checkpoint.arrive_and_wait();
        checkpoint.arrive_and_wait();
    }
    writer.join();
    CHECK(produced);
    CHECK(received);
    CHECK(queue->empty());
    CHECK(queue->frames() == kBatches * kBlocks * kCount);
}

TEST_CASE("A stop racing a callback never exposes half a block or permits a stale session")
{
    Engine engine;
    REQUIRE(engine.prepare(48000));
    auto &rec = engine.recorder();
    std::barrier checkpoint(2);
    bool safe = true;
    constexpr std::uint64_t kPasses = 160;
    std::thread audio(
        [&]
        {
            std::array<float, 128> left{}, right{};
            for (std::uint64_t i = 1; i <= kPasses; ++i)
            {
                checkpoint.arrive_and_wait();
                if (i % 2 == 0)
                    engine.render(left.data(), right.data(), 128);
                checkpoint.arrive_and_wait();
                engine.render(left.data(), right.data(), 128);
                checkpoint.arrive_and_wait();
                engine.render(left.data(), right.data(), 128);
                checkpoint.arrive_and_wait();
            }
        });
    MasterBlock block;
    for (std::uint64_t i = 1; i <= kPasses; ++i)
    {
        safe = rec.start(i, 48000) && safe;
        checkpoint.arrive_and_wait();
        checkpoint.arrive_and_wait();
        safe = (i % 4 < 2 ? rec.stop(i) : rec.cancel(i)) && safe;
        checkpoint.arrive_and_wait();
        checkpoint.arrive_and_wait();
        const auto status = rec.status();
        const auto min = i % 2 == 0 ? 128U : 0U;
        safe = safe &&
               status.state == (i % 4 < 2 ? MasterState::stopped : MasterState::cancelled) &&
               status.session == i && (status.frames == min || status.frames == min + 128);
        std::uint64_t frames = 0;
        while (rec.pop(block))
        {
            safe = safe && block.session == i && block.frames == 128;
            frames += block.frames;
        }
        safe = rec.release(i) && safe && frames == status.frames;
    }
    audio.join();
    CHECK(safe);
}
} // namespace dj::audio
