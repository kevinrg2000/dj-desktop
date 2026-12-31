#include "audio/engine/Engine.h"

#include <catch2/catch_test_macros.hpp>

#include <barrier>
#include <cmath>
#include <thread>

namespace dj::audio
{
namespace
{
struct FollowRig
{
    Engine engine;
    std::array<float, 512> left{}, right{};
    PhaseGrid grid{{{1, 120., 0.}, {2, 120., 0.}}};

    explicit FollowRig(int rate = 48000)
    {
        REQUIRE(engine.prepare(rate));
        for (auto deck : {Deck::a, Deck::b})
        {
            auto track = std::make_unique<Track>();
            track->sampleRateHz = deck == Deck::a ? 48000 : 44100;
            track->left.resize(48000 * 7);
            track->right.resize(track->left.size());
            const auto loaded = engine.load(deck, std::move(track),
                                            {grid[static_cast<std::size_t>(deck)].generation});
            REQUIRE(loaded);
            REQUIRE(engine.play(deck));
        }
        render();
    }

    auto render(int count = 128) -> Snapshot
    {
        engine.render(left.data(), right.data(), count);
        return engine.snapshot();
    }
};
} // namespace

TEST_CASE("Continuous follow slews in both directions without seeking or moving the reference")
{
    for (int rate : {44100, 48000})
        for (int block : {128, 256, 512})
        {
            FollowRig rig(rate);
            for (int warmup = 0; warmup < 4; ++warmup)
                rig.render(512);
            const auto id = block == 256 ? Deck::b : Deck::a;
            const auto i = static_cast<std::size_t>(id);
            rig.grid[i].anchorSeconds = block == 512 ? .048 : 0.;
            rig.grid[1U - i].anchorSeconds = .024;
            const auto ticket = rig.engine.startFollow(id, rig.grid);
            REQUIRE(ticket);
            auto previous = rig.render(block);
            CHECK(previous.follow.active);
            CHECK(previous.follow.ticket == ticket);
            CHECK(previous.decks[i].stableSpeed == 0.);
            CHECK(rig.render(block).follow.correcting);
            previous = rig.engine.snapshot();
            double maxVariation{}, maxReference{};
            for (int n = 0; n < 4 * rate / block; ++n)
            {
                const auto now = rig.render(block);
                const auto deviation = [&](std::size_t j)
                {
                    return std::abs(
                        (now.decks[j].positionSeconds - previous.decks[j].positionSeconds) * rate /
                            block -
                        1.);
                };
                maxVariation = std::max(maxVariation, deviation(i));
                maxReference = std::max(maxReference, deviation(1U - i));
                previous = now;
            }
            CHECK(maxVariation <= .01001);
            CHECK(maxVariation > .009);
            CHECK(maxReference < 1.e-7);
            CHECK(previous.follow.aligned);
            CHECK(std::abs(previous.decks[i].positionSeconds -
                           previous.decks[1U - i].positionSeconds - rig.grid[i].anchorSeconds +
                           .024) < .002);
        }
}

TEST_CASE("Continuous follow requires a matching upcoming pulse on measured maps", "[follow]")
{
    FollowRig rig;
    rig.grid[0].window = PhaseWindow{{0., .5, 1.}, 3};
    rig.grid[1].window = PhaseWindow{{0., .54, 1.}, 3};
    const auto ticket = rig.engine.startFollow(Deck::b, rig.grid);
    REQUIRE(ticket);
    REQUIRE(rig.render().follow.active);
    const auto divergent = rig.render();
    CHECK_FALSE(divergent.follow.aligned);
    CHECK_FALSE(divergent.follow.correcting);
    rig.grid[1].window = rig.grid[0].window;
    rig.engine.refreshFollow(ticket, rig.grid);
    CHECK(rig.render().follow.aligned);
}

TEST_CASE("Follow ignores stale grids and never resumes after transport changes")
{
    FollowRig rig;
    CHECK_FALSE(rig.engine.startFollow(Deck::count, {}));
    const auto first = rig.engine.startFollow(Deck::b, {});
    REQUIRE(first);
    CHECK(rig.render().follow.active);
    CHECK_FALSE(rig.render().follow.aligned);
    rig.engine.refreshFollow(first, rig.grid);
    CHECK(rig.render().follow.aligned);
    ++rig.grid[0].generation;
    rig.engine.refreshFollow(first, rig.grid);
    CHECK_FALSE(rig.render().follow.aligned);
    REQUIRE(rig.engine.seek(Deck::a, 1.));
    rig.engine.refreshFollow(first, rig.grid);
    CHECK_FALSE(rig.render().follow.active);
    const auto second = rig.engine.startFollow(Deck::a, {});
    REQUIRE(second > first);
    rig.engine.refreshFollow(first, rig.grid);
    CHECK(rig.render().follow.active);
    rig.engine.cancelFollow();
    CHECK_FALSE(rig.render().follow.active);
    REQUIRE(rig.engine.startFollow(Deck::b, {}));
    REQUIRE(rig.engine.pause(Deck::b));
    REQUIRE(rig.engine.play(Deck::b));
    CHECK_FALSE(rig.render().follow.active);
    REQUIRE(rig.engine.startFollow(Deck::a, {}));
    rig.engine.disconnect();
    CHECK_FALSE(rig.engine.snapshot().follow.active);
    CHECK_FALSE(rig.engine.startFollow(Deck::a, {}));
}
TEST_CASE("Follow honours the initial phase alignment across interleaved audio blocks")
{
    for (int block : {128, 256, 512})
        for (int extra : {0, 1, 2})
        {
            FollowRig rig;
            rig.grid[0].anchorSeconds = .16;
            rig.grid[1].anchorSeconds = .10;
            REQUIRE(rig.engine.startFollow(Deck::a, rig.grid));
            for (int i = 0; i < extra; ++i)
                rig.render(block);
            REQUIRE(rig.engine.syncPhase(Deck::a, rig.grid));
            const auto aligned = rig.render(block);
            REQUIRE(aligned.aligned);
            CHECK_FALSE(aligned.follow.correcting);
            auto final = aligned;
            for (int i = 0; i < 12; ++i)
                final = rig.render(block);
            CHECK(final.follow.aligned);
            CHECK(std::abs(final.decks[0].positionSeconds - final.decks[1].positionSeconds - .06) <
                  .0001);
        }
}
TEST_CASE("Concurrent follow refresh and cancellation never revive a retired link")
{
    FollowRig rig;
    std::barrier boundary(2);
    constexpr int kRounds = 32;
    std::thread render(
        [&]
        {
            for (int n = 0; n < kRounds; ++n)
            {
                boundary.arrive_and_wait();
                for (int i = 0; i < 8; ++i)
                    rig.engine.render(rig.left.data(), rig.right.data(), 128);
                boundary.arrive_and_wait();
            }
        });
    bool accepted = true;
    for (int n = 0; n < kRounds; ++n)
    {
        boundary.arrive_and_wait();
        const auto ticket = rig.engine.startFollow(n % 2 == 0 ? Deck::a : Deck::b, rig.grid);
        accepted = accepted && ticket != 0;
        for (int i = 0; i < 64; ++i)
        {
            rig.grid[0].anchorSeconds = static_cast<double>(i) * .001;
            rig.engine.refreshFollow(ticket, rig.grid);
        }
        rig.engine.cancelFollow();
        rig.engine.refreshFollow(ticket, rig.grid);
        boundary.arrive_and_wait();
    }
    render.join();
    CHECK(accepted);
    CHECK_FALSE(rig.render().follow.active);
}
} // namespace dj::audio
