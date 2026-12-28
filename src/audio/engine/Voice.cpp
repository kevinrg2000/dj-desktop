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
    if (preserveAttack && spinRemaining == 0)
        return;
    const auto length = loopEnd - loopBegin;
    // Keep the seam transition shorter than the loop, even on a short roll.
    const auto fade =
        std::clamp(0.25 * length / std::max(step, 1.e-12), 1.0, static_cast<double>(fadeFrames));
    transition.start(static_cast<int>(fade));
}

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
