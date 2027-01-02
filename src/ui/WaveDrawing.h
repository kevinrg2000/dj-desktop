#pragma once

#include "app/DeckLayout.h"
#include "domain/BeatGrid.h"
#include "infrastructure/TrackMemory.h"
#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cstdint>
#include <optional>

namespace dj::wave
{
class Waveform;
}

namespace dj::app
{
struct TrackInfo;
struct DeckControls;
} // namespace dj::app

namespace dj::ui::waveDrawing
{
inline constexpr float kOverviewPeakFraction = .82F;
inline constexpr float kSeparateChannelHeight = 36.0F;
inline constexpr float kBeatLabelHeight = 12.0F;
inline constexpr float kPulseStripHeight = 10.0F;
inline constexpr float kTimeTickHeight = 12.0F;
inline constexpr int kMinPlaybackSeconds = 1;
inline constexpr int kMaxPlaybackSeconds = 64;

struct Markers
{
    std::array<std::optional<double>, 8> cues{};
    double loopStart{}, loopEnd{};
    std::optional<std::pair<double, double>> savedLoop{};
    std::array<std::optional<io::NamedLoop>, io::TrackMarks::kNamedLoopCount> namedLoops{};
    std::optional<double> entry{}, exit{};
    double sampleRate{};
    auto operator==(const Markers &) const -> bool = default;
};

enum class Channels
{
    automatic,
    combined,
    separate
};

struct Window
{
    double start{}, span{};
    float heightScale{1.F};
    Channels channels{Channels::automatic};
    bool bands{}, savedLoops{true};
};

struct Detail
{
    const wave::Waveform &waveform;
    const grid::BeatGrid &grid;
    const Markers &marks;
    Window view;
    juce::Rectangle<float> bounds;
    juce::Colour ink;
    double duration{};
    bool mono{}, pulseStrip{};
    int playbackSeconds{};
};

auto speedForTrack(const app::DeckControls *, std::uint64_t generation) -> double;
auto at(juce::Rectangle<float>, Window, double seconds) -> float;
auto gridWindow(const wave::Waveform &, Window) -> grid::FrameWindow;
auto secondsText(double seconds, bool tenths = true) -> juce::String;
auto trackMarkers(const app::TrackInfo &, const app::DeckControls *) -> Markers;
auto combinesChannels(Channels, float height) -> bool;
void detail(juce::Graphics &, const Detail &);
void peaks(juce::Graphics &, const wave::Waveform &, juce::Rectangle<float>, Window, bool mono,
           std::optional<juce::Colour> detailInk = {});
void beats(juce::Graphics &, juce::Rectangle<float>, Window, const grid::BeatGrid &,
           const wave::Waveform &, juce::Colour, bool compact = false);
void barLines(juce::Graphics &, juce::Rectangle<float>, Window, const grid::BeatGrid &,
              const wave::Waveform &, bool overview);
enum class Guide
{
    none,
    tempo,
    pulse,
    bar
};
struct Light
{
    int beat{};
    Guide guide{};
    auto operator==(const Light &) const -> bool = default;
};
void rhythmLines(juce::Graphics &, juce::Rectangle<float>, Window, const grid::BeatGrid &,
                 const wave::Waveform &, juce::Colour, bool overview);
auto beatAt(const grid::BeatGrid &, const wave::Waveform &, double seconds) -> Light;
void beatLights(juce::Graphics &, juce::Rectangle<int>, const std::array<int, 2> &, bool compact,
                std::array<Guide, 2> guides = {Guide::bar, Guide::bar}, app::DeckColours pair = {});
void markers(juce::Graphics &, juce::Rectangle<float>, const Markers &, Window, juce::Colour,
             std::optional<float> cursor = {}, bool overview = false);
auto referenceHelp(const Markers &, double seconds, double tolerance) -> juce::String;
auto bandColumn(juce::Graphics &, juce::Colour, int x, float top, float bottom, float origin,
                const std::array<float, 3> &fractions, float relativeRms) -> bool;
void timeTicks(juce::Graphics &, juce::Rectangle<float>, Window, double duration,
               int playbackSeconds = 0);
void playhead(juce::Graphics &, juce::Rectangle<float>, float x, bool flag = false);
} // namespace dj::ui::waveDrawing
