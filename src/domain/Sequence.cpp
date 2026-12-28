#include "Sequence.h"
#include <algorithm>

namespace dj::clips
{
namespace
{
void append(Sequence &out, const Pattern &block)
{
    for (auto piece : block.parts)
    {
        const auto lane = static_cast<std::size_t>(piece.lane);
        if (lane >= block.levels.size() || block.muted[lane] || !block.levels[lane] || !piece.gain)
            continue;
        piece.start += out.bars * kBar;
        out.regions.push_back({piece, block.levels[lane]});
    }
    out.bars += block.bars;
}
auto slice(const Project &project, BarRange range) -> Pattern
{
    auto result = pattern(project, project.patternId);
    result.parts.clear();
    result.bars = range.last - range.first + 1;
    const int begin = (range.first - 1) * kBar, end = range.last * kBar;
    for (auto piece : project.parts)
    {
        const auto left = std::max(piece.start, begin);
        const auto right = std::min(piece.start + piece.length, end);
        if (left >= right)
            continue;
        piece.offset += left - piece.start;
        piece.start = left - begin;
        piece.length = right - left;
        result.parts.push_back(piece);
    }
    return result;
}
} // namespace

auto arrange(const Project &project, bool sequence) -> Sequence
{
    Sequence result;
    if (sequence)
    {
        for (const auto id : project.sequence)
            append(result, pattern(project, id));
    }
    else
        append(result, pattern(project, project.patternId));
    return result;
}

auto occupied(const Sequence &sequence, int first, int last) -> std::optional<BarRange>
{
    BarRange range{sequence.bars + 1, 0};
    for (const auto &region : sequence.regions)
    {
        const auto &p = region.part;
        const auto left = std::max(first, p.start / kBar + 1);
        const auto right = std::min(last, (p.start + p.length - 1) / kBar + 1);
        if (left > right)
            continue;
        range.first = std::min(range.first, left);
        range.last = std::max(range.last, right);
    }
    if (range.first > range.last)
        return {};
    return range;
}

auto addPattern(Project &project, std::string title, std::optional<BarRange> copy, int after)
    -> bool
{
    if (!valid(project) || project.others.size() >= kMaxPatterns - 1 || after < -1 ||
        after >= static_cast<int>(project.sequence.size()))
        return false;
    if (copy && (copy->first < 1 || copy->first > copy->last || copy->last > project.bars))
        return false;
    auto next = project;
    Pattern created;
    created.bars = 1;
    if (copy)
        created = slice(project, *copy);
    int id = 0;
    while (pattern(project, id).id != -1)
        ++id;
    created.id = id;
    created.title = std::move(title);
    next.others.push_back(std::move(created));
    if (next.sequence.size() < kMaxBlocks)
        next.sequence.insert(next.sequence.begin() + after + 1, id);
    if (!switchPattern(next, id) || !valid(next))
        return false;
    project = std::move(next);
    return true;
}
} // namespace dj::clips
