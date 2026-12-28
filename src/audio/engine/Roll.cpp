#include "Roll.h"

#include <algorithm>
#include <cmath>

namespace dj::audio::detail
{
namespace
{
// Wrap in measured beats before converting back to a source-frame distance.
// If either loop edge lies outside the map, use one fixed clock for the whole turn.
auto mappedLength(const BeatEdit &edit, double position, double beats) noexcept
    -> std::optional<double>
{
    const auto &grid = edit.timing;
    const auto begin = edit.beginFrame, end = edit.endFrame;
    if (end <= begin)
    {
        const auto result = grid::shiftByBeats(grid, position, beats);
        return result ? std::optional{std::abs(*result - position)} : std::nullopt;
    }
    const auto total = grid::beatsBetween(grid, begin, end);
    const auto offset = grid::beatsBetween(grid, begin, position);
    if (!total || !offset || *total <= 0.)
        return {};
    const auto target = *offset + beats;
    const auto wrapped = loopPosition(target, 0., *total);
    const auto frame = grid::shiftByBeats(grid, begin, wrapped);
    if (!frame)
        return {};
    const auto delta = *frame - position;
    return std::abs(delta + std::round((target - wrapped) / *total) * (end - begin));
}
} // namespace

auto BeatEdit::fitsRoll(double rate) const noexcept -> bool
{
    const auto beats = rollBeats(slot);
    if (beats == 0.)
        return false;
    if (endFrame <= beginFrame)
        return true;
    const auto available = grid::beatsBetween(timing, beginFrame, endFrame)
                               .value_or((endFrame - beginFrame) * timing.bpm100 / (rate * 6000.));
    return beats <= available + 1.e-10;
}

auto BeatEdit::rollLength(double rate, double position, bool reverse) const noexcept -> double
{
    const auto count = rollBeats(slot);
    return mappedLength(*this, position, reverse ? -count : count)
        .value_or(rate * 6000. * count / timing.bpm100);
}

void Roll::start(const BeatEdit &edit, const Track &track, double position, bool reverse) noexcept
{
    const auto looping = edit.endFrame > edit.beginFrame;
    const auto first = static_cast<std::size_t>(std::ceil(edit.beginFrame));
    const auto past =
        looping ? static_cast<std::size_t>(std::ceil(edit.endFrame)) : track.left.size();
    if (first >= past || past > track.left.size())
        return;
    const auto anchor = std::clamp(static_cast<std::size_t>(position), first, past - 1);
    const auto distance = edit.rollLength(track.sampleRateHz, position, reverse);
    const auto limit = looping ? past - first : (reverse ? anchor - first + 1 : past - anchor);
    if (!(distance >= 1.))
        return;
    // A fractional outer loop can contain fewer whole samples than its
    // duration. Limit the address span independently from the beat clock.
    length = looping ? distance : std::min(distance, static_cast<double>(limit));
    frames = std::min(static_cast<std::size_t>(std::ceil(length)), limit);
    // Spread the fractional frame over the whole cycle. Truncating just
    // the last interpolation interval can skip the first attack entirely.
    scale = static_cast<double>(frames) / length;
    region = {first, past, anchor, reverse};
    seam = static_cast<double>(reverse ? anchor - first + 1 : past - anchor) / scale;
    passes = edit.oneShot ? 2U : 0U;
    slot = edit.slot;
}

auto Roll::read(const Track &track, KeyLock *key, double ratio, double speed) const noexcept
    -> Stereo
{
    const auto phase = cursor * scale;
    if (key)
        return key->next(track, phase, ratio, speed, 0., static_cast<double>(frames), false,
                         &region);
    const auto frame = [&](std::size_t offset)
    {
        const auto index = region.physical(offset);
        return Stereo{safeSample(track.left[index]), safeSample(track.right[index])};
    };
    const auto i = std::min(static_cast<std::size_t>(phase), frames - 1);
    const auto next = i + 1 < frames ? i + 1 : 0;
    return blend(frame(i), frame(next), static_cast<float>(phase - static_cast<double>(i)));
}
} // namespace dj::audio::detail
