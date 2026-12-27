#include "domain/BeatGrid.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <limits>

namespace dj::grid
{
TEST_CASE("Beat grid rounds half frames away from the origin on both sides")
{
    // Three frames past a round beat makes the previous downbeat visible.
    const BeatGrid grid{12800, 82691};
    std::array<BeatMark, 16> marks{};
    const auto count = marksIn(grid, 44100, {0, 165384}, marks);
    REQUIRE(count == 9);
    CHECK(marks[0].frame == 3);
    CHECK(marks[0].index == -4);
    CHECK(marks[0].beatInBar() == 1);
    CHECK(marks[1].beatInBar() == 2);
    CHECK(marks[2].beatInBar() == 3);
    CHECK(marks[3].beatInBar() == 4);
    CHECK(marks[4].frame == 82691);
    CHECK(marks[4].index == 0);
    CHECK(marks[4].beatInBar() == 1);
    CHECK(marks[2].frame == 41347);
    CHECK(marks[6].frame == 124035);
    CHECK(marks[8].frame == 165379);
}

TEST_CASE("Beat grid windows at 44.1 and 48 kHz match individually rounded marks")
{
    for (const auto rate : {44100, 48000})
        for (const auto bpm100 : {3000, 11982, 12345, 30000})
        {
            const auto middle = static_cast<std::int64_t>(rate) * 240;
            const std::int64_t length = middle * 2;
            for (const auto anchor : {std::int64_t{0}, middle + 19, length - 1})
                for (const auto seconds : {4, 8, 16, 32})
                {
                    const std::int64_t span = static_cast<std::int64_t>(seconds) * rate;
                    const auto begin = middle - span / 2;
                    const auto end = begin + span;
                    CAPTURE(rate, bpm100, anchor, seconds);
                    std::array<BeatMark, 161> marks{};
                    const auto count = marksIn({bpm100, anchor}, rate, {begin, end}, marks);
                    REQUIRE(count > 0);
                    std::size_t seen = 0;
                    for (int index = -2400; index <= 2400; ++index)
                    {
                        const auto offset = index * 6000.0 * rate / bpm100;
                        const auto frame = anchor + std::llround(offset);
                        if (frame < begin || frame >= end)
                            continue;
                        REQUIRE(seen < count);
                        CHECK(marks[seen].frame == frame);
                        CHECK(marks[seen].index == index);
                        ++seen;
                    }
                    CHECK(seen == count);
                }
        }
}

TEST_CASE("Beat grids include the first frame, exclude the end, and bound the output")
{
    std::array<BeatMark, 1> marks{};
    CHECK(marksIn({12000, 0}, 48000, {0, 72000}, marks) == 1);
    CHECK(marks.front().frame == 0);
    CHECK(marksIn({12000, 0}, 48000, {1, 24000}, marks) == 0);
    CHECK(marksIn({12000, 0}, 48000, {24000, 24001}, marks) == 1);
    CHECK(marks.front().frame == 24000);
    CHECK(marksIn({12000, 24000}, 48000, {0, 1}, marks) == 1);
    CHECK(marks.front().index == -1);
    CHECK(marksIn({12000, 95999}, 48000, {95999, 96000}, marks) == 1);
    CHECK(marks.front().index == 0);
    CHECK(marksIn({12000, 0}, 48000, {0, 1}, {}) == 0);
}

TEST_CASE("Beat grid rejects missing or invalid source data and invalid window bounds")
{
    constexpr auto far = std::numeric_limits<std::int64_t>::max();
    std::array<BeatMark, 8> marks{};
    for (const auto &grid : {BeatGrid{12000, {}}, BeatGrid{12000, -1}, BeatGrid{12000, far},
                             BeatGrid{2999, 0}, BeatGrid{30001, 0}})
        CHECK(marksIn(grid, 48000, {0, 96000}, marks) == 0);
    CHECK(marksIn({12000, 0}, 96000, {0, 96000}, marks) == 0);
    CHECK(marksIn({12000, 0}, 48000, {-1, 96000}, marks) == 0);
    CHECK(marksIn({12000, 0}, 48000, {1, 1}, marks) == 0);
    CHECK(marksIn({12000, 0}, 48000, {0, far}, marks) == 0);
}

TEST_CASE("Measured grids page exact marks without extending the tempo beyond the map", "[meter]")
{
    for (const int rate : {44100, 48000})
    {
        auto frames = std::make_shared<std::vector<std::int64_t>>();
        std::int64_t at = 137;
        for (int i = 0; i < 643; ++i)
        {
            frames->push_back(at);
            at += i % 2 == 0 ? rate * 3 / 5 : rate * 2 / 5;
        }
        for (std::size_t origin = 0; origin < 4; ++origin)
        {
            const BeatGrid grid{12000, (*frames)[origin], frames};
            FrameWindow window{0, at + rate};
            std::array<BeatMark, 321> page{};
            std::size_t i{};
            for (auto expected : {321U, 321U, 1U, 0U})
            {
                const auto count = marksIn(grid, rate, window, page);
                REQUIRE(count == expected);
                for (const auto &mark : std::span(page).first(count))
                {
                    CHECK(mark.frame == (*frames)[i]);
                    CHECK(mark.index ==
                          static_cast<std::int64_t>(i) - static_cast<std::int64_t>(origin));
                    CHECK(mark.beatInBar() == static_cast<int>((i + 4 - origin) % 4) + 1);
                    ++i;
                    window.begin = mark.frame + 1;
                }
            }
            CHECK(marksIn(grid, rate, {0, frames->front()}, page) == 0);
            CHECK(marksIn(grid, rate, {frames->front(), (*frames)[1]}, page) == 1);
            CHECK(marksIn(grid, rate, {frames->front(), at}, {}) == 0);
        }
    }
}

TEST_CASE("Active measured beats follow the next attack instead of a nominal period", "[meter]")
{
    auto frames = std::make_shared<std::vector<std::int64_t>>();
    for (std::int64_t n = 0; n < 24; ++n)
        frames->push_back(48 + n * 24000 + n % 2 * 3000);
    BeatGrid clock{12000, (*frames)[2], frames};
    CHECK_FALSE(beatAtFrame(clock, 47));
    for (std::size_t i = 1; i < frames->size(); ++i)
    {
        const auto frame = (*frames)[i];
        const auto previous = beatAtFrame(clock, frame - 1);
        const auto current = beatAtFrame(clock, frame);
        REQUIRE(previous);
        REQUIRE(current);
        CHECK(previous->frame == (*frames)[i - 1]);
        CHECK(current->frame == frame);
        CHECK(current->index == static_cast<std::int64_t>(i) - 2);
    }
    CHECK_FALSE(beatAtFrame(clock, frames->back() + 27000));
    clock.firstFrame.reset();
    std::array<BeatMark, 2> marks{};
    REQUIRE(marksIn(clock, 48000, {0, 48000}, marks) == 2);
    CHECK(marks[0].index == 0);
    CHECK(marks[1].frame == 27048);
    clock.firstFrame = 49;
    CHECK_FALSE(beatAtFrame(clock, 48000));
    CHECK(marksIn(clock, 48000, {0, 48000}, marks) == 0);
    clock.beatFrames = std::make_shared<const std::vector<std::int64_t>>();
    CHECK(marksIn(clock, 48000, {0, 48000}, marks) == 0);
    CHECK_FALSE(beatAtFrame({}, 0));
}
} // namespace dj::grid
