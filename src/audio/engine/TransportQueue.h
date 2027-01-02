#pragma once

#include "Latest.h"
#include "Voice.h"

#include <algorithm>
#include <optional>
#include <utility>

namespace dj::audio::detail
{
enum class Action
{
    replace,
    play,
    seek,
    beatJump,
    roll,
    loopEntry,
    sample,
    installPad,
    playPad
};

struct Stop
{
    std::uint64_t sequence{};
    std::optional<double> cue{};
    std::uint64_t cueSequence{};
    bool keepPlaying{};
    std::uint64_t spinSequence{};
    float spinVelocity{};
    std::uint64_t directionSequence{};
    bool reverse{};
    std::array<std::uint64_t, kSampleSlotCount> sampleReleases{};
    std::uint64_t rollRelease{};
};

struct Command
{
    Action action{};
    Deck deck{};
    double seconds{};
    std::unique_ptr<Track> track{};
    unsigned slot{};
    double duration{};
    Stop before{};
    LoadOptions load{};
    float launchSpeed{};
    double loopEnd{};
    bool repeat{};
    BeatEdit beat{};
};

struct Progress
{
    std::uint64_t count{};    // Ring entries, for reclaiming PCM and maps on the producer.
    std::uint64_t sequence{}; // All accepted edits, including stops.
};

// Single control producer, single render consumer. Publish the ring boundary
// and both trailing stops together, so audio can never see half an edit.
class TransportQueue
{
    struct Boundary
    {
        Progress progress;
        std::array<Stop, kDeckCount> stops{};
        // The loop and the jump to its new position must reach the same block.
        std::array<Parameters, kDeckCount> parameters{};
    };

  public:
    void reclaim(Progress acknowledged) noexcept
    {
        while (reclaimed != acknowledged.count)
        {
            auto &command = commands[reclaimed++ % commands.size()];
            command.track.reset();
            command.beat.timing.beatFrames.reset();
        }
    }

    auto sequence() const noexcept -> std::uint64_t { return pending.progress.sequence; }

    auto full(std::size_t needed = 1) const noexcept -> bool
    {
        return commands.size() - (pending.progress.count - reclaimed) < needed;
    }

    // After validation and a successful space check. A later command carries
    // any preceding stop for its own deck, even if the reader skips a boundary.
    auto push(Command command) noexcept -> std::uint64_t
    {
        stage(std::move(command));
        return publish();
    }

    auto push(Command command, const Parameters &parameters) noexcept -> std::uint64_t
    {
        pending.parameters[static_cast<std::size_t>(command.deck)] = parameters;
        return push(std::move(command));
    }

    // Knob edits do not consume command slots or advance the transport sequence.
    void setParameters(std::size_t index, const Parameters &parameters) noexcept
    {
        pending.parameters[index] = parameters;
        boundary.publish(pending);
    }

    // Reserve space for all eight entries before calling. Only the final boundary
    // is visible to render, even if the bank straddles the end of the ring.
    auto pushPadBank(Deck deck,
                     std::array<std::unique_ptr<Track>, kSampleSlotCount> &tracks) noexcept
        -> std::uint64_t
    {
        for (unsigned slot = 0; slot < tracks.size(); ++slot)
            stage({Action::installPad, deck, 0., std::move(tracks[slot]), slot});
        return publish();
    }

    // Always has space. Consecutive stops coalesce until the next edit on this
    // deck. A redundant pause must not erase a pending return position.
    auto stop(std::size_t index, std::optional<double> cue, bool keepPlaying) noexcept
        -> std::uint64_t
    {
        auto &stop = pending.stops[index];
        if (!cue && stop.sequence != 0 && !stop.keepPlaying)
            return stop.sequence;
        stop.sequence = pending.progress.sequence + 1;
        stop.keepPlaying = keepPlaying;
        if (cue)
        {
            stop.cue = cue;
            stop.cueSequence = stop.sequence;
        }
        return publish();
    }

    auto releaseSample(std::size_t deck, unsigned slot) noexcept -> std::uint64_t
    {
        pending.stops[deck].sampleReleases[slot] = pending.progress.sequence + 1;
        return publish();
    }

    auto releaseRoll(std::size_t deck) noexcept -> std::uint64_t
    {
        pending.stops[deck].rollRelease = pending.progress.sequence + 1;
        return publish();
    }

    // Direction changes cannot be dropped when the normal ring is full.
    auto setReverse(std::size_t index, bool enabled) noexcept -> std::uint64_t
    {
        auto &stop = pending.stops[index];
        stop.directionSequence = pending.progress.sequence + 1;
        stop.reverse = enabled;
        return publish();
    }

    auto updateSpin(std::size_t index, float velocity) noexcept -> std::uint64_t
    {
        pending.stops[index].spinSequence = pending.progress.sequence + 1;
        pending.stops[index].spinVelocity = velocity;
        return publish();
    }

    // Audio thread. At most 32 commands and two trailing stops per block.
    auto consume(std::array<Voice, kDeckCount> &voices,
                 std::array<Parameters, kDeckCount> &parameters) noexcept -> Progress
    {
        const auto &end = boundary.read();
        while (consumed.count != end.progress.count)
        {
            auto &command = commands[consumed.count++ % commands.size()];
            auto &voice = voices[static_cast<std::size_t>(command.deck)];
            applyStop(voice, command.before);
            apply(voice, command);
        }
        for (std::size_t i = 0; i < voices.size(); ++i)
            applyStop(voices[i], end.stops[i]);
        parameters = end.parameters;
        consumed = end.progress;
        return consumed;
    }

  private:
    void stage(Command command) noexcept
    {
        const auto index = static_cast<std::size_t>(command.deck);
        command.before = std::exchange(pending.stops[index], Stop{});
        commands[pending.progress.count++ % commands.size()] = std::move(command);
    }

    auto publish() noexcept -> std::uint64_t
    {
        ++pending.progress.sequence;
        boundary.publish(pending);
        return pending.progress.sequence;
    }

    void applyStop(Voice &voice, const Stop &stop) const noexcept
    {
        for (unsigned i = 0; i < stop.sampleReleases.size(); ++i)
            if (stop.sampleReleases[i] > consumed.sequence)
                voice.releaseSample(i);
        if (stop.rollRelease > consumed.sequence)
            voice.stopRoll();
        // A stop already applied in a previous block may also travel with the
        // next command. Never replay it or apply it to a replacement track.
        if (stop.sequence > consumed.sequence)
        {
            if (!stop.keepPlaying)
                voice.pause();
            if (stop.cue && stop.cueSequence > consumed.sequence)
                voice.seek(*stop.cue);
        }
        // A seek cancels earlier motion. Replay newer gestures in arrival order.
        const auto after = std::max(consumed.sequence, stop.sequence);
        const bool spin = stop.spinSequence > after;
        if (spin && stop.spinSequence < stop.directionSequence)
            voice.updateSpin(stop.spinVelocity);
        if (stop.directionSequence > after)
            voice.setReverse(stop.reverse);
        if (spin && stop.spinSequence > stop.directionSequence)
            voice.updateSpin(stop.spinVelocity);
    }

    static void apply(Voice &voice, Command &command) noexcept
    {
        switch (command.action)
        {
        case Action::replace:
            voice.replace(command.track, command.load);
            break;
        case Action::play:
            voice.play(command.launchSpeed);
            break;
        case Action::sample:
            voice.trigger({command.slot, command.seconds, command.duration, command.repeat});
            break;
        case Action::installPad:
            voice.installPad(command.slot, command.track);
            break;
        case Action::playPad:
            voice.playPad(command.slot);
            break;
        case Action::loopEntry:
            voice.seek(command.seconds, command.loopEnd);
            break;
        case Action::beatJump:
            voice.beatJump(command.beat);
            break;
        case Action::roll:
            voice.queueRoll(command.beat);
            break;
        case Action::seek:
            voice.seek(command.seconds);
            break;
        }
    }

    std::array<Command, 32> commands{};
    Latest<Boundary> boundary;
    Boundary pending{};
    std::uint64_t reclaimed{};
    Progress consumed{};
};
} // namespace dj::audio::detail
