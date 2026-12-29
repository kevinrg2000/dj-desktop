#include "Voice.h"

#include <algorithm>
#include <cmath>
#include <span>

namespace dj::audio::detail
{
namespace
{
struct Edge
{
    double mean{}, variance{}, peakSquared{};
};

// Trim the two extremes before comparing backgrounds. An isolated attack can
// be positive or negative and must not itself look like a sustained step.
auto edge(std::span<const float> samples) noexcept -> Edge
{
    double sum{}, squares{};
    double low = 1., high = -1.;
    for (const auto sample : samples)
    {
        const double x = safeSample(sample);
        sum += x;
        squares += x * x;
        low = std::min(low, x);
        high = std::max(high, x);
    }
    const auto count = static_cast<double>(samples.size() - 2);
    const auto mean = (sum - low - high) / count;
    const auto variance = (squares - low * low - high * high) / count - mean * mean;
    const auto peak = std::max(high - mean, mean - low);
    return {mean, std::max(0., variance), peak * peak};
}

enum class Seam
{
    step,
    steady,
    attack
};

auto classify(std::span<const float> samples) noexcept -> Seam
{
    constexpr std::size_t kProbeFrames = 64;
    const auto count = std::min(kProbeFrames, samples.size() / 2);
    const auto head = edge(samples.first(count)), tail = edge(samples.last(count));
    const auto variance = head.variance + tail.variance;
    const auto change = head.mean - tail.mean;
    // Reject a difference over three standard errors in either channel.
    if (change * change > 9. * variance / static_cast<double>(count - 2) + 1.e-14)
        return Seam::step;
    const auto peak = std::max(head.peakSquared, tail.peakSquared);
    return peak > 25. * variance && peak > 1.e-14 ? Seam::attack : Seam::steady;
}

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

auto loopTarget(const BeatEdit &jump, double frame, double framesPerBeat) noexcept -> double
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

void Voice::set(Parameters settings, bool adaptive) noexcept
{
    const auto &p = settings.values;
    const auto immediate = state != State::playing || starting;
    if (adaptive && track)
    {
        settings.eq.low *= track->eqRoots[0];
        settings.eq.mid *= track->eqRoots[1];
        settings.eq.high *= track->eqRoots[2];
    }
    processor.set(settings, immediate);
    filterOutput.set(settings.filterOutput, fresh ? 0 : fadeFrames);
    fresh = false;
    const bool looping = p.loop && track && p.loopEnd <= duration();
    const auto begin = looping ? p.loopStart * track->sampleRateHz : 0;
    const auto end =
        looping ? std::min(static_cast<double>(track->left.size()), p.loopEnd * track->sampleRateHz)
                : 0;
    const bool loopChanged = begin != loopBegin || end != loopEnd;
    if (loopChanged || p.speed != speed.target)
        ++transportRevision;
    if (loopChanged)
        preserveAttack = hasBoundaryAttack(begin, end);
    if (p.keyLock != locked || (locked && loopChanged))
    {
        keyLock.reset();
        locked = p.keyLock;
        if (state == State::playing)
            transition.start(fadeFrames);
    }
    speed.set(p.speed, immediate ? 0 : fadeFrames);

    starting = false;
    loopBegin = begin;
    loopEnd = std::ceil(begin) < std::ceil(end) ? end : 0.;
    if (loopEnd > loopBegin && (position < loopBegin || position >= loopEnd))
    {
        if (state == State::ended)
            state = State::paused;
        resetPosition(loopPosition(position, loopBegin, loopEnd));
        keyLock.reset();
        transition.start(fadeFrames);
    }
    if (loopChanged || pendingRoll)
        resolveRoll();
}

auto Voice::hasBoundaryAttack(double begin, double end) const noexcept -> bool
{
    if (!track || end <= begin)
        return false;
    const auto first = static_cast<std::size_t>(std::ceil(begin));
    const auto past = static_cast<std::size_t>(std::ceil(end));
    if (past - first < 64)
        return false;
    const auto left = classify(std::span(track->left).subspan(first, past - first));
    const auto right = classify(std::span(track->right).subspan(first, past - first));
    return left != Seam::step && right != Seam::step &&
           (left == Seam::attack || right == Seam::attack);
}

void Voice::fadeLoop(double step) noexcept
{
    // Do not cancel an existing seek or start transition. Scratch always fades.
    if (roll.slot || (preserveAttack && spinRemaining == 0))
        return;
    const auto length = loopEnd - loopBegin;
    // Keep the seam transition shorter than the loop, even on a short roll.
    const auto fade =
        std::clamp(0.25 * length / std::max(step, 1.e-12), 1.0, static_cast<double>(fadeFrames));
    transition.start(static_cast<int>(fade));
}

void Voice::seek(double seconds, std::optional<double> loopOut) noexcept
{
    stopRoll();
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

void Voice::beatJump(const BeatEdit &jump) noexcept
{
    stopRoll();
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

auto Voice::rollBoundaryAttack() const noexcept -> bool
{
    if (roll.frames < 64)
        return false;
    const auto classifyChannel = [this](std::span<const float> channel)
    {
        std::array<float, 128> samples{};
        const auto count = std::min(samples.size() / 2, roll.frames / 2);
        for (std::size_t i = 0; i < count; ++i)
        {
            samples[i] = channel[roll.region.physical(i)];
            samples[i + count] = channel[roll.region.physical(roll.frames - count + i)];
        }
        return classify(std::span(samples).first(2 * count));
    };
    const auto left = classifyChannel(track->left), right = classifyChannel(track->right);
    return left != Seam::step && right != Seam::step &&
           (left == Seam::attack || right == Seam::attack);
}

void Voice::stopRoll() noexcept
{
    pendingRoll = nullptr;
    if (!roll.slot)
        return;
    roll = {};
    keyLock.reset();
    if (state == State::playing)
        transition.start(fadeFrames);
}

void Voice::resolveRoll() noexcept
{
    const auto *request = pendingRoll;
    stopRoll();
    if (!request || state != State::playing || spinRemaining || !track ||
        request->generation != loadGeneration || request->beginFrame != loopBegin ||
        request->endFrame != loopEnd || (reversing && position <= 0. && loopEnd <= loopBegin))
        return;
    roll.start(*request, *track, position, reversing);
    if (roll.slot)
    {
        roll.preserveAttack = rollBoundaryAttack();
        keyLock.reset();
    }
}

void Voice::advanceRoll() noexcept
{
    if (state != State::playing || (reversing && position <= 0. && loopEnd <= loopBegin))
        return stopRoll();
    const auto step = track->sampleRateHz / outputRate * speed.current;
    const auto before = roll.cursor;
    // Compensate the fractional rate conversion. Otherwise an exact
    // two-cycle action can remain latched for one extra output frame.
    const auto increment = step - roll.roundoff;
    roll.cursor += increment;
    roll.roundoff = (roll.cursor - before) - increment;
    if (roll.cursor < roll.length - roll.length * kEndTolerance)
    {
        // Only the audible cursor crossing OUT is a seam. The slip cursor
        // can independently wrap many times without touching this fade.
        if (before < roll.seam && roll.cursor >= roll.seam && !preserveAttack)
            fadeRoll(step);
        return;
    }
    if (roll.passes && --roll.passes == 0)
        return stopRoll();
    roll.cursor = loopPosition(std::max(0., roll.cursor - roll.length), 0., roll.length);
    if (!roll.preserveAttack)
        fadeRoll(step);
}

void Voice::fadeRoll(double step) noexcept
{
    const auto fade = std::clamp(.25 * roll.length / step, 1., static_cast<double>(fadeFrames));
    transition.start(static_cast<int>(fade));
}
} // namespace dj::audio::detail
