#include "audio/engine/ArrangementRender.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <limits>
#include <numbers>
#include <span>
#include <stdexcept>
#include <utility>

namespace dj::clips
{
namespace
{
auto session(int sourceBpm, int bpm, int rate = 48000, int bars = 1) -> Project
{
    Project project{
        "session",
        "Prueba",
        bpm,
        {{"take", "Rejilla", 0, bars, rate, framesAt(kBar * bars, rate, sourceBpm), 0, true, true}},
        {{0, 0, 0, 0, kBar * bars}}};
    project.bars = bars;
    return project;
}

auto silent(const Clip &clip) -> std::unique_ptr<audio::Track>
{
    auto track = std::make_unique<audio::Track>();
    track->sampleRateHz = clip.rate;
    track->left.resize(clip.frames);
    track->right.resize(clip.frames);
    return track;
}

constexpr double kProbeHz = 997.;

auto probeAt(const Clip &clip, double hz) -> std::unique_ptr<audio::Track>
{
    auto track = silent(clip);
    if (clip.source == 0)
        for (std::size_t i = 0; i < clip.frames; ++i)
        {
            const auto phase = 2. * std::numbers::pi * hz * static_cast<double>(i) / clip.rate;
            track->left[i] = static_cast<float>(.3 * std::sin(phase));
            track->right[i] = -.5F * track->left[i];
        }
    return track;
}

auto probe(const Clip &clip) -> std::unique_ptr<audio::Track> { return probeAt(clip, kProbeHz); }

void checkProbe(const audio::Track &track, double expected)
{
    const auto margin = static_cast<std::size_t>(track.sampleRateHz / 10.);
    REQUIRE(track.left.size() > 2 * margin);
    REQUIRE(track.right.size() == track.left.size());
    double power{}, crossings{};
    bool stereo = true;
    for (std::size_t i = margin; i < track.left.size() - margin; ++i)
    {
        const double sample = track.left[i];
        power += sample * sample;
        if (sample > 0. && track.left[i - 1] <= 0.F)
            ++crossings;
        stereo &= track.right[i] == -.5F * track.left[i];
    }
    const auto count = static_cast<double>(track.left.size() - 2 * margin);
    CHECK(stereo);
    // The window can end between zero crossings. Allow one cycle of uncertainty.
    CHECK(std::abs(crossings - expected * count / track.sampleRateHz) <= 1.);
    CHECK(std::abs(10. * std::log10(power / (count * .045))) <= .1);
}
} // namespace

TEST_CASE("Grid takes keep pitch through one and two passes at the project rate", "[clips][pitch]")
{
    constexpr std::array tempos{std::pair{12500, 12000}, std::pair{12000, 12500},
                                std::pair{6000, 20000}, std::pair{20000, 6000}};
    for (const auto &[src, dst] : tempos)
        for (const auto &[in, out] : {std::pair{44100, 44100}, {48000, 48000}, {44100, 48000}})
        {
            CAPTURE(src, dst, in, out);
            auto p = session(src, dst, in);
            if (in != out)
            {
                p.clips.push_back({"other", "Otra", 1, 1, out, framesAt(kBar, out, dst)});
                p.parts.push_back({1, 1, 0, 0, 1});
            }
            const auto mix = render(p, 1, 1, probe);
            REQUIRE(mix->sampleRateHz == out);
            REQUIRE(mix->left.size() == framesAt(kBar, out, dst));
            checkProbe(*mix, kProbeHz);
        }
}

TEST_CASE("Offline alignment keeps probe energy at the original frequency", "[clips][pitch]")
{
    for (const int rate : {44100, 48000})
        for (const auto &[hz, speed] : {std::pair{30., .96},
                                        {40., .25},
                                        {55., 4.},
                                        {73., .96},
                                        {73., 1. / .96},
                                        {73., 3.2},
                                        {6023., 3.2}})
        {
            CAPTURE(rate, hz, speed);
            auto p = session(12000, 12000, rate);
            p.clips.front().frames = static_cast<std::uint64_t>(std::llround(2. * rate * speed));
            const auto mix = render(p, 1, 1, [hz](const Clip &clip) { return probeAt(clip, hz); });
            // Project onto the original frequency over the inner 1.8 s.
            // Counting crossings alone misses sidebands from misaligned grains.
            REQUIRE(mix->left.size() == static_cast<std::size_t>(2 * rate));
            const auto margin = static_cast<std::size_t>(rate / 10);
            double cosine{}, sine{};
            for (auto i = margin; i < mix->left.size() - margin; ++i)
            {
                const auto phase = 2. * std::numbers::pi * hz * static_cast<double>(i) / rate;
                cosine += mix->left[i] * std::cos(phase);
                sine += mix->left[i] * std::sin(phase);
            }
            const auto amplitude = 2. * std::hypot(cosine, sine) / (1.8 * rate);
            CHECK(std::abs(20. * std::log10(amplitude / .3)) <= .5);
        }
}

TEST_CASE("Pitch off changes speed and unity bypass preserves the original samples",
          "[clips][pitch]")
{
    auto p = session(12000, 18000);
    p.clips.front().preservePitch = false;
    checkProbe(*render(p, 1, 1, probe), kProbeHz * 1.5);
    p = session(12000, 12000);
    const auto input = probe(p.clips.front());
    const auto mix = render(p, 1, 1, probe);
    CHECK(mix->left == input->left);
    CHECK(mix->right == input->right);
}

TEST_CASE("Pitch lock preserves isolated attacks close to both crop boundaries", "[clips][pitch]")
{
    auto p = session(12000, 12000);
    const auto frames = framesAt(kBar, 48000, 12000);
    for (const auto length : {frames / 4, frames * 4, framesAt(kBar, 48000, 12500)})
    {
        p.clips.front().frames = length;
        for (const auto index : {length / 100, length - 1})
        {
            CAPTURE(length, index);
            const auto mix = render(p, 1, 1,
                                    [&](const Clip &clip)
                                    {
                                        auto track = silent(clip);
                                        track->right[index] = .5F;
                                        return track;
                                    });
            CHECK(std::ranges::all_of(mix->left, [](float sample) { return sample == 0.F; }));
            const auto peak = std::ranges::max_element(mix->right);
            REQUIRE(peak != mix->right.end());
            CHECK(*peak >= .25F);
            const auto expected = static_cast<double>(index * frames) / static_cast<double>(length);
            const auto at = static_cast<double>(peak - mix->right.begin());
            CHECK(std::abs(at - expected) <= 192.); // 4 ms at 48 kHz.
            CHECK(std::ranges::count_if(mix->right, [](float sample) { return sample > .1F; }) ==
                  1);
        }
    }
}

TEST_CASE("Short pitch-locked crops keep the last attack inside a single step", "[clips][pitch]")
{
    for (const auto rate : {44100, 48000})
        for (const auto bpm : {15000, 20000})
        {
            auto p = session(bpm, bpm, rate);
            const auto outputLength = framesAt(1, rate, bpm);
            p.parts.front().length = 1;
            for (const double speed : {.25, .30, .357, .49, .501, .52, .793})
            {
                CAPTURE(rate, bpm, speed);
                const auto frames =
                    static_cast<std::size_t>(std::llround(speed * 15. * 100. * rate / bpm));
                p.clips.front().frames = frames * kBar;
                const auto mix = render(p, 1, 1,
                                        [frames](const Clip &clip)
                                        {
                                            auto track = silent(clip);
                                            track->left[frames - 1] = .5F;
                                            return track;
                                        });
                const auto &left = mix->left;
                const auto index =
                    static_cast<std::size_t>(std::ranges::max_element(left) - left.begin());
                CHECK(left[index] > .1F);
                CHECK(index < outputLength);
                CHECK(index + static_cast<std::size_t>(rate / 250) >= outputLength);
            }
        }
}

TEST_CASE("Pitch-locked runs survive splits and partial exports on the fractional clock",
          "[clips][pitch]")
{
    auto p = session(17300, 8631, 44100, 2);
    p.sequence = {0, 0};
    p.parts.front().gain = 70;
    p.levels.front() = 80;
    const auto all = render(p, 1, 4, probe, true);
    REQUIRE(cut(p, 0, 9, 9));
    const auto split = render(p, 1, 4, probe, true);
    CHECK(split->left == all->left);
    CHECK(split->right == all->right);
    const auto excerpt = render(p, 2, 3, probe, true);
    const auto start = framesAt(kBar, 44100, p.bpm100);
    REQUIRE(excerpt->left.size() == framesAt(3 * kBar, 44100, p.bpm100) - start);
    CHECK(std::ranges::equal(excerpt->left,
                             std::span{all->left}.subspan(start, excerpt->left.size())));
    CHECK(std::ranges::equal(excerpt->right,
                             std::span{all->right}.subspan(start, excerpt->right.size())));
}

TEST_CASE("A pitch-locked crop never feeds discarded samples to either pass", "[clips][pitch]")
{
    auto p = session(6000, 20000);
    p.parts.front() = {0, 0, 2, 5, 3};
    const auto mix = render(p, 1, 1,
                            [&](const Clip &clip)
                            {
                                auto track = silent(clip);
                                track->left[clipFrame(clip, 5, p.bpm100) - 1] = .75F;
                                track->right[clipFrame(clip, 8, p.bpm100)] = -.5F;
                                return track;
                            });
    CHECK(std::ranges::all_of(mix->left, [](float sample) { return sample == 0.F; }));
    CHECK(std::ranges::all_of(mix->right, [](float sample) { return sample == 0.F; }));
}

TEST_CASE("Pitch lock limits nominal speed before loading and handles tick rounding",
          "[clips][pitch]")
{
    auto p = session(12000, 19643, 44100);
    const auto duration = framesAt(kBar, 44100, p.bpm100);
    auto &clip = p.clips.front();
    for (const auto length : {4 * duration, (duration + 3) / 4})
    {
        clip.frames = length;
        p.parts = {{0, 0, 1, 4, 1}};
        const auto mix = render(p, 1, 1, probe);
        CHECK(std::ranges::max(mix->left) > .25F);
    }
    for (const auto length : {4 * duration + 1, (duration - 1) / 4})
    {
        clip.frames = length;
        int loads{};
        CHECK_THROWS_AS(render(p, 1, 1,
                               [&](const Clip &c)
                               {
                                   ++loads;
                                   return silent(c);
                               }),
                        std::runtime_error);
        CHECK(loads == 0);
    }
}

TEST_CASE("Pitch lock rejects invalid data and preserves stereo headroom before gain",
          "[clips][pitch]")
{
    auto p = session(12000, 16000);
    p.parts.front().gain = 25;
    const auto mix = render(p, 1, 1,
                            [](const Clip &clip)
                            {
                                auto track = silent(clip);
                                std::ranges::fill(track->left, 2.F);
                                std::ranges::fill(track->right, -.5F);
                                return track;
                            });
    const auto centre = mix->left.size() / 2;
    CHECK(mix->left[centre] == .5F);
    CHECK(mix->right[centre] == -.125F);
    CHECK_THROWS_AS(render(p, 1, 1,
                           [](const Clip &clip)
                           {
                               auto track = silent(clip);
                               track->right.front() = std::numeric_limits<float>::quiet_NaN();
                               return track;
                           }),
                    std::runtime_error);
}
} // namespace dj::clips
