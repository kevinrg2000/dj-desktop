#pragma once

#include "Engine.h"
#include "Mixer.h"

namespace dj::audio::detail
{
// Cursors borrow either the deck or a stored pad. Only an install command
// can swap out a pad's PCM, carrying the old owner back to the producer.
class Sampler
{
    struct Slot
    {
        const Track *source{};
        double position{}, start{}, end{}, step{};
        bool repeat{};
        Ramp gate{0};
        Ramp trim{1};
        Transition seam{};
    };
    std::array<Slot, kSampleSlotCount> slots{};
    std::array<std::unique_ptr<Track>, kSampleSlotCount> pads{};

  public:
    struct Trigger
    {
        unsigned index{};
        double start{}, length{};
        bool repeat{};
    };

    void reset() noexcept { slots = {}; }
    void stopStoredPads() noexcept
    {
        for (std::size_t i = 0; i < slots.size(); ++i)
            if (pads[i] && slots[i].source == pads[i].get())
                slots[i] = {};
    }
    void install(unsigned index, std::unique_ptr<Track> &incoming) noexcept
    {
        slots[index] = {};
        pads[index].swap(incoming);
    }

    void release(unsigned index, int fade) noexcept { slots[index].gate.set(0, fade); }

    void setPadLevel(unsigned index, float gain, int fade) noexcept
    {
        auto &slot = slots[index];
        if (slot.source && slot.source == pads[index].get())
            slot.trim.set(gain, slot.gate.current == 0.F ? 0 : fade);
    }

    void playPad(unsigned index, double outputRate, int fade) noexcept
    {
        if (const auto &pcm = pads[index])
            start({index, 0., 0., true}, *pcm, outputRate, fade);
    }

    void trigger(Trigger sample, const Track &track, double outputRate, int fade) noexcept
    {
        if (sample.length == 0)
            return release(sample.index, fade);
        start(sample, track, outputRate, fade);
        slots[sample.index].trim = Ramp{1};
    }

    auto active() const noexcept -> std::array<bool, kSampleSlotCount>
    {
        std::array<bool, kSampleSlotCount> result{};
        for (std::size_t i = 0; i < slots.size(); ++i)
            result[i] = slots[i].position < slots[i].end;
        return result;
    }

    auto addTo(Stereo input, int fade) noexcept -> Stereo
    {
        for (auto &slot : slots)
        {
            if (slot.position >= slot.end)
                continue;
            const auto sample = read(slot, *slot.source);
            const auto step = slot.step;
            const auto tail = slot.repeat ? 1. : (slot.end - slot.position) / (step * fade);
            const auto gain =
                slot.gate.next() * slot.trim.next() * static_cast<float>(std::min(1.0, tail));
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
    void start(Trigger sample, const Track &track, double outputRate, int fade) noexcept
    {
        auto &slot = slots[sample.index];
        if (sample.repeat && slot.repeat && slot.gate.current > 0 && slot.source == &track)
            slot.seam.start(fade);
        else
            slot = {};
        slot.source = &track;
        slot.step = track.sampleRateHz / outputRate;
        slot.repeat = sample.repeat;
        slot.position = slot.start = sample.start * track.sampleRateHz;
        const auto limit = static_cast<double>(track.left.size());
        slot.end =
            sample.length == 0
                ? limit
                : std::min(limit, slot.start + std::min(sample.length, limit) * track.sampleRateHz);
        slot.gate.set(1, fade);
    }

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
