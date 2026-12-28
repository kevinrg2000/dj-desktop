#include "audio/dsp/KeyLock.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace dj::audio::detail
{
namespace
{
auto blank(std::size_t count, double rate = 48000.0) -> Track
{
    return {rate, std::vector<float>(count), std::vector<float>(count)};
}

// Repeating index signatures allow sample-by-sample comparison against the
// original spacing without a music fixture, player or hardware clock.
auto signatures(double rate) -> Track
{
    auto track = blank(48000, rate);
    for (std::size_t i = 0; i < track.left.size(); ++i)
    {
        const auto code = (i * 71) % 127;
        track.left[i] = static_cast<float>(code) / 128.0F - 0.5F;
        track.right[i] = -track.left[i];
    }
    return track;
}

struct AttackResponse
{
    float peak{};
    int peakFrame{}, excursions{}, lastAboveThreshold{-1};

    void measure(float sample, int frame, int rate)
    {
        if (sample > peak)
        {
            peak = sample;
            peakFrame = frame;
        }
        if (std::abs(sample) <= 0.1F)
            return;
        constexpr int kHalfMillisecondsPerSecond = 2000;
        if (lastAboveThreshold < 0 ||
            (frame - lastAboveThreshold) * kHalfMillisecondsPerSecond > rate)
            ++excursions;
        lastAboveThreshold = frame;
    }
};
} // namespace

TEST_CASE("Key lock preserves isolated attacks at every tested phase", "[key-attack]")
{
    for (const int rate : {32000, 44100, 48000})
    {
        auto track = blank(static_cast<std::size_t>(rate), rate);
        for (const double speed : {0.84, 0.92, 1.0, 1.08, 1.16})
        {
            CAPTURE(rate, speed);
            int missed{}, repeated{};
            bool finite = true;
            float minimumPeak = 1.0F, stereoError{};
            double maximumErrorMs{};
            for (int phase = 0; phase < 80; ++phase)
            {
                // Move one attack by a quarter millisecond between independent runs.
                const auto hit = static_cast<std::size_t>(rate / 10 + phase * rate / 4000);
                track.left[hit] = 1.0F;
                track.right[hit] = -1.0F;
                KeyLock lock;
                AttackResponse left, right;
                for (int frame = 0; frame < rate / 5; ++frame)
                {
                    const auto sample = lock.next(track, frame * speed, 1.0, speed, 0.0, 0.0);
                    finite &= std::isfinite(sample.left) && std::isfinite(sample.right);
                    stereoError = std::max(stereoError, std::abs(sample.left + sample.right));
                    left.measure(sample.left, frame, rate);
                    right.measure(-sample.right, frame, rate);
                }
                const auto expected = static_cast<double>(hit) / speed;
                for (const auto &response : {left, right})
                {
                    missed += response.excursions == 0 ? 1 : 0;
                    repeated += response.excursions > 1 ? 1 : 0;
                    minimumPeak = std::min(minimumPeak, response.peak);
                    maximumErrorMs = std::max(
                        maximumErrorMs, std::abs(response.peakFrame - expected) * 1000.0 / rate);
                }
                track.left[hit] = track.right[hit] = 0.0F;
            }
            CHECK(finite);
            CHECK(missed == 0);
            CHECK(repeated == 0);
            CHECK(minimumPeak >= 0.95F);
            CHECK(maximumErrorMs <= 4.0);
            CHECK(stereoError <= 0.000001F);
        }
    }
}

TEST_CASE("Key lock keeps distinct left and right attacks over a low background", "[key-attack]")
{
    for (const auto rate : {32000, 44100, 48000})
    {
        for (const auto gapMs : {2, 5, 8})
        {
            auto track = blank(static_cast<std::size_t>(rate / 4), rate);
            for (std::size_t i = 0; i < track.left.size(); ++i)
            {
                track.left[i] = static_cast<float>((i * 17) % 127) / 2048.F - .03F;
                track.right[i] = -track.left[i];
            }
            const auto first = static_cast<std::size_t>(rate * 11 / 100);
            const auto gap = static_cast<std::size_t>(gapMs * rate / 1000);
            track.left[first] = .9F;
            track.right[first + gap] = -.75F;
            for (const auto speed : {.84, 1.16})
            {
                CAPTURE(rate, gapMs, speed);
                const double ratio = rate / 48000.;
                KeyLock lock;
                AttackResponse left, right;
                for (int i = 0; i < 9600; ++i)
                {
                    const auto sample = lock.next(track, i * ratio * speed, ratio, speed, 0, 0);
                    left.measure(sample.left, i, 48000);
                    right.measure(-sample.right, i, 48000);
                }
                CHECK(left.excursions == 1);
                CHECK(right.excursions == 1);
                CHECK(left.peak > .4F);
                CHECK(right.peak > .3F);
                CHECK(std::abs((right.peakFrame - left.peakFrame) * ratio -
                               static_cast<double>(gap)) <= 1.);
            }
        }
    }
}

TEST_CASE("Key lock preserves sample spacing and anti-phase stereo through tempo changes")
{
    for (const auto rate : {44100.0, 48000.0})
    {
        const auto track = signatures(rate);
        const auto ratio = rate / (rate == 44100.0 ? 48000.0 : 44100.0);
        KeyLock lock;
        constexpr auto start = 2048.5;
        double transport = start;
        double maxError = 0;
        int count = 0;
        for (const auto speed : {0.4, 0.84, 1.08, 1.6})
        {
            for (int i = 0; i < 6000; ++i)
            {
                const auto result = lock.next(track, transport, ratio, speed, 0, 0);
                const auto native = start + count++ * ratio;
                const auto index = static_cast<std::size_t>(native);
                const auto expected = std::lerp(track.left[index], track.left[index + 1],
                                                static_cast<float>(native - std::floor(native)));
                REQUIRE(std::isfinite(result.left));
                maxError =
                    std::max(maxError, std::abs(static_cast<double>(expected - result.left)));
                REQUIRE(result.right == -result.left);
                transport += speed * ratio;
            }
        }
        // Float interpolation and fractional cursor accumulation only.
        CHECK(maxError < 0.00001);
        CHECK(std::abs(transport - (start + count * ratio)) > 100);
    }
}

TEST_CASE("Key lock bounds both grains and interpolation to an exclusive loop")
{
    auto track = blank(128);
    std::ranges::fill(track.left, -1.0F);
    std::ranges::fill(track.right, 1.0F);
    for (int length : {1, 17})
    {
        for (int i = 0; i < length; ++i)
        {
            track.left[static_cast<std::size_t>(64 + i)] = 0.25F;
            track.right[static_cast<std::size_t>(64 + i)] = -0.75F;
        }
        KeyLock lock;
        for (int i = 0; i < 1000; ++i)
        {
            const auto position = 64 + std::fmod(i * 1.375, length);
            const auto sample = lock.next(track, position, 1.1, 1.25, 64, 64 + length);
            REQUIRE(sample.left == Catch::Approx(0.25F));
            REQUIRE(sample.right == Catch::Approx(-0.75F));
        }
    }
}

TEST_CASE("Pre-roll cannot read ahead beyond the loop out point")
{
    auto track = blank(4800);
    std::fill(track.left.begin() + 1050, track.left.end(), 1.0F);
    KeyLock lock;
    for (int i = 0; i < 640; ++i)
        REQUIRE(lock.next(track, i * 1.5, 1, 1.5, 960, 1050).left == 0.0F);
}

TEST_CASE("Key lock returns to the transport after unity speed and reset")
{
    const auto track = signatures(48000);
    KeyLock lock;
    for (int i = 0; i < 3000; ++i)
        lock.next(track, 1.5 * i, 1, 1.5, 0, 0);
    for (int i = 4500; i < 6500; ++i)
        lock.next(track, i, 1, 1, 0, 0);
    CHECK(lock.next(track, 6500, 1, 1, 0, 0).left == track.left[6500]);
    lock.next(track, 6501, 1, 0.5, 0, 0);
    lock.reset();
    CHECK(lock.next(track, 121, 1, 0.4, 0, 0).left == track.left[121]);
    lock.reset();
    const auto seam = lock.next(track, 199.5, 1, 1, 100, 200);
    CHECK(seam.left == (track.left[199] + track.left[100]) / 2.0F);
}

TEST_CASE("A slowed track reaches the final frame without stretching a held value")
{
    auto track = blank(4800);
    for (std::size_t i = 0; i < track.left.size(); ++i)
        track.left[i] = static_cast<float>(i) / 8192.0F;

    KeyLock lock;
    for (int i = 0; i < 9600; ++i)
    {
        const auto sample = lock.next(track, i * 0.5, 1, 0.5, 0, 0);
        if (i >= 9000)
            REQUIRE(sample.left == Catch::Approx(track.left[static_cast<std::size_t>(i - 4800)]));
    }
    CHECK(lock.next(track, 4800, 1, 0.5, 0, 0).left == 0.0F);
}

TEST_CASE("Key lock remains silent on invalid inputs, missing channels and silence")
{
    KeyLock lock;
    const auto silence = blank(4800);
    for (int i = 0; i < 9600; ++i)
    {
        const auto sample = lock.next(silence, 0.5 * i, 1, 0.5, 0, 0);
        REQUIRE(sample.left == 0.0F);
        REQUIRE(sample.right == 0.0F);
    }
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    Track track{48000, {1.0F}, {0.5F}};
    for (const auto invalid : {nan, -1.0, 0.0, std::numeric_limits<double>::infinity()})
    {
        CHECK(lock.next(track, 0, invalid, 0.8, 0, 0).left == 0.0F);
        CHECK(lock.next(track, 0, 1, invalid, 0, 0).right == 0.0F);
    }
    CHECK(lock.next(track, nan, 1, 0.8, 0, 0).left == 0.0F);
    CHECK(lock.next(track, 0.9, 1, 0.8, 0, 0).left == 1.0F);
    CHECK(lock.next(track, 1, 1, 0.8, 0, 0).left == 0.0F);
    track.left[0] = std::numeric_limits<float>::infinity();
    CHECK(lock.next(track, 0, 1, 0.8, 0, 0).left == 0.0F);
    track.right.clear();
    CHECK(lock.next(track, 0, 1, 0.8, 0, 0).right == 0.0F);
}

TEST_CASE("Reverse key lock matches a mirrored track including grain alignment", "[reverse]")
{
    const auto track = signatures(48000);
    auto mirror = track;
    std::ranges::reverse(mirror.left);
    std::ranges::reverse(mirror.right);
    KeyLock forward, backward;
    double maxError = 0.;
    double cursor = 1800.;
    for (double speed : {.75, 1.25, 1.})
    {
        for (int i = 0; i < 8000; ++i)
        {
            const auto expected = forward.next(mirror, cursor, 1., speed, 0., 0.);
            const auto result = backward.next(track, 47999. - cursor, 1., speed, 0., 0., true);
            maxError =
                std::max(maxError, std::abs(static_cast<double>(result.left - expected.left)));
            REQUIRE(result.left == -result.right);
            cursor += speed;
        }
    }
    CHECK(maxError < 1.e-6);
}
} // namespace dj::audio::detail
