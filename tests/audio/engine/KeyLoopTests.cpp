#include "audio/dsp/KeyLock.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace dj::audio::detail
{
namespace
{
constexpr std::size_t kCycles = 8;
constexpr float kThreshold = 0.085F;

struct LoopCase
{
    int rate, length, attack, gap;
    double speed;
    bool reverse;

    [[nodiscard]] auto begin() const -> int { return rate / 40; }
    [[nodiscard]] auto end() const -> int { return begin() + length; }

    [[nodiscard]] auto frame(int offset) const -> std::size_t
    {
        return static_cast<std::size_t>(reverse ? end() - 1 - offset : begin() + offset);
    }

    [[nodiscard]] auto position(int output) const -> double
    {
        const auto offset = std::fmod(output * speed, length);
        const auto source = reverse ? std::fmod(2.0 * length - 1.0 - offset, length) : offset;
        return begin() + source;
    }
};

struct Response
{
    float peak{};
    int frame{};
};

struct Cycle
{
    int excursions{};
    std::array<Response, 2> hits{};
};

struct LoopMeasurement
{
    std::array<Cycle, kCycles> cycles{};
    bool leaked{}, invalidStereo{};
};

auto impulses(const LoopCase &config) -> Track
{
    const auto size = static_cast<std::size_t>(config.end() + config.begin());
    Track track{static_cast<double>(config.rate), std::vector<float>(size),
                std::vector<float>(size)};
    const auto first = config.frame(config.attack);
    track.left[first] = 1.0F;
    track.right[first] = -1.0F;
    if (config.gap != 0)
    {
        const auto second = config.frame(config.attack + config.gap);
        track.left[second] = 0.8F;
        track.right[second] = -0.8F;
    }
    return track;
}

auto poisoned(Track clean, const LoopCase &config) -> Track
{
    std::fill_n(clean.left.begin(), config.begin(), -0.91F);
    std::fill_n(clean.right.begin(), config.begin(), 0.96F);
    std::fill(clean.left.begin() + config.end(), clean.left.end(), 0.97F);
    std::fill(clean.right.begin() + config.end(), clean.right.end(), -0.89F);
    return clean;
}

auto firstAttack(const LoopCase &config, double period) -> double
{
    const auto warmup = config.rate / 10.0;
    const auto phase = config.attack / config.speed;
    const auto firstCycle = std::ceil((warmup + period / 2.0 - phase) / period);
    return firstCycle * period + phase;
}

auto measure(const LoopCase &config) -> LoopMeasurement
{
    const auto clean = impulses(config);
    const auto dirty = poisoned(clean, config);
    const auto period = config.length / config.speed;
    const auto first = firstAttack(config, period);
    const auto begin = first - 0.5 * period;
    const auto end = begin + static_cast<double>(kCycles) * period;
    LoopMeasurement result;
    KeyLock reference, sentinel;
    int last = -config.rate;
    for (int frame = 0; frame < end; ++frame)
    {
        const auto pos = config.position(frame);
        const auto sample = reference.next(clean, pos, 1.0, config.speed, config.begin(),
                                           config.end(), config.reverse);
        const auto other = sentinel.next(dirty, pos, 1.0, config.speed, config.begin(),
                                         config.end(), config.reverse);
        result.leaked |= sample.left != other.left || sample.right != other.right;
        result.invalidStereo |= !std::isfinite(sample.left) || sample.left != -sample.right;
        if (frame < begin || std::abs(sample.left) <= kThreshold)
            continue;
        const auto index = static_cast<std::size_t>((frame - begin) / period);
        if (index >= kCycles)
            continue;
        auto &cycle = result.cycles[index];
        if (frame - last > 0.0005 * config.rate)
            ++cycle.excursions;
        last = frame;
        const auto middle =
            first + static_cast<double>(index) * period + 0.5 * config.gap / config.speed;
        auto &hit = cycle.hits[config.gap != 0 && frame >= middle ? 1U : 0U];
        if (sample.left > hit.peak)
            hit = {sample.left, frame};
    }
    return result;
}

void checkLoop(const LoopCase &config)
{
    const auto result = measure(config);
    const auto period = config.length / config.speed;
    const auto first = firstAttack(config, period);
    const auto expectedCount = config.gap != 0 ? 2U : 1U;
    CAPTURE(config.rate, config.length, config.speed, config.reverse, config.attack, config.gap);
    CHECK(!result.invalidStereo);
    CHECK(!result.leaked);
    for (std::size_t index = 0; index < kCycles; ++index)
    {
        CAPTURE(index);
        const auto &cycle = result.cycles[index];
        CHECK(static_cast<unsigned>(cycle.excursions) == expectedCount);
        for (std::size_t hit = 0; hit < expectedCount; ++hit)
        {
            const auto &response = cycle.hits[hit];
            const auto expected = first + static_cast<double>(index) * period +
                                  static_cast<double>(hit) * config.gap / config.speed;
            CHECK(response.peak > kThreshold);
            CHECK(std::abs(response.frame - expected) * 1000.0 / config.rate <= 4.0);
        }
    }
}
} // namespace

TEST_CASE("Key lock preserves one isolated attack per complete loop cycle", "[key-loop]")
{
    for (const int rate : {44100, 48000})
        for (const double speed : {0.84, 1.0, 1.16})
            for (const bool reverse : {false, true})
                for (const int length : {rate / 10, rate / 80})
                    for (const int attack : {0, length / 2, length - 1})
                        checkLoop({rate, length, attack, 0, speed, reverse});
}

TEST_CASE("Key lock preserves two nearby attacks in the same loop", "[key-loop]")
{
    for (const int rate : {44100, 48000})
        for (const double speed : {0.84, 1.0, 1.16})
            for (const bool reverse : {false, true})
                checkLoop({rate, rate / 10, rate / 20, rate / 200, speed, reverse});
}

TEST_CASE("Key lock preserves one attack while the tempo changes in five milliseconds",
          "[key-ramp]")
{
    for (const int rate : {44100, 48000})
    {
        const auto size = static_cast<std::size_t>(rate);
        Track track{static_cast<double>(rate), std::vector<float>(size), std::vector<float>(size)};
        for (const double increase : {0.02, 0.08, 0.16, 0.32})
        {
            CAPTURE(rate, increase);
            int missing{}, duplicated{};
            double maxTimingErrorMs{};
            bool invalidStereo{};
            for (int phase = 0; phase < 80; ++phase)
            {
                const auto hit = static_cast<std::size_t>(rate / 10 + phase * rate / 4000);
                track.left[hit] = 1.0F;
                track.right[hit] = -1.0F;
                KeyLock lock;
                double position{};
                const auto target = static_cast<double>(hit);
                double crossing = -1.;
                Response strongest;
                int groups{};
                bool above{};
                for (int frame = 0; frame < rate / 5; ++frame)
                {
                    const auto ramp = std::clamp((frame - 0.119 * rate) / (0.005 * rate), 0.0, 1.0);
                    const auto speed = 0.84 + increase * ramp;
                    const auto sample = lock.next(track, position, 1.0, speed, 0.0, 0.0);
                    invalidStereo |= !std::isfinite(sample.left) || sample.left != -sample.right;
                    if (position <= target && position + speed > target)
                        crossing = frame + (target - position) / speed;
                    if (sample.left > strongest.peak)
                        strongest = {sample.left, frame};
                    const auto loud = std::abs(sample.left) > 0.1F;
                    if (loud && !above)
                        ++groups;
                    above = loud;
                    position += speed;
                }
                const auto errorMs = 1000. * std::abs(strongest.frame - crossing) / rate;
                maxTimingErrorMs = std::max(maxTimingErrorMs, errorMs);
                if (groups == 0)
                    ++missing;
                if (groups > 1)
                    ++duplicated;
                track.left[hit] = track.right[hit] = 0.0F;
            }
            CHECK(!invalidStereo);
            CHECK(missing == 0);
            CHECK(duplicated == 0);
            CHECK(maxTimingErrorMs <= 4.);
        }
    }
}
} // namespace dj::audio::detail
