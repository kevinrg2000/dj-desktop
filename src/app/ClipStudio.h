#pragma once

#include "app/Session.h"
#include "audio/dsp/ClipSound.h"
#include "audio/engine/Capture.h"
#include "domain/Arrangement.h"
#include <filesystem>
#include <span>

namespace dj::app
{
class GridStudio;
class LiveControls;

struct GridTake
{
    double seconds{}, bpm{};
    juce::String reason;
    audio::GridCapture request{};
};

struct SoundSource
{
    std::optional<audio::Deck> deck{};
    std::uint64_t generation{};
    double position{};
    clips::Hit hit{};
    std::optional<std::uint64_t> startFrame{};
    std::string projectId{};
};

class ClipStudio final
{
  public:
    ClipStudio(Session &, std::filesystem::path directory);
    ~ClipStudio();
    ClipStudio(const ClipStudio &) = delete;
    auto operator=(const ClipStudio &) -> ClipStudio & = delete;

    // UI thread. Cabin calls this even when the panel is folded.
    void update(const ViewState &);
    [[nodiscard]] auto project() const -> const clips::Project &;
    [[nodiscard]] auto projects() const -> const std::vector<clips::Project> &;
    [[nodiscard]] auto active() const -> int;
    [[nodiscard]] auto wave(int clip) const -> const wave::Waveform *;
    [[nodiscard]] auto busy() const -> bool;
    [[nodiscard]] auto ready() const -> bool;
    [[nodiscard]] auto canUndo() const -> bool;
    [[nodiscard]] auto canRedo() const -> bool;
    [[nodiscard]] auto version() const -> std::uint64_t;
    [[nodiscard]] auto notice() const -> juce::String;
    [[nodiscard]] auto marked(int source) const -> bool;
    [[nodiscard]] auto status() const -> audio::CaptureStatus;

    void create(juce::String name, int bpm100);
    void select(int index);
    void bindGrid(const GridStudio &, const LiveControls &);
    [[nodiscard]] auto gridTake(int source, int bars) const -> GridTake;
    void armGrid(int source, int bars);
    void mark(int source);
    void arm(int source, int bars, juce::String name = {});
    void cancel();
    auto saveSound(juce::String name, int steps, const SoundSource &source) -> juce::String;
    auto place(clips::Part, int replace = -1) -> bool;
    auto cut(int index, int from, int to) -> bool;
    auto removeClips(std::span<const int> bank, bool includeUsed = false) -> bool;
    auto renameClip(int bankIndex, juce::String name) -> bool;
    auto setRootNote(int bankIndex, int note) -> bool;
    auto setPreservePitch(int bankIndex, bool enabled) -> bool;
    [[nodiscard]] auto savingPitch() const -> bool;
    [[nodiscard]] auto lastCaptureVersion() const -> std::uint64_t;
    void undo();
    void redo();
    auto edit(clips::Project) -> bool;
    void choosePattern(int id);
    void send(audio::Deck, int firstBar, int lastBar, bool sequence = false);
    auto previewSound(int steps, const SoundSource &) -> juce::String;
    void listenTo(int clip);
    void stopPreview();
    auto previewAvailable(audio::PreviewRoute route = audio::PreviewRoute::headphones) const
        -> bool;
    auto previewing() const -> bool;
    auto previewingMontage() const -> bool;
    auto previewPending() const -> bool;
    auto previewTick() const -> int;
    void preview(int first, int last, bool sequence,
                 audio::PreviewRoute route = audio::PreviewRoute::headphones);
    using SamplerResult = std::function<void(std::unique_ptr<audio::Track>, juce::String)>;
    auto renderSampler(int first, int last, bool sequence, SamplerResult) -> bool;
    void cancelSamplerRender();
    void exportWav(std::filesystem::path, int first, int last, bool sequence);
    void cancelExport();
    auto exporting() const -> bool;
    auto outputRange(bool sequence, int first = 1, int last = 32) const
        -> std::optional<clips::BarRange>;
    auto outputBars(bool sequence) const -> int;
    auto outputReady(bool sequence, int first, int last) const -> bool;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace dj::app
