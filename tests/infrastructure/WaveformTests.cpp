#include "features/waveform/Waveform.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <random>
#include <vector>

namespace dj::wave
{
TEST_CASE("Waveform peaks preserve both channels and partial final bins")
{
    std::array<float, 129> left{}, right{};
    left[63] = -0.75F;
    left[64] = 0.5F;
    left.back() = 0.25F;
    right[0] = 0.875F;
    right[127] = -0.25F;
    right.back() = 0.125F;
    const auto analysis = analyze(left, right, 44100.0, [] { return false; });
    REQUIRE(analysis);
    CHECK(analysis->frameCount() == left.size());
    CHECK(analysis->sampleRate() == 44100.0);
    const auto first = analysis->range(0, 64);
    CHECK(first.leftMin == -0.75F);
    CHECK(first.leftMax == 0.0F);
    CHECK(first.rightMax == 0.875F);
    const auto second = analysis->range(64, 128);
    CHECK(second.leftMax == 0.5F);
    CHECK(second.rightMin == -0.25F);
    const auto tail = analysis->range(128, 200);
    CHECK(tail.leftMin == 0.25F);
    CHECK(tail.rightMin == 0.125F);
    const auto all = analysis->range(0, 129);
    CHECK(all.leftMin == -0.75F);
    CHECK(all.leftMax == 0.5F);
    CHECK(all.rightMin == -0.25F);
    CHECK(all.rightMax == 0.875F);
    CHECK(analysis->range(140, 150).leftMin == 0.0F);
}

TEST_CASE("Silence and a stable level have no estimated tempo")
{
    constexpr std::size_t kFrames = 48000 * 12;
    const std::vector<float> silence(kFrames, 0.0F);
    const std::vector<float> steady(kFrames, 0.25F);
    for (const auto *samples : {&silence, &steady})
    {
        const auto analysis = analyze(*samples, *samples, 48000.0, [] { return false; });
        REQUIRE(analysis);
        CHECK(analysis->bpm == 0.0);
    }
}

TEST_CASE("Waveform analysis is cancellable and validates PCM input")
{
    std::vector<float> samples(48000, 0.0F);
    CHECK_FALSE(analyze({}, {}, 48000.0, [] { return false; }));
    CHECK_FALSE(analyze(samples, {}, 48000.0, [] { return false; }));
    CHECK_FALSE(analyze(samples, samples, 0.0, [] { return false; }));
    int checks = 0;
    CHECK_FALSE(analyze(samples, samples, 48000.0, [&] { return ++checks == 4; }));
    CHECK(checks == 4);
    samples.back() = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(analyze(samples, samples, 48000.0, [] { return false; }));
}

TEST_CASE("Waveform RMS preserves stereo energy even with cached tempo", "[waveform-rms]")
{
    std::array<float, 513> left{}, right{};
    left.fill(.5F);
    std::fill_n(right.begin(), 256, -.5F);
    right.back() = .25F;
    constexpr auto kEpsilon = 1e-6F;
    for (const int rate : {44100, 48000})
    {
        const library::Analysis cached{static_cast<std::int64_t>(left.size()), rate, 11975};
        for (const auto *value : {&cached, static_cast<const library::Analysis *>(nullptr)})
        {
            const auto wave = analyze(left, right, rate, [] { return false; }, 0., value);
            REQUIRE(wave);
            CHECK(wave->bpm == (value ? 119.75 : 0.));
            CHECK(wave->rms(0, 256) == .5F);
            CHECK(std::abs(wave->rms(256, 512) - std::sqrt(.125F)) < kEpsilon);
            CHECK(std::abs(wave->rms(255, 257) - std::sqrt(.1875F)) < kEpsilon);
            CHECK(std::abs(wave->rms(512, 999) - std::sqrt(.15625F)) < kEpsilon);
            CHECK(std::abs(wave->rms(0, 513) - std::sqrt(96.15625F / 513.F)) < kEpsilon);
            CHECK(wave->rms(1, 2) == .5F);
            CHECK(wave->rms(512, 512) == 0.F);
            CHECK(wave->rms(514, std::numeric_limits<std::size_t>::max()) == 0.F);
        }
    }
}

TEST_CASE("Waveform RMS distinguishes density at equal peaks and keeps a short tail",
          "[waveform-rms]")
{
    std::array<float, 770> samples{};
    samples[0] = 1.F;
    std::fill_n(samples.begin() + 256, 256, 1.F);
    samples.back() = .5F;
    const auto wave = analyze(samples, samples, 48000., [] { return false; });
    REQUIRE(wave);
    CHECK(wave->range(0, 256).leftMax == wave->range(256, 512).leftMax);
    CHECK(wave->rms(0, 256) == .0625F);
    CHECK(wave->rms(256, 512) == 1.F);
    CHECK(wave->rms(512, 768) == 0.F);
    CHECK(std::abs(wave->rms(768, 770) - std::sqrt(.125F)) < 1e-6F);
}

TEST_CASE("Waveform Auto ignores sparse peaks and uses a fixed per-track reference",
          "[waveform-auto]")
{
    constexpr std::size_t kBlock = 256;
    std::vector<float> left(120 * kBlock), right(left.size());
    std::fill_n(left.begin() + 80 * kBlock, 39 * kBlock, .4F);
    std::fill_n(right.begin() + 80 * kBlock, 39 * kBlock, -.2F);
    std::fill_n(left.begin() + 119 * kBlock, kBlock, 1.F);
    std::fill_n(right.begin() + 119 * kBlock, kBlock, -1.F);
    const auto analysed = analyze(left, right, 48000., [] { return false; });
    REQUIRE(analysed);
    CHECK(std::abs(analysed->displayReference() - std::sqrt(.1F)) < 1e-6F);
    CHECK(analysed->rms(0, kBlock, 0) == 0.F);
    CHECK(analysed->rms(80 * kBlock, 81 * kBlock, 0) == .4F);
    CHECK(analysed->rms(81 * kBlock, 82 * kBlock, 1) == .2F);
    CHECK(analysed->rms(119 * kBlock, 120 * kBlock, 0) == 1.F);

    std::ranges::fill(left, .001F);
    std::ranges::fill(right, 0.F);
    const auto quiet = analyze(left, right, 48000., [] { return false; });
    REQUIRE(quiet);
    CHECK(quiet->displayReference() == .08F);
    CHECK(quiet->rms(0, kBlock, 1) == 0.F);
    CHECK(quiet->rms(0, kBlock, 2) == 0.F);
    CHECK(analysed->displayReference() > 3.F * quiet->displayReference());
}

TEST_CASE("Waveform bounds stored energy groups on long inputs", "[waveform-rms]")
{
    constexpr std::size_t kFrames = 8192 * 256 + 3;
    std::vector<float> samples(kFrames, .25F);
    samples.back() = .5F;
    const library::Analysis cached{static_cast<std::int64_t>(samples.size()), 48000, 11975};
    const auto wave = analyze(samples, samples, 48000., [] { return false; }, 0., &cached);
    REQUIRE(wave);
    CHECK(wave->rms(37, 1447) == .25F);
    // Preserve the original aggregate across a partial block at the old 8192-group boundary.
    const auto tail = kFrames % 320;
    const auto mean = .0625F + .1875F / static_cast<float>(tail);
    CHECK(std::abs(wave->rms(kFrames - tail, kFrames) - std::sqrt(mean)) < 1e-6F);
    CHECK(std::abs(wave->rms(kFrames - 3, kFrames) - std::sqrt(.125F)) < 1e-6F);
    CHECK(wave->rms(kFrames - 259, kFrames - 3) == .25F);
    int checks = 0;
    const auto cancelled = [&] { return ++checks == 4; };
    CHECK(!analyze(samples, samples, 48000., cancelled, 0., &cached));
    CHECK(checks == 4);
}

// Observation indices only, never rendered or passed to an audio device.
namespace
{
auto activity(double bpm, unsigned group = 0) -> std::vector<double>
{
    std::vector<double> measurements(6000);
    for (std::size_t event = 0;; ++event)
    {
        const auto instant =
            static_cast<std::size_t>(std::round(static_cast<double>(event) * 6000. / bpm));
        if (instant >= measurements.size())
            return measurements;
        measurements[instant] = group != 0 && event % (group * 2) >= group ? .1 : 1.;
    }
}
} // namespace
TEST_CASE("Tempo refinement uses fractional periods and later observations", "[tempo]")
{
    const auto run = [](const auto &input)
    { return tempoFromActivity(input, [] { return false; }); };
    for (double bpm : {73.25, 91.75, 100., 106.56, 117.2})
    {
        CAPTURE(bpm);
        const auto observations = activity(bpm);
        CHECK(std::abs(run(observations) - bpm) < .1);
        std::vector<double> late(12000);
        late.insert(late.end(), observations.begin(), observations.end());
        CHECK(std::abs(run(late) - bpm) < .1);
    }
    auto changing = activity(107.5);
    CHECK(run(std::span(changing).first(1199)) == 0);
    const auto end = activity(96.6);
    changing.insert(changing.end(), end.begin(), end.end());
    CHECK(run(changing) == 0);
    CHECK(run(activity(120)) == 0);
    CHECK(run(activity(123.45)) == 0);
    CHECK(std::abs(run(activity(151.23, 2)) - 151.23) < .1);
    CHECK(run(activity(184.8, 2)) == 0);
    for (double bpm : {123.45, 127.2, 128.8, 133.33, 151.23, 184.8})
    {
        CAPTURE(bpm);
        CHECK(std::abs(run(activity(bpm, 3)) - bpm) < .1);
    }
    auto bad = activity(99.3);
    bad[10] = std::numeric_limits<double>::infinity();
    CHECK(run(bad) == 0);
    unsigned calls{};
    CHECK(tempoFromActivity(end, [&] { return ++calls >= 80; }) == 0);
    CHECK(calls >= 80);
}
TEST_CASE("Compases retains its exact tempo independently of the sample rate", "[tempo]")
{
    const std::array<float, 256> silent{};
    for (double rate : {44100., 48000.})
    {
        const auto wave = analyze(silent, silent, rate, [] { return false; }, 123.45);
        REQUIRE(wave);
        CHECK(wave->bpm == 123.45);
    }
}
TEST_CASE("Pulse phase is distinct from a consistent four-beat accent", "[tempo]")
{
    const auto run = [](const auto &input, double bpm, int rate)
    { return gridFromActivity(input, bpm, rate, [] { return false; }); };
    for (const int rate : {44100, 48000})
    {
        for (const double bpm : {100., 123.45})
        {
            CAPTURE(rate, bpm);
            const double period = 6000. / bpm;
            std::vector<double> levels(3600);
            const auto fill = [&](const auto &level)
            {
                for (int i = 0; i < 56; ++i)
                    levels[17 + static_cast<std::size_t>(std::round(i * period))] = level(i);
            };
            fill([](int i) { return i % 4 == 1 ? 1. : .2; });
            const auto grid = run(levels, bpm, rate);
            REQUIRE(grid.pulse);
            REQUIRE(grid.downbeat);
            CHECK(std::abs(static_cast<double>(*grid.pulse) / rate - .17) <= .01);
            CHECK(std::abs(static_cast<double>(*grid.downbeat) / rate - (.17 + period / 100.)) <=
                  .01);
            fill([](int) { return 1.; });
            const auto plain = run(levels, bpm, rate);
            REQUIRE(plain.pulse);
            CHECK_FALSE(plain.downbeat);
            Waveform wave;
            wave.bpm = bpm;
            wave.pulseFrame = plain.pulse;
            const auto detected = static_cast<int>(std::round(bpm * 100));
            CHECK(wave.pulseAtTempo(detected) == plain.pulse);
            CHECK_FALSE(wave.pulseAtTempo(detected + 1));
            fill([](int i) { return i % 4 == 1 + (i / 4) % 2 ? 1. : .2; });
            CHECK_FALSE(run(levels, bpm, rate).downbeat);
            CHECK_FALSE(gridFromActivity(levels, bpm, rate, [] { return true; }).pulse);
            levels[2200] = std::numeric_limits<double>::quiet_NaN();
            CHECK_FALSE(run(levels, bpm, rate).pulse);
        }
    }
    std::vector<double> empty(1800);
    CHECK_FALSE(run(empty, 100, 48000).pulse);
    empty[250] = 1.;
    CHECK_FALSE(run(empty, 100, 48000).pulse);
}
TEST_CASE("A competing rhythm never wins because the last bar was odd", "[tempo]")
{
    const auto keep = [] { return false; };
    for (const int bars : {7, 9, 20})
    {
        std::vector<double> onsets(static_cast<std::size_t>(bars) * 240);
        for (int i = 0; i < bars * 4; ++i)
        {
            const auto accent = bars == 20 ? static_cast<int>(i / 4 >= 9) : (i / 4) % 2;
            onsets[static_cast<std::size_t>(i) * 60 + 17] = i % 4 == accent ? 1. : .2;
        }
        const auto grid = gridFromActivity(onsets, 100., 48000, keep);
        CHECK(grid.pulse);
        CHECK_FALSE(grid.downbeat);
    }
    std::vector<double> shifted(4800);
    for (std::size_t i = 0; i < 80; ++i)
        shifted[i * 60 + (i < 36 ? 17 : 47)] = i % 4 == 0 ? 1. : .2;
    CHECK_FALSE(gridFromActivity(shifted, 100., 44100, keep).pulse);
}

TEST_CASE("Clear four-beat accents disambiguate otherwise regular half-time candidates", "[tempo]")
{
    const auto keep = [] { return false; };
    for (const double bpm : {120., 123.45, 128., 160., 200.})
    {
        CAPTURE(bpm);
        std::vector<double> values(4800);
        for (std::size_t i = 0;; ++i)
        {
            const auto bin =
                17 + static_cast<std::size_t>(std::round(static_cast<double>(i) * 6000. / bpm));
            if (bin >= values.size())
                break;
            values[bin] = i % 4 == 0 ? 1. : .2;
        }
        const auto measured = tempoFromActivity(values, keep);
        REQUIRE(std::abs(measured - bpm) < .1);
        const auto result = gridFromActivity(values, measured, 48000, keep);
        REQUIRE(result.downbeat);
        CHECK(std::abs(*result.downbeat - 8160) <= 480);
    }
}
TEST_CASE("Low-band agreement recovers a pulse at constant full-band energy", "[tempo]")
{
    // Numeric sign changes only. Never rendered, exported or sent to an audio device.
    for (const std::size_t rate : {44100U, 48000U})
    {
        CAPTURE(rate);
        std::vector<float> data(rate * 30);
        for (std::size_t i = 0; i < data.size(); ++i)
        {
            const auto bin = (i / (rate / 100)) % 60;
            data[i] = (bin == 17 || i % 2 == 0) ? .25F : -.25F;
        }
        const auto before = data;
        const auto result = analyze(data, data, static_cast<double>(rate), [] { return false; });
        REQUIRE(result);
        CHECK(data == before);
        REQUIRE(std::abs(result->bpm - 100.) < .1);
        REQUIRE(result->pulseFrame);
        CHECK(std::abs(static_cast<double>(*result->pulseFrame) / static_cast<double>(rate) -
                       .17) <= .01);
        CHECK_FALSE(result->firstBeatFrame);
    }
}
namespace
{
// Synthetic feature observations only, never PCM or sent to a deck.
auto observations(double bpm)
{
    std::mt19937 generator(9024);
    std::pair<std::vector<double>, std::vector<double>> bands;
    const auto noise = [&] { return static_cast<double>(generator()) / std::mt19937::max(); };
    for (int i = 0; i < 18000; ++i)
    {
        const double beat = i * bpm / 6000.;
        const auto distance = std::remainder(beat, 1.);
        const auto height = std::lround(beat) % 4 == 0 ? 1. : .55;
        const auto value = std::exp(-500. * distance * distance) * height;
        bands.first.push_back(value + .35 * noise());
        bands.second.push_back(value + .28 * noise());
    }
    return bands;
}
} // namespace

TEST_CASE("Multi-section tempo consensus resolves accented half-time, boundaries and fractions",
          "[tempo][retry]")
{
    for (const auto bpm : {60., 63.35, 70., 74.75, 87., 95., 100., 110., 119.5, 120., 126., 131.,
                           145., 150., 160., 173.25, 180., 190., 200.})
    {
        CAPTURE(bpm);
        const auto [full, bass] = observations(bpm);
        const auto measured = consensusTempo(full, bass, [] { return false; });
        CHECK(std::abs(measured - bpm) < .05);
    }
}

TEST_CASE("Consensus requires sustained support, compatible sections and cancellable input",
          "[tempo][retry]")
{
    const auto keep = [] { return false; };
    auto [full, bass] = observations(110.);
    CHECK(consensusTempo(full, {}, keep) == 0.);
    CHECK(consensusTempo(std::span(full).first(3599), std::span(bass).first(3599), keep) == 0.);
    CHECK(consensusTempo(activity(120.), activity(120.), keep) == 0.);
    int checks{};
    CHECK(consensusTempo(full, bass, [&] { return ++checks > 60; }) == 0.);
    const auto other = observations(91.);
    std::copy_n(other.first.begin(), 6000, full.begin());
    std::copy_n(other.second.begin(), 6000, bass.begin());
    CHECK(consensusTempo(full, bass, keep) == 0.);
    full[4] = std::numeric_limits<double>::quiet_NaN();
    CHECK(consensusTempo(full, bass, keep) == 0.);
    std::ranges::fill(full, 0.);
    CHECK(consensusTempo(full, full, keep) == 0.);
}

TEST_CASE("A common bar harmonic cannot bridge a decisive change of tempo", "[tempo][retry]")
{
    for (const auto &[first, last] : {std::pair{120., 80.}, std::pair{180., 120.},
                                      std::pair{160., 128.}, std::pair{192., 128.}})
    {
        CAPTURE(first, last);
        std::vector<double> full(12000), bass(full.size());
        std::mt19937 noise(7381);
        for (std::size_t i = 0; i < full.size(); ++i)
        {
            const auto beat = static_cast<double>(i) * (i < 4000 ? first : last) / 6000.;
            const auto distance = std::remainder(beat, 1.);
            const auto accent = std::lround(beat) % 4 == 0 ? 1. : .6;
            const auto level = accent * std::exp(-500. * distance * distance);
            full[i] = level + .29 * static_cast<double>(noise()) / std::mt19937::max();
            bass[i] = level + .28 * static_cast<double>(noise()) / std::mt19937::max();
        }
        const auto meter = meterFromActivity(full, bass, 0., 48000, [] { return false; });
        CHECK(meter.bpm == 0.);
        CHECK_FALSE(meter.grid.pulse);
        CHECK_FALSE(meter.grid.downbeat);
    }
}

TEST_CASE("A silent band does not halve repeatable onset evidence", "[tempo][retry]")
{
    std::vector<double> activeBand(18000), emptyBand(activeBand.size());
    std::uint32_t seed = 9024;
    for (std::size_t i = 0; i < activeBand.size(); ++i)
    {
        seed = seed * 1664525U + 1013904223U;
        const auto beat = static_cast<double>(i) / 60.;
        const auto distance = std::remainder(beat, 1.);
        activeBand[i] = .35 * (seed / 4294967296.) + .27 * (std::lround(beat) % 4 == 0 ? 1. : .55) *
                                                         std::exp(-500. * distance * distance);
    }
    const auto keep = [] { return false; };
    CHECK(std::abs(consensusTempo(activeBand, emptyBand, keep) - 100.) < .05);
    CHECK(std::abs(consensusTempo(emptyBand, activeBand, keep) - 100.) < .05);
    std::ranges::fill(std::span(activeBand).first(12000), 0.);
    CHECK(consensusTempo(activeBand, emptyBand, keep) == 0.);
}

TEST_CASE("Percussion retry never infers a pulse from silence and handles cancellation",
          "[tempo][retry]")
{
    const std::vector<float> zeros(48000 * 37);
    const auto keep = [] { return false; };
    CHECK(percussionMeter(zeros, zeros, 48000, keep).bpm == 0.);
    CHECK(percussionMeter(zeros, {}, 48000, keep).bpm == 0.);
    CHECK(percussionMeter(zeros, zeros, 0, keep).bpm == 0.);
    CHECK(percussionMeter({}, {}, 44100, keep).bpm == 0.);
    unsigned checks{};
    CHECK(percussionMeter(zeros, zeros, 48000, [&] { return ++checks == 4; }).bpm == 0.);
    CHECK(checks == 4);
}

} // namespace dj::wave
