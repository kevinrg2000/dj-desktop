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

    static auto padded(double rate, std::size_t frames) -> audio::Track
    {
        if (frames < 2 || frames > 48000U * kMaxCaptureSeconds)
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

    auto pass(double rate, std::size_t frames) const -> audio::Track
    {
        auto result = padded(rate, frames);
        const double ratio = current.sampleRateHz / rate;
        // Align the actual endpoints. At exactly 2x the last attack would
        // otherwise round to the first frame beyond the destination.
        const double step = (length() - 1.) / static_cast<double>(frames - 1);
        // The nominal whole-take speed is validated before rendering. A
        // tick boundary or the intermediate length may round a few frames
        // past 2x. Bound the grain speed but keep the exact transport step.
        const double speed = std::min(2., step / ratio);
        auto lock = audio::detail::KeyLock::forOfflineTake();
        // Advance one complete grain in silence so the first real attack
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

    void fit(double rate, std::size_t frames)
    {
        const auto native = length() * rate / current.sampleRateHz;
        const auto speed = native / static_cast<double>(frames);
        if (speed < .5 || speed > 2.)
        {
            const auto middle = static_cast<std::size_t>(std::llround(native / std::sqrt(speed)));
            current = pass(rate, middle);
        }
        current = pass(rate, frames);
    }

    struct Stereo
    {
        double left, right;
    };

    auto read(std::size_t frame) const -> Stereo
    {
        return {peak * current.left[kHead + frame], peak * current.right[kHead + frame]};
    }
};
} // namespace dj::clips::detail
