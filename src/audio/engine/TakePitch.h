#pragma once

#include "audio/dsp/KeyLock.h"
#include "domain/Arrangement.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>
#include <stdexcept>

namespace dj::clips::detail
{
// Worker only. Keep the crop and at most one destination, independent of
// the number of occurrences or repetitions in the arrangement.
class TakePitch
{
    // Keep both alignment boundaries outside the audible crop. The head
    // fits a 20 ms grain at 48 kHz and 2x, with room for tick rounding.
    static constexpr double kPreRollSeconds = .020;
    static constexpr std::size_t kHead = 2048;
    static constexpr std::size_t kTail = 8192;
    audio::Track current;
    double peak{1.};

    static auto padded(double rate, std::size_t frames, unsigned seconds = kMaxCaptureSeconds)
        -> audio::Track
    {
        if (frames < 2 || frames > 48000U * seconds)
            throw std::runtime_error("Duración no válida para conservar el tono.");
        audio::Track result;
        result.sampleRateHz = rate;
        result.left.resize(frames + kHead + kTail);
        result.right.resize(frames + kHead + kTail);
        return result;
    }

    auto length() const -> double
    {
        return static_cast<double>(current.left.size() - kHead - kTail);
    }

    // Offline alignment can reach beyond a crop by one hop plus its search
    // radius. Reflect sustained edges within the trim, but never mirror an
    // isolated attack (the same 5x crest threshold as KeyLock).
    auto extendEdge(bool tail) -> bool
    {
        const auto frames = current.left.size() - kHead - kTail;
        const auto width = std::min(kHead, frames - 1);
        const auto edge = tail ? kHead + frames - 1 : kHead;
        double sum{}, largest{};
        for (std::size_t i = 0; i <= width; ++i)
        {
            const auto index = tail ? edge - i : edge + i;
            const auto l = current.left[index], r = current.right[index];
            const double power = l * l + r * r;
            sum += power;
            largest = std::max(largest, power);
        }
        if (width == 0 || largest * static_cast<double>(width + 1) >= 25. * sum)
            return false;
        // Synced notes can have less than one grain of source material.
        for (std::size_t i = 1; i <= kHead; ++i)
        {
            const auto phase = i % (2 * width);
            const auto distance = std::min(phase, 2 * width - phase);
            const auto from = tail ? edge - distance : edge + distance;
            const auto to = tail ? edge + i : edge - i;
            current.left[to] = current.left[from];
            current.right[to] = current.right[from];
        }
        return true;
    }

    // A phase-matched grain need not end at the original boundary. Anchor
    // both channels to that boundary before the rate-changing FIR.
    void anchorEdge(audio::Track &result, bool tail) const
    {
        const auto available = std::min(current.left.size(), result.left.size()) - kHead - kTail;
        const auto width =
            std::min(available / 2, static_cast<std::size_t>(result.sampleRateHz * .003));
        const auto ratio = current.sampleRateHz / result.sampleRateHz;
        for (std::size_t i = 0; i < width; ++i)
        {
            const auto position = static_cast<double>(i) * ratio;
            const auto index = static_cast<std::size_t>(position);
            const auto from = tail ? current.left.size() - kTail - 1 - index : kHead + index;
            const auto next = tail ? from - 1 : from + 1;
            const auto fraction = static_cast<float>(position - static_cast<double>(index));
            const auto to = tail ? result.left.size() - kTail - 1 - i : kHead + i;
            const auto x = static_cast<float>(i) / static_cast<float>(width);
            const auto w = x * x * (3.F - 2.F * x);
            const auto l = std::lerp(current.left[from], current.left[next], fraction);
            const auto r = std::lerp(current.right[from], current.right[next], fraction);
            result.left[to] = std::lerp(l, result.left[to], w);
            result.right[to] = std::lerp(r, result.right[to], w);
        }
    }

    auto pass(double rate, std::size_t frames, bool note) -> audio::Track
    {
        // Only the intermediate for a +12 semitone note can reach twice
        // the capture limit, before resampling to the original duration.
        auto result = padded(rate, frames, 2U * kMaxCaptureSeconds);
        const auto head = note && extendEdge(false);
        const auto tail = note && extendEdge(true);
        const double ratio = current.sampleRateHz / rate;
        // Align the actual endpoints. At exactly 2x the last attack would
        // otherwise round to the first frame beyond the destination.
        const double step = (length() - 1.) / static_cast<double>(frames - 1);
        // The nominal whole-take speed is validated before rendering. A
        // tick boundary or the intermediate length may round a few frames
        // past 2x. Bound the grain speed but keep the exact transport step.
        const double speed = std::min(2., step / ratio);
        auto lock = audio::detail::KeyLock::forOfflineTake();
        // Advance one complete grain in the guard so the first real attack
        // can be aligned instead of snapping it to the start of the track.
        const auto preRoll = static_cast<std::size_t>(rate * kPreRollSeconds);
        for (std::size_t i = preRoll; i > 0; --i)
            lock.next(current, kHead - static_cast<double>(i) * step, ratio, speed, 0., 0.);
        for (std::size_t i = 0; i < frames; ++i)
        {
            const auto sample =
                lock.next(current, kHead + static_cast<double>(i) * step, ratio, speed, 0., 0.);
            if (!std::isfinite(sample.left) || !std::isfinite(sample.right))
                throw std::runtime_error("No se pudo conservar el tono de la toma.");
            result.left[kHead + i] = sample.left;
            result.right[kHead + i] = sample.right;
        }
        if (head)
            anchorEdge(result, false);
        if (tail)
            anchorEdge(result, true);
        return result;
    }

  public:
    TakePitch(const audio::Track &input, std::size_t offset, std::size_t frames)
        : current(padded(input.sampleRateHz, frames))
    {
        const auto left = std::span{input.left}.subspan(offset, frames);
        const auto right = std::span{input.right}.subspan(offset, frames);
        // KeyLock limits its input to full scale. Scale both channels
        // together and restore headroom before adding to the mix.
        for (std::size_t i = 0; i < frames; ++i)
            peak = std::max({peak, std::abs(double{left[i]}), std::abs(double{right[i]})});
        for (std::size_t i = 0; i < frames; ++i)
        {
            current.left[kHead + i] = static_cast<float>(left[i] / peak);
            current.right[kHead + i] = static_cast<float>(right[i] / peak);
        }
    }

    void fit(double rate, std::size_t frames, bool note)
    {
        const auto native = length() * rate / current.sampleRateHz;
        const auto speed = native / static_cast<double>(frames);
        if (speed < .5 || speed > 2.)
        {
            const auto middle = static_cast<std::size_t>(std::llround(native / std::sqrt(speed)));
            current = pass(rate, middle, note);
        }
        current = pass(rate, frames, note);
    }

    struct Stereo
    {
        double left, right;
    };

    auto read(std::size_t frame) const -> Stereo
    {
        return {peak * current.left[kHead + frame], peak * current.right[kHead + frame]};
    }

    auto readFiltered(const auto &filter, double position) const -> Stereo
    {
        const auto frames = current.left.size() - kHead - kTail;
        const auto value = filter.read(std::span{current.left}.subspan(kHead, frames),
                                       std::span{current.right}.subspan(kHead, frames), position);
        return {peak * value.left, peak * value.right};
    }
};
} // namespace dj::clips::detail
