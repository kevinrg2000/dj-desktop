#pragma once
#include "app/ClipStudio.h"
#include <future>
#include <stop_token>

namespace dj::app
{
using ClipWaves = std::vector<std::shared_ptr<const wave::Waveform>>;

enum class ClipJob
{
    open,
    create,
    select,
    capture,
    preservePitch,
    edit,
    metadata,
    undo,
    redo,
    render,
    audition,
    exportFile,
    sampler
};
struct ClipResult
{
    ClipJob job{};
    std::vector<clips::Project> projects;
    ClipWaves waves;
    RenderedMix rendered;
    juce::String error;
    bool takeUnavailable{};
};
struct ClipRequest
{
    ClipJob job{};
    clips::Project project;
    std::unique_ptr<audio::Track> take;
    int first{}, last{};
    std::optional<clips::Hit> hit{};
    bool sequence{};
    std::filesystem::path destination{};
    std::stop_token cancel{};
    int bankIndex{-1};
};
auto clipTask(std::filesystem::path directory, ClipRequest request) -> ClipResult;

struct ClipStudio::Impl
{
    struct Anchor
    {
        std::uint64_t clock{}, epoch{};
        std::array<std::uint64_t, 2> activities{};
    };
    struct Recording
    {
        int source{}, bars{};
        std::string name;
        bool synced{};
    };
    explicit Impl(Session &target, std::filesystem::path path);
    Session &session;
    const GridStudio *grid{};
    const LiveControls *controls{};
    std::filesystem::path root;
    std::vector<clips::Project> all;
    int index{-1}, requested{};
    ClipWaves waves;
    struct EditSnapshot
    {
        clips::Project project;
        ClipWaves waves;
        bool metadataOnly{};
    };
    std::vector<EditSnapshot> past, future;
    std::array<std::optional<Anchor>, 3> anchors;
    std::optional<Recording> recording;
    std::future<ClipResult> worker;
    juce::String message, renderName;
    std::uint64_t revision{}, captureVersion{}, activity{}, generation{};
    audio::Deck destination{};
    bool cancelling{};
    int pitchIndex{-1};
    std::optional<std::stop_source> exporting;
    SamplerResult samplerResult;
    struct Listen
    {
        int first{}, last{};
        bool sequence{}, pending{}, replacing{};
        std::uint64_t epoch{};
        audio::PreviewRoute route{audio::PreviewRoute::headphones};
        std::optional<audio::Deck> deck{};
        std::uint64_t generation{};
    };
    std::optional<Listen> listening;
    void stopListening();
    void refreshLoop();
    void acceptPreview(std::unique_ptr<audio::Track>);
    auto prepareSound(ClipRequest &, int steps, const SoundSource &) -> juce::String;
    auto audition(ClipRequest request, audio::PreviewRoute route = audio::PreviewRoute::headphones,
                  bool replacing = false) -> bool;

    auto say(const juce::String &text) -> bool;
    auto start(ClipRequest request, const char *progress) -> bool;
    void accept(ClipResult result);
    void applyEdit(ClipJob job, clips::Project next);
    void acceptCapture(ClipResult);
    void acceptPitch(ClipResult);
    void restore(ClipJob job);
    static void remember(std::vector<EditSnapshot> &history, EditSnapshot entry);
    void deliver(RenderedMix mix);
    void acknowledge(const ViewState &view);
    void finishCapture();
    auto sourceAvailable(int source) const -> bool;
    auto current() -> clips::Project & { return all.at(static_cast<std::size_t>(index)); }
};
} // namespace dj::app
