#pragma once

#include "domain/Vinyl.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace dj::app
{
// MIDI arrival times, not the time of the UI poll. Keep packet counts and the
// intervals over which they accumulated together, including simultaneous packets.
class WheelMotion
{
  public:
    static constexpr double kSecondsPerCount = .012;
    static constexpr double kGapMs = 115.;

    void start(double now)
    {
        *this = {};
        last = now;
    }

    void add(double delta, double now)
    {
        if (!std::isfinite(now) || !std::isfinite(delta) || now < last || delta == 0.)
            return;
        if (now - last > kGapMs)
            return start(now);
        if (delta * counts < 0.)
            start(last);
        // An untimed packet moves the held platter but cannot measure velocity.
        if (!size && now == last)
            return;
        if (size && now == last)
            samples[size - 1].counts += delta;
        else
        {
            while (size && (size == samples.size() || now - samples[0].end >= 42.))
            {
                counts -= samples[0].counts;
                std::move(samples.begin() + 1, samples.begin() + static_cast<std::ptrdiff_t>(size),
                          samples.begin());
                --size;
            }
            samples[size++] = {last, now, delta};
        }
        last = now;
        counts += delta;
    }

    [[nodiscard]] auto speed() const -> float
    {
        if (!size || last <= samples[0].begin)
            return 0.F;
        const auto ms = last - samples[0].begin;
        return vinyl::wheelRate(counts * (1000. * kSecondsPerCount) / ms);
    }

    [[nodiscard]] auto launch(double now) const -> float
    {
        if (!size || now < last || now - last > kGapMs || std::abs(counts) < 3.)
            return 0.F;
        const auto rate = speed();
        if (std::abs(rate) < 1.1F ||
            now - last > std::max(25., 2. * (last - samples[size - 1].begin)))
            return 0.F;
        return rate;
    }
    [[nodiscard]] auto empty() const -> bool { return size == 0; }

  private:
    struct Interval
    {
        double begin{}, end{}, counts{};
    };
    std::array<Interval, 16> samples{};
    std::size_t size{};
    double last{}, counts{};
};
} // namespace dj::app
