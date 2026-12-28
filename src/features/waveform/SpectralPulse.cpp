#include "features/waveform/Spectrum.h"
#include "features/waveform/TrackPreparation.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace dj::wave
{
namespace
{
constexpr std::size_t kSize = 512;
constexpr std::size_t kHopsPerSecond = 200;
using Samples = std::span<const float>;
using Frame = std::array<std::complex<double>, kSize>;

struct Flux
{
    std::array<double, kSize / 2> previous{};
    std::array<double, kSize> window{};

    Flux()
    {
        for (std::size_t i = 0; i < kSize; ++i)
            window[i] = .5 - .5 * std::cos(2. * std::numbers::pi * static_cast<double>(i) / kSize);
    }

    // Pack the two channels into one transform. Mirror bins recover the
    // combined power without losing attacks present only in the stereo side.
    auto measure(Samples left, Samples right) -> std::array<double, 2>
    {
        Frame bins;
        for (std::size_t i = 0; i < kSize; ++i)
        {
            const auto j = 2 * i;
            bins[i] = std::complex<double>{left[j] + left[j + 1], right[j] + right[j + 1]} *
                      (.5 * window[i]);
        }
        spectrum::transform(bins);
        std::array<double, 2> rises{};
        for (std::size_t i = 6; i < kSize / 2; ++i)
        {
            const auto power = .25 * (std::norm(bins[i]) + std::norm(bins[kSize - i]));
            const auto level = std::log1p(4. * std::sqrt(power));
            rises[i < 40 ? 0 : 1] += std::max(0., level - previous[i]);
            previous[i] = level;
        }
        for (auto &rise : rises)
            rise = rise * rise * rise;
        return rises;
    }
};
auto measurePulse(Samples left, Samples right, const Waveform &wave,
                  const std::function<bool()> &cancelled, std::vector<std::int64_t> *path)
    -> std::optional<std::int64_t>
{
    if (wave.pulseFrame || wave.firstBeatFrame || left.size() != right.size() ||
        left.size() != wave.frameCount() || !std::isfinite(wave.bpm) || wave.bpm < 60. ||
        wave.bpm > 200. || (wave.sampleRate() != 44100. && wave.sampleRate() != 48000.) ||
        cancelled())
        return {};
    const auto rate = static_cast<std::size_t>(wave.sampleRate());
    const auto hops = left.size() * kHopsPerSecond / rate;
    if (hops < 36 * kHopsPerSecond)
        return {};
    Flux flux;
    std::vector<double> mid(hops), high(hops);
    bool primed{};
    for (std::size_t i = 0; i < hops; ++i)
    {
        if (i % 32 == 0 && cancelled())
            return {};
        // Absolute centres avoid a half-sample error per hop at 44.1 kHz.
        const auto at = i * rate / kHopsPerSecond;
        if (at < kSize || at + kSize > left.size())
            continue;
        const auto rises =
            flux.measure(left.subspan(at - kSize, 2 * kSize), right.subspan(at - kSize, 2 * kSize));
        if (primed)
        {
            mid[i] = rises[0];
            high[i] = rises[1];
        }
        primed = true;
    }
    const auto phase = fluxPhase(mid, high, wave.bpm, cancelled);
    if (phase && !stableFluxTempo(mid, high, wave.bpm, cancelled))
        return {};
    if (!phase && path && !cancelled())
    {
        *path = beatPath(mid, high, wave.bpm, static_cast<int>(rate), cancelled);
        if (!path->empty())
            return path->front();
    }
    return phase ? std::optional<std::int64_t>{std::llround(*phase * wave.sampleRate())}
                 : std::nullopt;
}

auto patternBar(Samples left, Samples right, const Waveform &wave,
                const std::function<bool()> &cancelled) -> std::optional<std::int64_t>
{
    std::vector<std::int64_t> uniform;
    if (wave.beatFrames.empty())
        for (std::size_t i = 0; i <= wave.completeBars() * 4; ++i)
            uniform.push_back(wave.beatFrame(i));
    const auto offset =
        patternOffset(left, right, wave.beatFrames.empty() ? uniform : wave.beatFrames, cancelled);
    if (!offset)
        return {};
    return wave.beatFrame(static_cast<std::size_t>(*offset));
}
} // namespace

auto spectralPulse(Samples left, Samples right, const Waveform &wave,
                   const std::function<bool()> &cancelled) -> std::optional<std::int64_t>
{
    return measurePulse(left, right, wave, cancelled, nullptr);
}

void completeGrid(Samples left, Samples right, Waveform &wave, bool conflictingAccents,
                  const std::function<bool()> &cancelled)
{
    if (wave.firstBeatFrame || cancelled())
        return;
    const bool recovered = !wave.pulseFrame;
    if (recovered)
        wave.pulseFrame = measurePulse(left, right, wave, cancelled, &wave.beatFrames);
    if (!wave.pulseFrame || cancelled())
        return;

    // The original pass already measured harmony for established pulses,
    // except where competing loud accents made the bar ambiguous.
    const auto harmonic =
        recovered || conflictingAccents ? harmonicBar(left, right, wave, cancelled) : std::nullopt;
    const auto phrase = phraseBar(left, right, wave, cancelled);
    if (cancelled())
        return;
    wave.firstBeatFrame = agreedBar(harmonic, phrase, conflictingAccents);
    if (wave.firstBeatFrame)
        return;
    const auto pattern = patternBar(left, right, wave, cancelled);
    // A conflicting accent requires an independent vote for the exact same beat.
    if (pattern &&
        ((!conflictingAccents && !harmonic && !phrase) || pattern == harmonic || pattern == phrase))
        wave.firstBeatFrame = pattern;
}
} // namespace dj::wave
