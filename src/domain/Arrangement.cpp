#include "Arrangement.h"

#include <algorithm>
#include <array>
#include <set>
#include <string_view>

namespace dj::clips
{
namespace
{
auto validTempo(int bpm100) -> bool { return bpm100 >= 6000 && bpm100 <= 20000; }

// Restrict the second byte to reject overlong encodings, surrogates and values
// beyond U+10FFFF. Any other continuation byte must also be in [0x80, 0xbf].
auto validPrefix(unsigned char lead, unsigned char second) -> bool
{
    switch (lead)
    {
    case 0xe0:
        return second >= 0xa0;
    case 0xed:
        return second < 0xa0;
    case 0xf0:
        return second >= 0x90;
    case 0xf4:
        return second < 0x90;
    default:
        return lead >= 0xc2 && lead <= 0xf4;
    }
}

auto validCaptureBars(int bars) -> bool { return bars == 1 || bars == 2 || bars == 4 || bars == 8; }

auto validSyncedTake(const Clip &clip) -> bool
{
    return (clip.source == 0 || clip.source == 1) && clip.steps == 0 &&
           validCaptureBars(clip.bars) && (clip.rate == 44100 || clip.rate == 48000) &&
           clip.frames >= static_cast<unsigned>(clip.ticks()) &&
           clip.frames <= static_cast<unsigned>(clip.rate) * kMaxCaptureSeconds;
}

auto validClip(const Clip &clip, int bpm100) -> bool
{
    if (!validNote(clip.rootNote) || !validId(clip.id) || !validName(clip.name) ||
        clip.source < 0 || clip.source > 3)
        return false;
    if (clip.preservePitch)
        return canPreservePitch(clip, bpm100);
    if (clip.synced)
        return validSyncedTake(clip);
    if (clip.steps)
    {
        if (clip.bars != 1 || clip.source == 2 || !validSteps(clip.steps, clip.source < 2))
            return false;
        const auto length = framesAt(clip.ticks(), clip.rate, bpm100);
        return length > 0 && clip.frames == length;
    }
    if (clip.source == 3 || !validCaptureBars(clip.bars))
        return false;
    const auto length = framesAt(clip.ticks(), clip.rate, bpm100);
    return length > 0 && clip.frames >= length - 1 && clip.frames <= length + 1;
}

auto validBank(const Project &project) -> bool
{
    // Filesystems on both target platforms can treat ASCII case variants as aliases.
    std::set<std::string> ids;
    for (const auto &clip : project.clips)
    {
        if (!validClip(clip, project.bpm100))
            return false;
        auto key = clip.id;
        for (auto &c : key)
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char>(c + ('a' - 'A'));
        if (!ids.insert(key).second)
            return false;
    }
    return true;
}

auto validLevel(int level) -> bool { return level >= 0 && level <= 100; }

auto inBounds(const std::vector<Clip> &clips, int bars, const Part &part) -> bool
{
    const auto end = bars * kBar;
    if (part.clip < 0 || static_cast<std::size_t>(part.clip) >= clips.size() || part.lane < 0 ||
        part.lane >= kLanes || part.length <= 0 || part.length > end || !validLevel(part.gain))
        return false;
    const auto &clip = clips[static_cast<std::size_t>(part.clip)];
    if (part.semitones < -kOctave || part.semitones > kOctave ||
        !validNote(clip.rootNote + part.semitones))
        return false;
    return part.start >= 0 && part.start <= end - part.length && part.offset >= 0 &&
           part.offset <= clip.ticks() - part.length;
}

auto occupy(std::array<bool, kLanes * kEnd> &occupied, const Part &part) -> bool
{
    for (int tick = part.start; tick < part.start + part.length; ++tick)
    {
        auto &slot = occupied[static_cast<std::size_t>(part.lane * kEnd + tick)];
        if (slot)
            return false;
        slot = true;
    }
    return true;
}

auto validPattern(const std::vector<Clip> &clips, int id, std::string_view title, int bars,
                  const std::array<int, kLanes> &levels, const std::vector<Part> &parts) -> bool
{
    if (id < 0 || !validName(title) || bars < 1 || bars > kMaxBars ||
        !std::ranges::all_of(levels, validLevel) ||
        parts.size() > static_cast<std::size_t>(bars * kBar * kLanes))
        return false;
    std::array<bool, kLanes * kEnd> occupied{};
    return std::ranges::all_of(parts, [&](const Part &part)
                               { return inBounds(clips, bars, part) && occupy(occupied, part); });
}
} // namespace

auto validSoundName(std::string_view name) -> bool
{
    if (!validName(name) || name.find_first_not_of(' ') == std::string_view::npos)
        return false;
    // UTF-8 C1 controls and the Unicode line and paragraph separators.
    for (std::size_t i = 1; i < name.size(); ++i)
        if (static_cast<unsigned char>(name[i - 1]) == 0xc2 &&
            static_cast<unsigned char>(name[i]) <= 0x9f)
            return false;
    return name.find("\xe2\x80\xa8") == std::string_view::npos &&
           name.find("\xe2\x80\xa9") == std::string_view::npos;
}

auto validName(std::string_view name) -> bool
{
    if (name.empty() || name.size() > 120)
        return false;
    for (std::size_t i = 0; i < name.size();)
    {
        const auto lead = static_cast<unsigned char>(name[i++]);
        if (lead < 0x20 || lead == 0x7f)
            return false;
        if (lead < 0x80)
            continue;
        const std::size_t count = lead < 0xe0 ? 1 : lead < 0xf0 ? 2 : 3;
        if (count > name.size() - i || !validPrefix(lead, static_cast<unsigned char>(name[i])))
            return false;
        for (std::size_t j = 0; j < count; ++j)
            if ((static_cast<unsigned char>(name[i++]) & 0xc0) != 0x80)
                return false;
    }
    return true;
}

auto validId(std::string_view id) -> bool
{
    return !id.empty() && id.size() <= 64 &&
           std::all_of(id.begin(), id.end(),
                       [](char c)
                       {
                           return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                                  (c >= '0' && c <= '9') || c == '-' || c == '_';
                       });
}

auto framesAt(int tick, int rate, int bpm100) -> std::uint64_t
{
    if (tick < 0 || (rate != 44100 && rate != 48000) || !validTempo(bpm100))
        return 0;
    // Even INT_MAX ticks at 48 kHz fit in 58 bits. Round once, half up.
    const auto numerator = static_cast<std::uint64_t>(tick) * static_cast<unsigned>(rate) * 1500;
    const auto denominator = static_cast<unsigned>(bpm100);
    return (numerator + denominator / 2) / denominator;
}

auto clipFrame(const Clip &clip, int tick, int bpm100) -> std::uint64_t
{
    if (!clip.synced)
        return framesAt(tick, clip.rate, bpm100);
    if (tick < 0 || !validSyncedTake(clip) || tick > clip.ticks())
        return 0;
    const auto ticks = static_cast<unsigned>(clip.ticks());
    return (static_cast<unsigned>(tick) * clip.frames + ticks / 2) / ticks;
}

auto canPreservePitch(const Clip &clip, int bpm100) -> bool
{
    if (!clip.synced || !validSyncedTake(clip) || !validTempo(bpm100))
        return false;
    constexpr auto kMaxSpeedRatio = 4U;
    const auto projectFrames = framesAt(clip.ticks(), clip.rate, bpm100);
    return clip.frames * kMaxSpeedRatio >= projectFrames &&
           clip.frames <= projectFrames * kMaxSpeedRatio;
}

auto valid(const Project &project) -> bool
{
    if (!validTempo(project.bpm100) || !validId(project.id) || !validName(project.name) ||
        !std::ranges::all_of(project.laneNames, validSoundName) ||
        project.clips.size() > kMaxBankSize || !validBank(project) ||
        project.others.size() >= kMaxPatterns || project.sequence.empty() ||
        project.sequence.size() > kMaxBlocks ||
        !validPattern(project.clips, project.patternId, project.title, project.bars, project.levels,
                      project.parts))
        return false;

    std::array<int, kMaxPatterns> ids{};
    ids.front() = project.patternId;
    auto next = ids.begin() + 1;
    for (const auto &other : project.others)
    {
        if (std::find(ids.begin(), next, other.id) != next ||
            !validPattern(project.clips, other.id, other.title, other.bars, other.levels,
                          other.parts))
            return false;
        *next++ = other.id;
    }
    return std::ranges::all_of(project.sequence,
                               [&](int id) { return std::find(ids.begin(), next, id) != next; });
}

auto pattern(const Project &project, int id) -> Pattern
{
    if (id == project.patternId)
        return {id, project.title, project.bars, project.levels, project.muted, project.parts};
    const auto found = std::ranges::find(project.others, id, &Pattern::id);
    return found != project.others.end() ? *found : Pattern{.id = -1};
}

auto switchPattern(Project &project, int id) -> bool
{
    if (id == project.patternId)
        return true;
    const auto found = std::ranges::find(project.others, id, &Pattern::id);
    if (found == project.others.end())
        return false;
    std::swap(project.patternId, found->id);
    std::swap(project.title, found->title);
    std::swap(project.bars, found->bars);
    std::swap(project.levels, found->levels);
    std::swap(project.muted, found->muted);
    std::swap(project.parts, found->parts);
    return true;
}

auto usedBars(const Project &project) -> std::optional<BarRange>
{
    if (project.parts.empty() || !valid(project))
        return {};
    int first = kEnd, end = 0;
    for (const auto &part : project.parts)
    {
        first = std::min(first, part.start);
        end = std::max(end, part.start + part.length);
    }
    return BarRange{first / kBar + 1, (end - 1) / kBar + 1};
}

auto fits(const Project &project, Part part, int replace) -> bool
{
    if (!valid(project) || !inBounds(project.clips, project.bars, part) || replace < -1 ||
        replace >= static_cast<int>(project.parts.size()))
        return false;
    for (std::size_t i = 0; i < project.parts.size(); ++i)
    {
        const auto &other = project.parts[i];
        if (static_cast<int>(i) != replace && other.lane == part.lane &&
            part.start < other.start + other.length && other.start < part.start + part.length)
            return false;
    }
    return true;
}

auto place(Project &project, Part part, int replace) -> bool
{
    if (!fits(project, part, replace))
        return false;
    if (replace < 0)
        project.parts.push_back(part);
    else
        project.parts[static_cast<std::size_t>(replace)] = part;
    return true;
}

auto cut(Project &project, int index, int from, int to) -> bool
{
    auto &parts = project.parts;
    if (!valid(project) || index < 0 || static_cast<std::size_t>(index) >= parts.size())
        return false;
    const auto position = parts.begin() + index;
    const auto original = *position;
    const auto end = original.start + original.length;
    if (from < original.start || to > end || from > to || from == end || to == original.start)
        return false;

    const Part right{
        original.clip, original.lane,     to, original.offset + (to - original.start), end - to,
        original.gain, original.semitones};
    if (from == original.start)
    {
        if (to == end)
            parts.erase(position);
        else
            *position = right;
    }
    else
    {
        if (to < end)
            parts.insert(position + 1, right);
        parts[static_cast<std::size_t>(index)].length = from - original.start;
    }
    return true;
}
} // namespace dj::clips
