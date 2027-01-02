#include "app/CatalogWorker.h"
#include "infrastructure/MediaInfo.h"
#include "infrastructure/catalog/Catalog.h"

#include <algorithm>
#include <utility>

namespace dj::library
{
namespace
{
auto missing(const Track &track, const Analysis &data) -> bool
{
    return data.key < 0 || (!track.grid && data.bpm100 == 0);
}

} // namespace

void CatalogWorker::retryIncomplete() { requestAnalysis(AnalysisMode::incomplete); }

void CatalogWorker::reanalyzeAll() { requestAnalysis(AnalysisMode::all); }

void CatalogWorker::requestAnalysis(AnalysisMode mode)
{
    const std::scoped_lock lock(mutex);
    if (closing || busy || targetedTicket)
        return;
    pendingAnalysis =
        AnalysisPass{cancellation.load(), mode, mode == AnalysisMode::all ? ++nextReanalysis : 0,
                     preferFile.load()};
    checking = true;
    wake.notify_one();
}

void CatalogWorker::resumeAnalysis()
{
    const std::scoped_lock lock(mutex);
    resume = true;
    wake.notify_one();
}

void CatalogWorker::stopAnalysis()
{
    analyzer.cancel();
    candidates.clear();
    selected.reset();
    cache.analyzing = false;
}

void CatalogWorker::beginTargets(Catalog &db, std::vector<Track> targets, AnalysisPass pass)
{
    analysisPass = pass;
    reanalysisOutcomes.clear();
    const bool batch = pass.mode == AnalysisMode::selection;
    cache.analysisTotal = static_cast<int>(targets.size());
    cache.reanalysis = {.id = pass.id,
                        .state = ReanalysisState::running,
                        .total = cache.analysisTotal,
                        .singleId = batch ? 0 : targets.front().id,
                        .singleTitle = batch ? std::string{} : targets.front().title,
                        .selection = batch};
    cache.analyzed = cache.analysisErrors = cache.reused = cache.incomplete = 0;
    if (pass.token != cancellation)
        return endReanalysis(pass, ReanalysisState::cancelled);
    cache.analyzing = true;
    candidates.clear();
    for (auto &target : targets)
        candidates.push_back(std::move(target));
    advanceAnalysis(db, false);
}

auto CatalogWorker::resolveTarget(Catalog &db, const Track &target) const -> std::optional<Track>
{
    if (target.id <= 0 || target.status != Status::available || target.path.empty() ||
        target.identity.empty())
        return {};
    auto current = db.find(target.path);
    if (!current || current->id != target.id || current->revision != target.revision ||
        !sameSource(*current, target) || current->status != Status::available ||
        current->analysisVersion > kAnalysisVersion)
        return {};
    if (analysisPass.mode == AnalysisMode::selection)
    {
        const auto stamp = inspect(current->path, false);
        if (stamp.status != Status::available || !sameSource(stamp, *current))
            return {};
    }
    return current;
}

void CatalogWorker::beginAnalysis(Catalog &db, AnalysisPass pass)
{
    if (analysisPass.id != pass.id)
        endReanalysis(analysisPass, ReanalysisState::cancelled);
    stopAnalysis();
    if (pass.token != cancellation)
    {
        endReanalysis(pass, ReanalysisState::cancelled);
        message = "Cancelado · Se conservan los análisis finalizados.";
        return;
    }
    analysisPass = pass;
    cache.incomplete = 0;
    analysisCursor = 0;
    cache.analysisTotal = db.analysisCount();
    cache.analyzed = cache.analysisErrors = cache.reused = 0;
    cache.analyzing = cache.analysisTotal > 0;
    if (pass.id && pass.id == cache.reanalysis.id)
    {
        reanalysisOutcomes.clear();
        auto &progress = cache.reanalysis;
        progress.processed = progress.errors = progress.incomplete = 0;
        progress.total = cache.analysisTotal;
        progress.state = cache.analyzing ? ReanalysisState::running : ReanalysisState::completed;
    }
    if (pass.mode != AnalysisMode::automatic && !cache.analyzing)
        ++cache.retryCompleted;
}

auto CatalogWorker::finishAnalysis(Catalog &db, const Track &track, const io::DecodeResult &output)
    -> ReanalysisRowState
{
    const auto current = db.find(track.path);
    if (!current || current->id != track.id || current->revision != track.revision ||
        current->status != Status::available || !sameSource(*current, track))
    {
        ++cache.analysisErrors;
        return ReanalysisRowState::failed;
    }
    const auto stamp = inspect(track.path, false);
    if (stamp.status != Status::available || !sameSource(stamp, track))
    {
        db.status(track.id, track.revision,
                  stamp.status == Status::available ? Status::changed : stamp.status);
        ++cache.analysisErrors;
        return ReanalysisRowState::failed;
    }
    if (!output.source || !output.source->analysis || !sameSource(track, *output.source))
    {
        if (output.error == io::ReadError::protectedContent)
        {
            db.status(track.id, track.revision, Status::protectedContent);
            if (analysisPass.mode == AnalysisMode::selection)
                return ReanalysisRowState::skipped;
            cache.analysisTotal = std::max(cache.analyzed, cache.analysisTotal - 1);
            if (analysisPass.id && analysisPass.id == cache.reanalysis.id)
                cache.reanalysis.total = cache.analysisTotal;
            return ReanalysisRowState::skipped;
        }
        ++cache.analysisErrors;
        if (output.error == io::ReadError::unsupported || output.error == io::ReadError::damaged ||
            output.error == io::ReadError::tooLong)
            db.status(track.id, track.revision, Status::incompatible);
        return ReanalysisRowState::failed;
    }
    if (analysisPass.token != cancellation)
        return ReanalysisRowState::skipped;
    try
    {
        const auto &measured = *output.source->analysis;
        const auto merged = analysisPass.mode == AnalysisMode::all || analysisPass.targeted()
                                ? measured
                                : io::mergeAnalysis(*current, measured);
        db.saveAnalysis(*current, merged);
        if (missing(*current, merged))
            ++cache.incomplete;
        return ReanalysisRowState::verified;
    }
    catch (const AnalysisConflict &)
    {
        ++cache.analysisErrors;
        return ReanalysisRowState::failed;
    }
}

void CatalogWorker::recordReanalysis(const Track &track, ReanalysisRowState state)
{
    auto &progress = cache.reanalysis;
    if (analysisPass.id == 0 || analysisPass.id != progress.id)
        return;
    reanalysisOutcomes.insert_or_assign(track.id, Outcome{track.revision, state});
    progress.processed = cache.analyzed;
    progress.errors = cache.analysisErrors;
    progress.incomplete = cache.incomplete;
    if (progress.selection && state == ReanalysisRowState::skipped)
        ++progress.skipped;
    progress.total = std::max(progress.total, progress.processed);
}

void CatalogWorker::endReanalysis(AnalysisPass pass, ReanalysisState state)
{
    auto &progress = cache.reanalysis;
    if (pass.id == 0 || pass.id != progress.id ||
        (progress.state != ReanalysisState::running && progress.state != ReanalysisState::scanning))
        return;
    progress.state = state;
    if (state == ReanalysisState::completed)
        progress.total = progress.processed;
}

void CatalogWorker::projectReanalysis()
{
    auto &progress = cache.reanalysis;
    const bool decoding =
        progress.state == ReanalysisState::running && selected && analysisPass.id == progress.id;
    progress.current = decoding ? selected->id : 0;
    progress.currentRevision = decoding ? selected->revision : 0;
    progress.rows.clear();
    for (const auto &row : cache.page.rows)
    {
        const auto found = reanalysisOutcomes.find(row.id);
        if (found == reanalysisOutcomes.end() || found->second.revision != row.revision)
            continue;
        const auto outcome = found->second.state;
        if (outcome != ReanalysisRowState::verified || row.status == Status::available)
            progress.rows.push_back({row.id, outcome});
    }
}

void CatalogWorker::advanceAnalysis(Catalog &db, bool ready)
{
    if (ready)
    {
        if (auto result = analyzer.take(); result && analysisPass.token == cancellation)
        {
            const auto track = std::move(*selected);
            selected.reset();
            const auto outcome = finishAnalysis(db, track, *result);
            if (outcome != ReanalysisRowState::skipped ||
                (cache.reanalysis.selection && analysisPass.token == cancellation))
            {
                ++cache.analyzed;
                recordReanalysis(track, outcome);
            }
        }
        return;
    }
    if (candidates.empty())
    {
        auto rows =
            analysisPass.targeted() ? std::vector<Track>{} : db.batch(analysisCursor, 64, true);
        if (rows.empty())
        {
            cache.analyzing = false;
            cache.analysisTotal = cache.analyzed;
            if (analysisPass.mode != AnalysisMode::automatic && analysisPass.token == cancellation)
            {
                ++cache.retryCompleted;
                endReanalysis(analysisPass, ReanalysisState::completed);
            }
            else
                endReanalysis(analysisPass, ReanalysisState::cancelled);
            return;
        }
        analysisCursor = rows.back().id;
        for (auto &row : rows)
            candidates.push_back(std::move(row));
    }
    while (!candidates.empty() && analysisPass.token == cancellation)
    {
        auto track = std::move(candidates.front());
        candidates.pop_front();
        if (analysisPass.targeted())
        {
            auto current = resolveTarget(db, track);
            if (!current)
            {
                ++cache.analyzed;
                if (analysisPass.mode == AnalysisMode::single)
                {
                    ++cache.analysisErrors;
                    recordReanalysis(track, ReanalysisRowState::failed);
                    cache.analyzing = false;
                    return endReanalysis(analysisPass, ReanalysisState::failed);
                }
                recordReanalysis(track, ReanalysisRowState::skipped);
                continue;
            }
            track = std::move(*current);
        }
        const bool partial = track.analysis && missing(track, *track.analysis);
        const auto mode = analysisPass.mode;
        const bool eligible =
            !track.analysis || track.damagedGrid || mode == AnalysisMode::all ||
            analysisPass.targeted() ||
            (mode == AnalysisMode::incomplete ? partial : !currentAnalysis(track));
        if (track.status != Status::available || !eligible)
        {
            ++cache.analyzed;
            if (track.status != Status::available)
                ++cache.analysisErrors;
            else
            {
                ++cache.reused;
                if (partial)
                    ++cache.incomplete;
            }
            recordReanalysis(track, ReanalysisRowState::skipped);
            continue;
        }
        selected = std::move(track);
        const auto &path = selected->path;
        // The loader normally trusts a matching cache. Keep the original until commit.
        auto input = *selected;
        input.analysis.reset();
        analyzer.request(std::u8string(path.begin(), path.end()), std::move(input), false,
                         analysisPass.useFile);
        break;
    }
}
} // namespace dj::library
