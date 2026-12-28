#include "features/waveform/Waveform.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>
#include <numeric>

namespace dj::wave
{
namespace
{
using Cancel = std::function<bool()>;
using Band = std::span<const double>;
using Complex = std::complex<double>;
// Zero-pad the 100 Hz onset envelopes. An FFT bin spans ~0.046 BPM.
constexpr std::size_t kSize = 131072;
constexpr double kScale = kSize / 6000.;
struct Peak
{
    double bpm{}, score{};
};

auto spectrum(Band band, std::vector<double> &levels, const Cancel &cancelled) -> bool
{
    if (std::ranges::count_if(band, [](double x) { return x > .01; }) <
        static_cast<std::ptrdiff_t>(band.size() / 20))
        return false;
    const auto mean =
        std::accumulate(band.begin(), band.end(), 0.) / static_cast<double>(band.size());
    std::vector<Complex> bins(kSize);
    double energy{};
    for (std::size_t i = 0, j = 0; i < band.size(); ++i)
    {
        const double x = band[i] - mean;
        bins[j] = x;
        energy += x * x;
        auto bit = kSize / 2;
        while (j & bit)
        {
            j ^= bit;
            bit >>= 1;
        }
        j |= bit;
    }
    if (!std::isfinite(energy) || energy < .01)
        return false;
    for (std::size_t width = 1; width < kSize; width *= 2)
    {
        if (cancelled())
            return false;
        const auto step = std::polar(1., std::numbers::pi / static_cast<double>(width));
        for (std::size_t start = 0; start < kSize; start += 2 * width)
        {
            Complex phase = 1.;
            for (std::size_t i = start; i < start + width; ++i)
            {
                const auto delta = phase * bins[i + width];
                bins[i + width] = bins[i] - delta;
                bins[i] += delta;
                phase *= step;
            }
        }
    }
    const auto gain = 1. / std::sqrt(energy);
    for (std::size_t i = 0; i < levels.size(); ++i)
        levels[i] += std::abs(bins[i]) * gain;
    return true;
}

// Include odd multiples so an offbeat or a triplet cannot set the clock alone.
auto support(Band levels, double bpm) -> double
{
    const auto strength = [&](double multiple)
    {
        const auto at = bpm * kScale * multiple;
        const auto index = static_cast<std::size_t>(at);
        return std::max(
            0., std::lerp(levels[index], levels[index + 1], at - static_cast<double>(index)) - 3.);
    };
    return strength(1.) + .95 * strength(2.) + .7 * strength(3.) + .8 * strength(4.) +
           .52 * strength(6.) + .35 * strength(8.) + .25 * strength(.5);
}

auto peakIn(Band full, Band high, const Cancel &cancelled) -> Peak
{
    std::vector<double> levels(kSize / 3);
    if (!spectrum(full, levels, cancelled) || !spectrum(high, levels, cancelled))
        return {};
    Peak peak;
    for (int step = 6000; step <= 20000; ++step)
    {
        if (step % 512 == 0 && cancelled())
            return {};
        const auto bpm = step / 100.;
        const auto score = support(levels, bpm);
        if (score > peak.score)
            peak = {bpm, score};
    }
    return peak;
}
} // namespace

auto spectralMeter(Band full, Band high, int rate, const Cancel &cancelled) -> Meter
{
    const auto valid = [](double x) { return std::isfinite(x) && x >= 0.; };
    if ((rate != 44100 && rate != 48000) || full.size() != high.size() || full.size() < 3600 ||
        full.size() > 60000 || cancelled() || !std::ranges::all_of(full, valid) ||
        !std::ranges::all_of(high, valid))
        return {};
    const auto best = peakIn(full, high, cancelled);
    if (best.score < 10. || cancelled())
        return {};
    // A section can favour the octave. A different local rhythm, even in
    // the intro or the outro, must not be explained by a common harmonic.
    bool drifting{};
    const auto length = full.size() / 3;
    for (std::size_t i = 0; i < 3; ++i)
    {
        const auto local =
            peakIn(full.subspan(i * length, length), high.subspan(i * length, length), cancelled);
        const auto ratio = local.bpm / best.bpm;
        const auto relative = ratio > 1.5 ? ratio / 2. : ratio < .75 ? ratio * 2. : ratio;
        drifting |= std::abs(relative - 1.) > .003;
        if (cancelled() || local.score < 6. || std::abs(relative - 1.) > .025)
            return {};
    }
    Meter result{best.bpm, {}};
    if (!drifting)
    {
        const auto fit = meterFromActivity(full, high, best.bpm, rate, cancelled);
        if (fit.grid.pulse && std::abs(fit.bpm - best.bpm) < .1)
            return fit;
    }
    result.tempoOnly = true;
    return cancelled() ? Meter{} : result;
}
} // namespace dj::wave
