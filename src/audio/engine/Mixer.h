#pragma once

#include <algorithm>
#include <cmath>

namespace dj::audio::detail
{
struct Stereo
{
    float left{};
    float right{};
};

struct Peaks
{
    float a{}, b{}, left{}, right{};

    void measure(Stereo first, Stereo second, Stereo main) noexcept
    {
        a = std::max(a, std::max(std::abs(first.left), std::abs(first.right)));
        b = std::max(b, std::max(std::abs(second.left), std::abs(second.right)));
        measureMaster(main);
    }

    void measureMaster(Stereo main) noexcept
    {
        left = std::max(left, std::abs(main.left));
        right = std::max(right, std::abs(main.right));
    }
};

inline auto safeSample(float value) noexcept -> float
{
    return std::isfinite(value) ? std::clamp(value, -1.0F, 1.0F) : 0.0F;
}

inline auto blend(Stereo a, Stereo b, float x) noexcept -> Stereo
{
    return {a.left * (1.0F - x) + b.left * x, a.right * (1.0F - x) + b.right * x};
}

inline auto scaled(Stereo input, float gain) noexcept -> Stereo
{
    return {input.left * gain, input.right * gain};
}

// Changes converge in exactly 5 ms (rounded to a whole output frame).
inline auto rampFrames(double rate) noexcept -> int
{
    return std::max(1, static_cast<int>(rate * 0.005 + 0.5));
}

// Interpolate from the last rendered value without advancing a paused cursor.
class Transition
{
  public:
    void start(int frames) noexcept
    {
        previous = last;
        remaining = length = frames;
    }

    void silence() noexcept
    {
        remaining = 0;
        last = {};
    }

    auto next(Stereo sample) noexcept -> Stereo
    {
        if (remaining > 0)
        {
            --remaining;
            const auto weight = static_cast<float>(remaining) / static_cast<float>(length);
            sample = blend(sample, previous, weight);
        }
        last = sample;
        return sample;
    }

  private:
    Stereo previous{};
    Stereo last{};
    int remaining{};
    int length{};
};

struct Ramp
{
    float current;
    float target{current};
    int remaining{};

    void set(float value, int frames) noexcept
    {
        if (frames <= 0)
            *this = Ramp{value};
        else if (target != value)
        {
            target = value;
            remaining = frames;
        }
    }

    auto next() noexcept -> float
    {
        if (remaining > 0)
        {
            current += (target - current) / static_cast<float>(remaining);
            --remaining;
        }
        return current;
    }
};

struct Monitor
{
    bool a{}, b{};
    // Match the Cue volume shown before the first pad, PFL or knob event.
    float mix{}, volume{.5F};
};

struct OutputMix
{
    Ramp master{1}, a{0}, b{0}, mix{0}, volume{0};

    void set(float gain, Monitor monitor, int length) noexcept
    {
        const auto weight = monitor.a && monitor.b ? 0.5F : 1.0F;
        master.set(gain, length);
        a.set(monitor.a ? weight : 0.0F, length);
        b.set(monitor.b ? weight : 0.0F, length);
        mix.set(monitor.mix, length);
        volume.set(monitor.volume, length);
    }

    auto cue(Stereo first, Stereo second, Stereo main, Stereo preview = {}) noexcept -> Stereo
    {
        const auto x = scaled(first, a.next());
        const auto y = scaled(second, b.next());
        return scaled(blend({x.left + y.left + preview.left, x.right + y.right + preview.right},
                            main, mix.next()),
                      volume.next());
    }
};
} // namespace dj::audio::detail
