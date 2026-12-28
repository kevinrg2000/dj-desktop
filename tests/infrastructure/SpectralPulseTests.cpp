#include "domain/BeatGrid.h"
#include "features/waveform/TrackPreparation.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <limits>
#include <random>

namespace dj::wave
{
namespace
{
constexpr auto kRun = [] { return false; };

auto transients(double bpm, double offset, bool shift = false) -> std::vector<double>
{
    std::vector<double> band(60000);
    std::minstd_rand random(911);
    for (auto &x : band)
        x = .003 * static_cast<double>(random() % 1000) / 1000.;
    for (std::size_t n = 0;; ++n)
    {
        const auto time = offset + static_cast<double>(n) * 60. / bpm;
        const auto at = static_cast<std::size_t>(std::round(time * 200.)) - 1;
        if (at >= band.size())
            break;
        band[at + (shift && at < band.size() / 9 ? 19 : 0)] = 1.;
    }
    return band;
}
} // namespace

TEST_CASE("Flux uses one absolute clock across five minutes and fractional tempos", "[meter]")
{
    for (const double bpm : {60., 74.25, 115.68, 172.53, 200.})
    {
        const auto band = transients(bpm, .173);
        const auto phase = fluxPhase(band, band, bpm, kRun);
        REQUIRE(phase);
        for (const int rate : {44100, 48000})
        {
            const grid::BeatGrid grid{static_cast<int>(std::lround(bpm * 100.)),
                                      std::llround(*phase * rate)};
            std::array<grid::BeatMark, 1024> marks{};
            const auto count = grid::marksIn(grid, rate, {0, 300LL * rate}, marks);
            REQUIRE(count >= 300);
            for (std::size_t i = 0; i < count; ++i)
                CHECK(std::abs(static_cast<double>(marks[i].frame) / rate -
                               (.173 + static_cast<double>(i) * 60. / bpm)) < .007);
        }
    }
}

TEST_CASE("Flux rejects clock changes, ambiguous subdivisions and unrelated bands", "[meter]")
{
    auto high = transients(120., .17);
    const auto mid = high;
    CHECK_FALSE(fluxPhase(mid, transients(120., .17, true), 120., kRun));
    CHECK_FALSE(fluxPhase(transients(120., .17, true), mid, 120., kRun));
    CHECK_FALSE(fluxPhase(mid, transients(120., .22), 120., kRun));
    CHECK_FALSE(fluxPhase(mid, transients(120.3, .17), 120., kRun));
    CHECK_FALSE(fluxPhase(mid, transients(240., .17), 120., kRun));
    CHECK_FALSE(fluxPhase(mid, {}, 120., kRun));
    CHECK_FALSE(fluxPhase(mid, mid, std::numeric_limits<double>::infinity(), kRun));
    int polls{};
    CHECK_FALSE(fluxPhase(mid, mid, 120., [&] { return ++polls > 2; }));
    std::ranges::fill(high, 0.);
    CHECK_FALSE(fluxPhase(mid, high, 120., kRun));
    for (std::size_t i = 33; i < high.size(); i += 6000)
        high[i] = 1.;
    CHECK_FALSE(fluxPhase(high, high, 120., kRun));
}

TEST_CASE("Centred stereo spectra retain opposite-polarity impulses without sample drift",
          "[meter]")
{
    for (const int rate : {44100, 48000})
    {
        library::Analysis clock{40LL * rate, rate, 12000};
        std::vector<float> left(static_cast<std::size_t>(clock.frames)), right(left);
        const auto wave = analyze(left, right, rate, kRun, 0., &clock);
        REQUIRE(wave);
        for (auto at = rate / 7; at < clock.frames; at += rate / 2)
        {
            left[static_cast<std::size_t>(at)] = .8F;
            right[static_cast<std::size_t>(at)] = -.8F;
        }
        const auto pulse = spectralPulse(left, right, *wave, kRun);
        REQUIRE(pulse);
        CHECK(std::abs(static_cast<double>(*pulse) / rate - 1. / 7.) < .007);
        CHECK_FALSE(spectralPulse(left, {}, *wave, kRun));
        int polls{};
        CHECK_FALSE(spectralPulse(left, right, *wave, [&] { return ++polls > 3; }));
    }
}

TEST_CASE("Conflicting accents require independent agreement on the same downbeat", "[meter]")
{
    CHECK(agreedBar(0, 0, true) == 0);
    CHECK(agreedBar(441, 441, true) == 441);
    CHECK_FALSE(agreedBar(441, {}, true));
    CHECK_FALSE(agreedBar({}, 441, true));
    CHECK_FALSE(agreedBar(441, 22491, true));
    CHECK_FALSE(agreedBar(441, 22491, false));
    CHECK(agreedBar(0, {}, false) == 0);
    CHECK(agreedBar({}, 441, false) == 441);
}
} // namespace dj::wave
