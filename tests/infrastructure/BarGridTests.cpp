#include "domain/BeatGrid.h"
#include "features/waveform/TrackPreparation.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <limits>

namespace dj::wave
{
namespace
{
constexpr auto kKeep = [] { return false; };
struct Pattern
{
    std::vector<double> full, bass;
    Pattern(double bpm, int offset, bool accented) : full(15840), bass(full.size())
    {
        for (int i = 0;; ++i)
        {
            const auto at = static_cast<std::size_t>(std::round(17. + i * 6000. / bpm));
            if (at + 2 >= full.size())
                break;
            if (i < 12 || (i >= 88 && i < 96))
                continue;
            const bool first = accented && (i % 4) == offset;
            full[at] = first ? .7 : .55;
            bass[at] = first ? 1. : .35;
            if (i % 4 == (offset + 1) % 4)
                full[at] = .95;
        }
    }
};

enum class LastThird
{
    steady,
    shifted,
    noPeaks,
    noSupport
};

auto denseEnvelope(bool accented, LastThird change = LastThird::steady) -> std::vector<double>
{
    constexpr std::size_t kPeriod = 80, kOffset = 17;
    std::vector<double> activity(14400, .15);
    const auto lastThird = activity.size() * 2 / 3;
    if (change == LastThird::noSupport)
        std::ranges::fill(std::span(activity).subspan(lastThird), 0.);
    for (std::size_t beat = 0, at = kOffset; at < activity.size(); ++beat, at += kPeriod)
    {
        const bool last = at >= lastThird;
        if (last && (change == LastThird::noPeaks || change == LastThird::noSupport))
            break;
        const auto offset = last && change == LastThird::shifted ? 7U : 0U;
        // Global focus is about .103 without accents and .107 with them.
        activity[at + offset] = accented && beat % 4 == 2 ? .54 : .46;
    }
    return activity;
}
} // namespace

TEST_CASE("Three isolated attacks cannot establish phase over steady or alternating noise",
          "[meter]")
{
    for (const auto background : {0., .05})
        for (const bool alternating : {false, true})
        {
            CAPTURE(background, alternating);
            std::vector<double> activity(3600, background);
            if (alternating)
                for (std::size_t i = 0; i < activity.size(); i += 2)
                    activity[i] = 0.;
            for (std::size_t i = 177; i < activity.size(); i += 1200)
                activity[i] = alternating ? .48916 : .776493;
            const auto meter = meterFromActivity(activity, activity, 75., 48000, kKeep);
            CHECK(!meter.grid.pulse);
            CHECK(!meter.grid.downbeat);
        }
}

TEST_CASE("Dense sections agree on a masked pulse without inventing a first beat", "[meter]")
{
    for (const int rate : {44100, 48000})
        for (const bool accented : {false, true})
        {
            CAPTURE(rate, accented);
            const auto input = denseEnvelope(accented);
            const auto result = meterFromActivity(input, input, 75., rate, kKeep);
            REQUIRE(result.grid.pulse);
            CHECK(std::abs(result.bpm - 75.) < .02);
            CHECK(std::abs(static_cast<double>(*result.grid.pulse) / rate - .17) < .02);
            CHECK(!result.conflicting);
            if (accented)
            {
                REQUIRE(result.grid.downbeat);
                CHECK(std::abs(static_cast<double>(*result.grid.downbeat) / rate - 1.77) < .02);
            }
            else
                CHECK(!result.grid.downbeat);
        }
}

TEST_CASE("Masked pulses require aligned evidence in the final third", "[meter]")
{
    for (const int rate : {44100, 48000})
        for (const auto change : {LastThird::shifted, LastThird::noPeaks, LastThird::noSupport})
        {
            CAPTURE(rate, change);
            const auto input = denseEnvelope(true, change);
            const auto result = meterFromActivity(input, input, 75., rate, kKeep);
            CHECK(!result.grid.pulse);
            CHECK(!result.grid.downbeat);
            CHECK(!result.fasterPulse);
        }
}

TEST_CASE("A phase-correct bar stays aligned across gaps and louder backbeats", "[meter]")
{
    for (auto bpm : {74.75, 119.5, 150., 173.25})
        for (int offset = 0; offset < 4; ++offset)
            for (const int rate : {44100, 48000})
            {
                CAPTURE(bpm, offset, rate);
                const Pattern p(bpm, offset, true);
                const auto result = meterFromActivity(p.full, p.bass, bpm, rate, kKeep);
                REQUIRE(result.grid.downbeat);
                CHECK(std::abs(result.bpm - bpm) < .05);
                const grid::BeatGrid grid{static_cast<int>(std::round(result.bpm * 100.)),
                                          result.grid.downbeat};
                std::array<grid::BeatMark, 640> marks{};
                const auto count = grid::marksIn(grid, rate, {0, 158LL * rate}, marks);
                REQUIRE(count > 160);
                for (std::size_t i = 0; i < count; ++i)
                {
                    const auto expected = .17 + static_cast<double>(i) * 60. / bpm;
                    CHECK(std::abs(static_cast<double>(marks[i].frame) / rate - expected) < .020);
                    CHECK((marks[i].beatInBar() == 1) == (static_cast<int>(i % 4) == offset));
                }
            }
}
TEST_CASE("Four-beat inference abstains on ties, contrasting sections and invalid data", "[meter]")
{
    Pattern p(150., 0, false);
    p.full = p.bass;
    auto result = meterFromActivity(p.full, p.bass, 150., 48000, kKeep);
    REQUIRE(result.grid.pulse);
    CHECK(!result.grid.downbeat);
    for (std::size_t i = 0; i < p.bass.size(); ++i)
        if (p.bass[i] > 0 && (i - 17) / 40 % 4 == i / (p.bass.size() / 3))
            p.bass[i] = 1.;
    CHECK(!meterFromActivity(p.full, p.bass, 150., 48000, kKeep).grid.downbeat);
    CHECK(!meterFromActivity(p.full, {}, 150., 48000, kKeep).grid.pulse);
    CHECK(!meterFromActivity(p.full, p.bass, 150., 0, kKeep).grid.pulse);
    CHECK(!meterFromActivity(p.full, p.bass, 201., 44100, kKeep).grid.pulse);
    int polls{};
    CHECK(!meterFromActivity(p.full, p.bass, 150., 44100, [&] { return ++polls > 8; }).grid.pulse);
    p.full[12] = std::numeric_limits<double>::infinity();
    CHECK(!meterFromActivity(p.full, p.bass, 150., 44100, kKeep).grid.pulse);
}
TEST_CASE("Strong opposing sections veto a misleading global accent", "[meter]")
{
    std::vector<double> activity(12000);
    for (std::size_t i = 0; i < 300; ++i)
        activity[5 + 40 * i] = i % 4 == (i < 240 ? 0U : 1U) ? 1. : .25;
    const auto meter = meterFromActivity(activity, activity, 150., 48000, kKeep);
    REQUIRE(gridFromActivity(activity, meter.bpm, 48000, kKeep).downbeat);
    CHECK(meter.grid.pulse);
    CHECK(meter.conflicting);
    CHECK_FALSE(meter.grid.downbeat);
    CHECK_FALSE(meter.fasterPulse);
}
TEST_CASE("Harmonic changes may establish bar phase but repeated spectra cannot", "[meter]")
{
    std::vector<Chroma> beats(192);
    CHECK(!barOffset(beats));
    for (int offset = 0; offset < 4; ++offset)
    {
        for (int i = 0; i < 192; ++i)
        {
            Chroma frame{};
            frame[static_cast<std::size_t>((i + 4 - offset) / 4) % 2] = 1.;
            beats[static_cast<std::size_t>(i)] = frame;
        }
        CHECK(barOffset(beats) == offset);
    }
    std::ranges::fill(beats, beats[0]);
    CHECK(!barOffset(beats));
    CHECK(!barOffset(std::span(beats).first(48)));
}

TEST_CASE("A loud section cannot certify an isolated or contradicted pulse", "[meter]")
{
    for (bool shifted : {false, true})
    {
        std::vector<double> events(12000);
        for (std::size_t i = 11; i < events.size(); i += 50)
        {
            if (i < 4000)
                events[i] = 1.;
            else if (shifted)
                events[i + 10] = .3;
        }
        const auto fit = meterFromActivity(events, events, 120., 48000, kKeep);
        CHECK(!fit.grid.pulse);
        CHECK(!fit.grid.downbeat);
    }
}

TEST_CASE("Spectral retry keeps tempo, phase and first beat independently testable",
          "[tempo][meter]")
{
    std::vector<double> activity(12000);
    const auto draw = [&](double initial)
    {
        for (std::size_t i = 0; i < activity.size(); ++i)
        {
            const auto beat =
                (static_cast<double>(i) - 17.) * (i < 4000 ? initial : 127.37) / 6000.;
            const auto phase = std::remainder(beat, 1.);
            activity[i] =
                .025 + (std::lround(beat) % 4 == 0 ? 1. : .5) * std::exp(-500. * phase * phase);
        }
    };
    draw(127.37);
    for (int rate : {44100, 48000})
    {
        const auto fit = spectralMeter(activity, activity, rate, kKeep);
        REQUIRE(fit.grid.pulse);
        REQUIRE(fit.grid.downbeat);
        CHECK(std::abs(fit.bpm - 127.37) < .011);
        const grid::BeatGrid grid{static_cast<int>(std::round(fit.bpm * 100)), fit.grid.downbeat};
        std::array<grid::BeatMark, 320> marks{};
        const auto count = grid::marksIn(grid, rate, {0, 120LL * rate}, marks);
        REQUIRE(count > 250);
        for (std::size_t i = 0; i < count; ++i)
        {
            CHECK((marks[i].beatInBar() == 1) == (i % 4 == 0));
            CHECK(std::abs(static_cast<double>(marks[i].frame) / rate - .17 -
                           static_cast<double>(i) * 60. / 127.37) < .020);
        }
    }
    draw(129.);
    const auto drift = spectralMeter(activity, activity, 48000, kKeep);
    CHECK(drift.bpm > 0.);
    CHECK(drift.tempoOnly);
    CHECK(!drift.grid.pulse);
    draw(150.);
    CHECK(spectralMeter(activity, activity, 48000, kKeep).bpm == 0.);
    int calls{};
    CHECK(spectralMeter(activity, activity, 48000, [&] { return ++calls >= 8; }).bpm == 0.);
    CHECK(spectralMeter(activity, {}, 48000, kKeep).bpm == 0.);
    CHECK(spectralMeter(activity, activity, 0, kKeep).bpm == 0.);
    activity[10] = std::numeric_limits<double>::infinity();
    CHECK(spectralMeter(activity, activity, 48000, kKeep).bpm == 0.);
    std::ranges::fill(activity, .1);
    CHECK(spectralMeter(activity, activity, 48000, kKeep).bpm == 0.);
}
} // namespace dj::wave
