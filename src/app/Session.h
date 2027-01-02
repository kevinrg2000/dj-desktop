#pragma once
#include "DeckLayout.h"
#include "MasterRun.h"
#include "PadShelf.h"
#include "audio/engine/Engine.h"
#include "audio/engine/Performance.h"
#include "domain/Catalog.h"
#include "features/waveform/Waveform.h"
#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <optional>

namespace juce
{
class AudioIODeviceType;
}

namespace dj::io
{
class MarkQueue;
}
namespace dj::audio
{
class StereoOutput;
struct OutputSettings;
} // namespace dj::audio
namespace dj::app
{
struct RenderedMix
{
    std::unique_ptr<audio::Track> track;
    std::shared_ptr<const wave::Waveform> waveform;

    [[nodiscard]] auto valid() const noexcept -> bool
    {
        return track && waveform &&
               (track->sampleRateHz == 44100 || track->sampleRateHz == 48000) &&
               waveform->sampleRate() == track->sampleRateHz && !track->left.empty() &&
               track->left.size() == track->right.size() &&
               waveform->frameCount() == track->left.size();
    }
};
struct TrackInfo
{
    juce::String name, detail, error;
    bool loading{};
    std::shared_ptr<const wave::Waveform> waveform{};
    std::uint64_t generation{};
    unsigned channels{};
    // Exposed only after audio acknowledges this generation.
    juce::File file{};
    double sampleRate{};
    std::uint64_t frames{};
    std::shared_ptr<const library::Track> source{};
    bool automaticGain{};
};
struct ViewState
{
    audio::Snapshot engine;
    std::array<TrackInfo, 2> tracks;
    juce::String route, warning, diagnostics;
    bool monitorAvailable{};
};

enum class BrowserLoadBlock
{
    none,
    invalidDeck,
    platterHeld,
    playing,
    sampleActive,
    pending
};

struct ReplacementReceipt
{
    std::uint64_t generation{};
    juce::String error;
};

class EffectMemories;
class Session final
{
  public:
    Session();
    explicit Session(std::unique_ptr<juce::AudioIODeviceType> backend, juce::File preferences = {});
    ~Session();
    Session(const Session &) = delete;
    auto operator=(const Session &) -> Session & = delete;
#if JUCE_MAC
    auto openPlugins(const juce::String &argument, unsigned percent) -> bool;
#endif
    auto effectMemories() noexcept -> EffectMemories &;
    auto pads() noexcept -> PadShelf & { return shelf; }
    auto recording() noexcept -> recording::MasterRun & { return masterRun; }
    [[nodiscard]] auto poll() -> ViewState;
    auto load(audio::Deck deck, const juce::File &file, std::optional<library::Track> expected = {})
        -> std::uint64_t;
    [[nodiscard]] auto canReplacePlaying(audio::Deck) const -> bool;
    auto replacePlaying(audio::Deck, const juce::File &,
                        std::optional<library::Track> expected = {}) -> std::uint64_t;
    [[nodiscard]] auto replacementReceipt(audio::Deck) const -> ReplacementReceipt;
    auto trackMemory() -> io::MarkQueue &;
    auto pendingMarks() noexcept -> io::MarkQueue * { return memory.get(); }
    auto startFollow(audio::Deck, const std::optional<audio::PhaseGrid> &) -> std::uint64_t;
    void refreshFollow(std::uint64_t, const std::optional<audio::PhaseGrid> &);
    void cancelFollow();
    void cancelPhase();
    auto syncPhase(audio::Deck, const audio::PhaseGrid &) -> std::uint64_t;
    [[nodiscard]] auto waveOptions() const -> WaveOptions;
    void setWaveOptions(WaveOptions);
    [[nodiscard]] auto deckLayout() const -> DeckLayout;
    void setDeckLayout(DeckLayout layout);
    [[nodiscard]] auto deckColours() const -> DeckColours;
    auto setDeckColours(DeckColours) -> bool;
    void setAdaptiveEq(bool enabled);
    [[nodiscard]] auto adaptiveEq() const -> bool;
    void setAutomaticGain(bool);
    [[nodiscard]] auto preferFileAnalysis() const -> bool;
    [[nodiscard]] auto setPreferFileAnalysis(bool enabled) -> bool;
    [[nodiscard]] auto automaticGain() const -> bool;
    auto loadGeneration(audio::Deck deck) const -> std::uint64_t;
    void protectPlatter(audio::Deck deck, bool held)
    {
        const auto i = static_cast<std::size_t>(deck);
        if (i < platterHeld.size())
            platterHeld[i] = held;
    }
    auto activity(audio::Deck deck) const -> std::uint64_t;
    auto noteDeckEdit(audio::Deck deck) -> bool;
    [[nodiscard]] auto browserLoadBlock(audio::Deck deck) const -> BrowserLoadBlock;
    auto canLoadFromBrowser(audio::Deck deck) const -> bool;
    auto canRestore(audio::Deck deck) const -> bool;
    auto canSave(audio::Deck deck) const -> bool;
    auto restore(audio::Deck deck, const juce::File &file, std::uint64_t frame, double sampleRate,
                 const library::Track &expected) -> std::uint64_t;
    auto loadMix(audio::Deck deck, RenderedMix mix, juce::String displayName) -> std::uint64_t;
    struct SliceLength
    {
        double seconds{};
        bool fits{};
    };
    [[nodiscard]] auto sliceLength(audio::Deck, int steps, int bpm100) const -> SliceLength;
    struct TakeSource
    {
        std::shared_ptr<const wave::Waveform> waveform;
        std::uint64_t generation{}, cursor{};
        [[nodiscard]] auto length(std::uint64_t start, int steps, int bpm100) const -> SliceLength;
    };
    [[nodiscard]] auto takeSource(audio::Deck) const -> std::optional<TakeSource>;
    [[nodiscard]] auto copySourceSlice(audio::Deck, std::uint64_t generation, std::uint64_t start,
                                       std::uint64_t frames) const -> std::unique_ptr<audio::Track>;
    [[nodiscard]] auto copyPausedSlice(audio::Deck deck, std::uint64_t generation, int ticks,
                                       int bpm100) -> std::unique_ptr<audio::Track>;
    void cancel(audio::Deck deck);
    auto canEject(audio::Deck deck) const -> bool;
    auto eject(audio::Deck deck) -> bool;
    void play(audio::Deck deck, float launchSpeed = 0.F);
    auto reverse(audio::Deck deck, bool enabled) -> bool;
    void followSpin(audio::Deck deck, float velocity);
    void cancelSpin(audio::Deck deck);
    void pause(audio::Deck deck);
    void returnToCue(audio::Deck deck, double seconds);
    void jog(audio::Deck deck, double seconds);
    void seek(audio::Deck deck, double seconds);
    // During a loop, move its entry to the mark or exit with an empty interval.
    auto recallHotCue(audio::Deck deck, std::uint64_t generation, double seconds,
                      std::optional<audio::LoopBounds> loop) -> bool;
    auto beatJump(audio::Deck deck, std::uint64_t generation, int beats,
                  const grid::BeatGrid &timing) -> bool;
    auto startRoll(audio::Deck deck, std::uint64_t generation, unsigned slot,
                   const grid::BeatGrid &timing, bool oneShot = false) -> bool;
    auto stopRoll(audio::Deck deck) -> bool;
    void returnToLoop(audio::Deck deck);
    void setLevel(audio::Deck deck, float level);
    void setCrossfaderCurve(audio::CrossfaderCurve);
    void setHistorySession(std::uint64_t id);
    auto popHistory(audio::HistoryEvent &) -> bool;
    [[nodiscard]] auto historyOverflowed() const -> bool;
    void setCrossfader(float position);
    auto performance(audio::Deck, const audio::Performance &) -> bool;
    auto snapshot() const -> audio::Snapshot;
    [[nodiscard]] auto captureStatus() const -> audio::CaptureStatus;
    auto armCapture(audio::CaptureSource source, std::uint64_t anchor, int bpm100, int bars)
        -> bool;
    auto armGridCapture(const audio::GridCapture &) -> bool;
    void invalidateCaptureGrid(audio::Deck);
    void cancelCapture();
    // Consumes a terminal status. Only a complete take returns audio.
    auto takeCapture() -> std::unique_ptr<audio::Track>;
    auto readScope(std::span<audio::ScopePoint> destination) noexcept -> std::size_t;
    void sample(audio::Deck, unsigned slot, double start, double length, bool repeat = false);
    auto previewClip(std::unique_ptr<audio::Track>, bool loop, bool replaceAtWrap,
                     audio::PreviewRoute route = audio::PreviewRoute::headphones) -> bool;
    void stopClipPreview();
    [[nodiscard]] auto clipPreviewEpoch() const -> std::uint64_t;
    [[nodiscard]] auto
    clipPreviewRoute(audio::PreviewRoute route = audio::PreviewRoute::headphones) const
        -> juce::String;
    [[nodiscard]] auto
    clipPreviewAvailable(audio::PreviewRoute route = audio::PreviewRoute::headphones) const -> bool;
    [[nodiscard]] auto clipPreviewActive() const -> bool;
    [[nodiscard]] auto clipPreviewSeconds() const -> double;
    void monitor(bool a, bool b, float mix, float volume);
    void master(float value);
    void showOutputMenu(juce::Component &button);

  private:
    std::array<bool, 2> platterHeld{};
    struct Impl;
    auto manualTransport(audio::Deck deck) -> bool;
    auto output() -> audio::StereoOutput &;
    auto rememberOutput(const audio::OutputSettings &choice) -> juce::String;
    std::unique_ptr<Impl> impl;
    juce::File memoryFile;
    std::unique_ptr<io::MarkQueue> memory;
    PadShelf shelf;
    recording::MasterRun masterRun;
    std::unique_ptr<juce::DialogWindow> dialog;
};
} // namespace dj::app
