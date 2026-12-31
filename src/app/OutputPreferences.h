#pragma once
#include "DeckLayout.h"

#include <juce_core/juce_core.h>

namespace dj::audio
{
class StereoOutput;
enum class CrossfaderCurve;
struct OutputSettings;
} // namespace dj::audio

namespace dj::app
{
// Message thread only. A null file disables persistence for injected backends.
class OutputPreferences final
{
  public:
    explicit OutputPreferences(const juce::File &target) : file(target) {}
    static auto location() -> juce::File;
    [[nodiscard]] auto waveOptions() const -> WaveOptions;
    [[nodiscard]] auto saveWaveOptions(WaveOptions) const -> bool;
    [[nodiscard]] auto deckLayout() const -> DeckLayout;
    [[nodiscard]] auto saveDeckLayout(DeckLayout) const -> bool;
    [[nodiscard]] auto deckColours() const -> DeckColours;
    [[nodiscard]] auto saveDeckColours(DeckColours) const -> bool;
    [[nodiscard]] auto curve() const -> audio::CrossfaderCurve;
    [[nodiscard]] auto saveCurve(audio::CrossfaderCurve) const -> bool;
    [[nodiscard]] auto preferFileAnalysis() const -> bool;
    [[nodiscard]] auto saveAnalysisSource(bool enabled) const -> bool;
    [[nodiscard]] auto adaptiveEq() const -> bool;
    [[nodiscard]] auto saveEq(bool enabled) const -> bool;
    [[nodiscard]] auto restore(audio::StereoOutput &output) const -> juce::String;
    [[nodiscard]] auto save(audio::StereoOutput &output, const audio::OutputSettings &choice) const
        -> juce::String;

  private:
    juce::File file;
};
} // namespace dj::app
