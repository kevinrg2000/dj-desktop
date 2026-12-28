#include "features/waveform/TrackPreparation.h"
#include "infrastructure/DeckLoader.h"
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
using Flux = std::vector<double>;
constexpr int kHopRate = 200;

auto drifting(Flux &band, int rate) -> std::vector<std::int64_t>
{
    std::vector<std::int64_t> truth;
    double at = 19.5;
    for (int index = 0; at < static_cast<double>(band.size()) - 2.; ++index)
    {
        const auto hop = static_cast<std::size_t>(std::round(at));
        band[hop] = index % 4 ? 1. : 3.;
        truth.push_back(std::llround((at + 1.) * rate / kHopRate));
        at += 100. - 3. * std::sin(.021 * index);
    }
    return truth;
}
} // namespace

TEST_CASE("Changing tempo follows measured attacks without extrapolating a fixed clock", "[meter]")
{
    for (const int rate : {44100, 48000})
    {
        Flux band(300 * kHopRate);
        const auto truth = drifting(band, rate);
        const auto path = beatPath(band, band, 120., rate, kRun);
        REQUIRE(path.size() == truth.size());
        for (std::size_t i = 0; i < path.size(); ++i)
            CHECK(std::abs(path[i] - truth[i]) <= rate / 100);
    }
}

TEST_CASE("The variable tracker rejects silence, phase rivals, gaps and invalid evidence",
          "[meter]")
{
    Flux band(36000);
    CHECK(beatPath(band, band, 120., 44100, kRun).empty());
    for (std::size_t i = 16; i < band.size(); i += 50)
        band[i] = 1.;
    CHECK(beatPath(band, band, 120., 44100, kRun).empty());
    for (std::size_t i = 66; i < band.size(); i += 100)
        band[i] = 0.;
    for (std::size_t part = 0; part < 9; ++part)
    {
        auto changed = band;
        for (auto i = part * 4000 + 16; i < (part + 1) * 4000; i += 100)
            std::swap(changed[i], changed[i + 35]);
        CHECK(beatPath(changed, band, 120., 48000, kRun).empty());
        CHECK(beatPath(band, changed, 120., 48000, kRun).empty());
    }
    auto gap = band;
    std::ranges::fill(std::span(gap).subspan(12000, 12000), 0.);
    CHECK(beatPath(gap, gap, 120., 48000, kRun).empty());
    CHECK(beatPath(band, {}, 120., 48000, kRun).empty());
    CHECK(beatPath(band, band, 120., 32000, kRun).empty());
    CHECK(beatPath(band, band, 0., 48000, kRun).empty());
    CHECK(beatPath(band, band, 201., 48000, kRun).empty());
    int calls{};
    CHECK(beatPath(band, band, 120., 48000, [&] { return ++calls > 5; }).empty());
    band[1800] = std::numeric_limits<double>::quiet_NaN();
    CHECK(beatPath(band, band, 120., 48000, kRun).empty());
    std::minstd_rand rng(191);
    for (auto &value : band)
        value = static_cast<double>(rng()) / rng.max();
    CHECK(beatPath(band, band, 120., 48000, kRun).empty());
}

TEST_CASE("Sparse random transients do not imply a clock even with a given BPM", "[meter]")
{
    std::minstd_rand random(727);
    Flux mid(24000), high(mid.size());
    for (const double bpm : {68., 110., 187.})
    {
        for (auto *band : {&mid, &high})
            for (auto &x : *band)
                x = random() % 100 < 7 ? .1 + static_cast<double>(random()) / random.max() : 0.;
        CHECK(beatPath(mid, mid, bpm, 44100, kRun).empty());
        CHECK(beatPath(mid, high, bpm, 48000, kRun).empty());
    }
}

TEST_CASE("A tempo break or a phase jump cannot be bridged by invented beats", "[meter]")
{
    for (const int step : {75, 80, 100, 125, 150})
    {
        Flux band(36000);
        for (int zone = 0; zone < 3; ++zone)
        {
            const auto shift = zone == 1 && step == 100 ? 50 : 0;
            for (int i = zone * 12000 + 16 + shift; i < (zone + 1) * 12000;
                 i += zone == 1 ? step : 100)
                band[static_cast<std::size_t>(i)] = 1.;
        }
        if (step != 100)
            CHECK_FALSE(stableFluxTempo(band, band, 120., kRun));
        CHECK(beatPath(band, band, 120., 48000, kRun).empty());
    }
}

TEST_CASE("Frame positions survive automatic merge and cached waveform loading", "[meter]")
{
    Flux band(8000);
    library::Analysis result{40LL * 44100, 44100, 12000};
    result.beatFrames = drifting(band, 44100);
    result.pulseFrame = result.beatFrames.front();
    result.firstBeatFrame = result.beatFrames[3];
    library::Track row;
    row.analysisVersion = 8;
    row.analysis = library::Analysis{result.frames, result.rate, result.bpm100};
    const auto merged = io::mergeAnalysis(row, result);
    CHECK(merged == result);
    const std::vector<float> data(static_cast<std::size_t>(result.frames));
    const auto wave = analyze(data, data, 44100, kRun, 0., &merged);
    REQUIRE(wave);
    CHECK(wave->beatFrames == result.beatFrames);
    CHECK(wave->beatFrame(3) == *result.firstBeatFrame);
    CHECK(wave->beatFrame(result.beatFrames.size()) == -1);
    CHECK(wave->completeBars() == (result.beatFrames.size() - 1) / 4);
    row.grid = grid::BeatGrid{12000, 441};
    CHECK(io::mergeAnalysis(row, result) == *row.analysis);
    row.grid.reset();
    row.analysis->pulseFrame = 441;
    CHECK(io::mergeAnalysis(row, result) == *row.analysis);
}
} // namespace dj::wave
