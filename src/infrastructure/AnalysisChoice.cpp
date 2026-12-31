#include "AnalysisChoice.h"

#include <algorithm>
#include <cmath>
#include <span>

namespace dj::io
{
namespace
{
auto validTempo(int bpm) -> bool { return bpm >= 6000 && bpm <= 20000; }

auto frameAt(double seconds, const library::Analysis &own) -> std::int64_t
{
    if (!std::isfinite(seconds) || seconds < 0. || own.rate <= 0 ||
        seconds >= static_cast<double>(own.frames) / own.rate)
        return -1;
    const auto frame = std::llround(seconds * own.rate);
    return frame >= own.frames ? -1 : frame;
}

auto gridValid(const library::FileAnalysis &tags, const library::Analysis &own) -> bool
{
    if (!validTempo(tags.gridBpm100) || !tags.pulseSeconds ||
        frameAt(*tags.pulseSeconds, own) < 0 || tags.beats.size() > 2048)
        return false;
    if (tags.beats.empty())
        return true;
    if (tags.beats.front() != *tags.pulseSeconds)
        return false;
    // Serato's final tempo only describes the tail. A Mixed In Key list
    // describes the whole grid and must agree with its declared tempo.
    if (!tags.extendTail && tags.beats.size() > 1)
    {
        const auto elapsed = tags.beats.back() - tags.beats.front();
        const auto expected = static_cast<double>(tags.beats.size() - 1) * 6000. / tags.gridBpm100;
        if (std::abs(elapsed - expected) > .04 * expected)
            return false;
    }
    auto last = frameAt(tags.beats.front(), own);
    for (const auto second : std::span(tags.beats).subspan(1))
    {
        const auto frame = frameAt(second, own);
        const auto gap = (frame - last) * 100;
        if (gap < own.rate * 22 || gap > own.rate * 125)
            return false;
        last = frame;
    }
    return true;
}

void applyTempo(library::Analysis &result, const library::FileAnalysis &tags)
{
    const auto tempo = tags.gridBpm100 ? tags.gridBpm100 : tags.bpm100;
    if (!tempo)
        return;
    if (tempo != result.bpm100)
    {
        result.bpm100 = tempo;
        result.firstBeatFrame.reset();
        result.pulseFrame.reset();
        result.beatFrames.clear();
    }
    if (!tags.pulseSeconds)
        return;
    const auto anchor = frameAt(*tags.pulseSeconds, result);
    result.pulseFrame = anchor;
    result.beatFrames.clear();
    if (tags.beats.size() >= 4)
        for (const double second : tags.beats)
            result.beatFrames.push_back(frameAt(second, result));
    // A beat label does not prove that this beat is the start of a bar.
    if (!result.firstBeatFrame)
        return;
    const auto first = *result.firstBeatFrame;
    if (!result.beatFrames.empty())
    {
        const auto opening = std::span(result.beatFrames).first(4);
        if (std::ranges::find(opening, first) == opening.end())
            result.firstBeatFrame.reset();
    }
    else if (std::abs(std::remainder(static_cast<double>(first - anchor),
                                     6000. * result.rate / tempo)) > .01 * result.rate)
        result.firstBeatFrame.reset();
}
} // namespace

void validateFileTags(library::FileAnalysis &tags, const library::Analysis &own)
{
    if (!validTempo(tags.bpm100))
        tags.bpm100 = 0;
    if (tags.key < 0 || tags.key >= 24)
        tags.key = -1;
    if (tags.energy < 1 || tags.energy > 10)
        tags.energy = 0;
    if ((tags.pulseSeconds || tags.gridBpm100 || !tags.beats.empty()) && !gridValid(tags, own))
    {
        tags.rejectedGrid = true;
        tags.gridBpm100 = 0;
        tags.pulseSeconds.reset();
        tags.beats.clear();
    }
    if (tags.extendTail && !tags.beats.empty())
    {
        const auto anchor = tags.beats.back();
        const auto step = 6000. / tags.gridBpm100;
        for (int i = 1; tags.beats.size() < 2048; ++i)
        {
            const auto next = anchor + step * i;
            if (frameAt(next, own) < 0)
                break;
            tags.beats.push_back(next);
        }
    }
    if (!tags.beats.empty() && tags.beats.size() < 4)
    {
        // The engine requires a full bar. Never publish an invented fixed phase.
        tags.rejectedGrid = true;
        tags.gridBpm100 = 0;
        tags.pulseSeconds.reset();
        tags.beats.clear();
    }
    for (auto &cue : tags.cues)
        if (cue && frameAt(cue->seconds, own) < 0)
            cue.reset();
}

void applyFileTags(library::Analysis &result, const library::FileAnalysis &tags, bool preferFile)
{
    const auto cues = static_cast<int>(
        std::ranges::count_if(tags.cues, [](const auto &cue) { return cue.has_value(); }));
    if (!tags.bpm100 && !tags.gridBpm100 && tags.key < 0 && !tags.energy && !cues &&
        !tags.rejectedGrid)
        return;
    result.sources = library::AnalysisSources{result.bpm100,
                                              result.key,
                                              tags.bpm100,
                                              tags.gridBpm100,
                                              tags.key,
                                              tags.energy,
                                              cues,
                                              preferFile,
                                              preferFile && tags.pulseSeconds.has_value(),
                                              tags.rejectedGrid};
    if (cues)
        result.sources->cues.assign(tags.cues.begin(), tags.cues.end());
    if (!preferFile)
        return;
    applyTempo(result, tags);
    if (tags.key >= 0)
        result.key = tags.key;
}
} // namespace dj::io
