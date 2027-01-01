#include "app/CatalogWorker.h"

#include "infrastructure/MediaInfo.h"
#include "infrastructure/TrackMemory.h"
#include "infrastructure/catalog/Catalog.h"

#include <stdexcept>

namespace dj::library
{
namespace
{
constexpr int kBatch = 64;

auto statusOf(Catalog &db, const Track &row, const Track &current) -> Status
{
    if (current.status != Status::available)
        return current.status;
    if (!sameSource(current, row))
        return Status::changed;
    if (row.status == Status::protectedContent)
        return row.status;
    // A formerly unsupported sample rate has no decoded time base. Restore metadata
    // before scheduling analysis, without retrying previously failed decodes.
    if (row.rate == 0.)
    {
        const auto verified = inspect(row.path, true);
        if (verified.identity.empty())
            return verified.status;
        if (!sameSource(verified, row))
            return Status::changed;
        if (verified.status == Status::available)
            db.add({verified});
        return verified.status;
    }
    // Older catalogs recorded protected audio as incompatible. Recheck only
    // metadata, without promoting a prior decoder failure to a playable file.
    if (row.status == Status::incompatible)
    {
        const auto verified = inspect(row.path, true);
        if (verified.identity.empty())
            return verified.status;
        if (!sameSource(verified, row))
            return Status::changed;
        return verified.status == Status::protectedContent ? verified.status : row.status;
    }
    if (row.status != Status::available)
    {
        const auto verified = inspect(row.path, true);
        if (verified.identity.empty())
            return verified.status;
        return sameSource(verified, row) ? verified.status : Status::changed;
    }
    return Status::available;
}
void verify(Catalog &db, std::vector<Track> &tracks, const std::filesystem::path &marksPath,
            std::string &message)
{
    bool inaccessible{};
    std::optional<io::TrackMemory> marks;
    for (auto &track : tracks)
    {
        const auto current = inspect(track.path, false);
        const auto moveMarks = [&]
        {
            if (inaccessible)
                return false;
            try
            {
                if (marksPath.empty() || !std::filesystem::exists(marksPath))
                    return true;
                if (!marks)
                    marks.emplace(marksPath);
                return marks->rekey(track, current);
            }
            catch (const std::runtime_error &)
            {
                inaccessible = true;
                message = "No se pudo acceder a las marcas. Revisa espacio y permisos.";
                return false;
            }
        };
        if (!sameSource(current, track) && db.upgradeIdentity(track, current, moveMarks))
            track.identity = current.identity;
        const auto status = statusOf(db, track, current);
        if (status != track.status)
            db.status(track.id, track.revision, status);
    }
}
} // namespace

void CatalogWorker::restoreLegacy(Catalog &db)
{
    Id after{};
    for (;;)
    {
        {
            const std::scoped_lock lock(mutex);
            if (closing)
                return;
        }
        auto tracks = db.legacyBatch(after, kBatch);
        verify(db, tracks, marksPath, message);
        if (tracks.size() < kBatch)
            return;
        after = tracks.back().id;
    }
}

void CatalogWorker::checkBatch(Catalog &db)
{
    if (scanPass.token != cancellation)
    {
        cursor.reset();
        endReanalysis(scanPass, ReanalysisState::cancelled);
        if (scanPass.mode != AnalysisMode::automatic)
            message = "Cancelado · Se conservan los análisis finalizados.";
        return;
    }
    auto tracks = db.batch(*cursor, kBatch);
    verify(db, tracks, marksPath, message);
    if (!tracks.empty())
        cursor = tracks.back().id;
    if (tracks.size() < kBatch)
    {
        cursor.reset();
        if (!job && (scanPass.mode != AnalysisMode::automatic || !cache.analyzing))
            beginAnalysis(db, scanPass);
    }
}
} // namespace dj::library
