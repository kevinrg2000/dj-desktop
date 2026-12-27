#include "audio/dsp/ClipSound.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <stdexcept>

namespace dj::clips
{
TEST_CASE("User-triggered single hits have finite bounded isolated envelopes", "[clips]")
{
    for (auto drum : {Drum::kick, Drum::snare, Drum::hat})
    {
        const auto shortHit = percussion({drum, 0, 0}, 3600);
        const auto longHit = percussion({drum, 0, 100}, 3600);
        const auto bright = percussion({drum, 100, 100}, 3600);
        CHECK(longHit->left != bright->left);
        for (auto *hit : {shortHit.get(), longHit.get(), bright.get()})
        {
            REQUIRE(hit->left.size() == 3600);
            CHECK(hit->left == hit->right);
            CHECK(hit->sampleRateHz == 48000);
            CHECK(hit->left.front() == 0.F);
            CHECK(hit->left.back() == 0.F);
            CHECK(std::ranges::all_of(hit->left, [](float x)
                                      { return std::isfinite(x) && std::abs(x) < 1.F; }));
        }
        const auto energy = [](const auto &track)
        {
            double total{};
            for (const float x : track->left)
                total += x * x;
            return total;
        };
        CHECK(energy(shortHit) > .1);
        CHECK(energy(longHit) > energy(shortHit));
    }
    CHECK_THROWS_AS(percussion({}, 0), std::runtime_error);
    CHECK_THROWS_AS(percussion({}, 192001), std::runtime_error);
    CHECK_THROWS_AS(percussion({Drum::hat, 101, 0}, 3600), std::runtime_error);
    CHECK_THROWS_AS(percussion({Drum::kick, 0, -1}, 3600), std::runtime_error);
    CHECK_THROWS_AS(percussion({Drum::count}, 3600), std::runtime_error);
}

TEST_CASE("Deck extraction fades only the edges of the independent stereo copy", "[clips]")
{
    for (const auto rate : {44100., 48000.})
    {
        audio::Track track;
        track.sampleRateHz = rate;
        track.left.assign(3200, .2F);
        track.right.assign(3200, -.3F);
        softenEdges(track);
        for (const auto &side : {track.left, track.right})
        {
            CHECK(side.front() == 0.F);
            CHECK(side.back() == 0.F);
            CHECK(std::abs(side[40]) > 0.F);
            CHECK(std::abs(side[40]) < std::abs(side[100]));
        }
        CHECK(track.left[100] == .2F);
        CHECK(track.right[100] == -.3F);
        track.left.pop_back();
        CHECK_THROWS_AS(softenEdges(track), std::runtime_error);
    }
}
} // namespace dj::clips
