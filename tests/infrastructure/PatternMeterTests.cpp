#include "features/waveform/TrackPreparation.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <limits>
#include <random>

namespace dj::wave
{
namespace
{
constexpr auto kContinue = [] { return false; };

struct PatternFixture
{
    std::vector<std::int64_t> beats;
    std::vector<float> left, right;

    explicit PatternFixture(int rate = 44100, bool variable = false)
    {
        std::int64_t frame = 177;
        for (int i = 0; i <= 120; ++i)
        {
            beats.push_back(frame);
            frame += rate / 3 + (variable ? (i % 7 - 3) * 117 : 0);
        }
        left.resize(static_cast<std::size_t>(beats.back()));
        right.resize(left.size());
    }

    // Signed noise at two correlation lengths. The louder second beat does
    // not define the boundary, and summing the channels would erase the data.
    void texture(std::array<int, 3> offset, int cycle = 4)
    {
        std::minstd_rand random(17);
        int group{};
        for (std::size_t i = 0; i + 1 < beats.size(); ++i)
        {
            const auto phase = static_cast<int>(i) - offset[i / 40];
            if (phase % cycle == 0)
                ++group;
            const auto stride = group % 2 == 0 ? 1U : 400U;
            const auto level = phase % 4 == 1 ? .6F : .4F;
            const auto end = static_cast<std::size_t>(beats[i + 1]);
            for (auto j = static_cast<std::size_t>(beats[i]); j < end;)
            {
                const auto stop = std::min(j + stride, end);
                const auto value = random() % 2 ? level : -level;
                for (; j < stop; ++j)
                {
                    left[j] = value;
                    right[j] = -value;
                }
            }
        }
    }

    auto detect() const -> std::optional<int>
    {
        return patternOffset(left, right, beats, kContinue);
    }
};
} // namespace

TEST_CASE("Pattern boundaries follow measured beat indices despite louder backbeats", "[meter]")
{
    for (const auto rate : {44100, 48000})
        for (int i = 0; i < 4; ++i)
        {
            CAPTURE(rate, i);
            PatternFixture data(rate, rate == 48000);
            data.texture({i, i, i});
            CHECK(data.detect() == i);
        }
}

TEST_CASE("A disputed pattern, silence or two-beat alternation cannot set the first beat",
          "[meter]")
{
    PatternFixture data;
    CHECK_FALSE(data.detect());
    data.texture({0, 0, 2});
    CHECK_FALSE(data.detect());
    data.texture({0, 0, 0}, 2);
    CHECK_FALSE(data.detect());
    data.texture({0, 0, 0});
    std::ranges::fill(std::span(data.left).subspan(static_cast<std::size_t>(data.beats[40])), 0.F);
    std::ranges::fill(std::span(data.right).subspan(static_cast<std::size_t>(data.beats[40])), 0.F);
    CHECK_FALSE(data.detect());
}

TEST_CASE("Pattern boundaries validate frame ranges and cancellation", "[meter]")
{
    PatternFixture data;
    data.texture({0, 0, 0});
    CHECK_FALSE(patternOffset(data.left, {}, data.beats, kContinue));
    CHECK_FALSE(patternOffset(data.left, data.right, {}, kContinue));
    int calls{};
    CHECK_FALSE(patternOffset(data.left, data.right, data.beats, [&] { return ++calls > 3; }));
    CHECK(calls == 4);
    calls = 0;
    CHECK_FALSE(patternOffset(data.left, data.right, data.beats, [&] { return ++calls > 125; }));
    CHECK(calls == 126);
    for (auto invalid : {-1LL, 0LL, 178LL, std::numeric_limits<long long>::max()})
    {
        data.beats[1] = invalid;
        CHECK_FALSE(data.detect());
    }
    data.beats[1] = 14877;
    data.left[177 + 15] = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(data.detect());
}
} // namespace dj::wave
