#pragma once
#include "audio/engine/Engine.h"
#include "domain/TrackAnalysis.h"
#include "features/waveform/Waveform.h"

#include <array>

namespace dj::wave
{
using Chroma = std::array<double, 12>;
// Summarise spectral changes without using the absolute tonality as a clock.
[[nodiscard]] auto chromaWindow(std::span<const float> left, std::span<const float> right,
                                double rate) -> Chroma;
[[nodiscard]] auto barOffset(std::span<const Chroma> observations) -> std::optional<int>;
[[nodiscard]] auto harmonicBar(std::span<const float> left, std::span<const float> right,
                               const Waveform &, const std::function<bool()> &cancelled)
    -> std::optional<std::int64_t>;
[[nodiscard]] auto phraseBar(std::span<const float> left, std::span<const float> right,
                             const Waveform &, const std::function<bool()> &cancelled)
    -> std::optional<std::int64_t>;
// Seconds from source frame zero. Both flux bands have a fixed 5 ms hop.
[[nodiscard]] auto fluxPhase(std::span<const double> mid, std::span<const double> high, double bpm,
                             const std::function<bool()> &cancelled) -> std::optional<double>;
[[nodiscard]] auto stableFluxTempo(std::span<const double> mid, std::span<const double> high,
                                   double bpm, const std::function<bool()> &cancelled) -> bool;
[[nodiscard]] auto beatPath(std::span<const double> mid, std::span<const double> high, double bpm,
                            int rate, const std::function<bool()> &cancelled)
    -> std::vector<std::int64_t>;
[[nodiscard]] auto patternOffset(std::span<const float> left, std::span<const float> right,
                                 std::span<const std::int64_t> beats,
                                 const std::function<bool()> &cancelled) -> std::optional<int>;
[[nodiscard]] auto spectralPulse(std::span<const float> left, std::span<const float> right,
                                 const Waveform &, const std::function<bool()> &cancelled)
    -> std::optional<std::int64_t>;
// Conflicting transient accents require two independent bar estimates.
// Both use the same frame origin and exact hundredth-BPM lattice.
[[nodiscard]] inline auto agreedBar(std::optional<std::int64_t> harmonic,
                                    std::optional<std::int64_t> phrase, bool conflictingAccents)
    -> std::optional<std::int64_t>
{
    if ((conflictingAccents || (harmonic && phrase)) && harmonic != phrase)
        return {};
    return harmonic ? harmonic : phrase;
}
void completeGrid(std::span<const float> left, std::span<const float> right, Waveform &,
                  bool conflictingAccents, const std::function<bool()> &cancelled);
[[nodiscard]] auto sectionKey(const std::array<Chroma, 4> &) -> int;
[[nodiscard]] auto prominentKey(std::span<const Chroma> windows) -> int;
[[nodiscard]] auto estimateKey(const Chroma &) -> int;
[[nodiscard]] auto adaptiveBalance(const audio::Track &, const std::function<bool()> &cancelled)
    -> std::optional<std::array<double, 3>>;
[[nodiscard]] auto prepareTrack(const audio::Track &, const Waveform &,
                                const std::function<bool()> &) -> std::optional<library::Analysis>;
[[nodiscard]] auto applyGain(audio::Track &, double gainDb, const std::function<bool()> &) -> bool;
} // namespace dj::wave
