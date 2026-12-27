#include "audio/devices/CueBridge.h"
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <thread>

namespace dj::audio
{
namespace
{
using Block = std::array<float, 128>;
struct Fixture
{
    CueBridge bridge;
    Block x{}, y{}, l{}, r{};

    void produce(float level)
    {
        x.fill(level);
        y.fill(-level);
        bridge.push(bridge.token(), x.data(), y.data(), 128);
    }

    void consume() { bridge.pull(l.data(), r.data(), 128); }

    auto matches(float level) const -> bool
    {
        for (std::size_t i = 0; i < l.size(); ++i)
            if (!std::isfinite(l[i]) || std::abs(l[i] - level) > 1.e-5F || l[i] != -r[i])
                return false;
        return true;
    }
};
} // namespace

TEST_CASE_METHOD(Fixture, "Cue bridge never replays a previous route or stale backlog", "[cue]")
{
    REQUIRE_FALSE(bridge.start(0., 128, 48000., 128));
    REQUIRE_FALSE(bridge.start(48000., 128, std::numeric_limits<double>::quiet_NaN(), 128));
    REQUIRE_FALSE(bridge.start(48000., 128, 48000., 4097));
    REQUIRE(bridge.start(48000., 128, 48000., 128));
    const auto prior = bridge.token();
    produce(.5F);
    produce(.5F);
    consume();
    CHECK(matches(0.F));
    produce(.5F);
    consume();
    CHECK(matches(.5F));
    bridge.stop();
    consume();
    CHECK(matches(0.F));
    REQUIRE(bridge.start(48000., 128, 48000., 128));
    for (int i = 0; i < 4; ++i)
        bridge.push(prior, x.data(), y.data(), 128);
    consume();
    CHECK(matches(0.F));
    for (int i = 0; i < 600; ++i)
        produce(.75F);
    consume();
    CHECK(matches(0.F));
    const auto drops = bridge.losses();
    CHECK(drops > 0);
    for (int i = 0; i < 3; ++i)
        produce(.125F);
    consume();
    CHECK(matches(.125F));
    consume();
    consume();
    CHECK(matches(0.F));
    CHECK(bridge.losses() > drops);
}

TEST_CASE_METHOD(Fixture, "Independent clocks keep the stereo cue primed", "[cue]")
{
    for (double source : {44100., 48000.})
        for (double sink : {44100., 48000.})
            for (double skew : {.9997, 1.0003})
            {
                REQUIRE(bridge.start(source, 128, sink, 128));
                double next = 0.;
                for (int i = 0; i < 2200; ++i)
                {
                    const auto now = i * 128. / (sink * skew);
                    while (next <= now)
                    {
                        produce(.25F);
                        next += 128. / source;
                    }
                    consume();
                    if (i > 10 && !matches(.25F))
                        FAIL("unexpected gap, drift or channel swap");
                }
                CHECK(bridge.losses() == 0);
            }
}

TEST_CASE_METHOD(Fixture, "Concurrent cue route changes while rendering the master", "[cue]")
{
    REQUIRE(bridge.start(48000., 128, 44100., 128));
    std::atomic<bool> done{};
    std::atomic<unsigned> blocks{};
    std::jthread producer(
        [&](std::stop_token stop)
        {
            while (!stop.stop_requested() && !done.load())
            {
                produce(.25F);
                ++blocks;
                std::this_thread::yield();
            }
        });
    while (blocks.load() < 4)
        std::this_thread::yield();
    for (int i = 0; i < 40; ++i)
    {
        bridge.stop();
        consume();
        REQUIRE(matches(0.F));
        REQUIRE(bridge.start(48000., 128, i % 2 == 0 ? 48000. : 44100., 128));
        for (int count = 0; count < 20; ++count)
        {
            consume();
            REQUIRE((matches(0.F) || matches(.25F)));
        }
    }
    done.store(true);
}
} // namespace dj::audio
