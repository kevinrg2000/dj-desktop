#include "audio/dsp/DeckProcessor.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <numbers>
#include <span>
#include <vector>

namespace dj::audio
{
namespace
{
using detail::DeckProcessor;
using detail::Stereo;

void configure(DeckProcessor &processor, int rate, float wet, Effect effect = Effect::reverb,
               bool immediate = true)
{
    processor.set(detail::prepareParameters({.wet = wet, .effect = effect, .fx = true}, rate),
                  immediate);
}

auto impulse(DeckProcessor &processor, int frames, Stereo input) -> std::vector<Stereo>
{
    std::vector<Stereo> output(static_cast<std::size_t>(frames));
    output.front() = processor.process(input);
    for (auto &sample : std::span(output).subspan(1))
        sample = processor.process({});
    return output;
}

auto spanAt(const std::vector<Stereo> &output, int rate, int firstMs, int lastMs)
    -> std::span<const Stereo>
{
    const auto begin = static_cast<std::size_t>(rate * firstMs / 1000);
    const auto size = static_cast<std::size_t>(rate * (lastMs - firstMs) / 1000);
    return std::span(output).subspan(begin, size);
}

auto energy(std::span<const Stereo> output) -> double
{
    double sum{};
    for (const auto &sample : output)
    {
        const double l = sample.left, r = sample.right;
        sum += (l * l + r * r) * .5;
    }
    return sum;
}

auto maxGain(std::span<const Stereo> output, int rate, int frequency) -> double
{
    const auto phase = -2. * std::numbers::pi * frequency / rate;
    const auto step = std::polar(1., phase);
    std::complex<double> rotation{1., 0.};
    std::complex<double> left{}, right{};
    for (const auto &sample : output)
    {
        left += static_cast<double>(sample.left) * rotation;
        right += static_cast<double>(sample.right) * rotation;
        rotation *= step;
    }
    return std::max(std::abs(left), std::abs(right));
}

auto density(std::span<const Stereo> output, float Stereo::*channel) -> double
{
    const auto count = std::ranges::count_if(output, [channel](const auto &sample)
                                             { return std::abs(sample.*channel) > 1e-6F; });
    return static_cast<double>(count) / static_cast<double>(output.size());
}

auto staysSilent(DeckProcessor &processor, int frames) -> bool
{
    for (int i = 0; i < frames; ++i)
    {
        const auto output = processor.process({});
        if (output.left != 0.F || output.right != 0.F)
            return false;
    }
    return true;
}
} // namespace

TEST_CASE("Reverb has bounded musical-band gain and a dense decaying impulse response", "[reverb]")
{
    for (int rate : {44100, 48000})
    {
        DeckProcessor processor;
        processor.prepare(rate);
        for (float wet : {.4F, 1.F})
        {
            CAPTURE(rate, wet);
            configure(processor, rate, wet);
            processor.reset();
            const auto output = impulse(processor, rate * 2, {1.F, 1.F});
            const auto tail = spanAt(output, rate, 100, 300);
            CHECK(density(tail, &Stereo::left) > .8);
            CHECK(density(tail, &Stereo::right) > .8);
            CHECK(energy(tail) > 1e-8);
            CHECK(energy(spanAt(output, rate, 1200, 1400)) < energy(tail) * .1);
            CHECK(energy(output) < 2.);
            CHECK(std::ranges::all_of(
                output, [](const Stereo &sample)
                { return std::abs(sample.left) <= 1.F && std::abs(sample.right) <= 1.F; }));
            if (wet == .4F)
                for (int frequency : {1000, 2000, 3000})
                {
                    CAPTURE(frequency);
                    CHECK(maxGain(output, rate, frequency) < 1.35);
                }
        }
    }
}

TEST_CASE("Reverb retains information from one channel and opposite-phase channels", "[reverb]")
{
    for (int rate : {44100, 48000})
    {
        CAPTURE(rate);
        DeckProcessor processor;
        processor.prepare(rate);
        configure(processor, rate, 1.F);
        const auto mono = impulse(processor, rate, {1.F, 0.F});
        CHECK(energy(std::span(mono).subspan(1)) > 1e-6);
        CHECK(energy(mono) < 1.);
        processor.reset();
        const auto anti = impulse(processor, rate, {1.F, -1.F});
        const auto tail = spanAt(anti, rate, 100, 300);
        double sideEnergy{};
        for (const auto &frame : tail)
        {
            const double side = (static_cast<double>(frame.left) - frame.right) * .5;
            sideEnergy += side * side;
        }
        CHECK(sideEnergy > 1e-8);
        CHECK(energy(anti) < 2.);
    }
}

TEST_CASE("Full reverb preserves return energy without narrow peaks or sub-bass buildup",
          "[reverb]")
{
    for (const auto rate : {44100, 48000, 88200})
    {
        DeckProcessor processor;
        processor.prepare(rate);
        configure(processor, rate, 1.F);
        for (const auto phase : {1.F, -1.F})
        {
            CAPTURE(rate, phase);
            processor.reset();
            REQUIRE(staysSilent(processor, rate / 10));
            const auto response = impulse(processor, rate, {1.F, phase});
            const auto tail = std::span(response).subspan(1);
            // Normalize for the fixed bandwidth of the return at higher sample rates.
            const auto power = energy(tail) * rate / 48000.;
            // A full send should have about 6 dB more energy than the former
            // .03 ceiling, while leaving the dry attack unchanged.
            CHECK(power > .11);
            CHECK(power < .14);
            for (const auto frequency : {40, 60, 80})
            {
                CAPTURE(frequency);
                CHECK(maxGain(tail, rate, frequency) < .12);
            }
            // Include the former mono and opposite-phase resonances and the new maxima.
            for (const auto frequency : {363, 631, 1056, 1185, 1315, 1509})
            {
                CAPTURE(frequency);
                // Bound coloration independently of the full-send trim.
                CHECK(maxGain(tail, rate, frequency) / .76 < 1.3);
            }
        }
    }
}

TEST_CASE("Reverb protects the direct attack and increases the return progressively", "[reverb]")
{
    for (int rate : {44100, 48000, 88200})
    {
        DeckProcessor processor;
        processor.prepare(rate);
        double previous{};
        for (float amount : {.2F, .4F, .6F, .8F, 1.F})
        {
            CAPTURE(rate, amount);
            configure(processor, rate, amount);
            processor.reset();
            const auto cold = processor.process({1, -1});
            CHECK(cold.left == 1.F);
            CHECK(cold.right == -1.F);
            processor.reset();
            REQUIRE(staysSilent(processor, rate / 10));
            const auto response = impulse(processor, rate, {1, 1});
            const auto direct = 1.F - .064F * amount;
            CHECK(std::abs(response.front().left - direct) < 1.e-6F);
            CHECK(response.front().right == response.front().left);
            const auto tail = energy(std::span(response).subspan(1));
            if (amount == .4F)
            {
                CHECK(tail * rate / 48000. > .016);
                CHECK(tail * rate / 48000. < .021);
            }
            if (amount == 1.F)
                CHECK(tail > 1.6 * previous); // At least 2 dB from 80% to 100%.
            CHECK(tail > previous);
            previous = tail;
        }
    }
}

TEST_CASE("Reverb spreads early energy across time and channels with a smooth late decay",
          "[reverb]")
{
    for (int rate : {44100, 48000, 88200})
    {
        CAPTURE(rate);
        DeckProcessor processor;
        processor.prepare(rate);
        configure(processor, rate, 1.F);
        const auto response = impulse(processor, rate, {1, 1});
        CHECK(energy(std::span(response).subspan(1, static_cast<std::size_t>(rate / 100))) == 0.);
        for (const auto early : {spanAt(response, rate, 11, 15), spanAt(response, rate, 20, 50)})
        {
            CAPTURE(early.size());
            CHECK(density(early, &Stereo::left) > .95);
            CHECK(density(early, &Stereo::right) > .95);
            double cross{}, fourth{};
            for (const auto &sample : early)
            {
                const double l = sample.left, r = sample.right;
                cross += l * r;
                fourth += (l * l * l * l + r * r * r * r) * .5;
            }
            const auto power = energy(early);
            REQUIRE(power > 1.e-4);
            CHECK(std::abs(cross / power) < .25);
            // A few isolated repeat spikes give much higher kurtosis than a diffuse field.
            CHECK(fourth * static_cast<double>(early.size()) / (power * power) < 6.);
        }
        const auto start = energy(spanAt(response, rate, 100, 200));
        const auto middle = energy(spanAt(response, rate, 500, 600));
        const auto end = energy(spanAt(response, rate, 900, 1000));
        CHECK(middle > start * .01);
        CHECK(middle < start * .02);
        CHECK(end > middle * .025);
        CHECK(end < middle * .06);
    }
}

TEST_CASE("Reverb follows beat duration without changing pre-delay", "[reverb]")
{
    constexpr int rate = 48000;
    DeckProcessor processor;
    processor.prepare(rate);
    const auto decayRatio = [&](float beats, float bpm)
    {
        processor.set(
            detail::prepareParameters(
                {.wet = 1.F, .beats = beats, .bpm = bpm, .effect = Effect::reverb, .fx = true},
                rate),
            true);
        processor.reset();
        const auto response = impulse(processor, rate, {1.F, -1.F});
        CHECK(energy(std::span(response).subspan(1, 527)) == 0.);
        CHECK(energy(spanAt(response, rate, 11, 15)) > 1.e-4);
        return energy(spanAt(response, rate, 500, 600)) / energy(spanAt(response, rate, 100, 200));
    };
    double previous{};
    for (const auto beats : {.0625F, .125F, .25F, .5F, 1.F, 2.F, 4.F, 8.F})
    {
        CAPTURE(beats);
        const auto ratio = decayRatio(beats, 120.F);
        CHECK(ratio > previous);
        previous = ratio;
    }
    CHECK(previous > .06);
    CHECK(decayRatio(1.F, 60.F) == decayRatio(2.F, 120.F));
    CHECK(decayRatio(1.F, 96.F) > decayRatio(1.F, 140.F));
}

TEST_CASE("Reverb retains stereo level under repeated activation and full-scale peaks", "[reverb]")
{
    for (int rate : {44100, 48000, 88200})
    {
        DeckProcessor processor;
        processor.prepare(rate);
        for (const float amount : {.4F, .8F, 1.F})
        {
            CAPTURE(rate, amount);
            processor.reset();
            std::uint32_t seed = 42;
            const auto noise = [&]
            {
                seed = 1664525U * seed + 1013904223U;
                return static_cast<float>(seed >> 8U) / 8388608.F - 1.F;
            };
            for (int block = 0; block < 20; ++block)
            {
                CAPTURE(block);
                const bool on = block < 10 || block % 2 == 0;
                processor.set(detail::prepareParameters(
                    {.wet = amount, .effect = Effect::reverb, .fx = on}, rate));
                double dry{}, mixed{};
                bool bounded = true;
                for (int i = 0; i < rate / 20; ++i)
                {
                    const Stereo x{noise(), noise()};
                    const auto y = processor.process(x);
                    dry += x.left * x.left + x.right * x.right;
                    mixed += y.left * y.left + y.right * y.right;
                    bounded &= std::abs(y.left) <= 1.F && std::abs(y.right) <= 1.F;
                }
                CHECK(bounded);
                CHECK(std::abs(10. * std::log10(mixed / dry)) < .75);
            }
        }
    }
}

TEST_CASE("A unilateral peak does not abruptly duck the opposite Reverb return", "[reverb]")
{
    constexpr int rate = 48000;
    DeckProcessor reference, processor;
    for (auto *deck : {&reference, &processor})
    {
        deck->prepare(rate);
        configure(*deck, rate, .4F);
    }
    std::uint32_t seed = 119;
    const auto noise = [&]
    {
        seed = 1664525U * seed + 1013904223U;
        return static_cast<float>(seed >> 8U) / 8388608.F - 1.F;
    };
    Stereo sample{};
    float maximumStep{};
    for (int n = 0; n < 32; ++n)
    {
        for (int i = 0; i < rate / 20; ++i)
        {
            sample.left = .82F * sample.left + .18F * noise();
            sample.right = .82F * sample.right + .18F * noise();
            const auto expected = reference.process(sample);
            const auto output =
                processor.process(i == rate / 20 - 1 ? Stereo{1.F, sample.right} : sample);
            maximumStep = std::max(maximumStep, std::abs(output.right - expected.right));
        }
        processor.reset();
        reference.reset();
    }
    CHECK(maximumStep == 0.F);
}

TEST_CASE("Reverb discards its live tail on reset, FX change and bypass", "[reverb]")
{
    for (int rate : {44100, 48000})
    {
        CAPTURE(rate);
        DeckProcessor processor;
        processor.prepare(rate);
        configure(processor, rate, 1.F);
        const auto excite = [&]
        {
            const auto output = impulse(processor, rate / 8, {1.F, 1.F});
            REQUIRE(energy(output) > 1e-6);
        };
        excite();
        processor.reset();
        CHECK(staysSilent(processor, rate));

        excite();
        configure(processor, rate, 1.F, Effect::echo, false);
        for (int i = 0; i < detail::rampFrames(rate) * 2; ++i)
            processor.process({});
        CHECK(staysSilent(processor, rate));
        configure(processor, rate, 1.F);
        CHECK(staysSilent(processor, rate));

        excite();
        processor.set(detail::prepareParameters({.wet = 1.F, .effect = Effect::reverb}, rate),
                      true);
        const auto dry = processor.process({.25F, -.5F});
        CHECK(dry.left == .25F);
        CHECK(dry.right == -.5F);
        CHECK(staysSilent(processor, rate));
        configure(processor, rate, 1.F);
        CHECK(staysSilent(processor, rate));
    }
}

TEST_CASE("Echo reopens over its old tail without playing the gap in the send", "[time-fx][echo]")
{
    for (const int rate : {44100, 48000, 88200})
    {
        CAPTURE(rate);
        DeckProcessor processor;
        processor.prepare(rate);
        configure(processor, rate, 1.F, Effect::echo, false);
        const auto off = detail::prepareParameters({.effect = Effect::echo}, rate);
        float previous = .25F, minimum = previous, step{};
        for (int frame = 0; frame < 2 * rate; ++frame)
        {
            if (frame == rate / 10)
                processor.set(off);
            if (frame == 7 * rate / 10)
                configure(processor, rate, 1.F, Effect::echo, false);
            const auto sample = processor.process({.25F, -.25F});
            minimum = std::min({minimum, sample.left, -sample.right});
            step = std::max(step, std::abs(sample.left - previous));
            previous = sample.left;
        }
        CHECK(minimum > .22F);
        CHECK(step < .005F);
    }
}

TEST_CASE("Echo limits the stereo return without ducking the live side", "[time-fx][echo]")
{
    for (float amount : {.4F, .7F, 1.F})
    {
        CAPTURE(amount);
        DeckProcessor processor;
        processor.prepare(48000);
        configure(processor, 48000, amount, Effect::echo);
        DeckProcessor reference;
        reference.prepare(48000);
        configure(reference, 48000, amount, Effect::echo);
        float peak{};
        bool independent = true;
        for (int i = 0; i < 120000; ++i)
        {
            const auto sample = processor.process({i == 108000 ? 1.F : .65F, .5F});
            const auto steady = reference.process({.65F, .5F});
            independent &= sample.right == steady.right;
            peak = std::max({peak, std::abs(sample.left), std::abs(sample.right)});
        }
        CHECK(peak <= 1.F);
        CHECK(peak >= .65F);
        CHECK(independent);
        processor.reset();
        CHECK(processor.process({.5F, -.5F}).left == .5F);
    }
}

TEST_CASE("Releasing an eight-beat Echo at 96 BPM retains the first return", "[time-fx][echo]")
{
    DeckProcessor processor;
    constexpr int rate = 48000;
    processor.prepare(rate);
    processor.set(detail::prepareParameters({.wet = .4F, .beats = 8, .bpm = 96, .fx = true}, rate));
    REQUIRE(staysSilent(processor, rate / 10));
    processor.process({.5F, -.25F});
    processor.set(detail::prepareParameters({.effect = Effect::echo}, rate));
    CHECK(staysSilent(processor, 5 * rate - 1));
    const auto delayed = processor.process({});
    CHECK(delayed.left > .12F);
    CHECK(delayed.right == -.5F * delayed.left);
    CHECK(staysSilent(processor, 6 * rate));
}

TEST_CASE("Time effects keep the attack at the default mix and decay after release", "[time-fx]")
{
    for (const int rate : {44100, 48000, 88200})
        for (const auto effect : {Effect::echo, Effect::reverb})
        {
            CAPTURE(rate, effect);
            DeckProcessor processor;
            processor.prepare(rate);
            configure(processor, rate, .4F, effect, false);
            REQUIRE(staysSilent(processor, detail::rampFrames(rate)));
            const auto attack = impulse(processor, rate / 10, {1.F, -1.F});
            CHECK(attack.front().left > .966F); // Less than 0.3 dB loss.
            CHECK(attack.front().left <= 1.F);
            CHECK(attack.front().right == -attack.front().left);
            const auto off = detail::prepareParameters({.effect = effect}, rate);
            processor.set(off);
            const auto tail = impulse(processor, rate / 2, {});
            CHECK(energy(tail) > 1.e-7);
            if (effect == Effect::echo)
            {
                const auto first = static_cast<std::size_t>(rate * 4 / 10);
                CHECK(energy(std::span(tail).first(first)) == 0.);
                CHECK(tail[first].left > .24F);
                CHECK(tail[first].right == -tail[first].left);
            }
            for (int i = 0; i < 4; ++i)
            {
                processor.set(off);
                const auto dry = impulse(processor, rate, {.25F, -.25F});
                CHECK(std::abs(dry.front().left - .25F) < .001F);
                if (i == 3)
                    CHECK(energy(std::span(dry).subspan(1)) == 0.);
            }
            configure(processor, rate, 1.F, effect, false);
            CHECK(staysSilent(processor, rate));
            processor.process({1.F, -1.F});
            processor.set(off);
            processor.reset();
            CHECK(processor.process({1.F, 0.F}).left == 1.F);
            CHECK(staysSilent(processor, rate));
        }
}

TEST_CASE("Echo changes fixed musical taps without sweeping across past audio", "[time-fx]")
{
    DeckProcessor processor;
    processor.prepare(48000);
    configure(processor, 48000, 1.F, Effect::echo);
    processor.process({1.F, 1.F});
    REQUIRE(staysSilent(processor, 17999));
    processor.set(detail::prepareParameters({.wet = 1, .beats = .5F, .fx = true}, 48000));
    CHECK(staysSilent(processor, 100));
    processor.set(detail::prepareParameters({.wet = 1, .beats = .25F, .fx = true}, 48000));
    CHECK(staysSilent(processor, 6000));
    processor.process({1.F, 0.F});
    CHECK(staysSilent(processor, 5999));
    CHECK(processor.process({}).left == 1.F);
}

TEST_CASE("Echo keeps the direct path until the first valid frame, then reaches full wet",
          "[time-fx][echo]")
{
    for (const int rate : {44100, 48000, 88200})
        for (const float beats : {1.F, 4.F, 8.F})
        {
            CAPTURE(rate, beats);
            DeckProcessor processor;
            processor.prepare(rate);
            const auto fx = detail::prepareParameters({.wet = 1, .beats = beats, .fx = true}, rate);
            const auto delay = static_cast<int>(fx.echoFrames);
            const auto fade = detail::rampFrames(rate);
            processor.set(fx, true);
            bool exact = true;
            for (int i = 0; i < delay; ++i)
            {
                const auto out = processor.process({.25F, -.125F});
                exact &= out.left == .25F && out.right == -.125F;
            }
            CHECK(exact);
            bool smooth = true;
            for (int i = 1; i <= fade; ++i)
            {
                const auto out = processor.process({-.125F, .25F});
                const auto weight = static_cast<float>(i) / static_cast<float>(fade);
                smooth &= std::abs(out.left - (-.125F + .375F * weight)) < 1.e-5F &&
                          std::abs(out.right - (.25F - .375F * weight)) < 1.e-5F;
            }
            CHECK(smooth);
            const auto delayed = processor.process({});
            CHECK(delayed.left == .25F);
            CHECK(delayed.right == -.125F);
            processor.reset();
            const auto fresh = processor.process({.125F, -.25F});
            CHECK(fresh.left == .125F);
            CHECK(fresh.right == -.25F);
        }
}

TEST_CASE("Longer Echo taps wait for audio and shorter taps can interrupt the wait",
          "[time-fx][echo]")
{
    DeckProcessor processor;
    constexpr int rate = 48000;
    processor.prepare(rate);
    const auto set = [&](float beats)
    { processor.set(detail::prepareParameters({.wet = 1, .beats = beats, .fx = true}, rate)); };
    const auto render = [&](int frames)
    {
        float minimum = 1;
        for (int i = 0; i < frames; ++i)
        {
            const auto out = processor.process({.25F, -.25F});
            minimum = std::min(minimum, std::min(out.left, -out.right));
        }
        return minimum;
    };
    set(1);
    REQUIRE(render(rate) > .249F);
    set(8);
    CHECK(render(rate * 3) > .249F);
    CHECK(render(rate / 4) > .249F);
    set(1);
    CHECK(render(rate / 4) > .249F);
    processor.reset();
    set(8);
    REQUIRE(render(rate) > .249F);
    set(1);
    CHECK(render(rate / 4) > .249F);
    CHECK(processor.process({}).left > .249F);
}

TEST_CASE("Echo activation with no input history stays dry across Wet changes", "[time-fx][echo]")
{
    DeckProcessor processor;
    processor.prepare(48000);
    for (const float wet : {0.F, .4F, .95F, 1.F, 0.F})
    {
        CAPTURE(wet);
        configure(processor, 48000, wet, Effect::echo, false);
        bool exact = true;
        for (int i = 0; i < 1024; ++i)
        {
            const auto sample = processor.process({.25F, -.5F});
            exact &= sample.left == .25F && sample.right == -.5F;
        }
        CHECK(exact);
    }
}

TEST_CASE("Lengthening Echo at the first read boundary keeps the live input", "[time-fx][echo]")
{
    for (const auto rate : {44100, 48000, 88200})
        for (const auto offset : {-1, 0})
        {
            CAPTURE(rate, offset);
            DeckProcessor processor;
            processor.prepare(rate);
            const auto bpm = rate == 48000 ? 125.F : 120.F;
            const auto initial =
                detail::prepareParameters({.wet = 1, .bpm = bpm, .fx = true}, rate);
            processor.set(initial, true);
            REQUIRE(staysSilent(processor, static_cast<int>(initial.echoFrames) + offset));
            processor.set(
                detail::prepareParameters({.wet = 1, .beats = 8, .bpm = bpm, .fx = true}, rate));
            bool live = true;
            for (int i = 0; i < rate / 50; ++i)
            {
                const auto out = processor.process({.25F, -.125F});
                live &= out.left == .25F && out.right == -.125F;
            }
            CHECK(live);
        }
}
} // namespace dj::audio
