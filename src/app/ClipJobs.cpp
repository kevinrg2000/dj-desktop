#include "ClipJobs.h"
#include "Text.h"
#include "audio/engine/ArrangementRender.h"
#include "domain/TrackAnalysis.h"
#include "infrastructure/ClipStore.h"
#include "infrastructure/MixExport.h"

namespace dj::app
{
namespace
{
auto preview(const audio::Track &track, const library::Analysis *grid = nullptr)
    -> std::shared_ptr<const wave::Waveform>
{
    return wave::analyze(
        track.left, track.right, track.sampleRateHz, [] { return false; }, 0., grid);
}

void loadWaves(ClipResult &result, clips::ClipStore &store, const clips::Project &project)
{
    for (const auto &clip : project.clips)
    {
        try
        {
            result.waves.push_back(preview(*store.read(clip)));
        }
        catch (const std::runtime_error &)
        {
            // A missing take does not make the rest of the project unavailable.
            result.waves.emplace_back();
        }
    }
}

auto prepareMix(clips::ClipStore &store, const ClipRequest &request) -> RenderedMix
{
    auto mix = clips::render(
        request.project, request.first, request.last,
        [&store](const clips::Clip &clip) { return store.read(clip); }, request.sequence);
    // Rendering starts at the selected downbeat, even when it leads with silence.
    const library::Analysis grid{.frames = static_cast<std::int64_t>(mix->left.size()),
                                 .rate = static_cast<int>(mix->sampleRateHz),
                                 .bpm100 = request.project.bpm100,
                                 .pulseFrame = 0,
                                 .firstBeatFrame = 0};
    auto waveform = preview(*mix, &grid);
    if (!waveform)
        throw std::runtime_error("No se pudo analizar el montaje.");
    return {std::move(mix), std::move(waveform)};
}

void commitTake(clips::ClipStore &store, const ClipRequest &request)
{
    const auto path = store.write(request.project.clips.back().id, *request.take);
    try
    {
        store.save(request.project);
    }
    catch (...)
    {
        // Only this job could have published the exclusive UUID above.
        std::error_code error;
        std::filesystem::remove(path, error);
        if (error)
            throw std::runtime_error(
                "La toma no se registró. Quedó un archivo en la carpeta de Compases.");
        throw;
    }
}

auto audition(clips::ClipStore &store, ClipRequest &request) -> std::unique_ptr<audio::Track>
{
    if (request.bankIndex >= 0)
        return store.read(request.project.clips.at(static_cast<std::size_t>(request.bankIndex)));
    if (request.hit)
        return clips::percussion(*request.hit,
                                 clips::framesAt(request.first, 48000, request.project.bpm100));
    if (request.take)
    {
        clips::softenEdges(*request.take);
        return std::move(request.take);
    }
    return clips::render(
        request.project, request.first, request.last,
        [&store](const clips::Clip &clip) { return store.read(clip); }, request.sequence);
}

auto perform(const std::filesystem::path &path, ClipRequest request) -> ClipResult
{
    ClipResult result;
    result.job = request.job;
    clips::ClipStore store(path);
    if (request.job == ClipJob::sampler)
    {
        result.rendered.track = audition(store, request);
        return result;
    }
    if (request.job == ClipJob::audition || request.job == ClipJob::exportFile)
    {
        auto track = audition(store, request);
        if (!track)
            throw std::runtime_error("No se pudo preparar el audio.");
        if (request.job == ClipJob::exportFile)
            clips::exportMix(request.destination, *track, request.cancel);
        else
            result.rendered.track = std::move(track);
        return result;
    }
    if (request.job == ClipJob::open)
    {
        result.projects = store.projects();
        if (result.projects.empty())
        {
            result.projects.push_back(std::move(request.project));
            store.save(result.projects.front());
        }
        loadWaves(result, store, result.projects.front());
        return result;
    }
    if (request.job == ClipJob::select)
        loadWaves(result, store, request.project);
    else if (request.job == ClipJob::render)
        result.rendered = prepareMix(store, request);
    else if (request.job == ClipJob::preservePitch)
    {
        try
        {
            (void)store.read(request.project.clips.at(static_cast<std::size_t>(request.bankIndex)));
        }
        catch (const std::runtime_error &)
        {
            result.takeUnavailable = true;
            result.error = tr("Toma no disponible");
            return result;
        }
        store.save(request.project);
    }
    else
    {
        if (request.job == ClipJob::capture)
        {
            const auto &clip = request.project.clips.back();
            if (request.hit)
                request.take = clips::percussion(*request.hit, clip.frames);
            if (!request.take)
                throw std::runtime_error("La toma no está disponible.");
            if (clip.steps && !request.hit)
                clips::softenEdges(*request.take);
            result.waves.push_back(preview(*request.take));
            if (!result.waves.back())
                throw std::runtime_error("La captura no tiene una onda válida.");
            commitTake(store, request);
        }
        else
            store.save(request.project);
    }
    result.projects.push_back(std::move(request.project));
    return result;
}
} // namespace

auto clipTask(std::filesystem::path directory, ClipRequest request) -> ClipResult
{
    ClipResult result;
    result.job = request.job;
    try
    {
        return perform(directory, std::move(request));
    }
    catch (const std::system_error &)
    {
        result.error = tr("Comprueba el espacio y los permisos de la carpeta de Compases.");
    }
    catch (const std::runtime_error &e)
    {
        result.error = tr(e.what());
    }
    catch (const std::exception &)
    {
        result.error =
            tr("No se pudo completar la operación. Revisa los archivos e inténtalo de nuevo.");
    }
    return result;
}
} // namespace dj::app
