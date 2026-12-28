#include "features/waveform/TrackPreparation.h"

#include "Spectrum.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>
#include <numeric>

namespace dj::wave
{
namespace
{
using spectrum::kWindow;
using spectrum::Spectrum;
using spectrum::transform;
constexpr std::size_t kStride = 4;
constexpr std::size_t kFrames = kWindow * kStride;
constexpr std::size_t kMinPeaksPerPass = 64;
constexpr double kTonic = 1.5;
auto addWindow(std::span<const float> channel, double rate, Chroma &total) -> bool
{
    Spectrum bins{};
    for (std::size_t i = 0; i < kWindow; ++i)
    {
        double sum{};
        for (std::size_t j = 0; j < kStride; ++j)
            sum += channel[i * kStride + j];
        const auto angle = 2. * std::numbers::pi * static_cast<double>(i) / (kWindow - 1);
        bins[i] = sum * (1. - std::cos(angle)) / (2. * kStride);
    }
    transform(bins);
    Chroma levels{};
    const double width = rate / kFrames;
    for (std::size_t i = 2; i < kWindow / 2 - 1; ++i)
    {
        const auto centre = std::abs(bins[i]);
        const auto before = std::abs(bins[i - 1]), after = std::abs(bins[i + 1]);
        if (centre < .02 || centre <= before || centre <= after)
            continue;
        const auto offset = .5 * (before - after) / (before + after - 2. * centre);
        const auto hz = (static_cast<double>(i) + offset) * width;
        if (hz < 55. || hz > 1900.)
            continue;
        const auto note = 69. + 12. * std::log2(hz / 440.);
        const auto nearest = std::round(note);
        const auto weight = 1. - std::abs(note - nearest);
        levels[static_cast<std::size_t>(nearest) % 12] += centre * weight * weight;
    }
    const auto energy = std::accumulate(levels.begin(), levels.end(), 0.);
    if (energy < 1.)
        return false;
    for (std::size_t i = 0; i < 12; ++i)
        total[i] += levels[i] / energy;
    return true;
}

using Votes = std::array<double, 24>;
struct Ranking
{
    int key{-1};
    double score{}, margin{};
    auto accepted() const -> int { return score >= 1.05 && margin >= .075 ? key : -1; }
};

auto rankKeys(const Chroma &values, const Votes &votes = {}, double tonicWeight = 0.) -> Ranking
{
    if (!std::ranges::all_of(values, [](double x) { return std::isfinite(x) && x >= 0.; }))
        return {};
    const auto sum = std::accumulate(values.begin(), values.end(), 0.);
    if (!std::isfinite(sum) || sum <= 0.)
        return {};
    // Remove the common noise floor before comparing a pitch distribution.
    const auto floor = *std::ranges::min_element(values);
    const auto contrast = sum - 12. * floor;
    if (contrast < .10 * sum)
        return {};
    // Diatonic templates favour the tonic, fifth and mode-defining third.
    constexpr Chroma major{5., -2., 1., -2., 3., 1., -2., 3.5, -2., 1., -2., .5};
    constexpr Chroma minor{5., -2., 1., 3., -2., 1., -2., 3.5, 1., -2., .5, -2.};
    const double strongest = *std::ranges::max_element(votes);
    double best{}, runner{};
    int key = -1;
    for (std::size_t candidate = 0; candidate < 24; ++candidate)
    {
        const auto &shape = candidate < 12 ? major : minor;
        double score{};
        for (std::size_t i = 0; i < 12; ++i)
            score += shape[i] * (values[(candidate + i) % 12] - floor) / contrast;
        score += tonicWeight * (values[candidate % 12] - floor) / contrast;
        if (strongest > 0.)
            score += .5 * votes[candidate] / strongest;
        if (score > best)
        {
            runner = best;
            best = score;
            key = static_cast<int>(candidate);
        }
        else
            runner = std::max(runner, score);
    }
    return {key, best, best - runner};
}

// Cross-check sparse estimates by combining a denser global distribution with support from
// independent local pitch profiles. Flat spectra and ties remain indeterminate.
auto resolveKey(const audio::Track &track, int initial, const std::function<bool()> &cancelled)
    -> int
{
    const auto frames = track.left.size();
    const auto count = std::min<std::size_t>(192, frames / kFrames);
    if (count <= 48)
        return initial;
    Chroma total{};
    std::array<Chroma, 4> sections{};
    Votes votes{};
    unsigned decisive{};
    for (std::size_t i = 0; i < count; ++i)
    {
        if (cancelled())
            return -1;
        const auto start = i * (frames - kFrames) / (count - 1);
        Chroma frame{};
        for (const auto *channel : {&track.left, &track.right})
            addWindow(std::span(*channel).subspan(start, kFrames), track.sampleRateHz, frame);
        for (std::size_t j = 0; j < total.size(); ++j)
        {
            total[j] += frame[j];
            sections[i * sections.size() / count][j] += frame[j];
        }
        const auto local = rankKeys(frame);
        if (local.key >= 0 && local.score > 1. && local.margin > .08)
        {
            votes[static_cast<std::size_t>(local.key)] += local.margin;
            ++decisive;
        }
    }
    if (decisive < 12)
        return initial < 0 ? sectionKey(sections) : initial;
    const auto global = rankKeys(total);
    if (initial >= 0)
    {
        if (global.accepted() < 0 || global.key == initial ||
            rankKeys(total, votes).key != global.key)
            return initial;
        const auto agree = std::ranges::count_if(sections, [&](const Chroma &section)
                                                 { return rankKeys(section).key == global.key; });
        return agree >= 3 ? global.key : initial;
    }
    if (global.accepted() >= 0)
        return global.key;
    const auto voted = global.score >= 1.05 ? rankKeys(total, votes).accepted() : -1;
    return voted >= 0 ? voted : sectionKey(sections);
}

auto supportsKey(const Chroma &pass, int key) -> bool
{
    const auto root = static_cast<std::size_t>(key % 12);
    const auto third = (root + (key < 12 ? 4U : 3U)) % 12;
    const auto local = rankKeys(pass);
    return std::accumulate(pass.begin(), pass.end(), 0.) >= kMinPeaksPerPass && local.key == key &&
           local.margin >= .04 && std::min({pass[root], pass[third], pass[(root + 7) % 12]}) >= 2.;
}

// Use a minimum hop of one quarter window to reduce sensitivity to onset
// placement. Check alternating windows separately across the whole track.
auto retryKey(const audio::Track &track, const std::function<bool()> &cancelled) -> int
{
    const auto range = track.left.size() - kFrames;
    std::array<Chroma, 768> windows{};
    const auto count = std::min(windows.size(), range / (kFrames / 4));
    if (count < 2 * kMinPeaksPerPass)
        return -1;
    for (std::size_t i = 0; i < count; ++i)
    {
        if (cancelled())
            return -1;
        const auto start = (2 * i + 1) * range / (2 * count);
        windows[i] =
            chromaWindow(std::span(track.left).subspan(start, kFrames),
                         std::span(track.right).subspan(start, kFrames), track.sampleRateHz);
    }
    return prominentKey(std::span(windows).first(count));
}

auto tonalKey(const audio::Track &track, const std::function<bool()> &cancelled) -> int
{
    const auto frames = track.left.size();
    const auto count = std::min<std::size_t>(48, frames / kFrames);
    if (count < 6)
        return -1;
    Chroma distribution{};
    unsigned valid{};
    for (std::size_t i = 0; i < count; ++i)
    {
        const auto start = i * (frames - kFrames) / (count - 1);
        for (const auto *channel : {&track.left, &track.right})
        {
            if (cancelled())
                return -1;
            if (addWindow(std::span(*channel).subspan(start, kFrames), track.sampleRateHz,
                          distribution))
                ++valid;
        }
    }
    if (cancelled())
        return -1;
    const auto key = valid >= 6 ? estimateKey(distribution) : -1;
    const auto resolved = resolveKey(track, key, cancelled);
    return resolved >= 0 || cancelled() ? resolved : retryKey(track, cancelled);
}

auto measureLevel(const audio::Track &track, library::Analysis &result,
                  const std::function<bool()> &cancelled) -> bool
{
    const auto window = static_cast<std::size_t>(track.sampleRateHz / 10.);
    double energy{};
    std::size_t included{};
    for (std::size_t start = 0; start < track.left.size(); start += window)
    {
        if (cancelled())
            return false;
        const auto end = std::min(start + window, track.left.size());
        double block{};
        for (std::size_t i = start; i < end; ++i)
        {
            const double l = track.left[i], r = track.right[i];
            if (!std::isfinite(l) || !std::isfinite(r))
                return false;
            result.peak = std::max({result.peak, std::abs(l), std::abs(r)});
            block += (l * l + r * r) * .5;
        }
        // Ignore quiet introductions and gaps below -50 dBFS RMS.
        if (block > 1.e-5 * static_cast<double>(end - start))
        {
            energy += block;
            included += end - start;
        }
    }
    if (included)
        result.rms = std::sqrt(energy / static_cast<double>(included));
    if (result.peak > 0.)
    {
        const auto target = result.rms > 0. ? -18. - 20. * std::log10(result.rms) : 0.;
        result.gainDb =
            std::clamp(std::min(target, -1. - 20. * std::log10(result.peak)), -120., 6.);
    }
    return true;
}
} // namespace

auto chromaWindow(std::span<const float> left, std::span<const float> right, double rate) -> Chroma
{
    Chroma levels{};
    if (left.size() >= kFrames && right.size() >= kFrames && (rate == 44100. || rate == 48000.))
    {
        addWindow(left, rate, levels);
        addWindow(right, rate, levels);
    }
    return levels;
}

// Require the same winner when giving a sustained tonic more weight. Agreement
// over separate quarters keeps a single loud passage from settling a close vote.
auto sectionKey(const std::array<Chroma, 4> &sections) -> int
{
    Chroma total{};
    for (const auto &section : sections)
        for (std::size_t i = 0; i < total.size(); ++i)
            total[i] += section[i];
    const auto global = rankKeys(total);
    const auto alternate = rankKeys(total, {}, kTonic);
    if (global.score < 1.05 || global.margin < .025 || global.key != alternate.key)
        return -1;
    int regular{}, weighted{};
    for (const auto &part : sections)
    {
        const auto a = rankKeys(part);
        const auto b = rankKeys(part, {}, kTonic);
        if (a.key == global.key && a.margin >= .02)
            ++regular;
        if (b.key == global.key && b.margin >= .04)
            ++weighted;
    }
    if ((weighted >= 3 && alternate.margin >= .075) ||
        (regular >= 3 && global.margin >= .05 && weighted >= 2 && alternate.margin >= .05))
        return global.key;
    return -1;
}

auto estimateKey(const Chroma &values) -> int { return rankKeys(values).accepted(); }

// Compare the most frequent peaks with a softer profile that also counts
// nearby contenders. Neither can resolve a tie in the underlying chroma.
auto prominentKey(std::span<const Chroma> windows) -> int
{
    Chroma raw{}, peaks{}, salience{};
    std::array<Chroma, 2> passes{};
    for (std::size_t i = 0; i < windows.size(); ++i)
    {
        const auto &frame = windows[i];
        if (!std::ranges::all_of(frame, [](double x) { return std::isfinite(x) && x >= 0.; }))
            return -1;
        std::transform(frame.begin(), frame.end(), raw.begin(), raw.begin(), std::plus<>{});
        const auto top = std::ranges::max_element(frame);
        // Require a unique peak at least 1.5 times the mean pitch energy.
        if (std::ranges::count(frame, *top) != 1 ||
            *top * 8. < std::accumulate(frame.begin(), frame.end(), 0.))
            continue;
        const auto peak = static_cast<std::size_t>(top - frame.begin());
        ++peaks[peak];
        ++passes[i % 2][peak];
        for (std::size_t j = 0; j < frame.size(); ++j)
        {
            const double x = frame[j] / *top;
            salience[j] += x * x * x * x;
        }
    }
    const auto key = estimateKey(peaks);
    const auto base = rankKeys(raw);
    const auto soft = rankKeys(salience, {}, kTonic);
    if (key < 0 || base.score < 1.05 || base.margin < .01 || soft.key != key || soft.margin < .05)
        return -1;
    return supportsKey(passes[0], key) && supportsKey(passes[1], key) ? key : -1;
}

auto prepareTrack(const audio::Track &track, const Waveform &wave,
                  const std::function<bool()> &cancelled) -> std::optional<library::Analysis>
{
    if (!wave.frameCount() || wave.frameCount() != track.left.size() ||
        track.left.size() != track.right.size() || track.sampleRateHz != wave.sampleRate() ||
        cancelled())
        return {};
    library::Analysis result;
    result.frames = static_cast<std::int64_t>(wave.frameCount());
    result.rate = static_cast<int>(wave.sampleRate());
    result.bpm100 = static_cast<int>(std::round(wave.bpm * 100.));
    result.pulseFrame = wave.pulseFrame;
    result.beatFrames = wave.beatFrames;
    result.firstBeatFrame = wave.firstBeatFrame;
    result.energy = wave.rhythmicEnergy();
    if (!measureLevel(track, result, cancelled))
        return {};
    if (result.rms > 0.)
    {
        result.key = tonalKey(track, cancelled);
        if (!cancelled())
            result.eqDb = adaptiveBalance(track, cancelled);
    }
    if (cancelled())
        return {};
    return result;
}

auto applyGain(audio::Track &track, double gainDb, const std::function<bool()> &cancelled) -> bool
{
    if (!std::isfinite(gainDb) || gainDb < -120. || gainDb > 6. || cancelled())
        return false;
    if (gainDb == 0.)
        return true;
    const auto gain = std::pow(10., gainDb / 20.);
    for (auto *channel : {&track.left, &track.right})
    {
        for (std::size_t i = 0; i < channel->size(); ++i)
        {
            if (i % 16384 == 0 && cancelled())
                return false;
            const auto value = (*channel)[i] * gain;
            if (!std::isfinite(value) || std::abs(value) > 1.)
                return false;
            (*channel)[i] = static_cast<float>(value);
        }
    }
    return true;
}
} // namespace dj::wave
