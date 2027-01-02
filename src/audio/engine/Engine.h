#pragma once

#include "Capture.h"
#include "MasterRecorder.h"
#include "MasterScope.h"
#include "Performance.h"
#include "domain/BeatGrid.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace dj::audio
{
inline constexpr std::size_t kMaxTrackFrames = 24'000'000;
inline constexpr std::size_t kSampleSlotCount = 8;

[[nodiscard]] constexpr auto rollBeats(unsigned slot) noexcept -> double
{
    return slot < 8 ? static_cast<double>(1U << slot) / 32. : 0.;
}

struct Track
{
    double sampleRateHz{};
    std::vector<float> left;
    std::vector<float> right;
    // Fourth roots of the per-band linear trims, prepared off the render thread.
    std::array<float, 3> eqRoots{1.F, 1.F, 1.F};
};

struct LoadOptions
{
    std::uint64_t generation{};
    // A saved position requires a nonzero generation and a free, empty deck.
    std::optional<std::uint64_t> pausedFrame{};
    bool replacePlaying{};
};

enum class Deck
{
    a,
    b,
    count
};
inline constexpr auto kDeckCount = static_cast<std::size_t>(Deck::count);

enum class CrossfaderCurve
{
    linear,
    power,
    cut
};

struct HistoryEvent
{
    std::uint64_t session{}, loadGeneration{}, firstFrame{};
    Deck deck{};
    double sampleRateHz{}; // Rate at first contribution, not at confirmation.
    double firstSeconds{}; // Elapsed audio time in this session, across rate changes.
};

enum class PreviewRoute
{
    headphones,
    master
};

enum class State
{
    empty,
    ready,
    playing,
    paused,
    ended
};

// Source seconds around the playhead. Index zero is the selected downbeat.
// On the faster side of a 2:1 pair, each two measured pulses form one common beat.
struct PhaseWindow
{
    std::array<double, 9> seconds{};
    std::size_t count{};
    int firstIndex{};
    int divisor{1};
};

struct BeatReference
{
    std::uint64_t generation{};
    double bpm{}, anchorSeconds{};
    std::optional<PhaseWindow> window{};
};
using PhaseGrid = std::array<BeatReference, kDeckCount>;

struct LoopBounds
{
    double start{}, end{};
};

struct DeckSnapshot
{
    State state{State::empty};
    double positionSeconds{};
    double durationSeconds{};
    float level{1.0F};
    // A transport or track edit has not reached the published audio block yet.
    bool commandPending{};
    std::array<bool, kSampleSlotCount> sampleActive{};
    float peak{};                   // Absolute stereo maximum before the channel fader, last block.
    bool playRequested{};           // Includes accepted edits awaiting the next audio block.
    std::uint64_t loadGeneration{}; // Last applied load, zero after unload.
    bool spinning{}, reversing{};
    std::optional<LoopBounds> confirmedLoop{};
    std::optional<unsigned> rollSlot{}; // The transport cursor always tracks the slip position.
    // Next source frame at clockFrames. A zero speed disallows grid capture.
    double sourceFrame{}, sourceRate{}, stableSpeed{};
    std::uint64_t transportRevision{};
};

struct FollowStatus
{
    std::uint64_t ticket{};
    bool active{}, aligned{}, correcting{};
};

struct Snapshot
{
    std::array<DeckSnapshot, kDeckCount> decks{};
    float crossfader{0.5F};
    bool connected{};
    std::uint64_t clockFrames{};
    float peakLeft{}, peakRight{}; // Last block after master gain, before clipping.
    std::uint64_t phaseTicket{};
    bool aligned{};
    CrossfaderCurve crossfaderCurve{CrossfaderCurve::linear};
    std::uint64_t historySession{};
    FollowStatus follow{};
};

// One serialized control thread owns all methods except render. Never call control
// methods from the real-time thread. Quiesce render before prepare, disconnect or
// destruction. Without an output, edits apply immediately and play is rejected.
struct PluginExchange;
class Engine final
{
  public:
    Engine();
    // Optional exchange must outlive this engine and all callbacks.
    explicit Engine(PluginExchange *);
    ~Engine();
    Engine(const Engine &) = delete;
    auto operator=(const Engine &) -> Engine & = delete;

    auto prepare(double sampleRateHz) noexcept -> bool;
    void disconnect() noexcept;

    // A false result means the command was not accepted. The engine consumes
    // ownership of the decoded buffers even if it rejects a replacement.
    auto load(Deck deck, std::unique_ptr<Track> track, LoadOptions options = {}) noexcept -> bool;
    auto unload(Deck deck) noexcept -> bool;
    // Control thread only. Copy original stereo PCM at the acknowledged playhead.
    [[nodiscard]] auto copyPausedSlice(Deck deck, std::uint64_t generation,
                                       std::uint64_t frames) const -> std::unique_ptr<Track>;
    // Control thread only. Read a fixed range of the acknowledged immutable source.
    [[nodiscard]] auto copySourceSlice(Deck, std::uint64_t generation, std::uint64_t start,
                                       std::uint64_t frames) const -> std::unique_ptr<Track>;
    auto play(Deck deck, float launchSpeed = 0.F) noexcept -> bool;
    auto setReverse(Deck deck, bool enabled) noexcept -> bool;
    auto updateSpin(Deck deck, float velocity) noexcept -> bool;
    auto cancelSpin(Deck deck) noexcept -> bool { return updateSpin(deck, 0.F); }
    // Stops are accepted for loaded decks even when the normal command ring
    // is full. Return pauses and seeks together at the next block boundary.
    auto pause(Deck deck) noexcept -> bool;
    auto returnToCue(Deck deck, double seconds) noexcept -> bool;
    // Coalesced platter seeks retain the requested play state even in large MIDI batches.
    auto jog(Deck deck, double seconds) noexcept -> bool;
    auto seek(Deck deck, double seconds) noexcept -> bool;
    // During a loop, move its entry to the mark or exit with an empty interval.
    auto recallHotCue(Deck deck, std::uint64_t generation, double seconds,
                      std::optional<LoopBounds> loop) noexcept -> bool;
    // Relative to the audio cursor when consumed, in beats of the source track.
    auto beatJump(Deck deck, std::uint64_t generation, int beats,
                  const grid::BeatGrid &timing) noexcept -> bool;
    // Zero-based slots span 1/32 through 4 beats. A one-shot plays two cycles.
    auto startRoll(Deck deck, std::uint64_t generation, unsigned slot, const grid::BeatGrid &timing,
                   bool oneShot = false) noexcept -> bool;
    // Priority release remains available even if the command ring is full.
    auto stopRoll(Deck deck) noexcept -> bool;
    // Enter the selected loop in the direction active when audio consumes the command.
    auto returnToLoop(Deck deck) noexcept -> bool;
    auto setLevel(Deck deck, float normalized) noexcept -> bool;
    auto setCrossfader(float normalized) noexcept -> bool;
    auto setCrossfaderCurve(CrossfaderCurve curve) noexcept -> bool;
    // Use a fresh nonzero id for each opt-in. Zero stops at a block boundary.
    // Drain even after stop, before releasing the matching load identities.
    void setHistorySession(std::uint64_t id) noexcept;
    auto popHistory(HistoryEvent &event) noexcept -> bool;
    [[nodiscard]] auto historyOverflowed() const noexcept -> bool;
    auto setPerformance(Deck deck, const Performance &settings) noexcept -> bool;
    // Zero length stops the slot. Use repeat on both edges of a held pad so
    // the release remains available even when the ordinary command ring is full.
    auto triggerSample(Deck deck, unsigned slot, double startSeconds, double lengthSeconds,
                       bool repeat = false) noexcept -> bool;
    // Control thread. A null source removes the pad. Rejection retains the caller's PCM.
    auto installPad(Deck deck, unsigned slot, std::unique_ptr<Track> &source) noexcept -> bool;
    // All eight slots (including holes) share one publication. A rejected edit retains all PCM.
    auto installPadBank(Deck deck, std::array<std::unique_ptr<Track>, kSampleSlotCount> &tracks,
                        const std::array<unsigned, kSampleSlotCount> &levels) noexcept -> bool;
    [[nodiscard]] auto padBankReady(Deck deck) const noexcept -> bool;
    // Stored pads only. Linear amplitude, 0..100. Independent of transport ring capacity.
    auto setPadLevel(Deck deck, unsigned slot, unsigned percent) noexcept -> bool;
    [[nodiscard]] auto padPending(Deck deck, unsigned slot) const noexcept -> bool;
    // Stored pads do not need a deck track. Releases bypass a full transport ring.
    auto triggerPad(Deck deck, unsigned slot, bool down) noexcept -> bool;
    // Zero rejects a request. A nonzero ticket is confirmed in the next published block.
    auto syncPhase(Deck follower, const PhaseGrid &grid) noexcept -> std::uint64_t;
    auto startFollow(Deck, const std::optional<PhaseGrid> &) noexcept -> std::uint64_t;
    void refreshFollow(std::uint64_t, const std::optional<PhaseGrid> &) noexcept;
    void cancelFollow() noexcept;
    void cancelPhase() noexcept;
    void setAdaptiveEq(bool enabled) noexcept;
    [[nodiscard]] auto adaptiveEq() const noexcept -> bool;
    auto setMaster(float gain) noexcept -> bool;
    // Monitor crossfade: zero selects pre-fader decks, one selects the master.
    auto setMonitor(bool a, bool b, float mix, float volume) noexcept -> bool;
    // Public preview is output-only, after recording and capture. Invalidate before rerouting.
    auto previewClip(std::unique_ptr<Track>, bool loop, bool replaceAtWrap,
                     PreviewRoute route = PreviewRoute::headphones) noexcept -> bool;
    void stopClipPreview() noexcept;
    void invalidateClipPreview() noexcept;
    [[nodiscard]] auto clipPreviewEpoch() const noexcept -> std::uint64_t;
    [[nodiscard]] auto clipPreviewActive() const noexcept -> bool;
    [[nodiscard]] auto clipPreviewSeconds() const noexcept -> double;
    [[nodiscard]] auto snapshot() const noexcept -> Snapshot;
    [[nodiscard]] auto captureStatus() const noexcept -> CaptureStatus;
    auto armCapture(CaptureSource source, std::uint64_t anchor, int bpm100, int bars) noexcept
        -> bool;
    auto armGridCapture(const GridCapture &request) noexcept -> bool;
    void cancelCapture() noexcept;
    // Consumes a terminal status. Only a complete take returns audio.
    auto takeCapture() noexcept -> std::unique_ptr<Track>;
    auto recorder() noexcept -> MasterRecorder &;
    // Drain completed 5 ms windows of the clipped stereo master, oldest first.
    auto readScope(std::span<ScopePoint> destination) noexcept -> std::size_t;

    // Single audio consumer. Each non-null channel spans at least frames samples.
    void render(float *left, float *right, int frames, float *cueLeft = nullptr,
                float *cueRight = nullptr) noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace dj::audio
