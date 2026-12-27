#include "features/waveform/TrackPreparation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace dj::wave
{
namespace
{
using Envelope = std::span<const double>;
using Cancel = std::function<bool()>;
constexpr std::size_t kBins = 120;
constexpr std::size_t kSections = 3;
constexpr std::size_t kBar = 4;
using Accents = std::array<double, kBar>;

struct Alignment
{
    double bpm{}, phase{}, focus{}, rival{};
};

auto fold(Envelope weights, double bpm, std::size_t origin = 0) -> Alignment
{
    std::array<double, kBins> bins{}, smooth{};
    const auto period = 6000. / bpm;
    for (std::size_t i = 0; i < weights.size(); ++i)
    {
        const auto position = static_cast<double>(origin + i) * kBins / period;
        const auto bin = static_cast<std::size_t>(position);
        const auto fraction = position - static_cast<double>(bin);
        bins[bin % kBins] += weights[i] * (1. - fraction);
        bins[(bin + 1) % kBins] += weights[i] * fraction;
    }
    const auto sum = std::accumulate(bins.begin(), bins.end(), 0.);
    if (sum == 0.)
        return {};
    for (std::size_t i = 0; i < kBins; ++i)
    {
        smooth[i] = bins[i];
        for (std::size_t j = 1; j < 7; ++j)
            smooth[i] += (bins[(i + j) % kBins] + bins[(i + kBins - j) % kBins]) *
                         (1. - static_cast<double>(j) / 7.);
    }
    const auto peak = std::ranges::max_element(smooth);
    const auto index = static_cast<std::size_t>(peak - smooth.begin());
    double rival{};
    for (std::size_t i = 12; i <= kBins - 12; ++i)
        rival = std::max(rival, smooth[(index + i) % kBins]);
    return {bpm, static_cast<double>(index) * period / kBins, *peak / sum, rival / sum};
}

auto align(Envelope weights, double bpm, const Cancel &cancelled) -> Alignment
{
    const auto rounded = std::round(bpm * 100.) / 100.;
    auto best = fold(weights, rounded);
    // A few hundredths of a BPM can move the last bar by a whole transient.
    // Search on the same hundredth-BPM lattice used by the renderer.
    for (int d = -8; d <= 8; ++d)
    {
        if (cancelled())
            return {};
        const auto candidate = rounded + d * .01;
        if (!d || candidate < 60. || candidate > 200.)
            continue;
        const auto next = fold(weights, candidate);
        if (next.focus > best.focus + .0002)
            best = next;
    }
    return best;
}

auto peakNear(Envelope band, int centre, int radius) -> double
{
    const auto first = std::max(0, centre - radius);
    const auto last = std::min(static_cast<int>(band.size()), centre + radius + 1);
    if (last <= first)
        return 0.;
    return *std::ranges::max_element(
        band.subspan(static_cast<std::size_t>(first), static_cast<std::size_t>(last - first)));
}

// Count distinct attacks rather than counting a steady noise floor on every beat.
auto repeatedAttacks(Envelope section, double phase, double period) -> bool
{
    const auto radius = static_cast<int>(std::round(.06 * period));
    const auto offset = static_cast<int>(std::round(.18 * period));
    auto beat = std::fmod(phase, period);
    if (beat < 0.)
        beat += period;
    int hits{};
    const auto count =
        static_cast<int>(std::ceil((static_cast<double>(section.size()) - beat) / period));
    for (int i = 0; i < count; ++i)
    {
        const auto at = static_cast<int>(std::round(beat + i * period));
        const auto nearby = std::max(peakNear(section, at - offset, radius),
                                     peakNear(section, at + offset, radius));
        if (peakNear(section, at, radius) > std::max(.01, 1.15 * nearby) && ++hits >= 8)
            return true;
    }
    return false;
}

// An isolated loud intro cannot establish a phase for the entire track.
// A clearly shifted section vetoes the putative clock even if quieter.
auto supportedPulse(Envelope weights, Alignment fit, const Cancel &cancelled) -> bool
{
    if (fit.focus < .115 || fit.rival > .88 * fit.focus)
        return false;
    const auto period = 6000. / fit.bpm;
    unsigned agreement{};
    for (std::size_t i = 0; i < kSections; ++i)
    {
        if (cancelled())
            return false;
        const auto start = i * weights.size() / kSections;
        const auto section = weights.subspan(start, (i + 1) * weights.size() / kSections - start);
        const auto local = fold(section, fit.bpm, start);
        if (local.focus < .09 || local.rival > .9 * local.focus)
            continue;
        const auto error = std::abs(std::remainder(local.phase - fit.phase, period));
        if (error > std::min(3., .075 * period))
            return false;
        if (repeatedAttacks(section, fit.phase - static_cast<double>(start), period))
            ++agreement;
    }
    return agreement >= 2;
}

// A broad but repeatable peak can be masked by a dense arrangement.
// Keep the absolute time origin so section boundaries need not be on a beat.
auto consistentPulse(Envelope weights, Alignment fit, const Cancel &cancelled) -> bool
{
    if (fit.focus < .09 || fit.rival > .82 * fit.focus)
        return false;
    const auto period = 6000. / fit.bpm;
    for (std::size_t part = 0; part < kSections; ++part)
    {
        if (cancelled())
            return false;
        const auto begin = part * weights.size() / kSections;
        const auto end = (part + 1) * weights.size() / kSections;
        const auto section = weights.subspan(begin, end - begin);
        const auto local = fold(section, fit.bpm, begin);
        const auto error = std::abs(std::remainder(local.phase - fit.phase, period));
        if (local.focus < .095 || local.rival > .85 * local.focus ||
            error > std::min(2., .04 * period))
            return false;

        if (!repeatedAttacks(section, fit.phase - static_cast<double>(begin), period))
            return false;
    }
    return true;
}

struct Section
{
    Accents sums{};
    unsigned bars{};
    void observe(const Accents &values)
    {
        const auto peak = *std::ranges::max_element(values);
        if (peak < .09 || std::ranges::count_if(values, [](double x) { return x > .04; }) < 3)
            return;
        ++bars;
        for (std::size_t j = 0; j < kBar; ++j)
            sums[j] += values[j] / peak;
    }

    auto winner(double margin) const -> int
    {
        if (bars < 3)
            return -1;
        const auto best = std::ranges::max_element(sums);
        for (const auto &other : sums)
            if (&other != &*best && *best - other < margin * bars)
                return -1;
        return static_cast<int>(best - sums.begin());
    }
};

// Normalise per bar so that a single loud break cannot determine the metre.
// A bass attack following a gap is stronger evidence than a loud offbeat.
auto accentAt(Envelope full, Envelope bass, int centre, double period) -> double
{
    const auto radius = static_cast<int>(std::round(.06 * period));
    const auto low = peakNear(bass, centre, radius);
    const auto high = peakNear(full, centre, radius);
    const auto previous =
        peakNear(bass, centre - static_cast<int>(std::round(.24 * period)), 2 * radius);
    return .55 * low + .25 * high + .2 * std::max(0., low - previous);
}

auto measureBars(Envelope full, Envelope bass, Alignment fit, const Cancel &cancelled,
                 bool &conflicting) -> std::optional<double>
{
    const auto period = 6000. / fit.bpm;
    std::array<Section, kSections> parts{};
    Section total;
    const auto beats =
        static_cast<std::size_t>((static_cast<double>(full.size()) - fit.phase) / period);
    for (std::size_t i = 0; i + kBar <= beats; i += kBar)
    {
        if (cancelled())
            return {};
        Accents values{};
        for (std::size_t j = 0; j < kBar; ++j)
        {
            const auto at = fit.phase + static_cast<double>(i + j) * period;
            values[j] = accentAt(full, bass, static_cast<int>(std::round(at)), period);
        }
        parts[i * kSections / beats].observe(values);
        total.observe(values);
    }
    const auto best = total.winner(.045);
    int strong = -1;
    int agreement{};
    for (const auto &part : parts)
    {
        const auto choice = part.winner(.025);
        if (choice == best)
            ++agreement;
        const auto clear = part.winner(.075);
        if (clear < 0)
            continue;
        if ((strong >= 0 && clear != strong) || (best >= 0 && clear != best))
        {
            conflicting = true;
            return {};
        }
        strong = clear;
    }
    return best >= 0 && agreement >= 2 ? std::optional{fit.phase + best * period} : std::nullopt;
}

auto strength(double v) -> double
{
    const auto x = std::min(2., v);
    return x * std::sqrt(x);
}

auto validateTempo(Envelope weights, double initial, double consensus, const Cancel &cancelled)
    -> Alignment
{
    if (initial == 0.)
        return align(weights, consensus, cancelled);
    if (consensus == 0.)
        return align(weights, initial, cancelled);
    const auto ratio = initial / consensus;
    // Compare the phase measurements at a common pulse rate. Retain a
    // supported octave rather than always preferring a faster pulse.
    const auto reference = std::abs(ratio - 2.) < .04   ? consensus * 2.
                           : std::abs(ratio - .5) < .01 ? consensus * .5
                                                        : consensus;
    const auto current = align(weights, initial, cancelled);
    if (reference < 60. || reference > 200. || std::abs(reference - initial) < .04)
        return current;
    const auto other = align(weights, reference, cancelled);
    return other.focus > current.focus * 1.12 ? other : current;
}
// A good fit across thirds can hide an intro or outro on another clock.
// Require support in each third and reject clear local phase changes.
auto localSupport(Envelope mid, Envelope high, Alignment fit, const Cancel &cancelled) -> bool
{
    constexpr std::size_t kParts = 9;
    const auto period = 6000. / fit.bpm;
    const auto tolerance = std::min(4., .05 * period);
    for (std::size_t part = 0; part < kSections; ++part)
    {
        if (cancelled())
            return false;
        const auto origin = part * high.size() / kSections;
        const auto third = high.subspan(origin, (part + 1) * high.size() / kSections - origin);
        if (!repeatedAttacks(third, fit.phase - static_cast<double>(origin), period))
            return false;
        unsigned aligned{};
        for (std::size_t i = part * 3; i < part * 3 + 3; ++i)
        {
            const auto start = i * high.size() / kParts;
            const auto count = (i + 1) * high.size() / kParts - start;
            // Midrange may be weak under a sustained chord. A distinct
            // incompatible midrange rhythm must still veto the treble clock.
            const auto body = fold(mid.subspan(start, count), fit.bpm, start);
            if (body.focus >= .095 && body.rival < .8 * body.focus &&
                std::abs(std::remainder(body.phase - fit.phase, period)) > tolerance)
                return false;
            const auto local = fold(high.subspan(start, count), fit.bpm, start);
            if (local.focus < .095)
                continue;
            const auto error = std::abs(std::remainder(local.phase - fit.phase, period));
            if (error <= tolerance)
                ++aligned;
            else if (local.rival < .8 * local.focus)
                return false;
        }
        if (aligned < 2)
            return false;
    }
    return true;
}
} // namespace

auto fluxPhase(Envelope mid, Envelope high, double bpm, const Cancel &cancelled)
    -> std::optional<double>
{
    if (!std::isfinite(bpm) || bpm < 60. || bpm > 200. || mid.size() != high.size() ||
        mid.size() < 7200 || mid.size() > 120000 || cancelled())
        return {};
    const auto valid = [](double x) { return std::isfinite(x) && x >= 0.; };
    if (!std::ranges::all_of(mid, valid) || !std::ranges::all_of(high, valid))
        return {};
    // fold expresses time in 10 ms units. At 5 ms per hop its period doubles.
    const auto scaled = std::round(bpm * 100.) / 200.;
    const auto body = fold(mid, scaled);
    const auto attack = fold(high, scaled);
    const auto period = 6000. / scaled;
    const auto delta = std::remainder(body.phase - attack.phase, period);
    if (body.focus < .08 || body.rival > .93 * body.focus || attack.focus < .11 ||
        attack.rival > .82 * attack.focus || std::abs(delta) > std::min(4., .05 * period) ||
        !localSupport(mid, high, attack, cancelled) || cancelled())
        return {};
    // Centred Hann windows start reacting before the transient. The rise
    // peaks about one hop early on an impulse.
    return std::fmod(attack.phase + 1., period) / 200.;
}

auto meterFromActivity(Envelope full, Envelope bass, double initial, int rate,
                       const Cancel &cancelled) -> Meter
{
    if (full.size() != bass.size() || full.size() < 3600 || full.size() > 60000 ||
        (rate != 44100 && rate != 48000) ||
        (initial != 0 && (!std::isfinite(initial) || initial < 60. || initial > 200.)) ||
        cancelled())
        return {};
    std::vector<double> weights(full.size());
    for (std::size_t i = 0; i < full.size(); ++i)
    {
        if (!std::isfinite(full[i]) || !std::isfinite(bass[i]) || full[i] < 0 || bass[i] < 0)
            return {};
        weights[i] = .45 * strength(full[i]) + .55 * strength(bass[i]);
    }
    const auto consensus = consensusTempo(full, bass, cancelled);
    if ((initial == 0. && consensus == 0.) || cancelled())
        return {};
    auto fit = validateTempo(weights, initial, consensus, cancelled);
    if (cancelled())
        return {};
    Meter result{initial > 0. ? initial : consensus, {}};
    if (supportedPulse(weights, fit, cancelled) || consistentPulse(weights, fit, cancelled))
    {
        result.bpm = fit.bpm;
        result.grid.pulse = std::llround(fit.phase * rate / 100.);
        if (const auto first = measureBars(full, bass, fit, cancelled, result.conflicting))
            result.grid.downbeat = std::llround(*first * rate / 100.);
    }
    // Test a faster pulse only if folding the competing phases together
    // concentrates energy and removes the ambiguity. Require a separate
    // metre cue before committing to this interpretation.
    if (!result.conflicting && !result.grid.downbeat && fit.bpm >= 60. && fit.bpm <= 100. &&
        fit.rival >= .7 * fit.focus && !cancelled())
    {
        const auto faster = align(weights, fit.bpm * 2., cancelled);
        if (faster.focus > std::max(.12, 1.25 * fit.focus) && faster.rival < .75 * faster.focus &&
            supportedPulse(weights, faster, cancelled))
        {
            const auto pulse = std::llround(faster.phase * rate / 100.);
            bool conflict{};
            if (const auto first = measureBars(full, bass, faster, cancelled, conflict))
                return {faster.bpm, {pulse, std::llround(*first * rate / 100.)}};
            if (conflict)
                return result;
            result.fasterBpm = faster.bpm;
            result.fasterPulse = pulse;
        }
    }
    return cancelled() ? Meter{} : result;
}
} // namespace dj::wave
