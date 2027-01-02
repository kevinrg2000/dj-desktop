#pragma once
#include "app/EffectMemories.h"
#include "app/Session.h"
#include "app/WheelMotion.h"
#include "domain/BeatGrid.h"
#include "domain/TempoMatch.h"
#include "infrastructure/TrackMemory.h"

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <utility>

namespace dj::midi
{
struct Action;
}

namespace dj::app
{
enum class PadMode
{
    hot,
    automatic,
    cuts,
    sampler,
    jump,
    roll
};
struct NamedLoopEdit
{
    std::size_t slot{};
    std::optional<io::NamedLoop> previous, replacement;
};

enum class TransitionMark
{
    entry,
    exit
};

struct TransitionEdit
{
    TransitionMark mark{};
    std::optional<double> position{}, previousEntry{}, previousExit{};
};

auto transitionTime(double seconds) -> juce::String;

struct DeckControls
{
    audio::Performance sound;
    std::uint64_t generation{};
    double detected{}, tempo{}, tapSum{}, cue{}, loopBeats{4}, jogTarget{}, lastJog{}, jogAngle{};
    std::optional<double> lastTap, gridTempo;
    grid::BeatGrid measuredGrid;
    double sourceRate{};
    // UI and MIDI may hold the same button. Only the last release ends the action.
    std::array<unsigned, 13> buttonContacts{};
    bool tappedTempo{}, fixedLoopFallback{};
    void useWaveform(const TrackInfo &);
    [[nodiscard]] auto performanceGrid() const -> grid::BeatGrid;
    [[nodiscard]] auto loopLengthBeats() const -> double;
    void updateLoopBeats();
    [[nodiscard]] auto reversing(const audio::DeckSnapshot &track) const -> bool
    {
        return reverseHeld && track.playRequested && (track.reversing || track.commandPending);
    }
    // A pad clipped at a file boundary still owns the second press.
    std::optional<double> clippedPadBeats;
    auto loopPadBeats() const -> double { return clippedPadBeats.value_or(loopBeats); }
    int intervals{}, range{};
    double jogDrive{}, jogUpdatedMs{}, shiftRun{};
    WheelMotion wheel;
    bool shiftedTouch{}, spinLaunched{}, followingWheel{};
    double releaseMs{};
    double pitch{0.5};
    double syncRatio{1.};
    float bend{}, jogBend{};
    double bendStartedMs{};
    std::array<bool, 2> bendButtons{};
    bool shift{}, scratch{}, touch{}, sync{}, locked{}, held{}, pfl{}, audition{}, detectedReady{};
    bool midiContact{}, uiContact{}, paddleUp{}, paddleDown{};
    bool manualInterval{}, trackReady{}, vinylHeld{}, resumeAfterTouch{};
    bool reverseHeld{};
    std::uint64_t touchActivity{}, touchEpoch{}, jogActivity{};
    std::shared_ptr<const library::Track> markSource;
    double markDuration{};
    bool unconfirmedLoop{}, phaseSynced{};
    bool following{}, correcting{}, followPending{};
    std::uint64_t markRequest{};
    unsigned dirtyMarks{}, importedCues{};
    bool marksReady{};
    std::uint64_t namedLoopRequest{};
    juce::String namedLoopError;
    std::array<std::optional<io::NamedLoop>, io::TrackMarks::kNamedLoopCount> namedLoops{};
    std::optional<double> entry{}, exit{};
    std::uint64_t transitionRequest{};
    juce::String transitionNotice;
    auto hasSavedLoop() const -> bool { return savedLoop.has_value() && !unconfirmedLoop; }
    std::uint64_t phaseTicket{};
    std::optional<double> detectedAnchor, gridAnchor;
    auto pulse() const -> std::optional<double>
    {
        return tempo == gridTempo.value_or(detected) ? (gridTempo ? gridAnchor : detectedAnchor)
                                                     : std::nullopt;
    }
    std::optional<std::pair<double, double>> savedLoop;
    PadMode mode{};
    static constexpr std::array kJumpPads{-1, -2, -4, -8, 1, 2, 4, 8};
    static constexpr std::array kLoopPads{1., 2., 4., 8., .125, .25, .5, 16.};
    static constexpr std::array kCutPads{0.F, 1.F / 3, 2.F / 3, 1.F, .1F, .25F, .5F, .75F};
    std::array<std::optional<double>, io::TrackMarks::kCueCount> marks{};
    [[nodiscard]] auto importedCue(std::size_t slot) const -> const library::FileCue *;
    std::array<std::optional<double>, audio::kSampleSlotCount> samples{};
    std::array<juce::String, audio::kSampleSlotCount> assigned{};
    unsigned sampleBank{};
    std::array<std::uint64_t, audio::kSampleSlotCount> padRevision{};
    std::array<std::size_t, 8> cutOrder{};
    std::size_t heldCuts{};
    std::array<unsigned, 8> rollOrder{};
    std::size_t heldRolls{};
    std::array<bool, 8> pads{};
    std::optional<float> previousLevel;
    [[nodiscard]] auto activePad(std::size_t index) const -> bool;
    [[nodiscard]] auto rollExceedsLoop(unsigned slot) const -> bool;
    [[nodiscard]] auto effectiveTempo() const -> double;
    // Fader speed for the waveform scale, independent of transient bends and scratch.
    [[nodiscard]] auto nominalSpeed() const -> double;
    [[nodiscard]] auto finePitchDistance() const -> double;
    [[nodiscard]] auto speed() const -> float;
};

class LiveControls final
{
  public:
    using TapClock = std::function<double()>;
    explicit LiveControls(Session &target, TapClock clock = juce::Time::getMillisecondCounterHiRes)
        : session(target), tapClock(std::move(clock))
    {
    }
    auto namedLoopTrack(audio::Deck, std::uint64_t generation) const -> bool;
    auto currentNamedLoop(audio::Deck, std::uint64_t generation) const
        -> std::optional<audio::LoopBounds>;
    auto editNamedLoop(audio::Deck, std::uint64_t generation, const NamedLoopEdit &) -> bool;
    auto editTransitionMark(audio::Deck, std::uint64_t generation, const TransitionEdit &) -> bool;
    auto activateNamedLoop(audio::Deck, std::uint64_t generation, std::size_t slot,
                           const io::NamedLoop &expected) -> juce::String;
    void setCrossfaderCurve(audio::CrossfaderCurve curve) { session.setCrossfaderCurve(curve); }
    auto adaptiveEq() const -> bool { return session.adaptiveEq(); }
    void setAdaptiveEq(bool enabled) { session.setAdaptiveEq(enabled); }
    auto followBlocker(audio::Deck) const -> juce::String;
    void toggleFollow(audio::Deck);
    void update(const ViewState &view);
    void updatePlatters();
    void dispatch(const juce::String &id, float value);
    void dispatchFromUi(const juce::String &id, float value);
    void release();
    void releaseRolls();
    auto sampler() -> PadShelf & { return session.pads(); }
    void chooseBank(audio::Deck, unsigned bank);
    auto memories() -> EffectMemories & { return session.effectMemories(); }
    [[nodiscard]] auto currentEffect() const -> EffectMemory;
    [[nodiscard]] auto effectBlocker() const -> juce::String;
    auto prepareEffect(unsigned slot) -> bool;
    void triggerRoll(audio::Deck, unsigned slot);
    void inform(const juce::String &message);
    auto setTargetBpm(audio::Deck, std::uint64_t generation, int bpm100) -> bool;
    void nudgePitch(audio::Deck, int steps);
    void movePitch(audio::Deck, double position);
    void stepPitch(audio::Deck, int steps);
    void centerPitch(audio::Deck);
    void gridTempo(audio::Deck, std::optional<double>, std::optional<double> anchor = {});
    void dispatchMidi(const midi::Action &action, float value,
                      std::optional<double> receivedMs = {});
    [[nodiscard]] auto waitingAt(const juce::String &id) const -> std::optional<float>;
    std::function<void(int)> browse;
    std::function<void()> pressBrowse;
    std::function<void(audio::Deck)> load, previous;
    std::array<DeckControls, 2> decks;
    float master{1}, cueMix{}, cueGain{0.5F};
    bool monitor{};
    bool exitLoopOnHotCue{};
    juce::String notice, pickupMessage;
    static constexpr auto kRanges = tempo::kRanges;

  private:
    using Deck = audio::Deck;
    using String = juce::String;
    enum class Contact : unsigned
    {
        ui = 1,
        midi = 2
    };
    auto blockedByOtherContact(const String &, float value, Contact) -> bool;
    struct Pickup
    {
        float value{};
        bool taken{};
    };
    std::map<String, Pickup> pickups;
    String waitingId;
    double pickupAt{};
    float cross{.5F};
    std::array<float, 2> levels{1, 1};
    auto targetFor(const String &id) const -> std::optional<float>;
    void rearm(const String &id);
    void manualPitch(Deck, double position);
    void routeAction(const String &id, float value);
    void global(const String &id, float value);
    void channel(Deck id, const String &name, float value);
    void cue(Deck id, bool down);
    void press(Deck id, const String &name);
    void gesture(Deck id, const String &name, bool down);
    void bendTempo(Deck id, bool faster, bool down);
    void updateTempoBend(Deck id, double now, bool validRoute);
    void startReverse(Deck id);
    void releaseReverse(Deck id);
    std::array<std::optional<EffectMemory>, audio::kDeckCount> tailSettings;
    auto publishSound(Deck) -> bool;
    void releasePads(Deck id);
    void updateSamples(Deck);
    void stopHeldRolls(Deck id);
    void releaseInterruptedPads(Deck, const audio::DeckSnapshot &, bool connected);
    auto startRoll(Deck, unsigned slot, bool oneShot = false) -> bool;
    void rollPad(Deck, unsigned slot, bool down);
    void cut(Deck id, std::size_t index, bool down);
    void shortcut(Deck id, std::size_t index);
    void pad(Deck id, std::size_t index, bool down);
    void recallHotCue(Deck id, double seconds, double duration);
    void loop(Deck id, const String &name, std::optional<double> padBeats = {});
    void tap(Deck id);
    void match(Deck id);
    std::optional<Deck> follower;
    std::uint64_t followTicket{};
    void stopFollowing();
    void followPitch(Deck);
    void updateFollow(const audio::Snapshot &);
    void invalidatePhase();
    void updatePhase(const audio::Snapshot &snapshot);
    auto tempoDeckReady(Deck id, const audio::Snapshot &) const -> bool;
    auto wheelClock() const -> double;
    auto followWheel(Deck id, double now, double delta) -> bool;
    void jog(Deck id, float delta, std::optional<double> receivedMs = {});
    void adjustJog(Deck id, double now, double delta);
    void clearJog(Deck id);
    void touch(Deck id, bool down, std::optional<double> midiTime = {});
    void beginVinylHold(Deck id);
    void cancelTouch(Deck id);
    auto validTouch(Deck id) -> bool;
    void manualLoop(Deck id, const String &name, double position);
    void apply(Deck id);
    void restoreMarks(Deck, const TrackInfo &, double duration);
    void saveMarks(Deck, std::size_t field);
    void pollMarks();
    void applyTransitionResult(Deck, const io::MarkQueue::Result &);
    void applyMonitor();
    auto state(Deck id) -> DeckControls & { return decks[static_cast<std::size_t>(id)]; }
    auto transport(Deck id) const -> audio::DeckSnapshot
    {
        return session.snapshot().decks[static_cast<std::size_t>(id)];
    }
    Session &session;
    TapClock tapClock;
    double noticeAt{};
};
} // namespace dj::app
