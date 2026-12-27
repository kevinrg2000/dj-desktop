#include "Voice.h"

#include <algorithm>
#include <cmath>

namespace dj::audio::detail
{
namespace
{
auto wrappedBeats(double offset, double beats, double length) noexcept -> double
{
    // Source seconds and measured coordinates can round either side of the exclusive OUT.
    constexpr double kBeatTolerance = 1.e-10;
    const auto step = std::remainder(beats, length);
    if (std::abs(step) < kBeatTolerance)
        return offset;
    const auto target = loopPosition(offset + step, 0., length);
    return length - target < kBeatTolerance ? 0. : target;
}

auto loopTarget(const BeatJump &jump, double frame, double framesPerBeat) noexcept -> double
{
    const auto begin = jump.beginFrame, end = jump.endFrame;
    const auto current = loopPosition(frame, begin, end);
    const auto &timing = jump.timing;
    const auto length = grid::beatsBetween(timing, begin, end);
    const auto offset = grid::beatsBetween(timing, begin, current);
    if (length && *length > 0. && offset)
    {
        const auto beat = wrappedBeats(*offset, jump.beats, *length);
        const auto target = grid::shiftByBeats(timing, begin, beat);
        if (target)
            return loopPosition(*target, begin, end);
    }
    const auto beat =
        wrappedBeats((current - begin) / framesPerBeat, jump.beats, (end - begin) / framesPerBeat);
    return loopPosition(begin + beat * framesPerBeat, begin, end);
}
} // namespace

void Voice::seek(double seconds, std::optional<double> loopOut) noexcept
{
    cancelSpin();
    reversing = reversing && loopOut.has_value();
    if (seconds >= duration())
    {
        processor.reset();
        keyLock.reset();
        state = State::ended;
        resetPosition(static_cast<double>(track->left.size()));
        transition.silence();
        return;
    }
    // OUT is exclusive. Enter on the last source frame inside the saved interval.
    reposition(reversing ? std::ceil(*loopOut * track->sampleRateHz) - 1.
                         : seconds * track->sampleRateHz);
}

void Voice::beatJump(const BeatJump &jump) noexcept
{
    const bool looping = jump.endFrame > jump.beginFrame;
    if (!track || jump.generation != loadGeneration ||
        (!looping && state == State::ended && jump.beats > 0))
        return;
    const auto framesPerBeat = track->sampleRateHz * 6000. / jump.timing.bpm100;
    const auto last = static_cast<double>(track->left.size() - 1);
    const auto target = looping ? loopTarget(jump, position, framesPerBeat)
                                : std::clamp(grid::shiftByBeats(jump.timing, position, jump.beats)
                                                 .value_or(position + jump.beats * framesPerBeat),
                                             0., last);
    // A whole number of loop turns must not restart the DSP or retrigger a fade.
    constexpr double kFrameTolerance = 1.e-7;
    if (std::abs(target - position) <= kFrameTolerance)
        return;
    reposition(target);
}

void Voice::reposition(double frame) noexcept
{
    if (state == State::ended)
        state = State::paused;
    resetPosition(frame);
    processor.reset();
    keyLock.reset();
    if (state == State::playing)
        transition.start(fadeFrames);
}
} // namespace dj::audio::detail
