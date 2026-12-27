#include "domain/TempoMatch.h"

#include <catch2/catch_test_macros.hpp>
#include <limits>

namespace dj::tempo
{
TEST_CASE("Direct matches keep inclusive fader endpoints and reject values beyond them",
          "[tempo-match]")
{
    for (int range = 0; range < 3; ++range)
    {
        const Fader f{100., 100., 0., range};
        const double span = kRanges[static_cast<std::size_t>(range)] * 100.;
        for (const double sign : {-1., 1.})
        {
            const double edge = 100. + sign * span;
            const auto match = position(f, edge);
            REQUIRE(match);
            CHECK(match->pitch == (sign < 0 ? 0. : 1.));
            CHECK(match->range == range);
            const auto beyond = position(f, std::nextafter(edge, edge + sign));
            if (range == 2)
                CHECK(!beyond);
            else
            {
                REQUIRE(beyond);
                CHECK(beyond->range == range + 1);
            }
        }
    }
}

TEST_CASE("Decimal BPM endpoints keep the intended ratio", "[tempo-match]")
{
    int missed{};
    for (int cents = 3000; cents <= 20000; ++cents)
        for (int pct : {-50, -16, -8, 8, 16, 50})
        {
            const auto bpm = cents / 100.;
            const auto expected = (cents * (100 + pct)) / 10000.;
            const auto current = std::fma(bpm, pct / 100., bpm);
            const auto match = nearest({bpm, current}, expected);
            if (!match || match->ratio != 1. || match->pitch != (pct < 0 ? 0. : 1.))
                ++missed;
        }
    CHECK(missed == 0);
}

TEST_CASE("Sync minimizes movement from current speed and prefers direct ties", "[tempo-match]")
{
    const auto verify = [](Fader source, double other, double ratio, double expected)
    {
        const auto match = nearest(source, other);
        REQUIRE(match);
        CHECK(match->ratio == ratio);
        const auto extent = kRanges[static_cast<std::size_t>(match->range)];
        const auto delivered =
            source.original * (1. + source.bend + (2. * match->pitch - 1.) * extent);
        CHECK(std::abs(delivered - expected) < 1.e-10);
    };
    verify({80., 80.}, 158., .5, 79.);
    verify({158., 158.}, 80., 2., 160.);
    verify({80., 80.}, 160., .5, 80.);
    verify({160., 160.}, 80., 2., 160.);
    verify({140., 140.}, 156., 1., 156.);
    verify({140., 81., 0., 2}, 156., .5, 78.);
    verify({120., 120.}, 160., 1., 160.);
    verify({120., 120.}, 80., 1., 80.);
    verify({100., 100., .04}, 51., 2., 102.);
    verify({100., 100.}, std::nextafter(50., 49.), 2., 100.);
    verify({100., 100.}, std::nextafter(150., 151.), .5, 75.);
    for (const auto value : {0., -1., 24., 301., std::numeric_limits<double>::quiet_NaN(),
                             std::numeric_limits<double>::infinity()})
        CHECK(!nearest({100., 100.}, value));
    CHECK(!nearest({0., 100.}, 100.));
    CHECK(!nearest({100., 0.}, 100.));
    CHECK(!nearest({100., 100., 0., -1}, 100.));
    CHECK(!nearest({100., 100., 0., 3}, 100.));
}
} // namespace dj::tempo
