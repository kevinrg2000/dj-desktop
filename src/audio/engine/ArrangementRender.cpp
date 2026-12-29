#include "ArrangementRender.h"

#include "domain/Sequence.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <tuple>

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
    return a.gain == b.gain && a.clip == b.clip && a.lane == b.lane &&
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

void mix(Track &output, const Selection &selection, Part part, const Track &input, const Clip &clip)
{
    const auto origin = selection.frame(selection.begin);
    const auto start = selection.frame(part.start);
    const auto end =
        std::min(selection.frame(part.start + part.length), origin + output.left.size());
    const std::size_t offset = clipFrame(clip, part.offset, selection.bpm100);
    const std::size_t limit = clipFrame(clip, part.offset + part.length, selection.bpm100);
    // The recorded final tick may differ by a frame when captured far from beat one.
    const auto last =
        (!clip.synced && input.left.size() <= limit + 1 ? input.left.size() : limit) - 1;
    const float gain = static_cast<float>(part.gain) / 10000.F;
    const auto step =
        clip.synced ? static_cast<double>(limit - offset) /
                          static_cast<double>(selection.frame(part.start + part.length) - start)
                    : input.sampleRateHz / output.sampleRateHz;
    for (auto frame = std::max(origin, start); frame < end; ++frame)
    {
        // Clamp a one-frame rounding discrepancy at the trim boundary. A moved
        // part must never borrow a sample from the removed region.
        const auto position = static_cast<double>(frame - start) * step;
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

void attenuate(Track &output)
{
    float peak = 1.0F;
    for (std::size_t i = 0; i < output.left.size(); ++i)
        peak = std::max({peak, std::abs(output.left[i]), std::abs(output.right[i])});
    if (!std::isfinite(peak))
        throw std::runtime_error("Nivel de mezcla no válido.");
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
        const auto source = readTake(take, load);
        while (i < runs.size() && runs[i].clip == clip)
            mix(*output, selection, runs[i++], *source, take);
    }
    attenuate(*output);
    return output;
}
catch (const std::bad_alloc &)
{
    throw std::runtime_error("Falta memoria para la mezcla.");
}
} // namespace dj::clips
