#pragma once

#include "Engine.h"
#include "Mixer.h"

namespace dj::audio::detail
{
// Voices borrow the current deck's PCM. Replacing the deck clears all
// cursors before releasing the old track to the control thread.
class Sampler
{
    struct Slot
    {
        double position{}, start{}, end{};
        bool repeat{};
        Ramp gate{0};
        Transition seam{};
    };
    std::array<Slot, kSampleSlotCount> slots{};

  public:
    struct Trigger
    {
        unsigned index{};
        double start{}, length{};
        bool repeat{};
    };

    void release(unsigned index, int fade) noexcept { slots[index].gate.set(0, fade); }

    void trigger(Trigger sample, const Track &track, int fade) noexcept
    {
        if (sample.length == 0)
            return release(sample.index, fade);
        auto &slot = slots[sample.index];
        if (sample.repeat && slot.repeat && slot.gate.current > 0)
            slot.seam.start(fade);
        else
            slot = {};
        slot.repeat = sample.repeat;
        slot.position = slot.start = sample.start * track.sampleRateHz;
        const auto limit = static_cast<double>(track.left.size());
        slot.end =
            std::min(limit, slot.start + std::min(sample.length, limit) * track.sampleRateHz);
        slot.gate.set(1, fade);
    }

    auto active() const noexcept -> std::array<bool, kSampleSlotCount>
    {
        std::array<bool, kSampleSlotCount> result{};
        for (std::size_t i = 0; i < slots.size(); ++i)
            result[i] = slots[i].position < slots[i].end;
        return result;
    }

    auto addTo(Stereo input, const Track &track, double step, int fade) noexcept -> Stereo
    {
        for (auto &slot : slots)
        {
            if (slot.position >= slot.end)
                continue;
            const auto sample = read(slot, track);
            const auto tail = slot.repeat ? 1. : (slot.end - slot.position) / (step * fade);
            const auto gain = slot.gate.next() * static_cast<float>(std::min(1.0, tail));
            input.left += sample.left * gain;
            input.right += sample.right * gain;
            slot.position += step;
            if (slot.gate.current == 0)
                slot = {};
            else if (slot.repeat && slot.position >= slot.end)
            {
                // Preserve fractional overshoot and the gate, including during release.
                slot.position = loopPosition(slot.position, slot.start, slot.end);
                const auto quarter = (slot.end - slot.start) / (4. * step);
                slot.seam.start(
                    static_cast<int>(std::clamp(quarter, 1., static_cast<double>(fade))));
            }
        }
        return input;
    }

  private:
    static auto read(Slot &slot, const Track &track) noexcept -> Stereo
    {
        const auto i = static_cast<std::size_t>(slot.position);
        const auto j = slot.repeat && static_cast<double>(i + 1) >= slot.end
                           ? i
                           : std::min(i + 1, track.left.size() - 1);
        const auto sample = blend({safeSample(track.left[i]), safeSample(track.right[i])},
                                  {safeSample(track.left[j]), safeSample(track.right[j])},
                                  static_cast<float>(slot.position - static_cast<double>(i)));
        return slot.repeat ? slot.seam.next(sample) : sample;
    }
};
} // namespace dj::audio::detail
