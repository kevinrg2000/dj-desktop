#include "features/waveform/Waveform.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace dj::wave
{
namespace
{
using Cancel = std::function<bool()>;
constexpr std::size_t kMaxPeriod = 100, kCycles = 8;
constexpr std::size_t kSections = 3, kMinSection = 1200;
constexpr double kMinScore = .1;
using Profile = std::array<double, kMaxPeriod * kCycles + 2>;
struct Candidate
{
    double bpm{}, score{};
};

auto similarity(std::span<const double> signal, std::size_t lag) -> double
{
    double early{}, late{}, sum{};
    for (std::size_t i = lag; i < signal.size(); ++i)
    {
        const auto a = signal[i - lag], b = signal[i];
        early += a * a;
        late += b * b;
        sum += a * b;
    }
    return early > 0 && late > 0 ? sum / std::sqrt(early * late) : 0.;
}

auto active(std::span<const double> input) -> bool
{
    // Sparse isolated clicks alone cannot decide between a tempo and its octave.
    return std::ranges::count_if(input, [](double x) { return x > .01; }) >=
           static_cast<std::ptrdiff_t>(input.size() / 20);
}
auto addBand(Profile &profile, std::span<const double> input, const Cancel &cancelled) -> bool
{
    const auto mean =
        std::accumulate(input.begin(), input.end(), 0.) / static_cast<double>(input.size());
    std::vector<double> values(input.begin(), input.end());
    for (auto &x : values)
        x -= mean;
    for (std::size_t lag = 30; lag < profile.size(); ++lag)
    {
        if (lag % 16 == 0 && cancelled())
            return false;
        profile[lag] += similarity(values, lag);
    }
    return true;
}

auto atLag(const Profile &profile, double lag) -> double
{
    const auto i = static_cast<std::size_t>(lag);
    return std::lerp(profile[i], profile[i + 1], lag - static_cast<double>(i));
}

auto scoreAt(const Profile &profile, double bpm) -> double
{
    const auto period = 6000. / bpm;
    double sum{}, odd{}, even{}, bars{};
    for (std::size_t n = 1; n <= kCycles; ++n)
    {
        const auto lag = period * static_cast<double>(n);
        const auto peak = atLag(profile, lag);
        const auto strength = std::max(0., peak);
        sum += strength * (n == 1 ? 2. : 1.);
        if (n % 2 == 1)
            odd += strength * .25;
        else if (n % 4 == 2)
            even += strength * .5;
        else
            bars += strength * .5;
    }
    // A recurring four-pulse accent distinguishes a beat from its half-time
    // alias. Require intervening pulses, not just one spike per bar.
    const auto accent = std::min(odd, std::max(0., bars - std::max(odd, even)));
    // At slow tempos the same bar accent can recur every third beat of a
    // faster candidate. Discount it only if both intervening pulses repeat.
    const auto thirds =
        period >= 90.
            ? std::max(0., std::min(atLag(profile, period / 3.), atLag(profile, 2. * period / 3.)))
            : 0.;
    return sum / (kCycles + 1) + .75 * accent - .15 * thirds;
}

auto strongest(const Profile &profile, const Cancel &cancelled) -> Candidate
{
    Candidate best;
    for (int step = 1200; step <= 4000; ++step)
    {
        if (step % 128 == 0 && cancelled())
            return {};
        const auto bpm = step / 20.;
        const auto score = scoreAt(profile, bpm);
        if (score > best.score)
            best = {bpm, score};
    }
    return best;
}

auto related(double a, double b) -> bool
{
    const auto faster = std::max(a, b), slower = std::min(a, b);
    return faster - slower <= .65 || std::abs(faster - 2. * slower) <= .65;
}

auto supported(const Profile &combined, const std::array<Candidate, kSections> &parts,
               Candidate best) -> bool
{
    if (best.score < kMinScore)
        return false;
    int agreement{};
    for (const auto &part : parts)
    {
        if (part.score < kMinScore)
            continue;
        if (!related(best.bpm, part.bpm))
            return false;
        ++agreement;
    }
    if (agreement < 2)
        return false;
    for (int step = 1200; step <= 4000; ++step)
    {
        const auto bpm = step / 20.;
        if (std::abs(best.bpm - bpm) < 2.)
            continue;
        const auto margin = related(best.bpm, bpm) ? .002 : std::min(.025, .10 * best.score);
        if (scoreAt(combined, bpm) + margin < best.score)
            continue;
        // In an octave tie require independent support from the first lag.
        // An equally strong pulse every other beat is still ambiguous.
        if (!related(best.bpm, bpm) ||
            atLag(combined, 6000. / best.bpm) < atLag(combined, 6000. / bpm) + .04)
            return false;
    }
    return true;
}
// A syncopated pattern may repeat most clearly over a full bar. Search for a
// period shared across sections, so a single strong break cannot set the tempo.
auto patternScore(const Profile &profile, double bpm) -> double
{
    const auto period = 6000. / bpm;
    const auto beat = atLag(profile, period);
    const auto pair = atLag(profile, period * 2.);
    const auto bar = atLag(profile, period * 4.);
    const auto repeat = atLag(profile, period * 8.);
    return .2 * beat + .2 * pair + .35 * bar + .25 * repeat;
}
auto sharedPattern(const Profile &combined, const std::array<Profile, kSections> &sections,
                   const Cancel &cancelled) -> double
{
    Candidate best;
    std::array<Candidate, kSections> peaks{};
    for (int step = 1200; step <= 4000; ++step)
    {
        if (step % 128 == 0 && cancelled())
            return 0.;
        const double bpm = step / 20.;
        const auto score = patternScore(combined, bpm);
        if (score > best.score)
            best = {bpm, score};
        for (std::size_t i = 0; i < kSections; ++i)
        {
            const auto strength = patternScore(sections[i], bpm);
            if (strength > peaks[i].score)
                peaks[i] = {bpm, strength};
        }
    }
    if (best.score < .11)
        return 0.;
    unsigned agreement{};
    for (std::size_t i = 0; i < kSections; ++i)
    {
        const auto measured = patternScore(sections[i], best.bpm);
        if (measured > .085 && measured >= .85 * peaks[i].score)
            ++agreement;
        else if (peaks[i].score > .15 && measured < .55 * peaks[i].score &&
                 !related(best.bpm, peaks[i].bpm))
            return 0.;
    }
    if (agreement < 2)
        return 0.;
    const auto period = 6000. / best.bpm;
    if (atLag(combined, period * 4.) < .12 || atLag(combined, period * 8.) < .09 ||
        std::max(atLag(combined, period), atLag(combined, period * 2.)) < .045)
        return 0.;
    for (int step = 1200; step <= 4000; ++step)
    {
        const double bpm = step / 20.;
        if (std::abs(best.bpm - bpm) < 2.)
            continue;
        const auto margin = related(best.bpm, bpm) ? .006 : .015;
        if (patternScore(combined, bpm) + margin >= best.score)
            return 0.;
    }
    return best.bpm;
}

// Extend the winning period over many beats. This limits the timing error
// introduced by integer lag bins without fitting a phase to a changing track.
auto refineConsensus(std::span<const double> full, std::span<const double> bass, double bpm,
                     const Cancel &cancelled) -> double
{
    constexpr int cycles = 32;
    const auto centre = static_cast<std::size_t>(std::round(6000. * cycles / bpm));
    if (centre * 2 >= full.size())
        return bpm;
    std::array<double, 11> support{};
    int bands{};
    for (auto signal : {full, bass})
    {
        if (!active(signal))
            continue;
        ++bands;
        const auto mean =
            std::accumulate(signal.begin(), signal.end(), 0.) / static_cast<double>(signal.size());
        std::vector<double> values(signal.begin(), signal.end());
        for (auto &x : values)
            x -= mean;
        for (std::size_t i = 0; i < support.size(); ++i)
        {
            if (cancelled())
                return 0.;
            support[i] += similarity(values, centre - 5 + i);
        }
    }
    const auto peak = std::ranges::max_element(support);
    if (peak == support.begin() || peak + 1 == support.end() || *peak < kMinScore * bands)
        return bpm;
    const auto curve = 2. * *peak - peak[-1] - peak[1];
    if (curve <= 0.)
        return bpm;
    const auto delta =
        static_cast<double>(peak - support.begin()) - 5. + .5 * (peak[1] - peak[-1]) / curve;
    return std::clamp(6000. * cycles / (static_cast<double>(centre) + delta), 60., 200.);
}
} // namespace

auto consensusTempo(std::span<const double> full, std::span<const double> bass,
                    const std::function<bool()> &cancelled) -> double
{
    if (full.size() != bass.size() || full.size() < kSections * kMinSection || cancelled())
        return 0.;
    Profile combined{};
    std::array<Candidate, kSections> parts{};
    std::array<Profile, kSections> sections{};
    const auto valid = [](double v) { return std::isfinite(v) && v >= 0.; };
    if (!std::ranges::all_of(full, valid) || !std::ranges::all_of(bass, valid))
        return 0.;
    unsigned used{};
    for (std::size_t i = 0; i < kSections; ++i)
    {
        auto &profile = sections[i];
        const auto start = i * full.size() / kSections;
        const auto length = (i + 1) * full.size() / kSections - start;
        int bands{};
        for (const auto signal : {full.subspan(start, length), bass.subspan(start, length)})
        {
            if (!active(signal))
                continue;
            if (!addBand(profile, signal, cancelled))
                return 0.;
            ++bands;
        }
        if (!bands)
            continue;
        ++used;
        for (auto &value : profile)
            value /= bands;
        parts[i] = strongest(profile, cancelled);
        for (std::size_t j = 0; j < profile.size(); ++j)
            combined[j] += profile[j];
    }
    if (used < 2)
        return 0.;
    for (auto &value : combined)
        value /= used;
    const auto best = strongest(combined, cancelled);
    const auto bpm =
        supported(combined, parts, best) ? best.bpm : sharedPattern(combined, sections, cancelled);
    if (bpm <= 0. || cancelled())
        return 0.;
    // A shared harmonic across a tempo change can resemble a repeating bar.
    // Let a strong, unrelated local pulse veto that interpretation.
    for (std::size_t i = 0; i < kSections; ++i)
        if (parts[i].score >= kMinScore && !related(bpm, parts[i].bpm) &&
            (parts[i].score >= .30 || scoreAt(sections[i], bpm) < .70 * parts[i].score))
            return 0.;
    return refineConsensus(full, bass, bpm, cancelled);
}
} // namespace dj::wave
