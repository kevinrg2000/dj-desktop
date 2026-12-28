#include "features/waveform/Waveform.h"
#include "features/waveform/TrackPreparation.h"

#include "audio/engine/Engine.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <numbers>
#include <numeric>
#include <optional>
#include <utility>

namespace dj::wave
{
namespace
{
constexpr int kEnvelopeHz = 100;
constexpr int kMinTempoLag = 30;
constexpr int kMaxTempoLag = 100;
constexpr std::size_t kTempoWindow = 60 * kEnvelopeHz;
constexpr std::size_t kMinTempoObservations = 12 * kEnvelopeHz;
constexpr std::size_t kCancelInterval = 256;

auto merge(Peaks a, Peaks b) noexcept -> Peaks
{
    return {std::min(a.leftMin, b.leftMin), std::max(a.leftMax, b.leftMax),
            std::min(a.rightMin, b.rightMin), std::max(a.rightMax, b.rightMax)};
}

auto envelope(std::span<const float> left, std::span<const float> right, std::size_t stride,
              const std::function<bool()> &cancelled, double cutoffHz = 0.) -> std::vector<double>
{
    const auto frames = left.size();
    std::vector<double> onsets;
    onsets.reserve(frames / stride);
    const auto alpha = 1. - std::exp(-2. * std::numbers::pi * cutoffHz /
                                     static_cast<double>(stride * kEnvelopeHz));
    double lowLeft{}, lowRight{};
    double previous = 0.0;
    for (std::size_t base = 0; base + stride <= frames; base += stride)
    {
        if (base % (stride * 64) == 0 && cancelled())
            return {};
        double energy = 0.0;
        for (std::size_t i = base; i < base + stride; ++i)
        {
            const auto a = static_cast<double>(left[i]);
            const auto b = static_cast<double>(right[i]);
            if (cutoffHz == 0.)
                energy += a * a + b * b;
            else
            {
                lowLeft += alpha * (a - lowLeft);
                lowRight += alpha * (b - lowRight);
                energy += lowLeft * lowLeft + lowRight * lowRight;
            }
        }
        const auto level = std::log1p(32.0 * std::sqrt(energy / static_cast<double>(2 * stride)));
        onsets.push_back(std::max(0.0, level - previous));
        previous = level;
    }
    return onsets;
}

// A filtered estimate can recover the pulse but does not establish the metre.
void recoverPulse(Waveform &result, std::span<const float> left, std::span<const float> right,
                  const std::function<bool()> &cancelled)
{
    const auto rate = static_cast<int>(result.sampleRate());
    const auto stride = static_cast<std::size_t>(rate) / kEnvelopeHz;
    const auto broad = envelope(left, right, stride, cancelled, 180.);
    const auto bpm = tempoFromActivity(broad, cancelled);
    if (bpm == 0. || cancelled())
        return;
    const auto bass = envelope(left, right, stride, cancelled, 90.);
    const auto second = tempoFromActivity(bass, cancelled);
    if (std::abs(bpm - second) > .025 || cancelled())
        return;
    const auto tempo = (bpm + second) * .5;
    const auto a = gridFromActivity(broad, tempo, rate, cancelled).pulse;
    const auto b = gridFromActivity(bass, tempo, rate, cancelled).pulse;
    if (!a || !b)
        return;
    const auto error = std::remainder(static_cast<double>(*a - *b), 60. * rate / tempo);
    if (std::abs(error) <= .02 * rate)
    {
        result.bpm = tempo;
        result.pulseFrame = a;
    }
}

auto correlation(std::span<const double> values, std::size_t lag) -> double
{
    double sum = 0.0, early = 0.0, late = 0.0;
    for (std::size_t i = lag; i < values.size(); ++i)
    {
        const auto a = values[i - lag];
        const auto b = values[i];
        sum += a * b;
        early += a * a;
        late += b * b;
    }
    return early > 0.0 && late > 0.0 ? sum / std::sqrt(early * late) : 0.0;
}

// For a consecutive sequence of isolated peaks, constrain the period with
// every pair. Each observed separation has at most one bin of rounding error.
// An extra or missing peak makes the fit invalid and leaves the correlation path.
auto regularPeriod(std::span<const double> values, int lag, const std::function<bool()> &cancelled)
    -> std::optional<double>
{
    constexpr auto kMaxEvents = kTempoWindow / kMinTempoLag + 1;
    std::array<double, kMaxEvents> peaks{};
    std::size_t count{};
    double lower = kMinTempoLag, upper = kMaxTempoLag;
    for (std::size_t i = 0; i < values.size(); ++i)
    {
        if (i % kCancelInterval == 0 && cancelled())
            return 0.;
        if (values[i] < .05 || (i && values[i] <= values[i - 1]) ||
            (i + 1 < values.size() && values[i] < values[i + 1]))
            continue;
        const double at = static_cast<double>(i);
        if (count == peaks.size() || (count && lag && std::abs(at - peaks[count - 1] - lag) > 1.5))
            return {};
        for (std::size_t j = 0; j < count; ++j)
        {
            const auto cycles = static_cast<double>(count - j);
            lower = std::max(lower, (at - peaks[j] - 1) / cycles);
            upper = std::min(upper, (at - peaks[j] + 1) / cycles);
        }
        if (lower > upper)
            return {};
        peaks[count++] = at;
    }
    if (count < 8)
        return {};
    // Do not claim an unambiguous tempo from too few observations.
    const double slow = 6000. / upper, fast = 6000. / lower;
    return fast - slow > .2 ? 0. : (slow + fast) * .5;
}
// Measure several cycles to make the 10 ms observation interval a smaller
// fraction of the period. Each search remains local to the preceding estimate.
auto refine(std::span<const double> onsets, int lag, const std::function<bool()> &cancelled)
    -> double
{
    double period = lag;
    for (int cycles = 1; cycles <= 32 && cycles * period < static_cast<double>(onsets.size()) * .6;
         cycles *= 2)
    {
        if (cancelled())
            return 0;
        const int centre = static_cast<int>(std::round(period * cycles));
        std::array<double, 7> values{};
        for (std::size_t i = 0; i < values.size(); ++i)
            values[i] = std::max(0., correlation(onsets, static_cast<std::size_t>(centre - 3) + i));
        const auto peak = std::max_element(values.begin() + 1, values.end() - 1);
        if (*peak < .3)
            continue;
        const auto weight = peak[-1] + *peak + peak[1];
        const auto shift = (peak[1] - peak[-1]) / weight;
        const auto distance = static_cast<double>(peak - values.begin()) - 3.0 + shift;
        period = (centre + distance) / cycles;
    }
    if (period < kMinTempoLag - .05 || period > kMaxTempoLag + .05)
        return 0;
    return std::clamp(60.0 * kEnvelopeHz / period, 60., 200.);
}
auto estimateTempo(std::span<const double> activity, const std::function<bool()> &cancelled)
    -> double
{
    std::vector<double> onsets(activity.begin(), activity.end());
    if (onsets.size() < kMinTempoObservations ||
        std::count_if(onsets.begin(), onsets.end(), [](double value) { return value > 0.08; }) < 8)
        return 0.0;
    const auto mean =
        std::accumulate(onsets.begin(), onsets.end(), 0.0) / static_cast<double>(onsets.size());
    for (auto &value : onsets)
        value -= mean;

    int bestLag = 0;
    double best = 0.0, runnerUp = 0.0;
    std::array<double, kMaxTempoLag + 2> scores{};
    for (int lag = kMinTempoLag - 1; lag <= kMaxTempoLag + 1; ++lag)
    {
        if (cancelled())
            return 0.0;
        scores[static_cast<std::size_t>(lag)] = correlation(onsets, static_cast<std::size_t>(lag));
    }
    for (int lag = kMinTempoLag; lag <= kMaxTempoLag; ++lag)
    {
        const auto index = static_cast<std::size_t>(lag);
        const auto peak = scores[index];
        if (peak <= scores[index - 1] || peak < scores[index + 1])
            continue;
        // Adjacent bins share a fractional period. Compare their combined
        // support so a sharper half-time peak cannot win by rounding alone.
        const auto score = peak + std::max(0., std::max(scores[index - 1], scores[index + 1]));
        if (score > best)
        {
            runnerUp = best;
            best = score;
            bestLag = lag;
        }
        else
            runnerUp = std::max(runnerUp, score);
    }
    // Similar peaks at several tempos are ambiguous, particularly at half/double time.
    if (best < 0.38)
        return 0.0;
    if (best - runnerUp < 0.06)
    {
        // Resolve a half-time tie only for consecutive isolated onsets with a stable
        // four-beat accent. The reference frame rate only scales unused frame indices.
        const auto fitted = regularPeriod(onsets, 0, cancelled);
        if (!fitted || *fitted <= 0)
            return 0.0;
        const auto period = 6000. / *fitted;
        if (std::abs(period - bestLag) > 1. && std::abs(2. * period - bestLag) > 1.)
            return 0.0;
        return gridFromActivity(activity, *fitted, 48000, cancelled).downbeat ? *fitted : 0.;
    }
    if (const auto fitted = regularPeriod(onsets, bestLag, cancelled))
        return *fitted;
    return refine(onsets, bestLag, cancelled);
}
} // namespace

auto tempoFromActivity(std::span<const double> activity, const std::function<bool()> &cancelled)
    -> double
{
    if (activity.size() < kMinTempoObservations || cancelled())
        return 0;
    const auto length = std::min(kTempoWindow, activity.size());
    const auto last = activity.size() - length;
    const auto count = last == 0 ? 1U : last < kTempoWindow ? 2U : 3U;
    double sum{};
    unsigned found{};
    for (unsigned i = 0; i < count; ++i)
    {
        const auto start = i == 0 ? 0 : i == count - 1 ? last : last / 2;
        const auto window = activity.subspan(start, length);
        if (cancelled() ||
            !std::ranges::all_of(window, [](double v) { return std::isfinite(v) && v >= 0; }))
            return 0;
        const double estimate = estimateTempo(window, cancelled);
        if (estimate == 0)
            continue;
        if (found && std::abs(estimate - sum / found) > .5)
            return 0;
        sum += estimate;
        ++found;
    }
    return found && !cancelled() ? sum / found : 0;
}

auto Waveform::range(std::size_t begin, std::size_t end) const noexcept -> Peaks
{
    end = std::min(end, frames);
    if (begin >= end || levels.empty())
        return {};
    auto first = begin / kFramesPerBin;
    const auto last = (end + kFramesPerBin - 1) / kFramesPerBin;
    auto result = levels.front()[first];
    while (first < last)
    {
        const auto available = static_cast<std::size_t>(std::bit_width(last - first) - 1);
        const auto alignment =
            first == 0 ? available : static_cast<std::size_t>(std::countr_zero(first));
        const auto level = std::min(available, alignment);
        result = merge(result, levels[level][first >> level]);
        first += std::size_t{1} << level;
    }
    return result;
}

auto Waveform::rms(std::size_t begin, std::size_t end) const noexcept -> float
{
    end = std::min(end, frames);
    if (begin >= end || energyPrefix.empty())
        return 0.F;
    const auto prefixAt = [this](std::size_t frame)
    {
        const auto block = std::min(frame / energyBlockFrames, energyPrefix.size() - 2);
        const auto start = block * energyBlockFrames;
        const auto width = std::min(frames - start, energyBlockFrames);
        const auto fraction = static_cast<double>(frame - start) / static_cast<double>(width);
        return std::lerp(energyPrefix[block], energyPrefix[block + 1], fraction);
    };
    const auto mean = (prefixAt(end) - prefixAt(begin)) / static_cast<double>(end - begin);
    return static_cast<float>(std::sqrt(std::max(0., mean)));
}

auto analyze(std::span<const float> left, std::span<const float> right, double sampleRateHz,
             const std::function<bool()> &cancelled, double knownBpm,
             const library::Analysis *cached) -> std::shared_ptr<const Waveform>
{
    if (left.empty() || left.size() != right.size() || left.size() > audio::kMaxTrackFrames ||
        (sampleRateHz != 44100.0 && sampleRateHz != 48000.0) || cancelled())
        return {};
    auto output = std::make_shared<Waveform>();
    output->frames = left.size();
    output->rate = sampleRateHz;
    auto &base = output->levels.emplace_back();
    const auto bins = (left.size() + Waveform::kFramesPerBin - 1) / Waveform::kFramesPerBin;
    constexpr std::size_t kMaxEnergyBlocks = 8192, kMinBinsPerEnergyBlock = 4;
    const auto energyBins = std::max(kMinBinsPerEnergyBlock, (bins - 1) / kMaxEnergyBlocks + 1);
    output->energyBlockFrames = energyBins * Waveform::kFramesPerBin;
    output->energyPrefix.resize((bins - 1) / energyBins + 2);
    double energy{};
    base.reserve(bins);
    for (std::size_t bin = 0; bin < bins; ++bin)
    {
        if (bin % kCancelInterval == 0 && cancelled())
            return {};
        const auto first = bin * Waveform::kFramesPerBin;
        const auto end = std::min(left.size(), first + Waveform::kFramesPerBin);
        Peaks peak{left[first], left[first], right[first], right[first]};
        for (std::size_t i = first; i < end; ++i)
        {
            if (!std::isfinite(left[i]) || !std::isfinite(right[i]))
                return {};
            peak = merge(peak, {left[i], left[i], right[i], right[i]});
            const double l = left[i], r = right[i];
            energy += (l * l + r * r) * .5;
        }
        base.push_back(peak);
        if ((bin + 1) % energyBins == 0 || bin + 1 == bins)
            output->energyPrefix[bin / energyBins + 1] = energy;
    }
    while (output->levels.back().size() > 1)
    {
        const auto &previous = output->levels.back();
        std::vector<Peaks> next;
        next.reserve((previous.size() + 1) / 2);
        for (std::size_t i = 0; i < previous.size(); i += 2)
        {
            if (i % kCancelInterval == 0 && cancelled())
                return {};
            next.push_back(i + 1 < previous.size() ? merge(previous[i], previous[i + 1])
                                                   : previous[i]);
        }
        output->levels.push_back(std::move(next));
    }
    if (!output->measureBands(left, right, cancelled))
        return {};
    if (cached && cached->rate == sampleRateHz &&
        cached->frames == static_cast<std::int64_t>(left.size()))
    {
        output->bpm = cached->bpm100 / 100.;
        output->pulseFrame = cached->pulseFrame;
        output->beatFrames = cached->beatFrames;
        output->firstBeatFrame = cached->firstBeatFrame;
        return cancelled() ? nullptr : output;
    }
    const auto stride = static_cast<std::size_t>(sampleRateHz) / kEnvelopeHz;
    const auto activity = envelope(left, right, stride, cancelled);
    if (cancelled())
        return {};
    output->bpm =
        knownBpm >= 60 && knownBpm <= 200 ? knownBpm : tempoFromActivity(activity, cancelled);
    const auto rate = static_cast<int>(sampleRateHz);
    if (output->bpm == 0. && activity.size() >= kMinTempoObservations && !cancelled())
        recoverPulse(*output, left, right, cancelled);
    Meter meter{};
    if (knownBpm == 0. && activity.size() >= 3 * kMinTempoObservations && !cancelled())
    {
        const auto bass = envelope(left, right, stride, cancelled, 140.);
        meter = meterFromActivity(activity, bass, output->bpm, rate, cancelled);
        if (meter.bpm == 0. && output->bpm == 0. && !cancelled())
            meter = percussionMeter(left, right, rate, cancelled, activity);
        if (meter.bpm > 0.)
        {
            if (meter.grid.pulse || output->bpm != meter.bpm)
                output->pulseFrame = meter.grid.pulse;
            output->bpm = meter.bpm;
            output->firstBeatFrame = meter.grid.downbeat;
        }
    }
    if (!meter.tempoOnly && !output->firstBeatFrame && output->bpm > 0. && !cancelled())
    {
        const auto grid = gridFromActivity(activity, output->bpm, rate, cancelled);
        if (!output->pulseFrame || (meter.bpm == 0. && grid.downbeat))
            output->pulseFrame = grid.pulse;
        if (meter.bpm == 0.)
            output->firstBeatFrame = grid.downbeat;
        if (!meter.conflicting && knownBpm == 0. && output->pulseFrame && !output->firstBeatFrame)
            output->firstBeatFrame = harmonicBar(left, right, *output, cancelled);
    }
    if (!output->firstBeatFrame && meter.fasterPulse && !cancelled())
    {
        const auto oldBpm = std::exchange(output->bpm, meter.fasterBpm);
        const auto oldPulse = std::exchange(output->pulseFrame, meter.fasterPulse);
        output->firstBeatFrame = harmonicBar(left, right, *output, cancelled);
        if (!output->firstBeatFrame)
        {
            output->bpm = oldBpm;
            output->pulseFrame = oldPulse;
        }
    }
    if (knownBpm == 0. && output->bpm > 0. && !output->firstBeatFrame && !cancelled())
        completeGrid(left, right, *output, meter.conflicting, cancelled);
    return cancelled() ? nullptr : output;
}
} // namespace dj::wave
