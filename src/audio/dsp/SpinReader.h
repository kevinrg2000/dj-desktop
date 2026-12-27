#pragma once

#include "audio/engine/Engine.h"
#include "audio/engine/Mixer.h"

#include <array>
#include <numbers>

namespace dj::audio::detail
{
// Three-lobe windowed sinc. Build once with the voice, never during render.
// The low-pass width tracks the source frames skipped per output frame.
class SpinReader
{
  public:
    SpinReader() noexcept
    {
        kernel[0] = 1.F;
        for (std::size_t i = 1; i < kernel.size(); ++i)
        {
            const auto x = std::numbers::pi * static_cast<double>(i) / kResolution;
            const auto window = x / kLobes;
            kernel[i] = static_cast<float>((std::sin(x) / x) * (std::sin(window) / window));
        }
    }

    struct Region
    {
        double begin{}, end{};
    };

    auto read(const Track &track, Region region, double position, double step) const noexcept
        -> Stereo
    {
        // At most 85 taps, including 48 kHz sources at 12x into 44.1 kHz.
        const auto width = std::clamp(std::abs(step), 1., 14.);
        const auto radius = kLobes * width;
        const auto first = static_cast<int>(std::ceil(std::max(region.begin, position - radius)));
        const auto past = static_cast<int>(std::ceil(std::min(region.end, position + radius)));
        const auto scale = kResolution / width;
        Stereo sum{};
        float weight{};
        for (int i = first; i < past; ++i)
        {
            const auto distance = std::abs(position - i) * scale;
            const auto index = std::min(kernel.size() - 1, static_cast<std::size_t>(distance + .5));
            const auto w = kernel[index];
            const auto frame = static_cast<std::size_t>(i);
            sum.left += w * safeSample(track.left[frame]);
            sum.right += w * safeSample(track.right[frame]);
            weight += w;
        }
        return weight > .001F ? scaled(sum, 1.F / weight) : Stereo{};
    }

  private:
    static constexpr int kResolution = 512, kLobes = 3;
    std::array<float, kResolution * kLobes + 1> kernel{};
};
} // namespace dj::audio::detail
