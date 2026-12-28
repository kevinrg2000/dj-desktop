#include "audio/dsp/KeyLock.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <locale>
#include <span>
#include <sstream>
#include <string_view>

namespace dj::audio::detail
{
namespace
{
constexpr double kSignalSeconds = .24;
constexpr double kWindowSeconds = .020;
constexpr std::array kInputRates{32000, 44100, 48000};
constexpr std::array kOutputRates{44100, 48000};
constexpr std::array kSpeeds{.84, 1., 1.16};

struct Signal
{
    std::string_view name;
    int period{};
    bool impulse{};
};

constexpr std::array kSignals{Signal{"signature97", 97}, Signal{"signature191", 191},
                              Signal{"signature421", 421}, Signal{"impulse", 0, true},
                              Signal{"silence"}};

auto measurementTrack(int rate, Signal signal) -> Track
{
    const auto frames = static_cast<std::size_t>(std::lround(rate * kSignalSeconds));
    Track track{static_cast<double>(rate), std::vector<float>(frames), std::vector<float>(frames)};
    std::vector<float> signature(static_cast<std::size_t>(signal.period));
    // Deterministic code words with no pitched input or rhythmic audio.
    std::uint32_t state = 0xb4e7U;
    for (auto &sample : signature)
    {
        state = state * 1664525U + 1013904223U;
        sample = static_cast<float>(state >> 24U) / 256.F - .5F;
    }
    for (std::size_t i = 0; i < frames && !signature.empty(); ++i)
    {
        const auto k = i % signature.size();
        track.left[i] = .25F * signature[(k + signature.size() - 1) % signature.size()] +
                        .5F * signature[k] + .25F * signature[(k + 1) % signature.size()];
    }
    if (signal.impulse)
        track.left[frames / 2] = .75F;
    std::ranges::transform(track.left, track.right.begin(), [](float sample) { return -sample; });
    return track;
}

auto nativeRead(std::span<const float> input, double position) -> float
{
    const auto index = static_cast<std::size_t>(position);
    const auto next = std::min(index + 1, input.size() - 1);
    const auto weight = position - static_cast<double>(index);
    return static_cast<float>(
        std::lerp(static_cast<double>(input[index]), static_cast<double>(input[next]), weight));
}

struct Probe
{
    double ratio{}, speed{};
    bool reverse{};
};

struct Rendered
{
    std::vector<float> left;
    bool finite{true}, opposing{true};
};

auto render(KeyLock &lock, const Track &track, Probe probe, bool keyLock) -> Rendered
{
    Rendered result;
    const auto last = static_cast<double>(track.left.size() - 1);
    const auto step = probe.ratio * probe.speed;
    const auto count = static_cast<std::size_t>(std::floor(last / step)) + 1;
    result.left.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        const auto offset = std::min(last, static_cast<double>(i) * step);
        const auto cursor = probe.reverse ? last - offset : offset;
        const auto sample =
            keyLock ? lock.next(track, cursor, probe.ratio, probe.speed, 0., 0., probe.reverse)
                    : Stereo{nativeRead(track.left, cursor), nativeRead(track.right, cursor)};
        result.finite &= std::isfinite(sample.left) && std::isfinite(sample.right);
        result.opposing &= sample.left == -sample.right;
        result.left.push_back(sample.left);
    }
    return result;
}

auto maximumError(std::span<const float> first, std::span<const float> second) -> double
{
    REQUIRE(first.size() == second.size());
    double error{};
    for (std::size_t i = 0; i < first.size(); ++i)
        error = std::max(error, std::abs(static_cast<double>(first[i]) - second[i]));
    return error;
}

struct Period
{
    double samples{}, correlation{};
};

auto similarity(std::span<const float> signal, std::size_t lag) -> double
{
    double product{}, before{}, after{};
    for (std::size_t i = 0; i + lag < signal.size(); i += 2)
    {
        const double a = signal[i], b = signal[i + lag];
        product += a * b;
        before += a * a;
        after += b * b;
    }
    return before > 0. && after > 0. ? product / std::sqrt(before * after) : 0.;
}

// Search one neighborhood containing both the native and sped-up periods.
// The limits exclude the zero lag and the next period multiple.
auto measurePeriod(std::span<const float> signal, double nativePeriod, double expected) -> Period
{
    if (nativePeriod <= 0.)
        return {};
    const auto first = static_cast<std::size_t>(std::floor(.9 * std::min(nativePeriod, expected)));
    const auto last = static_cast<std::size_t>(std::ceil(1.1 * std::max(nativePeriod, expected)));
    auto best = first;
    double peak = -2.;
    for (auto lag = first; lag <= last; ++lag)
    {
        const auto value = similarity(signal, lag);
        if (value > peak)
        {
            best = lag;
            peak = value;
        }
    }
    const auto left = similarity(signal, best - 1), right = similarity(signal, best + 1);
    const auto curvature = left + right - 2. * peak;
    const auto correction =
        curvature < 0. ? std::clamp(.5 * (left - right) / curvature, -.5, .5) : 0.;
    return {static_cast<double>(best) + correction, peak};
}

struct Region
{
    double rmsLow{}, rmsHigh{}, delta{};
    std::size_t impulses{};
};

auto regionMetrics(std::span<const float> signal, std::size_t window, bool impulse) -> Region
{
    Region result{1.};
    double energy{};
    bool active{};
    std::size_t count{};
    float previous = signal.front();
    for (const auto sample : signal)
    {
        result.delta = std::max(result.delta, std::abs(static_cast<double>(sample) - previous));
        previous = sample;
        if (impulse)
        {
            const bool detected = std::abs(sample) > 1.e-7F;
            if (detected && !active)
                ++result.impulses;
            active = detected;
        }
        energy += static_cast<double>(sample) * sample;
        if (++count != window)
            continue;
        const auto rms = std::sqrt(energy / static_cast<double>(count));
        result.rmsLow = std::min(result.rmsLow, rms);
        result.rmsHigh = std::max(result.rmsHigh, rms);
        energy = 0.;
        count = 0;
    }
    return result;
}

void metrics(std::ostream &output, const Rendered &rendered, std::string_view mode, Signal signal,
             const Probe &probe, int input, int rate)
{
    const auto window = static_cast<std::size_t>(std::lround(rate * kWindowSeconds));
    const auto edge = 2 * window;
    const std::span<const float> samples{rendered.left};
    REQUIRE(samples.size() >= 2 * edge + window);
    const auto interior = samples.subspan(edge, samples.size() - 2 * edge);
    const double nativePeriod = signal.period / probe.ratio;
    const double movingPeriod = nativePeriod / probe.speed;
    const auto period = measurePeriod(interior, nativePeriod, movingPeriod);
    if (signal.period && mode == "bypass")
        CHECK(std::abs(period.samples - movingPeriod) < 1.);
    output << "KEY_QUALITY," << signal.name << ',' << input << ',' << rate << ',' << probe.speed
           << ',' << (probe.reverse ? "reverse" : "forward") << ',' << mode << ',' << nativePeriod
           << ',' << movingPeriod << ',' << period.samples << ',' << period.correlation;
    for (const auto region : {samples.first(edge), interior, samples.last(edge)})
    {
        const auto stats = regionMetrics(region, window, signal.impulse);
        output << ',' << stats.rmsLow << ',' << stats.rmsHigh << ',' << stats.delta << ','
               << stats.impulses;
    }
    output << '\n';
}

void measure(std::ostream &output, const Track &track, const Track &mirror, Signal signal, int rate,
             Probe probe)
{
    const auto input = static_cast<int>(track.sampleRateHz);
    CAPTURE(signal.name.data(), input, rate, probe.speed, probe.reverse);
    KeyLock lock;
    const auto locked = render(lock, track, probe, true);
    REQUIRE(locked.finite);
    CHECK(locked.opposing);
    lock.reset();
    const auto repeated = render(lock, track, probe, true);
    REQUIRE(repeated.finite);
    CHECK(repeated.opposing);
    CHECK(maximumError(locked.left, repeated.left) == 0.);
    if (probe.reverse)
    {
        lock.reset();
        const auto reflected = render(lock, mirror, {probe.ratio, probe.speed, false}, true);
        REQUIRE(reflected.finite);
        CHECK(reflected.opposing);
        CHECK(maximumError(locked.left, reflected.left) < 1.e-6);
    }
    const auto bypass = render(lock, track, probe, false);
    REQUIRE(bypass.finite);
    CHECK(bypass.opposing);
    if (probe.speed == 1.)
        CHECK(maximumError(locked.left, bypass.left) < 1.e-5);
    if (!signal.period && !signal.impulse)
        CHECK(std::ranges::all_of(locked.left, [](float value) { return value == 0.F; }));
    metrics(output, locked, "locked", signal, probe, input, rate);
    metrics(output, bypass, "bypass", signal, probe, input, rate);
}
} // namespace

TEST_CASE("Key lock measures period, level, transitions and impulse survival", "[key-quality]")
{
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::setprecision(10)
           << "KEY_QUALITY,signal,input_rate,output_rate,speed,direction,mode,"
              "native_period,moving_period,measured_period,correlation,"
              "head_rms_min,head_rms_max,head_max_delta,head_impulses,"
              "interior_rms_min,interior_rms_max,interior_max_delta,interior_impulses,"
              "tail_rms_min,tail_rms_max,tail_max_delta,tail_impulses\n";
    for (const auto &signal : kSignals)
        for (const auto input : kInputRates)
        {
            const auto track = measurementTrack(input, signal);
            auto mirror = track;
            std::ranges::reverse(mirror.left);
            std::ranges::reverse(mirror.right);
            for (const auto rate : kOutputRates)
                for (const auto speed : kSpeeds)
                    for (const auto reverse : {false, true})
                        measure(output, track, mirror, signal, rate,
                                {static_cast<double>(input) / rate, speed, reverse});
        }
    std::cout << output.str();
}

namespace
{
struct PairRamp
{
    double startMs, from, to, firstMs, initialFrame;
    std::array<float, 2> amplitudes;
};

// Fractional starts exercise braking towards a strong first hit, and
// acceleration just before a very quiet precursor to a stronger one.
constexpr std::array kPairRamps{PairRamp{100., 1., .84, 119., 0., {.60F, -.85F}},
                                PairRamp{122., .84, 1.16, 114., 0., {.85F, -.60F}},
                                PairRamp{100., 1.16, .84, 127., .375, {.85F, -.60F}},
                                PairRamp{100., .84, 1.16, 84.375, .375, {.02F, -.85F}}};

struct PairResponse
{
    std::array<double, 2> actual{};
    std::array<float, 2> peaks{};
    int count{}, last{};
    bool stereo = true;

    void observe(Stereo sample, int frame, int rate)
    {
        stereo &= std::isfinite(sample.left) && sample.left == -sample.right;
        if (std::abs(sample.left) <= .007F)
            return;
        if (!count || frame - last > rate / 2000)
            ++count;
        last = frame;
        const auto k = static_cast<std::size_t>(sample.left < 0.F);
        if (std::abs(sample.left) > peaks[k])
        {
            peaks[k] = std::abs(sample.left);
            actual[k] = frame;
        }
    }
};
} // namespace

TEST_CASE("Key lock preserves both attack times, polarity and order through a speed ramp",
          "[key-ramp-pair]")
{
    const auto source = GENERATE(Catch::Generators::from_range(kInputRates));
    const auto output = GENERATE(Catch::Generators::from_range(kOutputRates));
    const auto gap = GENERATE(2, 5, 8);
    const auto reverse = GENERATE(false, true);
    const auto ramp = GENERATE(Catch::Generators::from_range(kPairRamps));
    CAPTURE(source, output, gap, reverse, ramp.from, ramp.to, ramp.firstMs);

    const auto first = static_cast<int>(source * ramp.firstMs / 1000.);
    const std::array targets{first, first + source * gap / 1000};
    auto track = measurementTrack(source, {"silence"});
    for (std::size_t k = 0; k < targets.size(); ++k)
    {
        const auto forward = static_cast<std::size_t>(targets[k]);
        const auto index = reverse ? track.left.size() - 1 - forward : forward;
        track.left[index] = ramp.amplitudes[k];
        track.right[index] = -track.left[index];
    }
    const auto ratio = static_cast<double>(source) / output;
    const auto rampStart = ramp.startMs * output / 1000.;
    KeyLock lock;
    PairResponse response;
    auto position = ramp.initialFrame;
    std::array<double, 2> expected{};
    for (int i = 0; i < output / 5; ++i)
    {
        const auto progress = std::clamp((i - rampStart) / (.005 * output), 0., 1.);
        const auto speed = ramp.from + (ramp.to - ramp.from) * progress;
        const auto step = ratio * speed;
        const auto frame =
            reverse ? static_cast<double>(track.left.size() - 1) - position : position;
        response.observe(lock.next(track, frame, ratio, speed, 0., 0., reverse), i, output);
        for (std::size_t k = 0; k < targets.size(); ++k)
            if (position <= targets[k] && position + step > targets[k])
                expected[k] = i + (targets[k] - position) / step;
        position += step;
    }
    REQUIRE(response.stereo);
    REQUIRE(response.count == 2);
    REQUIRE(response.actual[0] < response.actual[1]);
    for (std::size_t k = 0; k < targets.size(); ++k)
    {
        CHECK(response.peaks[k] > .4F * std::abs(ramp.amplitudes[k]));
        CHECK(std::abs(response.actual[k] - expected[k]) <= .004 * output);
    }
}
} // namespace dj::audio::detail
