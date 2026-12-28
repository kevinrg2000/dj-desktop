#include "Spectrum.h"
#include "TrackPreparation.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>

namespace dj::wave
{
namespace
{
using spectrum::kWindow;
using Bands = std::array<double, 3>;
constexpr std::size_t kObservations = 96;

// Measure the original sample rate, not the decimated pitch spectrum.
// Measuring power before combining channels also preserves anti-phase content.
auto energyAt(const audio::Track &track, std::size_t start,
              const std::array<double, kWindow> &window) -> Bands
{
    Bands energy{};
    spectrum::Spectrum bins{};
    for (const auto *channel : {&track.left, &track.right})
    {
        for (std::size_t i = 0; i < kWindow; ++i)
            bins[i] = static_cast<double>((*channel)[start + i]) * window[i];
        spectrum::transform(bins);
        for (std::size_t i = 1; i < kWindow / 2; ++i)
        {
            const auto hz = static_cast<double>(i) * track.sampleRateHz / kWindow;
            if (hz >= 35. && hz <= 16000.)
                energy[hz < 300. ? 0U : hz < 2400. ? 1U : 2U] += std::norm(bins[i]);
        }
    }
    return energy;
}

// Fixed reference shares are a conservative mixing preset, not a genre classifier.
// Compare band-to-rest ratios so a bass-heavy track cannot get a treble boost.
auto trimDb(double share, double reference) -> double
{
    const auto excess = 10. * std::log10((share / (1. - share)) * ((1. - reference) / reference));
    return -std::round(10. * std::clamp((excess - 1.5) * .35, 0., 2.)) / 10.;
}
} // namespace

auto adaptiveBalance(const audio::Track &track, const std::function<bool()> &cancelled)
    -> std::optional<std::array<double, 3>>
{
    const auto n = track.left.size();
    if ((track.sampleRateHz != 44100. && track.sampleRateHz != 48000.) || n != track.right.size() ||
        n > audio::kMaxTrackFrames || n < static_cast<std::size_t>(3. * track.sampleRateHz) ||
        cancelled())
        return {};
    std::array<double, kWindow> window{};
    for (std::size_t i = 0; i < kWindow; ++i)
        window[i] =
            .5 - .5 * std::cos(2. * std::numbers::pi * static_cast<double>(i) / (kWindow - 1));
    std::array<std::array<double, kObservations>, 3> shares{};
    std::size_t count{};
    for (std::size_t i = 0; i < kObservations; ++i)
    {
        if (cancelled())
            return {};
        const auto energy = energyAt(track, i * (n - kWindow) / (kObservations - 1), window);
        const auto total = std::accumulate(energy.begin(), energy.end(), 0.);
        if (!std::isfinite(total))
            return {};
        // Hann mean-square gain 3/8, one-sided power and two channels.
        if (total < 1.e-5 * kWindow * kWindow * .375)
            continue;
        for (std::size_t j = 0; j < 3; ++j)
            shares[j][count] = energy[j] / total;
        ++count;
    }
    if (count < 12 || cancelled())
        return {};
    Bands median{};
    for (std::size_t j = 0; j < 3; ++j)
    {
        auto &values = shares[j];
        std::sort(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(count));
        median[j] = (values[(count - 1) / 2] + values[count / 2]) * .5;
        if (median[j] < .0001)
            return {};
    }
    const auto total = std::accumulate(median.begin(), median.end(), 0.);
    return Bands{trimDb(median[0] / total, .70), trimDb(median[1] / total, .23),
                 trimDb(median[2] / total, .07)};
}
} // namespace dj::wave
