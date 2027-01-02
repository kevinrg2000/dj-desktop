#include "audio/engine/Engine.h"
#include "audio/engine/PluginSend.h"

#include <catch2/catch_test_macros.hpp>

#include <limits>

namespace dj::audio
{
namespace
{
auto pluginProbe(float sample) -> std::unique_ptr<Track>
{
    auto track = std::make_unique<Track>();
    track->sampleRateHz = 48000;
    track->left.assign(48000, sample);
    track->right.assign(48000, -sample);
    return track;
}

void respond(PluginExchange &link, float amplitude)
{
    PluginPacket packet;
    while (link.input.pop(packet))
    {
        packet.left.fill(amplitude);
        packet.right.fill(-amplitude);
        REQUIRE(link.output.push(packet));
    }
}
} // namespace

TEST_CASE("An external deck send excludes private audio and honors master before recording",
          "[plugin]")
{
    for (unsigned token : {2U, 3U})
    {
        PluginExchange link;
        Engine engine(&link);
        REQUIRE(engine.prepare(48000));
        const bool b = token == 3;
        REQUIRE(engine.setCrossfader(b ? 1.F : 0.F));
        REQUIRE(engine.setMaster(.5F));
        REQUIRE(engine.setMonitor(b, !b, 0, 1));
        REQUIRE(engine.load(Deck::a, pluginProbe(.25F), {1}));
        REQUIRE(engine.load(Deck::b, pluginProbe(.125F), {2}));
        REQUIRE(engine.play(Deck::a));
        REQUIRE(engine.play(Deck::b));
        std::array<float, 512> l{}, r{}, cl{}, cr{};
        const auto render = [&] { engine.render(l.data(), r.data(), 512, cl.data(), cr.data()); };
        render();
        link.token.store(token);
        link.percent.store(50);
        for (int i = 0; i < 8; ++i)
        {
            render();
            PluginPacket packet;
            for (int n = 0; n < 2; ++n)
            {
                REQUIRE(link.input.pop(packet));
                CHECK(packet.left[0] == (b ? .125F : .25F));
                CHECK(packet.right.back() == -packet.left[0]);
                REQUIRE(link.output.push(packet));
            }
            CHECK(cl.back() == (b ? .25F : .125F));
            CHECK(cr.back() == -cl.back());
            CHECK(l.back() == (b ? .125F : .25F) * (i < 4 ? .5F : .75F));
            CHECK(r.back() == -l.back());
        }
        REQUIRE(engine.setMaster(0));
        render();
        CHECK(l.back() == 0);
        CHECK(cl.back() > 0);
        engine.disconnect();
        CHECK(link.token.load() == 0);
        CHECK(link.rate.load() == 0);
    }
}

TEST_CASE("External returns follow sample time, ignore late and invalid buffers and fade to dry",
          "[plugin]")
{
    PluginExchange exchange;
    detail::PluginSend bus(&exchange);
    bus.configure(44100);
    exchange.percent.store(100);
    exchange.token.store(2);
    constexpr detail::Stereo source{.25F, -.125F};
    const auto render = [&](unsigned frames)
    {
        detail::Stereo result;
        for (unsigned i = 0; i < frames; ++i)
        {
            if (i % 157 == 0)
                bus.begin(1, 2);
            result = bus.mix(source, {});
        }
        return result.left;
    };
    CHECK(render(kPluginDelay) == .25F);
    respond(exchange, .25F);
    CHECK(render(256) == .5F);
    CHECK(render(kPluginDelay) == .25F);
    CHECK(exchange.misses.load() > 0);
    respond(exchange, std::numeric_limits<float>::infinity());
    CHECK(render(kPluginDelay) == .25F);
    respond(exchange, .25F);
    CHECK(render(256) == .5F);
    exchange.token.store(5);
    CHECK(render(128) == .25F);
    CHECK(render(kPluginDelay) == .25F);
    exchange.token.store(0);
    CHECK(render(512) == .25F);
}

TEST_CASE("An unresponsive auxiliary process never blocks the direct signal", "[plugin]")
{
    PluginExchange exchange;
    detail::PluginSend bus(&exchange);
    bus.configure(48000);
    exchange.token.store(3);
    bus.begin(1, 2);
    bool clean = true;
    for (unsigned i = 0; i < 96000; ++i)
        clean &= bus.mix({.25F, -.125F}, {}).left == .25F;
    CHECK(clean);
    CHECK(exchange.misses.load() > 0);
    PluginPacket packet;
    REQUIRE(exchange.input.pop(packet));
    CHECK(packet.left[0] == 0.F);
}
TEST_CASE("An invalid callback, a new device or a replacement never replay a held return",
          "[plugin]")
{
    for (int cause = 0; cause < 3; ++cause)
    {
        PluginExchange exchange;
        detail::PluginSend bus(&exchange);
        bus.configure(48000);
        exchange.token.store(2);
        bus.begin(1, 2);
        for (unsigned i = 0; i < kPluginDelay; ++i)
            bus.mix({}, {});
        respond(exchange, .25F);
        detail::Stereo wet;
        for (int i = 0; i < 256; ++i)
            wet = bus.mix({}, {});
        REQUIRE(wet.left > 0);
        if (cause == 0)
            bus.configure(44100);
        else if (cause == 1)
            bus.invalidate();
        bus.begin(cause == 2 ? 3 : 1, 2);
        bool silent = true;
        for (unsigned i = 0; i < kPluginDelay + 256; ++i)
        {
            const auto sample = bus.mix({}, {});
            silent &= sample.left == 0 && sample.right == 0;
        }
        CHECK(silent);
    }
}
TEST_CASE("A malformed future frame cannot block a valid plugin response", "[plugin]")
{
    PluginExchange exchange;
    detail::PluginSend bus(&exchange);
    bus.configure(48000);
    exchange.token.store(2);
    bus.begin(1, 2);
    for (unsigned i = 0; i < kPluginDelay; ++i)
        bus.mix({}, {});
    PluginPacket packet;
    REQUIRE(exchange.input.pop(packet));
    auto invalid = packet;
    invalid.frame = std::numeric_limits<std::uint64_t>::max();
    REQUIRE(exchange.output.push(invalid));
    invalid.frame = 1;
    REQUIRE(exchange.output.push(invalid));
    invalid.frame = kPluginDelay;
    REQUIRE(exchange.output.push(invalid));
    invalid.frame = 0;
    invalid.activation = 5;
    REQUIRE(exchange.output.push(invalid));
    packet.left.fill(.25F);
    REQUIRE(exchange.output.push(packet));
    detail::Stereo wet;
    for (int i = 0; i < 256; ++i)
        wet = bus.mix({}, {});
    CHECK(wet.left > 0);
    CHECK(exchange.misses.load() == 0);
}
} // namespace dj::audio
