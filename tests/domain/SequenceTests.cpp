#include "audio/engine/ArrangementRender.h"
#include "domain/Sequence.h"
#include "infrastructure/MixExport.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <fstream>
#include <limits>
#include <numbers>
#include <span>
#include <utility>

namespace dj::clips
{
namespace
{
auto draft(int bpm = 12000, int hz = 48000) -> Project
{
    Project p{
        "id", "Prueba", bpm, {{"a", "A", 0, 1, hz, framesAt(16, hz, bpm)}}, {{0, 3, 0, 0, 16}}};
    p.bars = 2;
    return p;
}
auto impulse(const Clip &c) -> std::unique_ptr<audio::Track>
{
    auto t = std::make_unique<audio::Track>();
    t->sampleRateHz = c.rate;
    t->left.resize(c.frames);
    t->right.resize(c.frames);
    t->left.front() = .5F;
    t->right.front() = -.5F;
    return t;
}

auto syncedDraft(int sourceTempo, int projectTempo, int rate) -> Project
{
    auto p = draft(projectTempo, rate);
    p.bars = 1;
    p.clips.front().synced = true;
    p.clips.front().frames = framesAt(kBar, rate, sourceTempo);
    p.parts.front().length = 1;
    return p;
}

constexpr auto kProbeAmplitude = .25;

auto probe(std::size_t frame, double cyclesPerFrame) -> double
{
    return kProbeAmplitude *
           std::sin(2. * std::numbers::pi * cyclesPerFrame * static_cast<double>(frame));
}

auto stereoProbe(const Clip &clip, std::size_t frames, double left, double right)
    -> std::unique_ptr<audio::Track>
{
    auto pcm = impulse(clip);
    for (std::size_t i = 0; i < frames; ++i)
    {
        pcm->left[i] = static_cast<float>(probe(i, left));
        pcm->right[i] = static_cast<float>(probe(i, right));
    }
    return pcm;
}

auto rms(std::span<const float> samples, double expectedCycles = 0.) -> double
{
    constexpr std::size_t kEdgeFrames = 512;
    REQUIRE(samples.size() > 2 * kEdgeFrames);
    double power = 0.;
    for (auto i = kEdgeFrames; i < samples.size() - kEdgeFrames; ++i)
    {
        const auto error = static_cast<double>(samples[i]) - probe(i, expectedCycles);
        power += error * error;
    }
    return std::sqrt(power / static_cast<double>(samples.size() - 2 * kEdgeFrames));
}
} // namespace
TEST_CASE("A linked sequence with an independent variation retains its exact clock")
{
    auto p = draft();
    p.sequence = {0, 0, 0};
    REQUIRE(addPattern(p, "Corte", BarRange{1, 2}, 1));
    CHECK(p.sequence == std::vector<int>{0, 0, 1, 0});
    p.muted[3] = true;
    REQUIRE(switchPattern(p, 0));
    p.levels[3] = 50;
    p.parts[0].gain = 50;
    const auto s = arrange(p, true);
    REQUIRE(s.bars == 8);
    CHECK(occupied(s)->last == 7);
    CHECK_FALSE(occupied(s, 5, 6));
    const auto mix = render(p, 1, 8, impulse, true);
    REQUIRE(mix->left.size() == 768000);
    for (const auto i : {0U, 192000U, 576000U})
    {
        CHECK(mix->left[i] == .125F);
        CHECK(mix->right[i] == -.125F);
    }
    CHECK(mix->left[384000] == 0.F);
    CHECK_THROWS(render(p, 5, 6, impulse, true));
    CHECK_THROWS(render(p, 1, 9, impulse, true));
    CHECK_THROWS(render(p, 1, 3, impulse));
    REQUIRE(addPattern(p, "Nuevo", {}, 0));
    CHECK(p.sequence.size() == 4);
    CHECK(p.parts.empty());
}
TEST_CASE("Selection copied across a bar boundary retains the source offset")
{
    auto p = draft();
    p.parts[0].start = 8;
    CHECK_FALSE(addPattern(p, "Copia", BarRange{2, 1}, 0));
    CHECK_FALSE(addPattern(p, "Copia", BarRange{1, 3}, 0));
    CHECK_FALSE(addPattern(p, "", BarRange{1, 1}, 0));
    REQUIRE(addPattern(p, "Copia", BarRange{2, 2}, 0));
    REQUIRE(p.parts.front() == Part{0, 3, 0, 8, 8});
    CHECK(pattern(p, 0).parts.front().start == 8);
}
TEST_CASE("Sequence uses absolute fractional clock boundaries for every repetition")
{
    auto p = draft(12345, 44100);
    p.bars = 8;
    p.sequence = {0, 0, 0, 0};
    const auto mix = render(p, 2, 32, impulse, true);
    const auto first = framesAt(16, 44100, 12345);
    REQUIRE(mix->left.size() == framesAt(512, 44100, 12345) - first);
    for (int bar : {8, 16, 24})
        CHECK(mix->left[framesAt(bar * 16, 44100, 12345) - first] == .5F);
}
TEST_CASE("Full 128-second float WAV publishes exclusively and cancellation leaves no file")
{
    namespace fs = std::filesystem;
    auto p = draft(6000);
    p.bars = 8;
    p.sequence = {0, 0, 0, 0};
    const auto mix = render(p, 1, 32, impulse, true);
    REQUIRE(mix->left.size() == 6144000);
    auto file =
        fs::temp_directory_path() /
        ("dj-export-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".wav");
    std::stop_source stop;
    stop.request_stop();
    CHECK_THROWS(exportMix(file, *mix, stop.get_token()));
    CHECK_FALSE(fs::exists(file));
    exportMix(file, *mix);
    CHECK(fs::file_size(file) == 56 + 8 * 6144000);
    CHECK_THROWS(exportMix(file, *mix));
    std::ifstream data(file, std::ios::binary);
    data.seekg(20);
    CHECK(data.get() == 3);
    data.seekg(22);
    CHECK(data.get() == 2);
    data.seekg(34);
    CHECK(data.get() == 32);
    data.close();
    CHECK(fs::remove(file));
}
TEST_CASE("Synced takes fit project bars without shifting a split or borrowing trimmed frames")
{
    for (const int rate : {44100, 48000})
        for (const int tempo : {9600, 12500})
        {
            auto p = draft(12000, rate);
            auto &take = p.clips.front();
            take.synced = true;
            take.bars = 2;
            take.frames = framesAt(32, rate, tempo);
            p.parts.front().length = 32;
            const auto read = [](const Clip &c)
            {
                auto t = impulse(c);
                for (std::size_t i = 0; i < c.frames; ++i)
                {
                    t->left[i] = static_cast<float>(i) / static_cast<float>(c.frames);
                    t->right[i] = i < c.frames / 2 ? -.25F : .75F;
                }
                return t;
            };
            const auto bar = framesAt(16, rate, p.bpm100);
            const auto all = render(p, 1, 2, read);
            REQUIRE(all->left.size() == bar * 2);
            CHECK(all->left[bar] == .5F);
            CHECK(all->left.back() > .9999F);
            CHECK(all->left[bar / 2] == .25F);
            p.parts = {{0, 3, 0, 0, 9}, {0, 3, 9, 9, 23}};
            CHECK(render(p, 1, 2, read)->left == all->left);
            const auto second = render(p, 2, 2, read);
            CHECK(std::equal(second->left.begin(), second->left.end(),
                             all->left.begin() + static_cast<std::ptrdiff_t>(bar)));
            p.parts = {{0, 3, 0, 16, 16}};
            CHECK(render(p, 1, 1, read)->left == second->left);
            p.parts.front().offset = 0;
            CHECK(render(p, 1, 1, read)->right.back() == -.25F);
            take.synced = false;
            CHECK_FALSE(valid(p));
        }
}

TEST_CASE("Accelerated synced takes preserve in-band pitch and suppress aliases", "[clips]")
{
    constexpr double kReferenceRms = kProbeAmplitude / std::numbers::sqrt2;
    constexpr std::array kTempoPairs{std::pair{10000, 15000}, std::pair{12000, 18000},
                                     std::pair{6000, 20000}, std::pair{9000, 18000}};
    for (const int rate : {44100, 48000})
        for (const auto &[sourceTempo, projectTempo] : kTempoPairs)
        {
            const auto p = syncedDraft(sourceTempo, projectTempo, rate);
            const auto frames = framesAt(1, rate, projectTempo);
            const auto sourceFrames = clipFrame(p.clips.front(), 1, projectTempo);
            const auto step = static_cast<double>(sourceFrames) / static_cast<double>(frames);
            for (const double band : {.1, .5, .75})
            {
                const auto stopBand = band == .1 ? 1.2 : std::lerp(1.2, step, band);
                CAPTURE(rate, sourceTempo, projectTempo, step, band, stopBand);
                const auto mix =
                    render(p, 1, 1,
                           [&](const Clip &clip)
                           {
                               return stereoProbe(clip, sourceFrames, band / (2. * step),
                                                  stopBand / (2. * step));
                           });
                REQUIRE(mix->left.size() >= frames);
                REQUIRE(mix->right.size() >= frames);
                const auto pass = std::span{mix->left}.first(frames);
                const auto stop = std::span{mix->right}.first(frames);
                CHECK(std::abs(20. * std::log10(rms(pass) / kReferenceRms)) <= .5);
                CHECK(rms(stop) <= .01 * kReferenceRms);
                // Compare against a zero-delay waveform allowing the measured passband ripple.
                CHECK(rms(pass, band / 2.) <= .07 * kReferenceRms);
            }
        }
}

TEST_CASE("An accelerated crop isolates both channels from discarded frames", "[clips]")
{
    auto p = syncedDraft(9600, 12000, 44100);
    p.parts.front() = {0, 3, 2, 5, 3};
    const auto first = framesAt(2, 44100, p.bpm100);
    const auto end = framesAt(5, 44100, p.bpm100);
    const auto read = [&](const Clip &clip, float exterior)
    {
        auto pcm = impulse(clip);
        const auto from = static_cast<std::ptrdiff_t>(clipFrame(clip, 5, p.bpm100));
        const auto to = static_cast<std::ptrdiff_t>(clipFrame(clip, 8, p.bpm100));
        std::ranges::fill(pcm->left, exterior);
        std::ranges::fill(pcm->right, -exterior);
        std::fill(pcm->left.begin() + from, pcm->left.begin() + to, .25F);
        std::fill(pcm->right.begin() + from, pcm->right.begin() + to, -.5F);
        return pcm;
    };
    const auto baseline = render(p, 1, 1, [&](const Clip &clip) { return read(clip, 0.F); });
    const auto cropped = render(p, 1, 1, [&](const Clip &clip) { return read(clip, .875F); });
    CHECK(cropped->sampleRateHz == 44100.);
    REQUIRE(cropped->left.size() == framesAt(kBar, 44100, p.bpm100));
    REQUIRE(cropped->right.size() == cropped->left.size());
    CHECK(cropped->left == baseline->left);
    CHECK(cropped->right == baseline->right);
    double error = 0.;
    for (std::size_t i = 0; i < cropped->left.size(); ++i)
    {
        const bool inCrop = i >= first && i < end;
        const auto left = inCrop ? .25F : 0.F;
        const auto right = inCrop ? -.5F : 0.F;
        error = std::max({error, std::abs(static_cast<double>(cropped->left[i]) - left),
                          std::abs(static_cast<double>(cropped->right[i]) - right)});
    }
    CHECK(error <= 1.e-6);
}

TEST_CASE("Synced takes at unity speed preserve exact samples and project duration", "[clips]")
{
    auto p = syncedDraft(12000, 12000, 48000);
    p.parts.front().length = kBar;
    const auto read = [](const Clip &clip)
    {
        auto pcm = impulse(clip);
        pcm->right[1] = .75F;
        pcm->left.back() = -.25F;
        return pcm;
    };
    const auto expected = read(p.clips.front());
    const auto mix = render(p, 1, 1, read);
    REQUIRE(mix->left.size() == framesAt(kBar, 48000, p.bpm100));
    CHECK(mix->left == expected->left);
    CHECK(mix->right == expected->right);
}

TEST_CASE("Accelerated synced takes handle silence and extreme PCM safely", "[clips]")
{
    auto p = syncedDraft(6000, 20000, 48000);
    const auto read = [](const Clip &clip, float value)
    {
        auto pcm = impulse(clip);
        std::ranges::fill(pcm->left, value);
        std::ranges::fill(pcm->right, -value);
        return pcm;
    };
    const auto silence = render(p, 1, 1, [&](const Clip &clip) { return read(clip, 0.F); });
    const auto zero = [](float sample) { return sample == 0.F; };
    CHECK(std::ranges::all_of(silence->left, zero));
    CHECK(std::ranges::all_of(silence->right, zero));

    const auto fullScale = [&](const Clip &clip)
    { return read(clip, std::numeric_limits<float>::max()); };
    const auto mix = render(p, 1, 1, fullScale);
    const auto frames = framesAt(1, 48000, p.bpm100);
    REQUIRE(mix->left.size() >= frames);
    REQUIRE(mix->right.size() >= frames);
    CHECK(std::ranges::all_of(std::span{mix->left}.first(frames),
                              [](float sample) { return sample >= .999999F && sample <= 1.F; }));
    CHECK(std::ranges::all_of(std::span{mix->right}.first(frames),
                              [](float sample) { return sample >= -1.F && sample <= -.999999F; }));

    for (const float value :
         {std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()})
        CHECK_THROWS(render(p, 1, 1, [&](const Clip &clip) { return read(clip, value); }));
    p.parts.push_back({0, 2, 0, 0, 1});
    CHECK_THROWS(render(p, 1, 1, fullScale));
}

TEST_CASE("Opposite overflowing takes cannot cancel into an invalid sample", "[clips]")
{
    auto p = syncedDraft(10000, 15000, 44100);
    auto other = p.clips.front();
    other.id = "b";
    other.source = 1;
    p.clips.push_back(other);
    p.parts = {{0, 0, 0, 0, 16}, {1, 1, 0, 0, 16}};
    REQUIRE(valid(p));
    const auto load = [](const Clip &clip)
    {
        auto pcm = impulse(clip);
        const float peak =
            clip.source ? -std::numeric_limits<float>::max() : std::numeric_limits<float>::max();
        for (std::size_t i = 0; i < clip.frames; ++i)
        {
            pcm->left[i] = i < clip.frames / 2 ? -peak : peak;
            pcm->right[i] = -.5F * pcm->left[i];
        }
        return pcm;
    };
    CHECK_THROWS_AS(render(p, 1, 1, load), std::runtime_error);
}
} // namespace dj::clips
