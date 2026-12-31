#include "ArrangementRender.h"

#include "TakePitch.h"
#include "domain/Sequence.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <span>
#include <stdexcept>
#include <tuple>
#include <vector>

namespace dj::clips
{
namespace
{
using audio::Track;
using Loader = std::function<std::unique_ptr<Track>(const Clip &)>;

struct Selection
{
    int begin{}, end{}, bpm100{}, rate{};

    auto frame(int tick) const -> std::size_t { return framesAt(tick, rate, bpm100); }
};

auto contiguous(Part a, Part b) -> bool
{
    return a.gain == b.gain && a.clip == b.clip && a.lane == b.lane && a.semitones == b.semitones &&
           a.start + a.length == b.start && a.offset + a.length == b.offset;
}

auto runsIn(const Project &project, Selection &selection, const Sequence &scope)
    -> std::vector<Part>
{
    // Reassemble untouched splits before slicing the requested bars. Rounding or
    // resampling each half separately would move the source cursor at the join.
    std::vector<Part> parts;
    for (auto region : scope.regions)
    {
        region.part.gain *= region.level;
        parts.push_back(region.part);
    }
    std::sort(parts.begin(), parts.end(), [](const Part &a, const Part &b)
              { return std::tie(a.clip, a.lane, a.start) < std::tie(b.clip, b.lane, b.start); });
    std::vector<Part> runs;
    for (const auto &part : parts)
    {
        if (!runs.empty() && contiguous(runs.back(), part))
            runs.back().length += part.length;
        else
            runs.push_back(part);
    }
    std::erase_if(
        runs, [&](Part part)
        { return part.start >= selection.end || part.start + part.length <= selection.begin; });
    if (runs.empty())
        throw std::runtime_error("El tramo no contiene tomas.");
    for (const auto &part : runs)
        selection.rate =
            std::max(selection.rate, project.clips[static_cast<std::size_t>(part.clip)].rate);
    return runs;
}

auto readTake(const Clip &clip, const Loader &load) -> std::unique_ptr<Track>
{
    auto source = load(clip);
    if (!source || source->sampleRateHz != clip.rate || source->left.size() != clip.frames ||
        source->right.size() != clip.frames)
        throw std::runtime_error("Toma ausente o incompleta.");
    const auto finite = [](float sample) { return std::isfinite(sample); };
    if (!std::all_of(source->left.begin(), source->left.end(), finite) ||
        !std::all_of(source->right.begin(), source->right.end(), finite))
        throw std::runtime_error("Muestras de audio no válidas.");
    return source;
}

// Offline polyphase low-pass. A larger step needs a proportionally longer
// kernel to retain the same transition band relative to output Nyquist.
constexpr std::size_t kLobes = 14;
class TakeFilter
{
    static constexpr std::size_t kPhases = 64;

    double preparedStep{};
    std::size_t radius{};
    std::vector<double> weights;

    void makePhase(std::size_t phase, double cutoff)
    {
        const auto centre = static_cast<double>(radius - 1) + static_cast<double>(phase) / kPhases;
        auto taps = std::span{weights}.subspan(phase * 2 * radius, 2 * radius);
        double sum{};
        for (std::size_t i = 0; i < taps.size(); ++i)
        {
            const double x = (static_cast<double>(i) - centre) * std::numbers::pi;
            const double w = x / static_cast<double>(radius);
            const double blackman = .42 + .50 * std::cos(w) + .08 * std::cos(2. * w);
            taps[i] = blackman * (x == 0. ? cutoff : std::sin(x * cutoff) / x);
            sum += taps[i];
        }
        for (auto &tap : taps)
            tap /= sum;
    }

    // Odd reflection keeps both the boundary value and a linear ramp intact.
    // Only samples inside the trim are visible, even when rendering one bar.
    static auto sample(std::span<const float> data, std::ptrdiff_t index) -> double
    {
        const auto last = std::ssize(data) - 1;
        if (index < 0)
            return 2. * data.front() - data[static_cast<std::size_t>(-index)];
        if (index > last)
            return 2. * data.back() - data[static_cast<std::size_t>(last - (index - last))];
        return data[static_cast<std::size_t>(index)];
    }

  public:
    void prepare(double step, std::size_t frames)
    {
        const auto half =
            static_cast<std::size_t>(std::ceil(static_cast<double>(kLobes) * std::max(1., step)));
        if (half >= frames)
            throw std::runtime_error("Toma demasiado corta para el ajuste de velocidad.");
        if (step == preparedStep)
            return;
        preparedStep = step;
        radius = half;
        weights.resize((kPhases + 1) * 2 * radius);
        for (std::size_t phase = 0; phase <= kPhases; ++phase)
            makePhase(phase, step < 1. ? 1. : .96 / step);
    }

    struct Stereo
    {
        double left{}, right{};
    };

    auto read(std::span<const float> left, std::span<const float> right, double position) const
        -> Stereo
    {
        // A stretched part can end between its final sample and the end
        // of the last frame. Hold that value instead of extrapolating it.
        if (position >= static_cast<double>(left.size() - 1))
            return {left.back(), right.back()};
        const auto base = static_cast<std::ptrdiff_t>(position);
        const auto start = base + 1 - static_cast<std::ptrdiff_t>(radius);
        const double phase = (position - static_cast<double>(base)) * kPhases;
        if (preparedStep < 1. && phase == 0.)
            return {left[static_cast<std::size_t>(base)], right[static_cast<std::size_t>(base)]};
        const auto row = static_cast<std::size_t>(phase);
        const auto blend = phase - static_cast<double>(row);
        const auto taps = 2 * radius;
        const auto first = std::span{weights}.subspan(row * taps, taps);
        const auto second = std::span{weights}.subspan((row + 1) * taps, taps);
        Stereo value;
        if (start >= 0 && static_cast<std::size_t>(start) + taps <= left.size())
        {
            const auto offset = static_cast<std::size_t>(start);
            for (std::size_t i = 0; i < taps; ++i)
            {
                const double weight = first[i] + blend * (second[i] - first[i]);
                value.left += weight * left[offset + i];
                value.right += weight * right[offset + i];
            }
            return value;
        }
        for (std::size_t i = 0; i < taps; ++i)
        {
            const double weight = first[i] + blend * (second[i] - first[i]);
            const auto index = start + static_cast<std::ptrdiff_t>(i);
            value.left += weight * sample(left, index);
            value.right += weight * sample(right, index);
        }
        return value;
    }
};

struct TakeSource
{
    const Clip &clip;
    const Track &samples;
    TakeFilter filter{};
};

auto addSample(float current, double sample) -> float
{
    // A normalized FIR can overshoot even when every input is finite.
    // Allow only double-precision rounding noise at the float boundary.
    constexpr double kMax = std::numeric_limits<float>::max();
    const double sum = current + sample;
    if (!(std::abs(sum) <= kMax * (1. + 1.e-12)))
        throw std::runtime_error("Nivel de mezcla no válido.");
    return static_cast<float>(std::clamp(sum, -kMax, kMax));
}

struct MixRange
{
    std::size_t begin, end, origin;
    float gain;

    void addTo(Track &output, const auto &read) const
    {
        for (auto frame = begin; frame < end; ++frame)
        {
            const auto value = read(frame);
            auto &leftSample = output.left[frame - origin];
            leftSample = addSample(leftSample, gain * value.left);
            auto &rightSample = output.right[frame - origin];
            rightSample = addSample(rightSample, gain * value.right);
        }
    }
};

void mixOriginal(Track &output, const Selection &selection, Part part, TakeSource &source)
{
    const auto &clip = source.clip;
    const auto &input = source.samples;
    const auto origin = selection.frame(selection.begin);
    const auto start = selection.frame(part.start);
    const auto partEnd = selection.frame(part.start + part.length);
    const auto end = std::min(partEnd, origin + output.left.size());
    const std::size_t offset = clipFrame(clip, part.offset, selection.bpm100);
    const std::size_t limit = clipFrame(clip, part.offset + part.length, selection.bpm100);
    // The recorded final tick may differ by a frame when captured far from beat one.
    const auto last =
        (!clip.synced && input.left.size() <= limit + 1 ? input.left.size() : limit) - 1;
    const float gain = static_cast<float>(part.gain) / 10000.F;
    const auto extent = static_cast<double>(partEnd - start);
    const auto step = clip.synced ? static_cast<double>(limit - offset) / extent
                                  : input.sampleRateHz / output.sampleRateHz;
    // Multiply bounded frame counts first so coincident samples stay exact.
    const auto positionAt = [&](std::size_t frame)
    {
        return clip.synced ? static_cast<double>((frame - start) * (limit - offset)) / extent
                           : static_cast<double>(frame - start) * step;
    };
    const auto begin = std::max(origin, start);
    const MixRange range{begin, end, origin, gain};
    if (clip.preservePitch && step != input.sampleRateHz / output.sampleRateHz)
    {
        // Warm up from the original run boundary even for a partial export.
        detail::TakePitch take(input, offset, limit - offset);
        take.fit(output.sampleRateHz, partEnd - start, part.semitones != 0);
        range.addTo(output, [&](std::size_t frame) { return take.read(frame - start); });
        return;
    }
    // Sub-tick synthetic crops can contain too few samples for reflection.
    if (clip.synced && step != 1. && limit - offset > kLobes)
    {
        source.filter.prepare(step, limit - offset);
        const auto left = std::span{input.left}.subspan(offset, limit - offset);
        const auto right = std::span{input.right}.subspan(offset, limit - offset);
        range.addTo(output, [&](std::size_t frame)
                    { return source.filter.read(left, right, positionAt(frame)); });
        return;
    }
    for (auto frame = begin; frame < end; ++frame)
    {
        // Clamp a one-frame rounding discrepancy at the trim boundary. A moved
        // part must never borrow a sample from the removed region.
        const auto position = positionAt(frame);
        const auto whole = static_cast<std::size_t>(position);
        const auto first = std::min(offset + whole, last);
        const auto second = std::min(first + 1, last);
        const auto fraction = static_cast<float>(position - static_cast<double>(whole));
        output.left[frame - origin] +=
            gain * std::lerp(input.left[first], input.left[second], fraction);
        output.right[frame - origin] +=
            gain * std::lerp(input.right[first], input.right[second], fraction);
    }
}

auto prepareNote(const Selection &run, Part part, TakeSource &source, std::size_t frames)
    -> detail::TakePitch
{
    const auto offset = clipFrame(source.clip, part.offset, run.bpm100);
    const auto limit = clipFrame(source.clip, part.offset + part.length, run.bpm100);
    if (source.clip.rate == run.rate && limit - offset == frames && limit <= source.clip.frames)
        return {source.samples, offset, frames};

    // Reuse the neutral key's grid, crop rounding and pitch-lock policy.
    // Release this temporary before allocating the stretched run.
    Track base;
    base.sampleRateHz = run.rate;
    base.left.resize(frames);
    base.right.resize(frames);
    part.gain = 10000;
    mixOriginal(base, run, part, source);
    return {base, 0, frames};
}

void mix(Track &output, const Selection &selection, Part part, TakeSource &source)
{
    if (part.semitones == 0)
        return mixOriginal(output, selection, part, source);

    // Start at the original run boundary even for partial exports.
    const auto start = selection.frame(part.start);
    const auto end = selection.frame(part.start + part.length);
    const auto origin = selection.frame(selection.begin);
    const MixRange range{std::max(start, origin), std::min(end, origin + output.left.size()),
                         origin, static_cast<float>(part.gain) / 10000.F};
    const auto frames = end - start;
    const Selection run{part.start, part.start + part.length, selection.bpm100, selection.rate};
    auto take = prepareNote(run, part, source, frames);

    // Stretch at constant pitch, then resample back to exactly the same
    // timeline. Map both endpoints to retain attacks on the last frame.
    const auto ratio = std::exp2(static_cast<double>(part.semitones) / kOctave);
    const auto intervals = static_cast<double>(frames - 1);
    const auto stretched = static_cast<std::size_t>(std::llround(intervals * ratio)) + 1;
    take.fit(output.sampleRateHz, stretched, true);
    const auto step = static_cast<double>(stretched - 1) / intervals;
    source.filter.prepare(step, stretched);
    range.addTo(
        output, [&](std::size_t frame)
        { return take.readFiltered(source.filter, static_cast<double>(frame - start) * step); });
}

void attenuate(Track &output)
{
    float peak = 1.0F;
    for (std::size_t i = 0; i < output.left.size(); ++i)
    {
        if (!std::isfinite(output.left[i]) || !std::isfinite(output.right[i]))
            throw std::runtime_error("Nivel de mezcla no válido.");
        peak = std::max({peak, std::abs(output.left[i]), std::abs(output.right[i])});
    }
    if (peak > 1.0F)
    {
        for (auto &sample : output.left)
            sample /= peak;
        for (auto &sample : output.right)
            sample /= peak;
    }
}
} // namespace

auto render(const Project &project, int firstBar, int lastBar, const Loader &load, bool sequence)
    -> std::unique_ptr<Track>
try
{
    if (std::ranges::any_of(
            project.clips, [&](const Clip &clip)
            { return clip.preservePitch && !canPreservePitch(clip, project.bpm100); }))
        throw std::runtime_error("No se puede conservar el tono con esta duración. Desmarca "
                                 "Conservar tono para ajustar por velocidad.");
    if (!valid(project) || firstBar < 1 || firstBar > lastBar || !load)
        throw std::runtime_error("Revisa el proyecto y el tramo.");
    const auto scope = arrange(project, sequence);
    if (lastBar > scope.bars)
        throw std::runtime_error("El tramo supera la duración.");
    Selection selection{(firstBar - 1) * kBar, lastBar * kBar, project.bpm100};
    const auto runs = runsIn(project, selection, scope);
    const auto count = selection.frame(selection.end) - selection.frame(selection.begin);
    auto output = std::make_unique<Track>();
    output->sampleRateHz = selection.rate;
    output->left.resize(count);
    output->right.resize(count);
    for (std::size_t i = 0; i < runs.size();)
    {
        const auto clip = runs[i].clip;
        const auto &take = project.clips[static_cast<std::size_t>(clip)];
        const auto samples = readTake(take, load);
        TakeSource source{take, *samples};
        while (i < runs.size() && runs[i].clip == clip)
            mix(*output, selection, runs[i++], source);
    }
    attenuate(*output);
    return output;
}
catch (const std::bad_alloc &)
{
    throw std::runtime_error("Falta memoria para la mezcla.");
}
} // namespace dj::clips
