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
constexpr auto kKeep = [] { return false; };
} // namespace

TEST_CASE("Tonal profile scoring rotates through all pitch classes and modes", "[preparation]")
{
    for (std::size_t root = 0; root < 12; ++root)
    {
        for (const bool minor : {false, true})
        {
            Chroma scores{};
            scores[root] = 1.;
            scores[(root + (minor ? 3U : 4U)) % 12] = .66;
            scores[(root + 7) % 12] = .8;
            CHECK(estimateKey(scores) == static_cast<int>(root) + (minor ? 12 : 0));
        }
    }
    Chroma ambiguous{};
    CHECK(estimateKey(ambiguous) == -1);
    ambiguous[1] = 1.;
    CHECK(estimateKey(ambiguous) == -1);
    ambiguous.fill(1.);
    CHECK(estimateKey(ambiguous) == -1);
    ambiguous[2] = std::numeric_limits<double>::infinity();
    CHECK(estimateKey(ambiguous) == -1);
}

TEST_CASE("Offline gain uses one factor, leaves silence unchanged and preserves peak headroom",
          "[preparation]")
{
    for (const auto rate : {44100, 48000})
    {
        for (const float level : {0.F, .0001F, .01F, .2F, .9F})
        {
            audio::Track source;
            source.sampleRateHz = rate;
            source.left.assign(static_cast<std::size_t>(rate), level);
            source.right.assign(source.left.size(), -level * .5F);
            const auto wave = analyze(source.left, source.right, rate, kKeep);
            REQUIRE(wave);
            const auto result = prepareTrack(source, *wave, kKeep);
            REQUIRE(result);
            CHECK(result->key == -1);
            CHECK(result->peak == level);
            CHECK(result->gainDb <= 6.);
            if (level <= .0001F)
                CHECK(result->gainDb == 0.);
            else if (level == .01F)
                CHECK(result->gainDb == 6.);
            else
                CHECK(result->gainDb < 0.);
            CHECK(!prepareTrack(source, *wave, [] { return true; }));
            CHECK(source.left[0] == level);
            CHECK(applyGain(source, result->gainDb, kKeep));
            CHECK(source.right.front() == -.5F * source.left.front());
            CHECK(std::abs(source.left.front()) <= .89126F);
        }
    }
    audio::Track peaks;
    peaks.sampleRateHz = 48000;
    peaks.left.resize(48000, .02F);
    peaks.left[44] = 1.F;
    peaks.right = peaks.left;
    const auto wave = analyze(peaks.left, peaks.right, 48000, kKeep);
    REQUIRE(wave);
    const auto result = prepareTrack(peaks, *wave, kKeep);
    REQUIRE(result);
    CHECK(result->gainDb == -1.);
    CHECK(!applyGain(peaks, 7., kKeep));
    CHECK(!applyGain(peaks, std::numeric_limits<double>::quiet_NaN(), kKeep));
    CHECK(!applyGain(peaks, -3., [] { return true; }));
    CHECK(applyGain(peaks, result->gainDb, kKeep));
    CHECK(std::abs(peaks.left[44] - .89125F) < .00001F);
}

TEST_CASE("Cached preparation skips tempo only for matching frames and sample rate",
          "[preparation]")
{
    const std::array<float, 20> data{};
    library::Analysis cache;
    cache.frames = 20;
    cache.rate = 44100;
    cache.bpm100 = 12345;
    cache.pulseFrame = 3;
    cache.firstBeatFrame = 14;
    const auto reused = analyze(data, data, 44100, kKeep, 0., &cache);
    REQUIRE(reused);
    CHECK(reused->bpm == 123.45);
    CHECK(reused->pulseFrame == 3);
    CHECK(reused->firstBeatFrame == 14);
    CHECK(analyze(data, data, 48000, kKeep, 0., &cache)->bpm == 0.);
    cache.frames = 19;
    CHECK(analyze(data, data, 44100, kKeep, 0., &cache)->bpm == 0.);
}
TEST_CASE("A longer tonal search rejects unpitched broadband input and cancels during the retry",
          "[preparation][retry]")
{
    std::mt19937 generator(42);
    audio::Track data;
    data.sampleRateHz = 48000;
    data.left.resize(48000 * 20);
    data.right.resize(data.left.size());
    for (auto *channel : {&data.left, &data.right})
        for (auto &value : *channel)
            value = static_cast<float>(static_cast<double>(generator()) / std::mt19937::max() - .5);
    const auto wave = analyze(data.left, data.right, data.sampleRateHz, kKeep);
    REQUIRE(wave);
    CHECK(wave->bpm == 0.);
    const auto result = prepareTrack(data, *wave, kKeep);
    REQUIRE(result);
    CHECK(result->key == -1);
    int checks{};
    CHECK(!prepareTrack(data, *wave, [&] { return ++checks > 310; }));
    CHECK(checks > 310);
    checks = 0;
    CHECK(!prepareTrack(data, *wave, [&] { return ++checks > 410; }));
    CHECK(checks > 410);
}

TEST_CASE("Recurring peaks resolve close profiles but never a true mode tie",
          "[preparation][retry]")
{
    for (std::size_t root = 0; root < 12; ++root)
    {
        for (const bool minor : {false, true})
        {
            const auto third = (root + (minor ? 3U : 4U)) % 12;
            const auto other = (root + (minor ? 4U : 3U)) % 12;
            std::array<Chroma, 160> frames{};
            Chroma total{};
            for (std::size_t i = 0; i < frames.size(); ++i)
            {
                const auto peak = i < 72 ? root : (i < 112 ? third : (root + 7) % 12);
                frames[i][peak] = 1.;
                frames[i][other] = .24;
                total[peak] += 1.;
                total[other] += .24;
            }
            REQUIRE(estimateKey(total) == -1);
            CHECK(prominentKey(frames) == static_cast<int>(root) + (minor ? 12 : 0));
            CHECK(prominentKey(std::span(frames).first(127)) == -1);
            for (auto &frame : frames)
                frame[other] = .25;
            CHECK(prominentKey(frames) == -1);
        }
    }
}

TEST_CASE("Peak consensus rejects invalid, sparse and conflicting evidence", "[preparation][retry]")
{
    std::array<Chroma, 160> frames{};
    CHECK(prominentKey(frames) == -1);
    for (auto &frame : frames)
        frame.fill(1.);
    CHECK(prominentKey(frames) == -1);
    for (auto &frame : frames)
        frame = {1.};
    CHECK(prominentKey(frames) == -1);
    for (std::size_t i = 0; i < frames.size(); ++i)
    {
        frames[i] = {};
        const auto peak = i < 80 ? 0U : (i < 120 ? 4U : 7U);
        frames[i][peak] = 1.;
    }
    REQUIRE(prominentKey(frames) == 0);
    frames[0][1] = std::numeric_limits<double>::quiet_NaN();
    CHECK(prominentKey(frames) == -1);
    frames[0][1] = -1.;
    CHECK(prominentKey(frames) == -1);
    frames[0][1] = 0.;
    for (std::size_t i = 1; i < frames.size(); i += 2)
        std::rotate(frames[i].begin(), frames[i].begin() + 6, frames[i].end());
    CHECK(prominentKey(frames) == -1);
}

TEST_CASE("Key recovery needs independent support over quarters and rejects ties",
          "[preparation][retry]")
{
    std::array<Chroma, 4> sections{};
    for (std::size_t root = 0; root < 12; ++root)
    {
        Chroma shape{};
        shape[root] = 1.;
        shape[(root + 4) % 12] = .65;
        shape[(root + 7) % 12] = .7;
        sections.fill(shape);
        CHECK(sectionKey(sections) == static_cast<int>(root));
        sections[0] = {};
        CHECK(sectionKey(sections) == static_cast<int>(root));
        sections[1] = {};
        CHECK(sectionKey(sections) == -1);
    }
    constexpr Chroma close{1., 0., .6, 0., .3, .55, 0., .05, 0., .4, 0., .35};
    REQUIRE(estimateKey(close) == -1);
    sections.fill(close);
    CHECK(sectionKey(sections) == 0);
    std::rotate(sections[2].begin(), sections[2].begin() + 6, sections[2].end());
    sections[3] = sections[2];
    CHECK(sectionKey(sections) == -1);
    Chroma single{};
    single[3] = 1.;
    sections.fill(single);
    CHECK(sectionKey(sections) == -1);
    single.fill(1.);
    sections.fill(single);
    CHECK(sectionKey(sections) == -1);
    sections[2][4] = std::numeric_limits<double>::infinity();
    CHECK(sectionKey(sections) == -1);
}

} // namespace dj::wave
