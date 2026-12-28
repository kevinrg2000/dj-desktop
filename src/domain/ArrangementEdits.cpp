#include "Arrangement.h"

#include <utility>

namespace dj::clips
{
namespace
{
auto selection(std::span<const int> indices, std::size_t size, std::size_t limit)
    -> std::optional<std::vector<bool>>
{
    if (indices.empty() || indices.size() > size || size > limit)
        return {};
    std::vector<bool> selected(size);
    for (const auto index : indices)
    {
        if (index < 0 || static_cast<std::size_t>(index) >= size ||
            selected[static_cast<std::size_t>(index)])
            return {};
        selected[static_cast<std::size_t>(index)] = true;
    }
    return selected;
}

auto commit(Project &project, Project candidate) -> bool
{
    if (!valid(candidate))
        return false;
    project = std::move(candidate);
    return true;
}

auto remapParts(std::vector<Part> &parts, const std::vector<int> &mapping, bool includeUsed) -> bool
{
    if (parts.size() > kLanes * kEnd)
        return false;
    for (auto &part : parts)
    {
        if (part.clip < 0 || static_cast<std::size_t>(part.clip) >= mapping.size())
            return false;
        const auto replacement = mapping[static_cast<std::size_t>(part.clip)];
        if (replacement < 0 && !includeUsed)
            return false;
        part.clip = replacement;
    }
    std::erase_if(parts, [](const Part &part) { return part.clip < 0; });
    return true;
}
auto transferParts(Project &project, std::span<const int> indices, int tickDelta, int laneDelta,
                   bool duplicate) -> bool
{
    if ((tickDelta == 0 && laneDelta == 0) ||
        !selection(indices, project.parts.size(), kLanes * kEnd))
        return false;
    auto candidate = project;
    for (const auto index : indices)
    {
        const auto i = static_cast<std::size_t>(index);
        auto part = project.parts[i];
        const auto tick = static_cast<std::int64_t>(part.start) + tickDelta;
        const auto lane = static_cast<std::int64_t>(part.lane) + laneDelta;
        if (tick < 0 || tick >= kEnd || lane < 0 || lane >= kLanes)
            return false;
        part.start = static_cast<int>(tick);
        part.lane = static_cast<int>(lane);
        if (duplicate)
            candidate.parts.push_back(part);
        else
            candidate.parts[i] = part;
    }
    return commit(project, std::move(candidate));
}
} // namespace

auto moveParts(Project &project, std::span<const int> indices, int tickDelta, int laneDelta) -> bool
{
    return transferParts(project, indices, tickDelta, laneDelta, false);
}

auto duplicateParts(Project &project, std::span<const int> indices, int tickDelta, int laneDelta)
    -> bool
{
    return transferParts(project, indices, tickDelta, laneDelta, true);
}

auto removeParts(Project &project, std::span<const int> indices) -> bool
{
    const auto selected = selection(indices, project.parts.size(), kLanes * kEnd);
    if (!selected)
        return false;
    auto candidate = project;
    candidate.parts.clear();
    for (std::size_t index = 0; index < project.parts.size(); ++index)
        if (!(*selected)[index])
            candidate.parts.push_back(project.parts[index]);
    return commit(project, std::move(candidate));
}

auto insertClips(Project &project, std::span<const int> bank, int start, int lane) -> bool
{
    if (start < 0 || start >= kEnd || lane < 0 || lane >= kLanes ||
        !selection(bank, project.clips.size(), kMaxBankSize))
        return false;
    auto candidate = project;
    for (const auto index : bank)
    {
        const auto &clip = project.clips[static_cast<std::size_t>(index)];
        const auto length = clip.steps ? static_cast<std::int64_t>(clip.steps)
                                       : static_cast<std::int64_t>(clip.bars) * kBar;
        if (length <= 0 || length > kEnd - start)
            return false;
        candidate.parts.push_back({index, lane, start, 0, static_cast<int>(length)});
        start += static_cast<int>(length);
    }
    return commit(project, std::move(candidate));
}

auto removeClips(Project &project, std::span<const int> bank, bool includeUsed) -> bool
{
    const auto selected = selection(bank, project.clips.size(), kMaxBankSize);
    if (!selected)
        return false;
    auto candidate = project;
    candidate.clips.clear();
    std::vector<int> mapping(project.clips.size(), -1);
    for (std::size_t index = 0; index < project.clips.size(); ++index)
    {
        if ((*selected)[index])
            continue;
        mapping[index] = static_cast<int>(candidate.clips.size());
        candidate.clips.push_back(project.clips[index]);
    }
    if (!remapParts(candidate.parts, mapping, includeUsed))
        return false;
    for (auto &pattern : candidate.others)
        if (!remapParts(pattern.parts, mapping, includeUsed))
            return false;
    return commit(project, std::move(candidate));
}
} // namespace dj::clips
