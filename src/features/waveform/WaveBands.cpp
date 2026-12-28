#include "Waveform.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace dj::wave
{
namespace
{
// Bound the cache to 4.3 MiB per track at the engine limit of 24 million frames.
constexpr std::size_t kBlock = 256;
using Power = std::array<double, 6>;

struct Split
{
    double bass{}, body{};

    void add(double sample, const std::array<double, 2> &coeff, double &low, double &mid,
             double &high) noexcept
    {
        bass += coeff[0] * (sample - bass);
        body += coeff[1] * (sample - body);
        const auto middle = body - bass;
        const auto treble = sample - body;
        low += bass * bass;
        mid += middle * middle;
        high += treble * treble;
    }
};

// Anchor activity windows at the first signal, independently of the drawing grid.
struct ActivityWindows
{
    std::vector<double> levels;
    double energy{};
    std::size_t samples{};

    void add(double left, double right)
    {
        if (levels.empty() && samples == 0 && left == 0. && right == 0.)
            return;
        energy += left * left + right * right;
        if (++samples == kBlock)
            flush();
    }

    void flush()
    {
        levels.push_back(std::sqrt(energy / static_cast<double>(2 * kBlock)));
        energy = 0.;
        samples = 0;
    }
};

// Count relative rises against a decaying envelope. Use the active span, not the
// duration of the file, and a relative noise floor so gain does not set the score.
auto activity(std::span<const double> levels, double secondsPerBlock) -> std::optional<double>
{
    const auto peak = *std::ranges::max_element(levels);
    if (!(peak > 1.e-10))
        return {};
    const auto audible = [peak](double rms) { return rms > peak * .005; };
    const auto begin = std::find_if(levels.begin(), levels.end(), audible);
    const auto end = std::find_if(levels.rbegin(), levels.rend(), audible).base();
    const auto span = static_cast<double>(end - begin) * secondsPerBlock;
    if (span < 2.)
        return {};
    double envelope = *begin;
    const auto decay = std::exp(-secondsPerBlock / .12);
    double strength{};
    double sinceAttack{};
    int events{};
    for (auto it = begin + 1; it != end; ++it)
    {
        sinceAttack += secondsPerBlock;
        if (sinceAttack >= .065 && *it > envelope * 1.35 && *it > peak * .04)
        {
            const auto contrast = (*it - envelope) / *it;
            strength += contrast * std::sqrt(*it / peak);
            ++events;
            sinceAttack = 0.;
        }
        envelope = std::max(envelope * decay, *it);
    }
    if (events < 3)
        return {};
    return 1. - std::exp(-strength / (span * 3.));
}
} // namespace

auto Waveform::measureBands(std::span<const float> left, std::span<const float> right,
                            const std::function<bool()> &cancelled) -> bool
{
    const auto coefficient = [this](double hz)
    { return 1. - std::exp(-2. * std::numbers::pi * hz / rate); };
    const std::array coeff{coefficient(300.), coefficient(2400.)};
    const auto count = (frames + kBlock - 1) / kBlock;
    bandPrefix.reserve(count + 1);
    bandPrefix.emplace_back();
    ActivityWindows activityWindows;
    activityWindows.levels.reserve(count);
    Split a, b;
    Power sum{};
    for (std::size_t offset = 0; offset < frames; offset += kBlock)
    {
        if (offset % (kBlock * 64) == 0 && cancelled())
            return false;
        const auto end = std::min(frames, offset + kBlock);
        for (auto i = offset; i < end; ++i)
        {
            const double l = left[i], r = right[i];
            a.add(l, coeff, sum[0], sum[1], sum[2]);
            b.add(r, coeff, sum[3], sum[4], sum[5]);
            activityWindows.add(l, r);
        }
        bandPrefix.push_back(sum);
    }
    if (activityWindows.samples || activityWindows.levels.empty())
        activityWindows.flush();
    activityScore = activity(activityWindows.levels, kBlock / rate);
    return !cancelled();
}

auto Waveform::bands(std::size_t begin, std::size_t end, int channel) const noexcept
    -> std::array<float, 3>
{
    end = std::min(end, frames);
    if (begin >= end || channel < -1 || channel > 1 || bandPrefix.empty())
        return {};
    const auto &first = bandPrefix[begin / kBlock];
    const auto &last = bandPrefix[(end + kBlock - 1) / kBlock];
    std::array<double, 3> values{};
    double total{};
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        if (channel != 1)
            values[i] += last[i] - first[i];
        if (channel != 0)
            values[i] += last[i + 3] - first[i + 3];
        total += values[i];
    }
    if (!(total > 0.))
        return {};
    return {static_cast<float>(values[0] / total), static_cast<float>(values[1] / total),
            static_cast<float>(values[2] / total)};
}
} // namespace dj::wave
