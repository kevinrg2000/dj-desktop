#include "features/waveform/TrackPreparation.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace dj::wave
{
namespace
{
using Envelope = std::span<const double>;
using Cancel = std::function<bool()>;
using Path = std::vector<int>;
constexpr int kHz = 200;
constexpr int kContext = 2 * kHz;

auto normalise(Envelope flux) -> std::vector<double>
{
    const auto size = static_cast<int>(flux.size());
    std::vector<double> mean(flux.size() + 1), strength(flux.size());
    for (std::size_t i = 0; i < flux.size(); ++i)
    {
        if (!std::isfinite(flux[i]) || flux[i] < 0.)
            return {};
        strength[i] = std::cbrt(flux[i]);
        mean[i + 1] = mean[i] + strength[i];
    }
    std::vector<double> result(flux.size());
    for (int i = 2; i < size - 2; ++i)
    {
        const auto start = static_cast<std::size_t>(std::max(0, i - kContext));
        const auto end = static_cast<std::size_t>(std::min(size, i + kContext + 1));
        const auto floor = (mean[end] - mean[start]) / static_cast<double>(end - start);
        double local{};
        for (int j = -2; j <= 2; ++j)
            local += strength[static_cast<std::size_t>(i + j)] * (3 - std::abs(j));
        result[static_cast<std::size_t>(i)] =
            std::clamp(local / (9. * (.001 + floor)) - 1., 0., 3.);
    }
    return result;
}

// Maximise accumulated attack evidence along a continuous trajectory. A
// displaced attack must compensate the cost of changing both adjacent intervals.
auto trace(Envelope mid, Envelope high, double period, const Cancel &cancelled) -> Path
{
    const auto shortest = static_cast<int>(std::round(.91 * period));
    const auto longest = static_cast<int>(std::round(1.09 * period));
    std::vector<double> score(mid.size());
    Path previous(mid.size(), -1);
    for (std::size_t i = 0; i < mid.size(); ++i)
    {
        if (i % 512 == 0 && cancelled())
            return {};
        auto best = static_cast<double>(i) < 1.04 * period ? 0. : -1.e6;
        for (int step = shortest; step <= longest && step <= static_cast<int>(i); ++step)
        {
            const auto from = i - static_cast<std::size_t>(step);
            const auto change = step / period - 1.;
            const auto value = score[from] - 650. * change * change;
            if (value > best)
            {
                best = value;
                previous[i] = static_cast<int>(from);
            }
        }
        score[i] = best + .5 * (mid[i] + high[i]);
    }
    const auto last = std::max_element(score.end() - longest, score.end());
    Path beats;
    for (int i = static_cast<int>(last - score.begin()); i >= 0;
         i = previous[static_cast<std::size_t>(i)])
        beats.push_back(i);
    std::ranges::reverse(beats);
    return beats;
}

auto near(Envelope band, int at) -> double
{
    const auto position = static_cast<std::size_t>(at);
    return std::max({band[position - 1], band[position], band[position + 1]});
}

// A very sharp transient can saturate several adjacent normalised hops.
// Resolve that plateau at the centre of the original spectral rise.
auto refine(Envelope mid, Envelope high, int position) -> double
{
    if (position < 2 || position + 2 >= static_cast<int>(mid.size()))
        return 0.;
    double weight{}, moment{};
    for (int i = -2; i <= 2; ++i)
    {
        const auto at = static_cast<std::size_t>(position + i);
        const auto value = mid[at] + high[at];
        weight += value;
        moment += value * i;
    }
    return weight > .01 && std::isfinite(moment) ? moment / weight : 0.;
}

// Normalised autocorrelation removes the local floor. This check is
// independent of the path optimiser and uses every hop, including misses.
auto repetition(Envelope band, double from, double to) -> double
{
    const auto low = static_cast<std::size_t>(std::round(from));
    const auto high = static_cast<std::size_t>(std::round(to));
    double best{};
    for (auto offset = low; offset <= high && offset < band.size(); ++offset)
    {
        double ab{}, aa{}, bb{}, left{}, right{};
        for (auto i = offset; i < band.size(); ++i)
        {
            const auto a = band[i], b = band[i - offset];
            aa += a * a;
            bb += b * b;
            ab += a * b;
            left += a;
            right += b;
        }
        const auto pairs = static_cast<double>(band.size() - offset);
        const auto scale = (aa - left * left / pairs) * (bb - right * right / pairs);
        if (scale > .001)
            best = std::max(best, (ab - left * right / pairs) / std::sqrt(scale));
    }
    return best;
}

// A strongly periodic passage at a different tempo may still line up
// once per bar. Do not accept its isolated coincidences as a pulse.
auto conflictingSection(Envelope band, double period) -> bool
{
    if (repetition(band, .945 * period, 1.055 * period) >= .18)
        return false;
    return repetition(band, .56 * period, .90 * period) > .55 ||
           repetition(band, 1.10 * period, 1.55 * period) > .55;
}

auto changesClock(Envelope mid, Envelope high, double period, const Cancel &cancelled) -> bool
{
    const auto parts = std::min<std::size_t>(9, mid.size() / (12 * kHz));
    const auto length = mid.size() / parts;
    for (std::size_t part = 0; part < parts; ++part)
    {
        if (cancelled() || (conflictingSection(mid.subspan(part * length, length), period) &&
                            conflictingSection(high.subspan(part * length, length), period)))
            return true;
    }
    return false;
}

auto repeatsAcrossTrack(Envelope mid, Envelope high, double period, const Cancel &cancelled) -> bool
{
    // At least twelve seconds per window, with one or more votes in each third.
    const auto perThird = std::min<std::size_t>(3, mid.size() / (36 * kHz));
    const auto length = mid.size() / (3 * perThird);
    for (std::size_t part = 0; part < 3; ++part)
    {
        double evidence{};
        for (std::size_t j = 0; j < perThird; ++j)
        {
            const auto start = (part * perThird + j) * length;
            for (const auto multiple : {1, 2, 4})
            {
                if (cancelled())
                    return false;
                const auto lag = period * multiple;
                evidence += repetition(mid.subspan(start, length), .945 * lag, 1.055 * lag);
                evidence += repetition(high.subspan(start, length), .945 * lag, 1.055 * lag);
            }
        }
        if (evidence < .10 * 6. * static_cast<double>(perThird))
            return false;
    }
    return true;
}

struct Votes
{
    double score{}, half{};
    int attacks{};
    void add(Envelope band, int beat, int next, double floor)
    {
        const auto strength = near(band, beat);
        score += strength;
        half += near(band, (beat + next) / 2);
        if (strength > std::max(.04, floor * 1.8))
            ++attacks;
    }
};

// The fit alone is not evidence. Require repeated attacks in both bands,
// even through weaker sections, and reject an equally strong subdivision.
auto supported(Envelope band, const Path &beats) -> bool
{
    const auto floor =
        std::accumulate(band.begin(), band.end(), 0.) / static_cast<double>(band.size());
    Votes total;
    for (std::size_t part = 0; part < 9; ++part)
    {
        const auto begin = std::max<std::size_t>(1, part * beats.size() / 9);
        const auto end = std::min(beats.size() - 1, (part + 1) * beats.size() / 9);
        Votes segment;
        for (auto i = begin; i < end; ++i)
            segment.add(band, beats[i], beats[i + 1], floor);
        const auto count = static_cast<double>(end - begin);
        if (segment.attacks < .18 * count || segment.score < 1.45 * count * floor ||
            segment.score < .55 * segment.half)
            return false;
        total.score += segment.score;
        total.half += segment.half;
        total.attacks += segment.attacks;
    }
    const auto count = static_cast<double>(beats.size() - 2);
    return total.attacks >= .36 * count && total.score > 2.25 * floor * count &&
           total.score > 1.13 * total.half;
}
} // namespace

auto stableFluxTempo(Envelope mid, Envelope high, double bpm, const Cancel &cancelled) -> bool
{
    if (mid.size() != high.size() || mid.size() < 36 * kHz || mid.size() > 600 * kHz ||
        !std::isfinite(bpm) || bpm < 60. || bpm > 200. || cancelled())
        return false;
    const auto body = normalise(mid), treble = normalise(high);
    return !body.empty() && !treble.empty() &&
           !changesClock(body, treble, 60. * kHz / bpm, cancelled);
}

auto beatPath(Envelope mid, Envelope high, double bpm, int rate, const Cancel &cancelled)
    -> std::vector<std::int64_t>
{
    if (mid.size() != high.size() || mid.size() < 36 * kHz || mid.size() > 600 * kHz ||
        !std::isfinite(bpm) || bpm < 60. || bpm > 200. || (rate != 44100 && rate != 48000) ||
        cancelled())
        return {};
    const auto body = normalise(mid), treble = normalise(high);
    if (body.empty() || treble.empty() || cancelled())
        return {};
    const auto period = 60. * kHz / bpm;
    if (changesClock(body, treble, period, cancelled) ||
        !repeatsAcrossTrack(body, treble, period, cancelled))
        return {};
    const auto beats = trace(body, treble, period, cancelled);
    if (beats.size() < 36 || beats.size() > 2048 || cancelled() || !supported(body, beats) ||
        !supported(treble, beats))
        return {};

    // A phase discontinuity forces the optimiser to manufacture a ramp
    // across missing attacks. Limit accumulated slip to a fifth of a beat per bar.
    for (std::size_t i = 4; i < beats.size(); ++i)
        if (std::abs(beats[i] - beats[i - 4] - 4. * period) > .20 * period)
            return {};
    std::vector<std::int64_t> frames;
    frames.reserve(beats.size());
    for (std::size_t i = 0; i < beats.size(); ++i)
    {
        // Smooth hop quantisation using immediate neighbours without
        // accumulating error. The centred FFT peaks one hop before the onset.
        double hop = beats[i] + 1. + refine(mid, high, beats[i]);
        if (i && i + 1 < beats.size())
            hop += .25 * (beats[i - 1] + beats[i + 1] - 2 * beats[i]);
        if (hop < static_cast<double>(mid.size()))
            frames.push_back(std::llround(hop * rate / kHz));
    }
    return frames;
}
} // namespace dj::wave
