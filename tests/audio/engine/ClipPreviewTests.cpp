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
auto plane(std::size_t frames, float level, int rate = 48000) -> std::unique_ptr<Track>
{
    auto pcm = std::make_unique<Track>();
    pcm->sampleRateHz = rate;
    pcm->left.assign(frames, level);
    pcm->right.assign(frames, -level);
    return pcm;
}

struct Bus
{
    std::array<float, 512> left{}, right{}, pflL{}, pflR{};
    void render(Engine &engine, int count)
    {
        engine.render(left.data(), right.data(), count, pflL.data(), pflR.data());
    }
    void advance(Engine &engine, int count)
    {
        while (count > 0)
        {
            const auto n = std::min(512, count);
            render(engine, n);
            count -= n;
        }
    }
};

void prepareSource(Engine &engine, int rate, CaptureSource source)
{
    REQUIRE(engine.setMonitor(true, false, 0, 1));
    REQUIRE(engine.prepare(rate));
    REQUIRE(engine.load(Deck::a, plane(130000, .125F, rate)));
    REQUIRE(engine.load(Deck::b, plane(130000, .25F, rate)));
    REQUIRE(engine.play(Deck::a));
    REQUIRE(engine.play(Deck::b));
    Bus{}.advance(engine, 512);
    REQUIRE(engine.armCapture(source, 512, 20000, 1));
}
} // namespace

TEST_CASE(
    "Compases preview changes only the selected output, never REC or deck and master captures",
    "[preview]")
{
    const auto route = GENERATE(PreviewRoute::headphones, PreviewRoute::master);
    for (const auto rate : {44100, 48000})
        for (const int frames : {128, 256, 512})
        {
            CAPTURE(route, rate, frames);
            const auto source = frames == 128   ? CaptureSource::a
                                : frames == 256 ? CaptureSource::b
                                                : CaptureSource::master;
            Engine primary, reference;
            prepareSource(primary, rate, source);
            prepareSource(reference, rate, source);
            REQUIRE(primary.previewClip(plane(513, .25F), true, false, route));
            REQUIRE(primary.recorder().start(1, rate));
            bool equal = true, isolated = true;
            Bus output, baseline;
            MasterBlock block;
            for (int i = 0; i < 120000; i += frames)
            {
                output.render(primary, frames);
                baseline.render(reference, frames);
                const auto n = static_cast<std::size_t>(frames);
                equal = equal && primary.recorder().pop(block) && block.frames == n &&
                        std::ranges::equal(std::span(block.left).first(n),
                                           std::span(baseline.left).first(n)) &&
                        std::ranges::equal(std::span(block.right).first(n),
                                           std::span(baseline.right).first(n));
                if (route == PreviewRoute::headphones)
                    isolated = isolated && output.left == baseline.left &&
                               output.right == baseline.right &&
                               output.pflL[n - 1] == baseline.pflL[n - 1] + .25F &&
                               output.pflR[n - 1] == baseline.pflR[n - 1] - .25F;
                else
                    isolated = isolated && output.pflL == baseline.pflL &&
                               output.pflR == baseline.pflR &&
                               output.left[n - 1] == baseline.left[n - 1] + .25F &&
                               output.right[n - 1] == baseline.right[n - 1] - .25F;
            }
            REQUIRE(equal);
            REQUIRE(isolated);
            const auto actual = primary.snapshot(), expected = reference.snapshot();
            CHECK(actual.clockFrames == expected.clockFrames);
            for (std::size_t i = 0; i < kDeckCount; ++i)
            {
                CHECK(actual.decks[i].state == expected.decks[i].state);
                CHECK(actual.decks[i].positionSeconds == expected.decks[i].positionSeconds);
            }
            const auto a = primary.takeCapture(), b = reference.takeCapture();
            REQUIRE(a);
            REQUIRE(b);
            CHECK(a->left == b->left);
            CHECK(a->right == b->right);
            primary.stopClipPreview();
            output.render(primary, frames);
            baseline.render(reference, frames);
            CHECK(output.pflL[127] == baseline.pflL[127]);
            CHECK(output.pflR[127] == baseline.pflR[127]);
            CHECK(output.left[127] == baseline.left[127]);
            CHECK(output.right[127] == baseline.right[127]);
        }
}

TEST_CASE("Public preview follows the master envelope once without a cue pair", "[preview]")
{
    Engine engine;
    Bus out;
    constexpr auto route = PreviewRoute::master;
    REQUIRE_FALSE(engine.previewClip(plane(128, .5F), true, false, route));
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.load(Deck::a, plane(10000, .5F)));
    REQUIRE(engine.play(Deck::a));
    REQUIRE(engine.setCrossfader(0.F));
    REQUIRE(engine.previewClip(plane(512, .5F), true, false, route));
    const auto render = [&](int frames)
    { engine.render(out.left.data(), out.right.data(), frames); };
    render(512);
    REQUIRE(out.left[511] == 1.F);
    REQUIRE(engine.setMaster(0.F));
    for (int block = 0; block < 4; ++block)
    {
        render(60);
        const auto expected = 1.F - static_cast<float>(block + 1) / 4.F;
        CHECK(std::abs(out.left[59] - expected) < 2.e-6F);
        CHECK(std::abs(out.right[59] + expected) < 2.e-6F);
    }
    REQUIRE(engine.previewClip(plane(512, 1.F), true, true, route));
    REQUIRE(engine.setMaster(1.F));
    render(272);
    CHECK(engine.clipPreviewSeconds() == 0.);
    render(512);
    CHECK(out.left[511] == 1.F);
    CHECK(out.right[511] == -1.F);
    REQUIRE(engine.previewClip(plane(512, -.5F), true, true, route));
    render(512);
    CHECK(out.left[511] == 1.F);
    render(128);
    CHECK(out.left[127] == 0.F);
    CHECK(out.right[127] == 0.F);
    CHECK(engine.clipPreviewActive());
}

TEST_CASE("Switching preview output never transfers a fade or a queued edit", "[preview]")
{
    const bool startPrivate = GENERATE(true, false);
    const auto oldRoute = startPrivate ? PreviewRoute::headphones : PreviewRoute::master;
    const auto nextRoute = startPrivate ? PreviewRoute::master : PreviewRoute::headphones;
    const auto stopFrames = GENERATE(-1, 0, 8);
    Engine engine;
    Bus out;
    REQUIRE(engine.setMonitor(false, false, 0, 1));
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.previewClip(plane(256, .75F), true, false, oldRoute));
    out.render(engine, 128);
    REQUIRE((startPrivate ? out.pflL : out.left)[127] == .75F);
    CHECK(!engine.previewClip(plane(256, .75F), true, true, nextRoute));
    REQUIRE(engine.previewClip(plane(256, .5F), true, true, oldRoute));
    out.render(engine, 32);
    if (stopFrames >= 0)
        engine.stopClipPreview();
    if (stopFrames > 0)
        out.render(engine, stopFrames);
    REQUIRE(engine.previewClip(plane(256, -.25F), true, false, nextRoute));
    CHECK(engine.clipPreviewSeconds() == 0.);
    out.render(engine, 512);
    const auto &active = startPrivate ? out.left : out.pflL;
    const auto &inactive = startPrivate ? out.pflL : out.left;
    CHECK(std::ranges::all_of(active, [](float x) { return x < 0.F; }));
    CHECK(std::ranges::all_of(inactive, [](float x) { return x == 0.F; }));
    CHECK(active.back() == -.25F);
}

TEST_CASE("Losing an output invalidates pending edits and never resumes preview", "[preview]")
{
    const auto route = GENERATE(PreviewRoute::headphones, PreviewRoute::master);
    Engine engine;
    Bus out;
    REQUIRE(engine.prepare(48000));
    REQUIRE_FALSE(engine.previewClip(plane(512, .5F), true, true, route));
    REQUIRE(engine.previewClip(plane(512, .5F), true, false, route));
    REQUIRE(engine.previewClip(plane(512, .25F), true, true, route));
    out.render(engine, 256);
    REQUIRE(engine.clipPreviewActive());
    REQUIRE(engine.previewClip(plane(512, .75F), true, true, route));
    if (route == PreviewRoute::headphones)
        engine.render(out.left.data(), out.right.data(), 512);
    else
        engine.render(nullptr, out.right.data(), 512, out.pflL.data(), out.pflR.data());
    CHECK(!engine.clipPreviewActive());
    CHECK(!engine.previewClip(plane(512, .5F), true, true, route));
    out.render(engine, 512);
    CHECK(std::ranges::all_of(out.left, [](float x) { return x == 0.F; }));
    CHECK(std::ranges::all_of(out.pflL, [](float x) { return x == 0.F; }));
    REQUIRE(engine.previewClip(plane(512, .75F), true, false, route));
    out.render(engine, 128);
    const auto epoch = engine.clipPreviewEpoch();
    engine.invalidateClipPreview();
    CHECK(engine.clipPreviewEpoch() != epoch);
    REQUIRE(engine.previewClip(plane(512, 0.F), true, false, route));
    out.render(engine, 512);
    CHECK(std::ranges::all_of(out.left, [](float x) { return x == 0.F; }));
    CHECK(std::ranges::all_of(out.pflL, [](float x) { return x == 0.F; }));
    engine.disconnect();
    REQUIRE(engine.prepare(44100));
    out.render(engine, 512);
    CHECK(!engine.clipPreviewActive());
}

TEST_CASE("Public preview drives the master meters and scope through the whole block", "[preview]")
{
    Engine engine;
    Bus bus;
    std::array<ScopePoint, 4> scope{};
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.previewClip(plane(96, .625F), false, false, PreviewRoute::master));
    bus.render(engine, 480);
    const auto snapshot = engine.snapshot();
    CHECK(snapshot.peakLeft == .625F);
    CHECK(snapshot.peakRight == .625F);
    CHECK(snapshot.decks[0].peak == 0.F);
    CHECK(snapshot.decks[1].peak == 0.F);
    REQUIRE(engine.readScope(scope) == 2);
    CHECK(scope[0].minimum == -.625F);
    CHECK(scope[0].maximum == .625F);
    CHECK(scope[1].minimum == 0.F);
    CHECK(scope[1].maximum == 0.F);
    REQUIRE(engine.previewClip(plane(512, .625F), true, false));
    bus.render(engine, 480);
    CHECK(engine.snapshot().peakLeft == 0.F);
    REQUIRE(engine.readScope(scope) == 2);
    CHECK(scope[0].maximum == 0.F);
    REQUIRE(engine.load(Deck::a, plane(4096, .75F)));
    REQUIRE(engine.play(Deck::a));
    REQUIRE(engine.setCrossfader(0.F));
    REQUIRE(engine.previewClip(plane(512, .625F), true, false, PreviewRoute::master));
    bus.render(engine, 480);
    CHECK(engine.snapshot().peakLeft == 1.375F);
    CHECK(engine.snapshot().peakRight == 1.375F);
    CHECK(engine.snapshot().decks[0].peak == .75F);
    REQUIRE(engine.readScope(scope) == 2);
    CHECK(scope[1].maximum == 1.F);
    CHECK(scope[1].minimum == -1.F);
    engine.stopClipPreview();
    bus.render(engine, 480);
    REQUIRE(engine.readScope(scope) == 2);
    CHECK(scope[1].maximum == .75F);
    CHECK(scope[1].minimum == -.75F);
}

TEST_CASE("Preview switches once at the next exact loop and honours cue mix and volume",
          "[preview]")
{
    Bus output;
    for (const auto rate : {44100, 48000, 88200})
    {
        Engine engine;
        REQUIRE(engine.setMonitor(false, false, 0, .5F));
        REQUIRE(engine.prepare(rate));
        REQUIRE_FALSE(engine.previewClip(plane(441, .4F), true, true));
        REQUIRE(engine.previewClip(plane(441, .5F, 44100), true, false));
        REQUIRE(engine.clipPreviewActive());
        output.render(engine, 128);
        CHECK(output.pflL[127] == .25F);
        CHECK(std::abs(engine.clipPreviewSeconds() - 128. / rate) < 1.e-12);
        REQUIRE(engine.previewClip(plane(480, .125F), true, true));
        output.render(engine, 128);
        REQUIRE(engine.previewClip(plane(480, -.5F), true, true));
        output.advance(engine, rate / 100 - 257);
        output.render(engine, 1);
        CHECK(output.pflL[0] == .25F);
        CHECK(engine.clipPreviewSeconds() == 0.);
        output.render(engine, 128);
        CHECK(output.pflL[127] == -.25F);
        CHECK(output.pflR[127] == .25F);
        output.advance(engine, rate - 128);
        CHECK(engine.clipPreviewSeconds() == 0.);
        REQUIRE(engine.setMonitor(false, false, 1, 1));
        output.render(engine, 512);
        CHECK(output.pflL[511] == 0.F);
        REQUIRE(engine.previewClip(plane(480, .25F), false, false));
        output.advance(engine, rate / 100 - 1);
        CHECK(engine.clipPreviewActive());
        output.render(engine, 1);
        CHECK_FALSE(engine.clipPreviewActive());
        CHECK(engine.clipPreviewSeconds() == 0.);
    }
}

TEST_CASE("Preview smooths each unedited loop seam without changing the clock", "[preview]")
{
    for (const auto rate : {44100, 48000, 88200})
    {
        CAPTURE(rate);
        Engine engine;
        REQUIRE(engine.setMonitor(false, false, 0, 1));
        REQUIRE(engine.prepare(rate));
        auto pcm = plane(480, 0.F);
        for (std::size_t i = 0; i < pcm->left.size(); ++i)
        {
            pcm->left[i] = static_cast<float>(i) / 240.F - 1.F;
            pcm->right[i] = -pcm->left[i];
        }
        const auto accepted = engine.previewClip(std::move(pcm), true, false);
        REQUIRE(accepted);
        Bus bus;
        const auto period = rate / 100;
        bus.advance(engine, period - 1);
        for (int turn = 0; turn < 8; ++turn)
        {
            bus.render(engine, 1);
            REQUIRE(engine.clipPreviewSeconds() == 0.);
            auto previous = bus.pflL[0];
            REQUIRE(previous > .98F);
            bus.render(engine, 96);
            float peakStep = 0.F;
            for (std::size_t i = 0; i < 96; ++i)
            {
                peakStep = std::max(peakStep, std::abs(bus.pflL[i] - previous));
                peakStep = std::max(peakStep, std::abs(bus.pflR[i] + previous));
                previous = bus.pflL[i];
            }
            // The raw seam is nearly 2.0. The 1 ms transition spans >=44 frames.
            CHECK(peakStep < .05F);
            CHECK(previous < -.5F);
            CHECK(std::abs(engine.clipPreviewSeconds() - 96. / rate) < 1.e-12);
            bus.advance(engine, period - 97);
        }
    }
}

TEST_CASE("Missing stereo cue, a cancelled preview or a changed route cannot resume it",
          "[preview]")
{
    Engine engine;
    Bus out;
    REQUIRE_FALSE(engine.previewClip(plane(32, .25F), true, false));
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.setMonitor(false, false, 0, 1));
    REQUIRE_FALSE(engine.previewClip({}, true, false));
    REQUIRE_FALSE(engine.previewClip(plane(0, 0), true, false));
    REQUIRE_FALSE(engine.previewClip(plane(1, 0, 0), true, false));
    auto malformed = plane(32, .1F);
    malformed->left.pop_back();
    const auto badChannels = engine.previewClip(std::move(malformed), true, false);
    REQUIRE_FALSE(badChannels);
    auto nonFinite = plane(32, std::numeric_limits<float>::quiet_NaN());
    const auto sanitized = engine.previewClip(std::move(nonFinite), true, false);
    REQUIRE(sanitized);
    out.render(engine, 512);
    CHECK(out.pflL[511] == 0.F);
    REQUIRE(engine.previewClip(plane(128, .25F), true, false));
    engine.stopClipPreview();
    CHECK_FALSE(engine.clipPreviewActive());
    out.render(engine, 512);
    CHECK(out.pflL[511] == 0.F);
    REQUIRE(engine.previewClip(plane(513, .5F), true, false));
    out.render(engine, 128);
    REQUIRE(engine.previewClip(plane(1024, .75F), true, true));
    const auto original = engine.clipPreviewEpoch();
    engine.invalidateClipPreview();
    CHECK(engine.clipPreviewEpoch() != original);
    out.render(engine, 512);
    CHECK(std::ranges::all_of(out.pflL, [](float x) { return x == 0.F; }));
    REQUIRE(engine.previewClip(plane(513, .5F), true, false));
    engine.render(out.left.data(), out.right.data(), 128, out.pflL.data(), nullptr);
    out.render(engine, 512);
    CHECK_FALSE(engine.clipPreviewActive());
    CHECK(out.pflL[511] == 0.F);
    REQUIRE(engine.previewClip(plane(513, .5F), true, false));
    out.render(engine, 128);
    engine.disconnect();
    REQUIRE(engine.prepare(48000));
    out.render(engine, 512);
    CHECK_FALSE(engine.clipPreviewActive());
    CHECK(out.pflL[511] == 0.F);
}

TEST_CASE("Preview ownership is bounded under concurrent edits, cancellation and route loss",
          "[preview][concurrency]")
{
    const bool switchRoutes = GENERATE(false, true);
    Engine engine;
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.setMonitor(false, false, 0, 1));
    std::barrier sync(2);
    bool silent = true, accepted = true;
    std::thread audio(
        [&]
        {
            Bus bus;
            for (int i = 0; i < 256; ++i)
            {
                sync.arrive_and_wait();
                for (int j = 0; j < 32; ++j)
                {
                    bus.render(engine, 16);
                    for (std::size_t k = 0; k < 16; ++k)
                        silent = silent && bus.pflL[k] >= 0 && bus.pflR[k] <= 0 &&
                                 bus.left[k] <= 0 && bus.right[k] >= 0 &&
                                 (switchRoutes || (bus.left[k] == 0 && bus.right[k] == 0));
                }
            }
        });
    for (int i = 0; i < 256; ++i)
    {
        sync.arrive_and_wait();
        for (int j = 0; j < 32; ++j)
        {
            if (j == 8)
                engine.stopClipPreview();
            else if (j == 16)
                engine.invalidateClipPreview();
            const bool useMaster = switchRoutes && j % 4 >= 2;
            const bool ok =
                engine.previewClip(plane(static_cast<std::size_t>(1 + j), useMaster ? -.25F : .25F),
                                   true, j % 2 == 1 && engine.clipPreviewActive(),
                                   useMaster ? PreviewRoute::master : PreviewRoute::headphones);
            accepted = accepted && ok && engine.clipPreviewSeconds() >= 0.;
            (void)engine.snapshot();
        }
    }
    audio.join();
    CHECK(accepted);
    CHECK(silent);
    engine.stopClipPreview();
    Bus{}.render(engine, 512);
    CHECK_FALSE(engine.clipPreviewActive());
}
} // namespace dj::audio
