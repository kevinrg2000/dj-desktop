#include "features/waveform/Waveform.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace dj::wave
{
namespace
{
using Cancel = std::function<bool()>;
struct Transients
{
    Transients(double rate, double cutoff)
        : alpha(1. - std::exp(-2. * std::numbers::pi * cutoff / rate))
    {
    }
    void add(double left, double right)
    {
        lowLeft += alpha * (left - lowLeft);
        lowRight += alpha * (right - lowRight);
        const auto l = left - lowLeft, r = right - lowRight;
        energy += l * l + r * r;
    }
    auto next(std::size_t frames) -> double
    {
        const auto level = std::log1p(64. * std::sqrt(energy / (2. * static_cast<double>(frames))));
        const auto onset = std::max(0., level - previous);
        energy = 0.;
        previous = level;
        return onset;
    }
    double alpha, lowLeft{}, lowRight{}, energy{}, previous{};
};
} // namespace

// A sustained bass line can hide the attacks in the wide-band envelope. Retain
// the original time origin and only use this path when the main estimate failed.
auto percussionMeter(std::span<const float> left, std::span<const float> right, int rate,
                     const Cancel &cancelled, std::span<const double> full) -> Meter
{
    if ((rate != 44100 && rate != 48000) || left.size() != right.size() || cancelled())
        return {};
    const auto stride = static_cast<std::size_t>(rate / 100);
    const auto count = left.size() / stride;
    if (count < 3600 || count > 60000)
        return {};
    Transients presence(rate, 400.), treble(rate, 3000.);
    std::vector<double> mid(count), high(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        if (i % 64 == 0 && cancelled())
            return {};
        for (std::size_t j = i * stride; j < (i + 1) * stride; ++j)
        {
            presence.add(left[j], right[j]);
            treble.add(left[j], right[j]);
        }
        mid[i] = presence.next(stride);
        high[i] = treble.next(stride);
    }
    auto meter = meterFromActivity(high, mid, 0., rate, cancelled);
    if (cancelled())
        return {};
    if (meter.grid.pulse)
        return meter;
    // When phase is unclear, require both frequency ranges to agree on
    // their own. Such a tempo is not enough to set the bar or drive phase sync.
    const auto a = consensusTempo(mid, mid, cancelled);
    if (cancelled())
        return {};
    const auto b = a == 0. ? 0. : consensusTempo(high, high, cancelled);
    if (b > 0. && std::abs(a - b) <= .12 && !cancelled())
        return {(a + b) * .5, {}};
    return cancelled() ? Meter{} : spectralMeter(full, high, rate, cancelled);
}
} // namespace dj::wave
