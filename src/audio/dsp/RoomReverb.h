#pragma once

#include "EffectReturn.h"
#include "audio/engine/Mixer.h"

#include <array>
#include <numbers>
#include <span>

namespace dj::audio::detail
{
// Indices refer to the deck's shared delay storage. Reset never clears that storage.
class RoomReverb
{
    struct Line
    {
        std::size_t begin{}, length{}, cursor{};

        auto read(std::span<Stereo> storage, std::size_t age) const noexcept -> Stereo
        {
            return age < length ? Stereo{} : storage[begin + cursor];
        }

        void push(std::span<Stereo> storage, Stereo value) noexcept
        {
            storage[begin + cursor] = value;
            if (++cursor == length)
                cursor = 0;
        }
    };

    using Field = std::array<float, 8>;

  public:
    void prepare(float rate) noexcept
    {
        std::size_t offset{};
        const auto makeLine = [&](float framesAt48k)
        {
            const auto length =
                static_cast<std::size_t>(std::max(1L, std::lround(framesAt48k * rate / 48000.F)));
            const Line line{offset, length};
            offset += length;
            return line;
        };
        preDelay = makeLine(528);
        // Short first stages fill the gaps before the longer reflections arrive.
        constexpr Field kScatterTimes{7, 17, 47, 89, 173, 241, 331, 419};
        constexpr Field kTravelTimes{911, 1063, 1277, 1451, 1627, 1847, 2063, 2269};
        for (std::size_t i = 0; i < paths.size(); ++i)
        {
            diffusers[i] = makeLine(kScatterTimes[i]);
            paths[i] = makeLine(kTravelTimes[i]);
            // Line loss only. Output coupling and damping shorten the actual decay.
            const auto seconds = static_cast<float>(paths[i].length) / rate;
            feedback[i] = std::pow(.001F, seconds / 2.1F) / std::sqrt(8.F);
        }
        const auto coefficient = [rate](float hz)
        { return 1.F - std::exp(-2.F * std::numbers::pi_v<float> * hz / rate); };
        bassCut = coefficient(160);
        highCut = coefficient(7400);
        damping = coefficient(5500);
        recoveryFrames = rampFrames(rate);
        gainStep = 1.F / static_cast<float>(recoveryFrames);
        reset();
    }

    void reset() noexcept
    {
        preDelay.cursor = 0;
        for (auto &line : diffusers)
            line.cursor = 0;
        for (auto &line : paths)
            line.cursor = 0;
        bass = {};
        band = {};
        damped = {};
        arrival = Ramp{0};
        returnGain = 1.F;
    }

    auto process(std::span<Stereo> storage, std::size_t age, Stereo input) noexcept -> Stereo
    {
        if (age == preDelay.length)
            arrival.set(1, recoveryFrames * 10);
        auto delayed = preDelay.read(storage, age);
        preDelay.push(storage, input);
        // Keep sub-bass out of both the early reflections and the feedback network.
        for (auto &low : bass)
        {
            low = filter(low, delayed, bassCut);
            delayed = {delayed.left - low.left, delayed.right - low.right};
        }
        band = filter(band, delayed, highCut);
        const auto early = diffuse(storage, age, band);
        return scaled(scatter(storage, age, early), .57F);
    }

    auto mix(Stereo input, Stereo response, float amount, float send) noexcept -> Stereo
    {
        // A parallel send keeps the attack and low end even at maximum depth.
        const auto direct = scaled(input, 1.F - .064F * amount * send * arrival.next());
        // Raise intermediate settings without changing the direct path or full-depth ceiling.
        const auto depth = amount * (2.F - amount);
        const auto wet = scaled(response, .70F * depth);

        // Limit only the return, linking both channels. Never raise an existing overload.
        const auto headroom = [](float source, float dry, float tail)
        {
            const auto peak = std::max(1.F, std::abs(source));
            if (dry + tail > peak)
                return (peak - dry) / tail;
            if (dry + tail < -peak)
                return (-peak - dry) / tail;
            return 1.F;
        };
        const auto ceiling = std::min(headroom(input.left, direct.left, wet.left),
                                      headroom(input.right, direct.right, wet.right));
        // Only sustained overload should move the whole stereo image. Individual
        // peaks use the soft knee on their own channel, with no lookahead or latency.
        const auto result = addReturn(direct, scaled(wet, returnGain));
        returnGain += std::clamp(ceiling - returnGain, -gainStep, gainStep);
        return result;
    }

  private:
    static auto clean(float value) noexcept -> float
    {
        return std::abs(value) < 1.e-20F ? 0.F : value;
    }

    static auto filter(Stereo state, Stereo input, float coefficient) noexcept -> Stereo
    {
        const auto value = blend(state, input, coefficient);
        return {clean(value.left), clean(value.right)};
    }

    auto diffuse(std::span<Stereo> storage, std::size_t age, Stereo signal) noexcept -> Stereo
    {
        // Opposite all-pass polarities give the channels different reflection patterns.
        constexpr Field kScatter{.60F, -.62F, .57F, .64F, -.59F, -.63F, .58F, -.61F};
        for (std::size_t i = 0; i < diffusers.size(); ++i)
        {
            auto &line = diffusers[i];
            const auto past = line.read(storage, age);
            const auto gain = kScatter[i];
            const Stereo out{past.left - gain * signal.left, past.right + gain * signal.right};
            line.push(storage, {clean(signal.left + gain * out.left),
                                clean(signal.right - gain * out.right)});
            signal = out;
        }
        return signal;
    }

    static void hadamard(Field &signal) noexcept
    {
        for (std::size_t step = 1; step < signal.size(); step *= 2)
            for (std::size_t base = 0; base < signal.size(); base += step * 2)
                for (std::size_t i = base; i < base + step; ++i)
                {
                    const auto a = signal[i], b = signal[i + step];
                    signal[i] = a + b;
                    signal[i + step] = a - b;
                }
    }

    auto scatter(std::span<Stereo> storage, std::size_t age, Stereo input) noexcept -> Stereo
    {
        Field field{};
        for (std::size_t i = 0; i < paths.size(); ++i)
        {
            const auto sample = paths[i].read(storage, age).left;
            damped[i] = clean(damped[i] + damping * (sample - damped[i]));
            field[i] = damped[i] * feedback[i];
        }
        hadamard(field);
        // Rotate each input against its projection on the corresponding unit feed vector.
        // The energy sent to the output is removed from the feedback paths.
        constexpr float kReflection = .60F, kTransmission = .80F;
        const auto feedDelta = [](float excitation, float projection)
        { return .5F * (kTransmission * excitation + (kReflection - 1.F) * projection); };
        const auto left = .5F * (field[0] + field[3] - field[4] + field[7]);
        const auto right = .5F * (field[1] - field[2] + field[5] + field[6]);
        const auto l = feedDelta(input.left, left), r = feedDelta(input.right, right);
        const Field feed{l, r, -r, l, -l, r, r, l};
        for (std::size_t i = 0; i < paths.size(); ++i)
            paths[i].push(storage, {clean(feed[i] + field[i]), 0});
        return {kReflection * input.left - kTransmission * left,
                kReflection * input.right - kTransmission * right};
    }

    Line preDelay;
    std::array<Line, 8> diffusers{}, paths{};
    Field feedback{}, damped{};
    std::array<Stereo, 2> bass{};
    Stereo band{};
    float bassCut{}, highCut{}, damping{};
    Ramp arrival{0};
    float returnGain{1.F}, gainStep{};
    int recoveryFrames{};
};
} // namespace dj::audio::detail
