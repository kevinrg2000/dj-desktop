#pragma once

#include "Engine.h"
#include "Mixer.h"
#include "Roll.h"
#include "Sampler.h"
#include "audio/dsp/ChannelFx.h"
#include "audio/dsp/KeyLock.h"
#include "audio/dsp/SpinReader.h"
#include "domain/Vinyl.h"

#include <limits>
#include <optional>

namespace dj::audio::detail
{
class Voice
{
  public:
    void replace(std::unique_ptr<Track> &incoming, LoadOptions options) noexcept
    {
        // The command carries the old buffers back to the control thread.
        stopRoll();
        sampler.reset();
        track.swap(incoming);
        fresh = !options.replacePlaying;
        state = track ? State::ready : State::empty;
        loadGeneration = options.generation;
        if (options.pausedFrame || options.replacePlaying)
            state = State::paused;
        processor.reset();
        keyLock.reset();
        loopBegin = loopEnd = 0;
        reversing = false;
        spinRemaining = 0;
        if (options.replacePlaying)
            processor.start(fadeFrames);
        else
            processor.silence();
        resetPosition(static_cast<double>(options.pausedFrame.value_or(0)));
    }

    void play(float launchSpeed) noexcept
    {
        if (state != State::playing)
        {
            const auto atEnd = position >= static_cast<double>(track->left.size());
            if (atEnd)
                processor.reset();
            // A tempo edit in pause must not retime already consumed frames.
            resetPosition(atEnd ? 0.0 : position);
            state = State::playing;
            starting = true;
            if (launchSpeed != 0.F)
                startSpin(launchSpeed, 0);
            keyLock.reset();
            processor.start(fadeFrames);
        }
    }

    void setReverse(bool enabled) noexcept
    {
        if (state != State::playing || reversing == enabled)
            return;
        spinRemaining = 0;
        stopRoll();
        reversing = enabled;
        resetPosition(position);
        keyLock.reset();
        processor.start(fadeFrames);
    }

    void updateSpin(float velocity) noexcept
    {
        if (velocity == 0.F)
            return cancelSpin();
        if (state == State::playing)
        {
            stopRoll();
            setReverse(false);
            startSpin(velocity, fadeFrames);
        }
    }

    void cancelSpin() noexcept
    {
        if (spinRemaining == 0)
            return;
        spinRemaining = 0;
        keyLock.reset();
        processor.start(fadeFrames);
    }

    void pause() noexcept
    {
        stopRoll();
        cancelSpin();
        reversing = false;
        if (state == State::playing)
        {
            state = State::paused;
            processor.reset();
            processor.start(fadeFrames);
        }
    }

    void seek(double seconds, std::optional<double> loopOut = {}) noexcept;
    void beatJump(const BeatEdit &jump) noexcept;
    // This borrow ends in set(), before the block can be published to the producer.
    void queueRoll(const BeatEdit &request) noexcept { pendingRoll = &request; }
    void stopRoll() noexcept;

    void set(Parameters settings, bool adaptive = false) noexcept;

    void configure(double rate, int fadeLength) noexcept
    {
        pause();
        resetPosition(position);
        fadeFrames = fadeLength;
        outputRate = rate;
        fresh = true;
        level = Ramp{level.target};
        speed = Ramp{speed.target};
        processor.reset();
        sampler.reset();
        keyLock.reset();
        processor.silence();
    }

    auto snapshot() const noexcept -> DeckSnapshot
    {
        DeckSnapshot result{state,      track ? position / track->sampleRateHz : 0.0,
                            duration(), level.target,
                            false,      sampler.active()};
        result.loadGeneration = loadGeneration;
        result.sourceFrame = position;
        result.sourceRate = track ? track->sampleRateHz : 0.;
        result.transportRevision = transportRevision;
        if (track && state == State::playing && !speed.remaining && !spinRemaining && !reversing &&
            loopEnd <= loopBegin && !roll.slot)
            result.stableSpeed = speed.current;
        result.spinning = spinRemaining > 0;
        result.reversing = reversing;
        if (track && loopEnd > loopBegin)
            result.confirmedLoop =
                LoopBounds{loopBegin / track->sampleRateHz, loopEnd / track->sampleRateHz};
        result.rollSlot = roll.slot;
        return result;
    }

    // Source seconds after accounting for the integrated error of the linear speed ramp.
    auto secondsAtSpeed(const BeatReference &grid) const noexcept -> std::optional<double>
    {
        if (state != State::playing || !track || loadGeneration != grid.generation ||
            spinRemaining || reversing || loopEnd > loopBegin || grid.anchorSeconds >= duration())
            return {};
        const auto rampOffset = (speed.current - speed.target) *
                                static_cast<double>(std::max(0, speed.remaining - 1)) /
                                (2. * outputRate);
        return position / track->sampleRateHz + rampOffset;
    }
    auto multiplier() const noexcept -> double { return speed.target; }

    void trigger(Sampler::Trigger sample) noexcept
    {
        sampler.trigger(sample, *track, outputRate, fadeFrames);
    }

    void installPad(unsigned slot, std::unique_ptr<Track> &incoming) noexcept
    {
        sampler.install(slot, incoming);
    }
    void playPad(unsigned slot) noexcept { sampler.playPad(slot, outputRate, fadeFrames); }
    void setPadLevel(unsigned slot, float gain) noexcept
    {
        sampler.setPadLevel(slot, gain, fadeFrames);
    }

    void releaseSample(unsigned slot) noexcept { sampler.release(slot, fadeFrames); }
    void stopStoredPads() noexcept { sampler.stopStoredPads(); }

    struct Frame
    {
        Stereo output, transport, master;
    };

    auto generation() const noexcept -> std::uint64_t { return loadGeneration; }

    auto next(float send = 1.F) noexcept -> Frame
    {
        processor.begin(send);
        const auto playing = state == State::playing;
        const auto sample = playing ? advance() : processor.next({});
        if (roll.slot)
            advanceRoll();
        const auto gain = filterOutput.next();
        // A pad or the tail of a pause must not credit a silent library track.
        const auto pads = sampler.addTo({}, fadeFrames);
        const Stereo full{sample.left + pads.left, sample.right + pads.right};
        return {scaled(full, gain), playing ? scaled(processor.master({}), gain) : Stereo{},
                scaled(processor.master(pads), gain)};
    }

    void gate(bool closed) noexcept { processor.gate(starting, closed || level.target == 0); }
    Ramp level{1.0F};
    ChannelFx processor;

  private:
    auto duration() const noexcept -> double
    {
        return track ? static_cast<double>(track->left.size()) / track->sampleRateHz : 0.0;
    }

    void reposition(double frame) noexcept;
    void resolveRoll() noexcept;
    void advanceRoll() noexcept;
    void fadeRoll(double step) noexcept;
    auto rollBoundaryAttack() const noexcept -> bool;

    void resetPosition(double frame) noexcept
    {
        // Keep a seek followed by a return in the same block observable.
        ++transportRevision;
        origin = position = frame;
        elapsed = 0;
    }

    auto frameAt(std::size_t frame) const noexcept -> Stereo
    {
        return {safeSample(track->left[frame]), safeSample(track->right[frame])};
    }

    auto advance() noexcept -> Stereo
    {
        const auto length = track->left.size();
        const bool looping = loopEnd > loopBegin;
        // Fractional transport boundaries are exact. Only samples in [IN, OUT) are readable.
        const auto first = looping ? std::ceil(loopBegin) : 0.;
        const auto past = looping ? std::ceil(loopEnd) : static_cast<double>(length);
        const auto cursor = std::max(position, first);
        const auto index =
            std::min(static_cast<std::size_t>(cursor), static_cast<std::size_t>(past) - 1);
        const auto fraction = static_cast<float>(cursor - static_cast<double>(index));
        const auto nextFrame = index + 1 < static_cast<std::size_t>(past)
                                   ? index + 1
                                   : (looping ? static_cast<std::size_t>(first) : index);
        const auto end = static_cast<double>(length);
        const bool changing = speed.remaining > 0;
        const auto ratio = track->sampleRateHz / outputRate;
        const auto multiplier = speed.next();
        if (spinRemaining > 0)
            return spin(blend(frameAt(index), frameAt(nextFrame), fraction), ratio, multiplier);
        if (reversing && !looping && position <= 0.)
            return processor.next({});
        const auto step = ratio * multiplier;
        const auto source = roll.slot
                                ? roll.read(*track, locked ? &keyLock : nullptr, ratio, multiplier)
                            : locked ? keyLock.next(*track, cursor, ratio, multiplier, first,
                                                    looping ? past : 0., reversing)
                                     : blend(frameAt(index), frameAt(nextFrame), fraction);
        if (reversing)
            return reverseFrame(source, step, looping);
        const auto sample = processor.process(source);
        const auto untilEnd = (end - position) / step;
        // Derive the cursor from an integer output-frame count, avoiding repeated
        // addition of a fractional sample-rate ratio over the lifetime of a track.
        if (changing)
            resetPosition(position + step);
        else
            position = origin + static_cast<double>(++elapsed) * step;
        if (looping)
        {
            const auto output = processor.next(sample);
            if (position >= loopEnd - loopEnd * kEndTolerance)
                wrap(step);
            return output;
        }
        const auto tail = std::min(1.0, untilEnd / static_cast<double>(fadeFrames));
        const auto output = processor.next(sample, static_cast<float>(tail));
        // Converting a requested seek time to source frames and back can land
        // a few ULPs before the mathematical end of the final output frame.
        if (position >= end - end * kEndTolerance)
        {
            state = State::ended;
            position = end;
            processor.silence();
        }
        return output;
    }

    auto reverseFrame(Stereo source, double step, bool looping) noexcept -> Stereo
    {
        const auto fade = looping ? 1. : std::min(1., position / (step * fadeFrames));
        const auto output = processor.next(processor.process(source), static_cast<float>(fade));
        const auto next = position - step;
        if (looping && next < loopBegin)
        {
            resetPosition(loopPosition(next, loopBegin, loopEnd));
            fadeLoop(step);
        }
        else
            resetPosition(std::max(0., next));
        return output;
    }

    void startSpin(float velocity, int ramp) noexcept
    {
        // Each new measured velocity takes over from the current sample speed.
        launch = Ramp{spinRemaining ? spinRate : speed.current};
        launch.set(velocity, ramp);
        spinRate = launch.current;
        spinLength = std::max(1, static_cast<int>(outputRate * vinyl::returnSeconds(velocity)));
        spinRemaining = spinLength;
    }

    // Scratch deliberately bypasses time stretching while velocity crosses zero.
    auto spin(Stereo raw, double ratio, float nominal) noexcept -> Stereo
    {
        // Zero slope and curvature at both ends avoid a tug towards pitch between MIDI packets.
        const auto t = static_cast<double>(spinRemaining) / spinLength;
        const auto momentum = t * t * t * (10. + t * (6. * t - 15.));
        spinRate = static_cast<float>(nominal + (launch.next() - nominal) * momentum);
        const auto step = ratio * spinRate;
        const auto end = static_cast<double>(track->left.size());
        const bool looping = loopEnd > loopBegin;
        if (std::abs(step) > 1.)
        {
            const auto region = looping ? SpinReader::Region{loopBegin, std::min(loopEnd, end)}
                                        : SpinReader::Region{0., end};
            const auto filtered = spinReader.read(*track, region, position, step);
            raw =
                blend(raw, filtered, static_cast<float>(std::min(1., (std::abs(step) - 1.) * 2.)));
        }
        // Fade through stationary samples rather than holding a DC value at the turn.
        const auto sample =
            processor.process(scaled(raw, std::min(1.F, std::abs(spinRate) * 10.F)));
        const auto distance = step < 0. ? position : end - position;
        const auto remaining =
            looping || step == 0. ? 1. : std::min(1., distance / (std::abs(step) * fadeFrames));
        const auto output = processor.next(sample, static_cast<float>(remaining));
        resetPosition(position + step);
        if (looping && (position < loopBegin || position >= loopEnd))
        {
            resetPosition(loopPosition(position, loopBegin, loopEnd));
            fadeLoop(std::abs(step));
        }
        else if (position < 0.)
        {
            resetPosition(0.);
            startSpin(0.F, 0);
        }
        else if (position >= end)
        {
            state = State::ended;
            resetPosition(end);
            spinRemaining = 0;
            processor.silence();
        }
        if (spinRemaining == 1)
            cancelSpin();
        else if (spinRemaining > 0)
            --spinRemaining;
        return output;
    }

    void wrap(double step) noexcept
    {
        const auto length = loopEnd - loopBegin;
        const auto excess = std::max(0.0, position - loopEnd);
        resetPosition(loopBegin + (excess - std::floor(excess / length) * length));
        fadeLoop(step);
    }

    auto hasBoundaryAttack(double begin, double end) const noexcept -> bool;
    void fadeLoop(double step) noexcept;

    static constexpr auto kEndTolerance = 4.0 * std::numeric_limits<double>::epsilon();
    Sampler sampler;
    Roll roll;
    const BeatEdit *pendingRoll{};
    KeyLock keyLock;
    bool locked{}, starting{}, reversing{}, fresh{true}, preserveAttack{};
    Ramp speed{1}, filterOutput{1};
    SpinReader spinReader;
    Ramp launch{0.F};
    float spinRate{};
    int spinRemaining{}, spinLength{};
    double loopBegin{}, loopEnd{};
    std::unique_ptr<Track> track;
    std::uint64_t loadGeneration{}, transportRevision{};
    State state{State::empty};
    double outputRate{48000.0};
    double position{};
    double origin{};
    std::uint64_t elapsed{};
    int fadeFrames{1};
};
} // namespace dj::audio::detail
