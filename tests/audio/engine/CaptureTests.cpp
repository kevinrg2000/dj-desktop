#include "audio/engine/Engine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <barrier>
#include <bit>
#include <cmath>
#include <limits>
#include <thread>

namespace dj::audio
{
namespace
{
auto silence(std::size_t frames = 200000, int rate = 48000) -> std::unique_ptr<Track>
{
    auto track = std::make_unique<Track>();
    track->sampleRateHz = rate;
    track->left.resize(frames);
    track->right.resize(frames);
    return track;
}

struct Output
{
    std::array<float, 512> left{}, right{}, cueLeft{}, cueRight{};

    void block(Engine &engine, int frames = 128)
    {
        engine.render(left.data(), right.data(), frames, cueLeft.data(), cueRight.data());
    }

    void advance(Engine &engine, std::uint64_t count)
    {
        while (count)
        {
            const auto n = std::min<std::uint64_t>(count, left.size());
            block(engine, static_cast<int>(n));
            count -= n;
        }
    }
};

void start(Engine &engine, std::size_t frames = 200000)
{
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.load(Deck::a, silence(frames), {42}));
    REQUIRE(engine.play(Deck::a));
    Output{}.block(engine);
}

auto rounded(int bar, int rate, int bpm100) -> std::uint64_t
{
    return static_cast<std::uint64_t>(std::llround(24000.0 * bar * rate / bpm100));
}
} // namespace

TEST_CASE("A take starts and ends on the anchor grid inside arbitrary output blocks")
{
    for (const auto rate : {44100, 48000})
        for (const auto frames : {128, 256, 512})
        {
            CAPTURE(rate, frames);
            constexpr auto kTempo = 12345;
            constexpr auto kAnchor = 37U;
            const auto first = kAnchor + rounded(3, rate, kTempo);
            const auto end = kAnchor + rounded(5, rate, kTempo);
            auto track = silence(end + 1000, rate);
            track->left[first - 1] = 0.75F;
            track->left[first] = 0.25F;
            track->right[end - 1] = -0.5F;
            track->right[end] = 0.75F;
            Output output;
            Engine engine;
            REQUIRE(engine.prepare(rate));
            const bool accepted = engine.load(Deck::a, std::move(track), {23});
            REQUIRE(accepted);
            REQUIRE(engine.play(Deck::a));
            output.advance(engine, kAnchor + rounded(2, rate, kTempo));
            REQUIRE(engine.armCapture(CaptureSource::a, kAnchor, kTempo, 2));
            const auto status = engine.captureStatus();
            REQUIRE(status.state == CaptureState::waiting);
            CHECK(status.start == first);
            CHECK(status.end == end);
            CHECK_FALSE(engine.armCapture(CaptureSource::master, kAnchor, kTempo, 1));
            CHECK_FALSE(engine.takeCapture());
            for (auto n = status.clock; n < end; n += static_cast<unsigned>(frames))
            {
                output.block(engine, frames);
                const auto current = engine.captureStatus();
                if (current.clock >= first && current.clock < end)
                    REQUIRE(current.state == CaptureState::recording);
            }
            REQUIRE(engine.captureStatus().state == CaptureState::complete);
            engine.cancelCapture();
            REQUIRE(engine.pause(Deck::a));
            REQUIRE(engine.unload(Deck::a));
            output.block(engine);
            const auto take = engine.takeCapture();
            REQUIRE(take);
            CHECK(take->sampleRateHz == rate);
            REQUIRE(take->left.size() == end - first);
            REQUIRE(take->right.size() == end - first);
            CHECK(take->left.front() == 0.25F);
            CHECK(take->right.back() == -0.5F);
            CHECK(std::ranges::count(take->left, 0.0F) ==
                  static_cast<std::ptrdiff_t>(end - first - 1));
            CHECK(std::ranges::count(take->right, 0.0F) ==
                  static_cast<std::ptrdiff_t>(end - first - 1));
            CHECK(engine.captureStatus().state == CaptureState::idle);
            CHECK_FALSE(engine.takeCapture());
        }
}

TEST_CASE("Post-processor deck includes sampler while master follows faders and excludes PFL")
{
    for (const auto source : {CaptureSource::a, CaptureSource::b, CaptureSource::master})
    {
        Engine engine;
        auto a = silence();
        auto b = silence();
        a->left[96000] = 0.25F;
        b->right[96000] = -0.5F;
        REQUIRE(engine.prepare(48000));
        const bool loadedA = engine.load(Deck::a, std::move(a));
        const bool loadedB = engine.load(Deck::b, std::move(b));
        REQUIRE(loadedA);
        REQUIRE(loadedB);
        REQUIRE(engine.play(Deck::a));
        REQUIRE(engine.play(Deck::b));
        REQUIRE(engine.triggerSample(Deck::a, 0, 0, 3));
        REQUIRE(engine.setPerformance(Deck::a, {.gain = 2}));
        REQUIRE(engine.setLevel(Deck::a, 0));
        REQUIRE(engine.setLevel(Deck::b, 0.5F));
        REQUIRE(engine.setCrossfader(0.5F));
        REQUIRE(engine.setMaster(0.5F));
        REQUIRE(engine.setMonitor(true, false, 0, 1));
        Output output;
        output.block(engine);
        REQUIRE(engine.armCapture(source, 0, 12000, 1));
        output.advance(engine, 96000 - 128);
        output.block(engine);
        CHECK(output.cueLeft.front() == 0.75F);
        CHECK(output.left.front() == 0);
        CHECK(output.right.front() == -0.0625F);
        output.advance(engine, 96000 - 128);
        const auto take = engine.takeCapture();
        REQUIRE(take);
        CHECK(take->left.front() == (source == CaptureSource::a ? 0.75F : 0));
        CHECK(take->right.front() == (source == CaptureSource::master ? -0.0625F
                                      : source == CaptureSource::b    ? -0.5F
                                                                      : 0));
    }
}

TEST_CASE("Arming requires a live supported route, confirmed source and valid grid")
{
    Engine engine;
    CHECK_FALSE(engine.armCapture(CaptureSource::a, 0, 12000, 1));
    REQUIRE(engine.prepare(96000));
    REQUIRE(engine.load(Deck::a, silence()));
    REQUIRE(engine.play(Deck::a));
    Output output;
    output.block(engine);
    CHECK_FALSE(engine.armCapture(CaptureSource::a, 0, 12000, 1));
    CHECK(engine.captureStatus().rate == 96000);
    CHECK(engine.snapshot().decks[0].state == State::playing);
    REQUIRE(engine.prepare(48000));
    const auto anchor = engine.snapshot().clockFrames;
    CHECK_FALSE(engine.armCapture(CaptureSource::master, anchor, 12000, 1));
    REQUIRE(engine.play(Deck::a));
    CHECK_FALSE(engine.armCapture(CaptureSource::a, anchor, 12000, 1));
    output.block(engine);
    CHECK_FALSE(engine.armCapture(CaptureSource::a, 0, 12000, 1));
    CHECK_FALSE(engine.armCapture(CaptureSource::a, anchor + 129, 12000, 1));
    CHECK_FALSE(engine.armCapture(std::bit_cast<CaptureSource>(-1), anchor, 12000, 1));
    CHECK_FALSE(engine.armCapture(CaptureSource::b, anchor, 12000, 1));
    for (const auto tempo : {0, 5999, 20001})
        CHECK_FALSE(engine.armCapture(CaptureSource::a, anchor, tempo, 1));
    for (const auto bars : {-1, 0, 3, 16})
        CHECK_FALSE(engine.armCapture(CaptureSource::a, anchor, 12000, bars));
    REQUIRE(engine.armCapture(CaptureSource::a, anchor, 6000, 8));
    const auto status = engine.captureStatus();
    CHECK(status.end - status.start == 1536000);
    engine.disconnect();
    CHECK(engine.captureStatus().rate == 0);
    CHECK(engine.captureStatus().epoch != status.epoch);
    REQUIRE(engine.prepare(48000));
    CHECK(engine.captureStatus().state == CaptureState::cancelled);
    CHECK_FALSE(engine.takeCapture());
    CHECK(engine.captureStatus().state == CaptureState::idle);
}

TEST_CASE("An active sampler is a source, and unusable output cancels without resuming")
{
    Engine engine;
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.load(Deck::b, silence(), {5}));
    REQUIRE(engine.triggerSample(Deck::b, 7, 0, 4));
    Output output;
    output.block(engine);
    REQUIRE(engine.armCapture(CaptureSource::b, 0, 20000, 1));
    REQUIRE(engine.load(Deck::a, silence(), {6}));
    output.advance(engine, 60000);
    REQUIRE(engine.captureStatus().state == CaptureState::recording);
    engine.render(output.left.data(), nullptr, 128);
    REQUIRE(engine.captureStatus().state == CaptureState::cancelled);
    CHECK_FALSE(engine.takeCapture());
    output.block(engine);
    CHECK(engine.captureStatus().state == CaptureState::idle);
    REQUIRE(engine.armCapture(CaptureSource::b, 0, 20000, 1));
    REQUIRE(engine.prepare(44100));
    CHECK(engine.captureStatus().state == CaptureState::cancelled);
    CHECK_FALSE(engine.takeCapture());
    CHECK_FALSE(engine.armCapture(CaptureSource::b, engine.captureStatus().clock, 20000, 1));
}

TEST_CASE("Exactly enough frames succeeds while a one-frame short take fails")
{
    for (const auto frames : {128U + 1, 192000U - 1, 192000U})
    {
        Engine engine;
        start(engine, frames);
        REQUIRE(engine.armCapture(CaptureSource::a, 0, 12000, 1));
        Output{}.advance(engine, 192000 + 128);
        const bool complete = frames == 192000;
        CHECK(engine.captureStatus().state ==
              (complete ? CaptureState::complete : CaptureState::failed));
        CHECK(static_cast<bool>(engine.takeCapture()) == complete);
    }
}

TEST_CASE(
    "Pause, replacement and cancellation with a full transport queue discard incomplete takes")
{
    Engine engine;
    Output output;
    start(engine);
    REQUIRE(engine.armCapture(CaptureSource::a, 0, 12000, 1));
    output.advance(engine, 96000);
    REQUIRE(engine.captureStatus().state == CaptureState::recording);
    REQUIRE(engine.pause(Deck::a));
    output.block(engine);
    CHECK(engine.captureStatus().state == CaptureState::failed);
    CHECK_FALSE(engine.takeCapture());
    REQUIRE(engine.play(Deck::a));
    output.block(engine);
    REQUIRE(engine.armCapture(CaptureSource::a, 0, 12000, 1));
    REQUIRE(engine.pause(Deck::a));
    REQUIRE(engine.load(Deck::a, silence(), {42}));
    REQUIRE(engine.play(Deck::a));
    output.block(engine);
    CHECK(engine.captureStatus().state == CaptureState::cancelled);
    CHECK_FALSE(engine.takeCapture());
    REQUIRE(engine.armCapture(CaptureSource::master, 0, 20000, 4));
    for (int i = 0; i < 32; ++i)
        REQUIRE(engine.seek(Deck::a, 0));
    CHECK_FALSE(engine.seek(Deck::a, 0));
    engine.cancelCapture();
    CHECK_FALSE(engine.takeCapture());
    output.block(engine);
    CHECK(engine.captureStatus().state == CaptureState::cancelled);
    CHECK_FALSE(engine.takeCapture());
    CHECK(engine.captureStatus().state == CaptureState::idle);
}

TEST_CASE("Capture rejects impossible windows and missed first frames without a partial buffer")
{
    detail::Capture capture;
    capture.configure(48000, 0);
    Snapshot snapshot;
    snapshot.decks[0].state = State::playing;
    constexpr auto kMax = std::numeric_limits<std::uint64_t>::max();
    snapshot.clockFrames = kMax;
    CHECK_FALSE(capture.arm({CaptureSource::a, 0, 12000, 1}, snapshot));
    CHECK_FALSE(capture.arm({CaptureSource::a, kMax - 1, 12000, 1}, snapshot));
    snapshot.clockFrames = 0;
    REQUIRE(capture.arm({CaptureSource::a, 0, 12000, 1}, snapshot));
    REQUIRE(capture.begin(96001, 128));
    capture.finish();
    CHECK(capture.status(96129).state == CaptureState::failed);
    CHECK_FALSE(capture.take());
}

TEST_CASE("Repeated control cancellation and rearming coexist with a single render consumer")
{
    Engine engine;
    start(engine);
    REQUIRE(engine.setPerformance(Deck::a, {.loopStart = 0, .loopEnd = 2, .loop = true}));
    Output{}.advance(engine, 57600);
    constexpr auto kPasses = 64;
    std::barrier boundary(2);
    std::thread audio(
        [&]
        {
            Output output;
            for (int i = 0; i < kPasses; ++i)
            {
                boundary.arrive_and_wait();
                output.block(engine);
                boundary.arrive_and_wait();
                output.block(engine);
                boundary.arrive_and_wait();
            }
        });
    bool safe = true;
    for (int i = 0; i < kPasses; ++i)
    {
        // The first block crosses the downbeat while control cancels. The
        // second guarantees delivery if the first block finished earlier.
        const auto anchor = engine.captureStatus().clock - 57600 + 5;
        safe = engine.armCapture(CaptureSource::a, anchor, 20000, 1) && safe;
        boundary.arrive_and_wait();
        engine.cancelCapture();
        boundary.arrive_and_wait();
        boundary.arrive_and_wait();
        safe = engine.captureStatus().state == CaptureState::cancelled && safe;
        safe = !engine.takeCapture() && safe;
    }
    audio.join();
    CHECK(safe);
}

TEST_CASE("Cancellation against the last frame yields one complete take or none", "[capture]")
{
    detail::Capture capture;
    capture.configure(48000, 0);
    Snapshot snapshot;
    snapshot.decks[1].state = State::playing;
    constexpr auto kLength = 57600;
    constexpr auto kPasses = 32;
    std::barrier boundary(2);
    std::thread audio(
        [&]
        {
            for (int pass = 0; pass < kPasses; ++pass)
            {
                boundary.arrive_and_wait();
                if (capture.begin(kLength, kLength))
                {
                    for (int i = 0; i < kLength; ++i)
                        capture.write(i, {}, {.25F, -.5F}, {});
                    capture.validate(snapshot.decks[0], snapshot.decks[1]);
                }
                boundary.arrive_and_wait();
                capture.finish();
                boundary.arrive_and_wait();
            }
        });
    bool valid = true;
    for (int pass = 0; pass < kPasses; ++pass)
    {
        valid = capture.arm({CaptureSource::b, 0, 20000, 1}, snapshot) && valid;
        boundary.arrive_and_wait();
        boundary.arrive_and_wait();
        capture.cancel();
        boundary.arrive_and_wait();
        const auto state = capture.status(2 * kLength).state;
        const auto take = capture.take();
        if (take)
            valid = valid && state == CaptureState::complete && take->left.size() == kLength &&
                    take->right.size() == kLength && take->left.front() == .25F &&
                    take->right.back() == -.5F;
        else
            valid = valid && state == CaptureState::cancelled;
        valid = !capture.take() && valid;
    }
    audio.join();
    CHECK(valid);
}
} // namespace dj::audio
