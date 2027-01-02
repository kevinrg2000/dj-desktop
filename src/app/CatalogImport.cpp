#include "app/CatalogWorker.h"
#include "infrastructure/MediaInfo.h"
#include "infrastructure/catalog/Catalog.h"

#include <algorithm>
#include <utility>

namespace dj::library
{
namespace
{
constexpr auto kBatch = 64;

// Only fill an empty cache after checking the current file and the inserted row.
// Existing measurements, newer versions and manual grids remain authoritative.
void reuseMeasurements(Catalog &db, const std::vector<Track> &rows,
                       const std::unordered_map<std::string, Track> &measured,
                       const std::function<bool()> &cancelled)
{
    for (const auto &row : rows)
    {
        if (cancelled())
            return;
        const auto it = measured.find(row.path);
        if (it == measured.end() || row.status != Status::available)
            continue;
        const auto &preview = it->second;
        if (!preview.analysis || preview.analysisVersion != kAnalysisVersion ||
            preview.analysis->rate != row.rate || !sameSource(row, preview) ||
            preview.path != row.path)
            continue;
        const auto stored = db.find(row.path);
        if (stored && stored->status == Status::available && !stored->analysis &&
            sameSource(row, *stored) && stored->rate == row.rate)
            db.saveAnalysis(*stored, *preview.analysis);
    }
}
} // namespace

auto CatalogWorker::addFolder(std::string path) -> bool
{
    return !path.empty() && addSelection({{std::move(path)}, {}});
}

auto CatalogWorker::addSelection(ImportSelection items) -> bool
{
    const std::scoped_lock lock(mutex);
    if (closing || busy || targetedTicket || (items.folders.empty() && items.files.empty()))
        return false;
    incoming.emplace();
    incoming->token = ++cancellation;
    incoming->useFile = preferFile.load();
    incoming->selection = std::move(items);
    busy = true;
    wake.notify_one();
    return true;
}

void CatalogWorker::importBatch(Catalog &db)
{
    auto &work = *job;
    if (work.selection && work.token == cancellation)
    {
        if (!work.scan)
            work.scan.emplace(std::move(work.selection->folders), std::move(work.selection->files));
        work.paths = work.scan->next([&] { return work.token != cancellation; });
        work.index = 0;
    }
    std::vector<Track> rows;
    const auto limit = std::min(work.paths.size(), work.index + kBatch);
    while (work.index < limit && work.token == cancellation)
    {
        auto track = inspect(work.paths[work.index++], true);
        ++work.visited;
        if (track.identity.empty())
            ++work.failed;
        else
            rows.push_back(std::move(track));
    }
    const auto canceledNow = [&] { return work.token != cancellation; };
    const int added = canceledNow() ? -1 : db.add(rows, canceledNow);
    const bool canceled = added < 0;
    if (!canceled)
    {
        work.added += added;
        if (work.selection && !work.selection->measured.empty())
            reuseMeasurements(db, rows, work.selection->measured, canceledNow);
    }
    message =
        "Importando " + std::to_string(work.index) + " / " + std::to_string(work.paths.size());
    if (work.scan)
        message = "Buscando pistas · " + std::to_string(work.visited);
    if (canceled || (work.index == work.paths.size() && (!work.scan || work.scan->done())))
    {
        message = std::string(canceled ? "Cancelado · " : "Importación completa · ") +
                  std::to_string(work.added) + " nuevas";
        if (!canceled)
            message += " · " + std::to_string(work.visited - work.added - work.failed) +
                       " repetidas · " +
                       std::to_string(work.failed + (work.scan ? work.scan->skipped() : 0)) +
                       " sin acceso";
        const AnalysisPass pass{work.token, AnalysisMode::automatic, 0, work.useFile};
        job.reset();
        if (!canceled)
            beginAnalysis(db, pass);
    }
}

void CatalogWorker::preview(ImportSelection items)
{
    const std::scoped_lock lock(mutex);
    ++previewVersion;
    previewRequest = std::move(items);
    previewResult.reset();
    discovering = true;
    wake.notify_one();
}

auto CatalogWorker::takePreview() -> std::optional<PreviewBatch>
{
    const std::scoped_lock lock(mutex);
    if (previewResult && discovering)
        wake.notify_one();
    return std::exchange(previewResult, {});
}

void CatalogWorker::servePreviewOnly()
{
    // A failed catalog remains closed to edits. The filesystem can still be browsed.
    for (;;)
    {
        std::unique_lock lock(mutex);
        wake.wait(lock, [this] { return stopping || (discovering && !previewResult); });
        if (stopping)
            return;
        const auto ticket = previewVersion.load();
        auto items = std::exchange(previewRequest, {});
        lock.unlock();
        previewBatch(nullptr, ticket, std::move(items));
    }
}

void CatalogWorker::previewBatch(Catalog *db, std::uint64_t ticket,
                                 std::optional<ImportSelection> inputs)
{
    const auto cancelled = [&] { return ticket != previewVersion; };
    PreviewBatch batch;
    try
    {
        if (inputs)
            previewScan.emplace(std::move(inputs->folders), std::move(inputs->files));
        for (auto &path : previewScan->next(cancelled))
        {
            if (cancelled())
                return;
            auto track = db ? db->find(path) : std::nullopt;
            if (!track)
            {
                track.emplace();
                track->path = std::move(path);
            }
            batch.tracks.push_back(std::move(*track));
        }
        batch.skipped = previewScan->skipped();
        batch.done = previewScan->done();
    }
    catch (const std::runtime_error &)
    {
        batch.done = true;
        batch.skipped = 1;
    }
    if (batch.done)
        previewScan.reset();
    const std::scoped_lock lock(mutex);
    if (!cancelled())
    {
        discovering = !batch.done;
        previewResult = std::move(batch);
    }
}
} // namespace dj::library
