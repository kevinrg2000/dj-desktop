#pragma once

#include "audio/engine/Mixer.h"
#include "audio/engine/Performance.h"

#include <array>
#include <numbers>

namespace dj::audio::detail
{
struct EqTargets
{
    float low{1}, mid{1}, high{1}, trim{1};
    float lowPass{}, highPass{}, sweep{};
};

inline auto prewarp(double hz, double rate) noexcept -> float
{
    return static_cast<float>(std::tan(std::numbers::pi * std::min(.45, hz / rate)));
}

// Prepared by the control thread. Two second-order sections per shelf.
inline auto eqTargets(const Performance &p, double rate) noexcept -> EqTargets
{
    const auto root = [](float v) { return std::sqrt(std::sqrt(v)); };
    const auto low = 1.F + p.low;
    const auto mid = 1.F + p.mid;
    const auto high = 1.F + p.high;
    // Bound the inverse mid gain when combining the two shelves.
    constexpr auto kFloor = .04F;
    const auto trim = std::min(1.F, std::max({low, mid, high}) / kFloor);
    const auto lp = 18000. * std::pow(18000. / 70., std::min(0.F, p.filter));
    const auto hp = 25. * std::pow(320., std::max(0.F, p.filter));
    return {root(std::max(low, kFloor)),
            root(std::max(mid, kFloor)),
            root(std::max(high, kFloor)),
            trim,
            root(prewarp(lp, rate)),
            root(prewarp(hp, rate)),
            std::clamp(16.F * p.filter, -1.F, 1.F)};
}

class ChannelEq
{
    struct Response
    {
        double high{}, band{}, low{};
    };

    // Trapezoidal state-variable section. Both channels use identical coefficients.
    struct Integrators
    {
        double first{}, second{};

        auto next(double input, double g, double damping) noexcept -> Response
        {
            const auto high = (input - (damping + g) * first - second) / (1. + g * (damping + g));
            const auto band = g * high + first;
            const auto low = g * band + second;
            first = clean(band + g * high);
            second = clean(low + g * band);
            return {high, band, low};
        }

        static auto clean(double x) noexcept -> double { return std::abs(x) < 1.e-24 ? 0. : x; }
    };

    struct Channel
    {
        std::array<Integrators, 2> lower{}, upper{};
        Integrators lowPass, highPass;
    };

    // Fourth-order Butterworth pole pair damping factors. Moving only the
    // numerator zeros preserves stability and an exact dry path at unity.
    static auto shelf(std::array<Integrators, 2> &state, double x, double g, double low,
                      double high) noexcept -> double
    {
        constexpr std::array kDamping{1.8477590650225735, .7653668647301796};
        for (std::size_t i = 0; i < state.size(); ++i)
        {
            const auto f = state[i].next(x, g, kDamping[i]);
            x = high * high * x +
                (low - high) * ((low + high) * f.low + high * kDamping[i] * f.band);
        }
        return x;
    }

  public:
    void prepare(double rate) noexcept
    {
        lower = prewarp(300., rate);
        upper = prewarp(2400., rate);
        reset();
    }
    void reset() noexcept { channels = {}; }

    void set(const EqTargets &target, int frames) noexcept
    {
        low.set(target.low, frames);
        mid.set(target.mid, frames);
        high.set(target.high, frames);
        trim.set(target.trim, frames);
        lowPass.set(target.lowPass, frames);
        highPass.set(target.highPass, frames);
        sweep.set(target.sweep, frames);
    }

    auto process(Stereo input) noexcept -> Stereo
    {
        const double l = low.next(), m = mid.next(), h = high.next() / m;
        // Interpolate the fourth root so returning from a low cutoff does
        // not traverse the entire bass range in the first few samples.
        const auto fourth = [](double x)
        {
            const auto square = x * x;
            return square * square;
        };
        const double lp = fourth(lowPass.next()), hp = fourth(highPass.next());
        const double amount = sweep.next(), scale = trim.next();
        const auto render = [&](Channel &channel, double x)
        {
            x = shelf(channel.lower, x, lower, l, m);
            x = shelf(channel.upper, x, upper, 1., h);
            const auto bass = channel.lowPass.next(x, lp, std::numbers::sqrt2).low;
            const auto treble = channel.highPass.next(x, hp, std::numbers::sqrt2).high;
            const auto filtered = amount < 0. ? bass : treble;
            return static_cast<float>(scale * (x + std::abs(amount) * (filtered - x)));
        };
        return {render(channels[0], input.left), render(channels[1], input.right)};
    }

  private:
    double lower{}, upper{};
    Ramp low{1}, mid{1}, high{1}, trim{1}, lowPass{0}, highPass{0}, sweep{0};
    std::array<Channel, 2> channels{};
};
} // namespace dj::audio::detail
