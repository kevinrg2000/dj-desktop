#pragma once

#include "domain/TrackAnalysis.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace dj::wave
{
struct Peaks
{
    float leftMin{}, leftMax{}, rightMin{}, rightMax{};
};

// Positive onset strengths at 100 observations per second, independent of PCM rate.
// Returns zero for insufficient evidence, cancellation or conflicting windows.
[[nodiscard]] auto tempoFromActivity(std::span<const double> activity,
                                     const std::function<bool()> &cancelled) -> double;

// Secondary estimate from two onset bands observed at 100 Hz. Never infers a downbeat.
[[nodiscard]] auto consensusTempo(std::span<const double> full, std::span<const double> bass,
                                  const std::function<bool()> &cancelled) -> double;

// Frames in the source. A stable pulse does not by itself establish a downbeat.
struct PulseGrid
{
    std::optional<std::int64_t> pulse, downbeat;
};
[[nodiscard]] auto gridFromActivity(std::span<const double> activity, double bpm, int rate,
                                    const std::function<bool()> &cancelled) -> PulseGrid;

struct Meter
{
    double bpm{};
    PulseGrid grid;
    // A strong subdivision still needs a bar boundary before changing tempo.
    double fasterBpm{};
    std::optional<std::int64_t> fasterPulse{};
    bool conflicting{}, tempoOnly{};
};

[[nodiscard]] auto meterFromActivity(std::span<const double> full, std::span<const double> bass,
                                     double initial, int rate,
                                     const std::function<bool()> &cancelled) -> Meter;

// Last resort for syncopated material. Validate the periodicities in each third.
[[nodiscard]] auto spectralMeter(std::span<const double> full, std::span<const double> high,
                                 int rate, const std::function<bool()> &cancelled) -> Meter;

[[nodiscard]] auto percussionMeter(std::span<const float> left, std::span<const float> right,
                                   int rate, const std::function<bool()> &cancelled,
                                   std::span<const double> full = {}) -> Meter;

class Waveform final
{
  public:
    static constexpr std::size_t kFramesPerBin = 64;
    double bpm{};
    std::optional<std::int64_t> firstBeatFrame, pulseFrame;
    std::vector<std::int64_t> beatFrames{};
    [[nodiscard]] auto beatFrame(std::size_t index) const -> std::int64_t;
    [[nodiscard]] auto completeBars() const -> std::size_t;
    [[nodiscard]] auto pulseAtTempo(int bpm100) const -> std::optional<std::int64_t>;

    [[nodiscard]] auto frameCount() const noexcept -> std::size_t { return frames; }
    [[nodiscard]] auto sampleRate() const noexcept -> double { return rate; }
    // Aggregates all base bins intersecting the requested half-open frame range.
    [[nodiscard]] auto range(std::size_t begin, std::size_t end) const noexcept -> Peaks;
    // RMS over a half-open frame range. -1 combines stereo; partial blocks use their mean.
    [[nodiscard]] auto rms(std::size_t begin, std::size_t end, int channel = -1) const noexcept
        -> float;
    [[nodiscard]] auto displayReference() const noexcept -> float { return displayLevel; }

    // Normalized low, mid and high power. -1 combines both channels without phase cancellation.
    [[nodiscard]] auto bands(std::size_t begin, std::size_t end, int channel = -1) const noexcept
        -> std::array<float, 3>;
    [[nodiscard]] auto rhythmicEnergy() const noexcept -> std::optional<double>
    {
        return activityScore;
    }

  private:
    auto measureBands(std::span<const float>, std::span<const float>, const std::function<bool()> &)
        -> bool;
    std::vector<std::array<double, 6>> bandPrefix;
    std::optional<double> activityScore{};
    friend auto analyze(std::span<const float>, std::span<const float>, double,
                        const std::function<bool()> &, double, const library::Analysis *)
        -> std::shared_ptr<const Waveform>;
    std::vector<std::vector<Peaks>> levels;
    std::vector<std::array<double, 2>> energyPrefix;
    float displayLevel{1.F};
    std::size_t energyBlockFrames{};
    std::size_t frames{};
    double rate{};
};

[[nodiscard]] auto analyze(std::span<const float> left, std::span<const float> right,
                           double sampleRateHz, const std::function<bool()> &cancelled,
                           double knownBpm = 0.0, const library::Analysis *cached = nullptr)
    -> std::shared_ptr<const Waveform>;
} // namespace dj::wave
