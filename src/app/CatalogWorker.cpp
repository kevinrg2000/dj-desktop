#include "app/CatalogWorker.h"

#include "infrastructure/MediaInfo.h"
#include "infrastructure/catalog/Catalog.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace dj::library
{
namespace
{
constexpr auto kQueue = 32U;

void prepare(const std::filesystem::path &path)
{
    const auto folder = path.parent_path();
    if (folder.empty())
        return;
    const bool created = std::filesystem::create_directories(folder);
    if (std::filesystem::is_symlink(folder) || std::filesystem::is_symlink(path))
        throw std::runtime_error("Elige una ubicación local sin enlaces para la biblioteca.");
    if (created)
        std::filesystem::permissions(folder, std::filesystem::perms::owner_all);
}

} // namespace

CatalogWorker::CatalogWorker(std::filesystem::path path, bool useFile, std::filesystem::path marks)
    : marksPath(std::move(marks)), preferFile(useFile), analyzer(
                                                            [this]
                                                            {
                                                                const std::scoped_lock lock(mutex);
                                                                decoded = true;
                                                                wake.notify_one();
                                                            }),
      thread([this, path = std::move(path)] { run(path); })
{
}

CatalogWorker::~CatalogWorker()
{
    {
        const std::scoped_lock lock(mutex);
        closing = stopping = true;
        ++previewVersion;
        ++selectionVersion;
        ++cancellation;
    }
    wake.notify_one();
    thread.join();
}

void CatalogWorker::notifyChange()
{
    dirty = true;
    ++requestId;
    wake.notify_one();
}

auto CatalogWorker::identify(ActivePaths value) -> bool
{
    const std::scoped_lock lock(mutex);
    if (closing)
        return false;
    paths = std::move(value);
    notifyChange();
    return true;
}

auto CatalogWorker::submit(Change change) -> bool
{
    const std::scoped_lock lock(mutex);
    if (closing || writes.size() >= kQueue)
        return false;
    writes.push_back(std::move(change));
    wake.notify_one();
    return true;
}

auto CatalogWorker::submitQueue(std::uint64_t ticket, std::function<int(Catalog &)> change) -> bool
{
    return submit(
        [this, ticket, change = std::move(change)](Catalog &db) -> std::string
        {
            cache.queue = {.ticket = ticket};
            try
            {
                cache.queue.position = change(db);
                cache.queue.saved = true;
            }
            catch (const std::runtime_error &)
            {
                // Keep transaction failures associated with their published catalog snapshot.
            }
            return {};
        });
}

auto CatalogWorker::reanalyzeOne(const Track &target) -> bool
{
    if (target.id <= 0 || target.status != Status::available || target.path.empty() ||
        target.identity.empty())
        return false;
    return requestTargets({target}, AnalysisMode::single) != 0;
}

auto CatalogWorker::reanalyzeSelection(std::vector<Track> targets) -> std::uint64_t
{
    std::unordered_set<Id> ids;
    std::erase_if(targets, [&](const Track &track) { return !ids.insert(track.id).second; });
    return requestTargets(std::move(targets), AnalysisMode::selection);
}

auto CatalogWorker::requestTargets(std::vector<Track> targets, AnalysisMode mode) -> std::uint64_t
{
    if (targets.empty() ||
        targets.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        return 0;
    const std::scoped_lock lock(mutex);
    if (closing || busy || analysisActive || targetedTicket || pendingAnalysis || checking ||
        resume || writes.size() >= kQueue)
        return 0;
    const AnalysisPass pass{cancellation.load(), mode, ++nextReanalysis, preferFile.load()};
    writes.emplace_back(
        [this, targets = std::move(targets), pass](Catalog &db) mutable
        {
            try
            {
                beginTargets(db, std::move(targets), pass);
            }
            catch (const std::runtime_error &)
            {
                endReanalysis(pass, ReanalysisState::failed);
                stopAnalysis();
                throw;
            }
            return std::string{};
        });
    targetedTicket = pass.id;
    wake.notify_one();
    return pass.id;
}

auto CatalogWorker::saveGrid(std::size_t index, const Track &track,
                             std::optional<grid::BeatGrid> value) -> std::uint64_t
{
    if (index >= cache.receipts.size())
        return 0;
    const auto ticket = ++nextGridWrite;
    // Receipts travel with every subsequent snapshot, even when a search supersedes
    // the publication immediately following this write. Only the worker touches cache.
    const bool accepted = submit(
        [this, index, track, value, ticket](Catalog &db) -> std::string
        {
            auto &receipt = cache.receipts[index];
            receipt = {ticket, false};
            const auto stamp = inspect(track.path, false);
            if (stamp.status != Status::available || !sameSource(stamp, track))
                return "Archivo ausente o modificado. Vuelve a cargar la pista.";
            db.saveGrid(track, value);
            receipt.saved = true;
            return {};
        });
    return accepted ? ticket : 0;
}

auto CatalogWorker::add(std::vector<std::string> files) -> bool
{
    const std::scoped_lock lock(mutex);
    if (closing || busy || targetedTicket || files.empty() || files.size() > 4096)
        return false;
    incoming = Job{std::move(files), 0, 0, 0, ++cancellation};
    incoming->useFile = preferFile.load();
    busy = true;
    wake.notify_one();
    return true;
}

void CatalogWorker::refresh()
{
    const std::scoped_lock lock(mutex);
    checking = true;
    wake.notify_one();
}

void CatalogWorker::cancel()
{
    const std::scoped_lock lock(mutex);
    ++cancellation;
    resume = false;
    wake.notify_one();
}

void CatalogWorker::run(const std::filesystem::path &path)
{
    try
    {
        prepare(path);
        Catalog db(path);
#if defined(__APPLE__)
        // Do not publish a restorable session with the previous mount's identities.
        restoreLegacy(db);
#endif
        serve(db);
        return;
    }
    catch (const std::exception &error)
    {
        const std::scoped_lock lock(mutex);
        closing = true;
        result.emplace();
        endReanalysis(scanPass, ReanalysisState::failed);
        endReanalysis(analysisPass, ReanalysisState::failed);
        result->reanalysis = std::move(cache.reanalysis);
        result->reanalysis.current = result->reanalysis.currentRevision = 0;
        result->reanalysis.rows.clear();
        // Filesystem exceptions include paths; only expose controlled catalog messages.
        const auto *reason = dynamic_cast<const std::runtime_error *>(&error);
        result->message = reason && !dynamic_cast<const std::system_error *>(&error)
                              ? reason->what()
                              : "Biblioteca no disponible. Comprueba permisos y espacio.";
    }
    servePreviewOnly();
}

void CatalogWorker::serve(Catalog &db)
{
    for (;;)
    {
        std::unique_lock lock(mutex);
        wake.wait(lock,
                  [this]
                  {
                      return closing || dirty || (checking && !targetedTicket) || incoming || job ||
                             cursor || (discovering && !previewResult) || !writes.empty() ||
                             decoded || (resume && !targetedTicket) ||
                             (cache.analyzing && (!selected || analysisPass.token != cancellation));
                  });
        if (closing && writes.empty())
            return; // Drain explicit edits, never unfinished scans.
        // A maintenance refresh waits for the exact selection to finish.
        const bool willCheck = checking && !targetedTicket;
        // Preview never delays an explicit edit, a view change or a pending import.
        if (!closing && discovering && !previewResult && !dirty && !willCheck && !incoming &&
            !job && writes.empty() && !decoded && !cursor && (!resume || targetedTicket))
        {
            const auto ticket = previewVersion.load();
            auto items = std::exchange(previewRequest, {});
            lock.unlock();
            previewBatch(&db, ticket, std::move(items));
            continue;
        }
        bool explicitRequest = false;
        if (willCheck)
        {
            checking = false;
            // A device or load refresh may restart the availability scan. Keep
            // the explicit analysis only while this scan is still current.
            if (pendingAnalysis)
            {
                endReanalysis(scanPass, ReanalysisState::cancelled);
                scanPass = *std::exchange(pendingAnalysis, std::nullopt);
                explicitRequest = true;
            }
            else if (!cursor || scanPass.token != cancellation)
            {
                if (scanPass.token != cancellation &&
                    cache.reanalysis.state == ReanalysisState::scanning)
                    endReanalysis(scanPass, ReanalysisState::cancelled);
                scanPass = {cancellation.load(), AnalysisMode::automatic, 0, preferFile.load()};
            }
            cursor = 0;
        }
        if (incoming)
            job = std::exchange(incoming, std::nullopt);
        const bool completed = writes.empty() && std::exchange(decoded, false);
        const auto restartToken = cancellation.load();
        const bool restart =
            resume && !targetedTicket && !job && !cursor && writes.empty() && !dirty;
        if (restart)
            resume = false;
        analysisActive = cache.analyzing || cursor.has_value() || restart;
        Change edit;
        if (!writes.empty())
        {
            edit = std::move(writes.front());
            writes.pop_front();
        }
        const bool justRead = dirty && !edit;
        lock.unlock();
        try
        {
            if (explicitRequest)
            {
                endReanalysis(analysisPass, ReanalysisState::cancelled);
                stopAnalysis();
                reanalysisOutcomes.clear();
                cache.reanalysis = {};
                if (scanPass.id)
                {
                    cache.reanalysis = {.id = scanPass.id, .state = ReanalysisState::scanning};
                    cache.reanalysis.total = db.analysisCount();
                }
            }
            if (cache.analyzing && analysisPass.token != cancellation)
            {
                endReanalysis(analysisPass, ReanalysisState::cancelled);
                stopAnalysis();
                if (!job)
                    message = "Cancelado · Se conservan los análisis finalizados.";
            }
            if (completed && cache.analyzing && selected)
                advanceAnalysis(db, true);
            if (edit)
                message = edit(db);
            else if (!justRead && job)
                importBatch(db);
            else if (!justRead && cursor)
                checkBatch(db);
            else if (restart)
            {
                // Relinking can make an already visited track eligible again.
                // Retain a current request when restarting the scan.
                const auto pass =
                    cache.analyzing && analysisPass.token == restartToken
                        ? analysisPass
                        : AnalysisPass{restartToken, AnalysisMode::automatic, 0, preferFile.load()};
                beginAnalysis(db, pass);
            }
            else if (!justRead && cache.analyzing && !selected)
                advanceAnalysis(db, false);
        }
        catch (const std::runtime_error &error)
        {
            message = dynamic_cast<const std::filesystem::filesystem_error *>(&error)
                          ? "No se pudo acceder a los archivos."
                          : error.what();
            if (!edit)
            {
                job.reset();
                cursor.reset();
                endReanalysis(scanPass, ReanalysisState::failed);
                endReanalysis(analysisPass, ReanalysisState::failed);
                stopAnalysis();
            }
        }
        publish(db, !justRead);
    }
}

} // namespace dj::library
