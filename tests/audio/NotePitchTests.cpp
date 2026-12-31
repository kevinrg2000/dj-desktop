#include "audio/engine/ArrangementRender.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <span>
#include <stdexcept>

namespace dj::clips
{
namespace
{
constexpr double kProbeHz = 997.;
constexpr double kAmplitude = .25;

auto fixture(int rate, int bpm = 12000, int bars = 1) -> Project
{
    const auto ticks = bars * kBar;
    return {"project",
            "Prueba",
            bpm,
            {{"probe", "Prueba", 0, bars, rate, framesAt(ticks, rate, bpm)}},
            {{0, 0, 0, 0, ticks}},
            bars};
}

auto silence(const Clip &clip) -> std::unique_ptr<audio::Track>
{
    auto result = std::make_unique<audio::Track>();
    result->sampleRateHz = clip.rate;
    result->left.resize(clip.frames);
    result->right.resize(clip.frames);
    return result;
}

auto probeAt(const Clip &clip, double hz) -> std::unique_ptr<audio::Track>
{
    auto result = silence(clip);
    if (clip.source != 0)
        return result;
    const double step = 2. * std::numbers::pi * hz / clip.rate;
    for (std::size_t i = 0; i < clip.frames; ++i)
    {
        result->left[i] = static_cast<float>(kAmplitude * std::sin(step * static_cast<double>(i)));
        result->right[i] = -.5F * result->left[i];
    }
    return result;
}

auto probe(const Clip &clip) -> std::unique_ptr<audio::Track> { return probeAt(clip, kProbeHz); }

auto constantProbe(const Clip &clip) -> std::unique_ptr<audio::Track>
{
    auto input = silence(clip);
    std::ranges::fill(input->left, .25F);
    std::ranges::fill(input->right, -.125F);
    return input;
}

auto silent(std::span<const float> channel) -> bool
{
    return std::ranges::all_of(channel, [](float x) { return x == 0.F; });
}

// Project onto the requested frequency. Check phase coherence across many
// overlapping grains, which a zero-crossing count alone would miss.
auto amplitude(std::span<const float> data, double rate, double hz) -> double
{
    const auto step = 2. * std::numbers::pi * hz / rate;
    double cosine{}, sine{};
    for (std::size_t i = 0; i < data.size(); ++i)
    {
        const auto phase = step * static_cast<double>(i);
        cosine += data[i] * std::cos(phase);
        sine += data[i] * std::sin(phase);
    }
    return 2. * std::hypot(cosine, sine) / static_cast<double>(data.size());
}

void checkPitch(const audio::Track &track, double expected, double gain = 1.)
{
    const auto margin = static_cast<std::size_t>(track.sampleRateHz / 10.);
    const auto left = std::span{track.left};
    REQUIRE(left.size() > 2 * margin);
    REQUIRE(track.right.size() == left.size());
    const auto interior = left.subspan(margin, left.size() - 2 * margin);
    const auto level = amplitude(interior, track.sampleRateHz, expected);
    CHECK(std::abs(20. * std::log10(level / (gain * kAmplitude))) <= .5);
    CHECK(std::ranges::equal(left, track.right, [](float l, float r) { return r == -.5F * l; }));
}
} // namespace

TEST_CASE("Every note maps to the requested pitch on the original stereo clock", "[clips][note]")
{
    for (int rate : {44100, 48000})
    {
        auto project = fixture(rate);
        const auto input = probe(project.clips.front());
        for (int semitones = -kOctave; semitones <= kOctave; ++semitones)
        {
            CAPTURE(rate, semitones);
            project.parts.front().semitones = semitones;
            const auto mix = render(project, 1, 1, probe);
            REQUIRE(mix->sampleRateHz == rate);
            REQUIRE(mix->left.size() == input->left.size());
            if (semitones == 0)
            {
                CHECK(mix->left == input->left);
                CHECK(mix->right == input->right);
            }
            checkPitch(*mix, kProbeHz * std::exp2(static_cast<double>(semitones) / 12.));
        }
    }
}

TEST_CASE("One-step notes respect both trims and the shortest destination", "[clips][note]")
{
    for (int rate : {44100, 48000})
        for (int shift : {-12, 12})
        {
            CAPTURE(rate, shift);
            auto project = fixture(rate, 20000);
            project.parts.front() = {0, 0, 3, 5, 1, 100, shift};
            const auto frame = [rate](int tick) { return framesAt(tick, rate, 20000); };
            const auto mix = render(project, 1, 1, probe);
            const auto left = std::span{mix->left};
            CHECK(silent(left.first(frame(3))));
            CHECK(silent(left.subspan(frame(4))));
            const auto body = left.subspan(frame(3), frame(4) - frame(3));
            const auto hz = shift < 0 ? kProbeHz * .5 : kProbeHz * 2.;
            CHECK(amplitude(body, rate, hz) > .6 * kAmplitude);
            const auto trimmed = render(project, 1, 1,
                                        [&](const Clip &clip)
                                        {
                                            auto track = silence(clip);
                                            track->left[frame(5) - 1] = .75F;
                                            track->right[frame(6)] = .5F;
                                            return track;
                                        });
            CHECK(silent(trimmed->left));
            CHECK(silent(trimmed->right));
        }
}

TEST_CASE("Adjacent notes retain sustained stereo edges at every transposition", "[clips][note]")
{
    for (const int rate : {44100, 48000})
    {
        auto project = fixture(rate, 20000);
        for (int shift = 1; shift <= kOctave; ++shift)
        {
            CAPTURE(rate, shift);
            project.parts.clear();
            for (int i = 0; i < kBar; ++i)
                project.parts.push_back({0, 0, i, i, 1, 100, i % 2 ? -shift : shift});
            const auto mix = render(project, 1, 1, constantProbe);
            CHECK(std::ranges::all_of(mix->left, [](float x) { return x == .25F; }));
            CHECK(std::ranges::all_of(mix->right, [](float x) { return x == -.125F; }));
        }
        // Also verify phase at both ends of every join on a nonconstant signal.
        const auto input = probe(project.clips.front());
        const auto shifted = render(project, 1, 1, probe);
        for (int i = 1; i < kBar; ++i)
        {
            const auto seam = framesAt(i, rate, project.bpm100);
            for (const auto frame : {seam - 1, seam})
            {
                CHECK(std::abs(shifted->left[frame] - input->left[frame]) <= 1.e-6F);
                CHECK(std::abs(shifted->right[frame] - input->right[frame]) <= 1.e-6F);
            }
        }
    }
}

TEST_CASE("Pitch-locked notes retain both edges through every stretch pass", "[clips][note]")
{
    for (const int rate : {44100, 48000})
    {
        auto project = fixture(rate, 20000);
        auto &clip = project.clips.front();
        const auto frames = clip.frames;
        clip.synced = clip.preservePitch = true;
        project.parts.clear();
        for (int i = 0; i < kBar; ++i)
            project.parts.push_back({0, 0, i, i, 1, 100, i % 2 ? -12 : 12});
        for (const auto length : {frames / 4, frames * 3 / 2, frames * 4})
        {
            CAPTURE(rate, length);
            clip.frames = length;
            const auto mix = render(project, 1, 1, constantProbe);
            CHECK(std::ranges::all_of(mix->left, [](float x) { return x == .25F; }));
            CHECK(std::ranges::all_of(mix->right, [](float x) { return x == -.125F; }));
        }
    }
}

TEST_CASE("Note shift follows the grid's speed and optional pitch lock", "[clips][note]")
{
    for (const bool lock : {false, true})
    {
        auto project = fixture(44100);
        auto &clip = project.clips.front();
        clip.frames = framesAt(kBar, clip.rate, 8000);
        clip.synced = true;
        clip.preservePitch = lock;
        project.parts.front().semitones = 7;
        project.parts.front().gain = 50;
        project.levels.front() = 60;
        project.clips.push_back({"other", "Otro", 1, 1, 48000, framesAt(kBar, 48000, 12000)});
        project.parts.push_back({1, 1, 0, 0, 1});
        const auto mix = render(project, 1, 1, probe);
        REQUIRE(mix->sampleRateHz == 48000);
        REQUIRE(mix->left.size() == framesAt(kBar, 48000, project.bpm100));
        checkPitch(*mix, (lock ? 1. : 1.5) * kProbeHz * std::exp2(7. / 12.), .3);
    }
}

TEST_CASE("Short bank notes keep isolated transients on the grid", "[clips][note]")
{
    for (int rate : {44100, 48000})
    {
        auto project = fixture(rate, 20000);
        const auto frames = framesAt(1, rate, project.bpm100);
        project.clips.front().steps = 1;
        project.clips.front().frames = frames;
        for (const int shift : {-12, -7, 5, 12})
            for (const auto at : {std::uint64_t{0}, frames / 3, frames - 1})
            {
                CAPTURE(rate, shift, at);
                project.parts.front() = {0, 0, 0, 0, 1, 100, shift};
                const auto mix = render(project, 1, 1,
                                        [at](const Clip &clip)
                                        {
                                            auto track = silence(clip);
                                            track->left[at] = 1.F;
                                            return track;
                                        });
                const auto peak = std::ranges::max_element(mix->left);
                CHECK(*peak >= .4F);
                const auto index = static_cast<std::size_t>(peak - mix->left.begin());
                CHECK(index <= at + 1);
                CHECK(index + 1 >= at);
                CHECK(silent(std::span{mix->left}.subspan(frames)));
            }
    }
}

TEST_CASE("An upward octave suppresses frequencies above destination Nyquist", "[clips][note]")
{
    for (int rate : {44100, 48000})
    {
        auto project = fixture(rate);
        project.parts.front().semitones = kOctave;
        const auto mix =
            render(project, 1, 1, [](const Clip &clip) { return probeAt(clip, 16000.); });
        const auto margin = static_cast<std::size_t>(rate / 10);
        const auto body = std::span{mix->left}.subspan(margin, mix->left.size() - 2 * margin);
        // At least 60 dB attenuation against the 16 kHz input.
        CHECK(std::ranges::all_of(body, [](float x) { return std::abs(x) < kAmplitude * .001; }));
    }
}

TEST_CASE("Only equally tuned splits reassemble across a fractional sequence", "[clips][note]")
{
    auto project = fixture(44100, 12737, 2);
    project.sequence = {0, 0};
    project.parts.front().semitones = -5;
    const auto whole = render(project, 1, 4, probe, true);
    REQUIRE(cut(project, 0, 9, 9));
    const auto split = render(project, 1, 4, probe, true);
    REQUIRE(split->left == whole->left);
    REQUIRE(split->right == whole->right);
    project.parts.back().semitones = 4;
    const auto different = render(project, 1, 4, probe, true);
    const auto excerpt = render(project, 2, 3, probe, true);
    const auto offset = framesAt(kBar, 44100, project.bpm100);
    const auto length = framesAt(3 * kBar, 44100, project.bpm100) - offset;
    CHECK(std::ranges::equal(excerpt->left, std::span{different->left}.subspan(offset, length)));
    CHECK(std::ranges::equal(excerpt->right, std::span{different->right}.subspan(offset, length)));
    const auto first = std::span{different->left}.subspan(4410, 22050);
    const auto second = std::span{different->left}.subspan(offset, 22050);
    CHECK(amplitude(first, 44100, kProbeHz * std::exp2(-5. / 12.)) > .95 * kAmplitude);
    CHECK(amplitude(second, 44100, kProbeHz * std::exp2(4. / 12.)) > .95 * kAmplitude);
}

TEST_CASE("Maximum capture and octave preserve the last transient", "[clips][note]")
{
    auto project = fixture(48000, 6000, kMaxBars);
    project.parts.front().semitones = kOctave;
    const auto mix = render(project, 1, kMaxBars,
                            [](const Clip &clip)
                            {
                                auto track = silence(clip);
                                track->left.back() = .5F;
                                return track;
                            });
    REQUIRE(mix->left.size() == 48000U * kMaxCaptureSeconds);
    CHECK(mix->left.back() > .2F);
    CHECK(silent(mix->right));
}

TEST_CASE("Invalid note offsets and invalid audio never reach the output", "[clips][note]")
{
    auto project = fixture(48000);
    for (int shift : {-13, 13, std::numeric_limits<int>::max()})
    {
        project.parts.front().semitones = shift;
        CHECK_THROWS_AS(render(project, 1, 1, probe), std::runtime_error);
    }
    project.parts.front().semitones = 1;
    CHECK_THROWS_AS(render(project, 1, 1,
                           [](const Clip &clip)
                           {
                               auto track = silence(clip);
                               track->right.front() = std::numeric_limits<float>::infinity();
                               return track;
                           }),
                    std::runtime_error);
}
} // namespace dj::clips
