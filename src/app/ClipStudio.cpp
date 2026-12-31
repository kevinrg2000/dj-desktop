#include "ClipJobs.h"
#include "Text.h"
#include <algorithm>

namespace dj::app
{
namespace
{
auto location(std::filesystem::path path) -> std::filesystem::path
{
    if (!path.empty())
        return path;
#if DJ_ISOLATED_TESTS
    return std::filesystem::current_path() / "isolated-clips";
#else
    auto base = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
#if JUCE_MAC
    base = base.getChildFile("Application Support");
#endif
    const auto directory = base.getChildFile("DJ Desktop/Compases").getFullPathName();
#if JUCE_WINDOWS
    return directory.toWideCharPointer();
#else
    return directory.toRawUTF8();
#endif
#endif
}
auto createProject(const juce::String &name, int bpm) -> clips::Project
{
    return {juce::Uuid().toString().toStdString(), name.trim().toStdString(), bpm, {}, {}};
}
auto remapWaves(const clips::Project &previous, const ClipWaves &waves, const clips::Project &next)
    -> ClipWaves
{
    ClipWaves remapped;
    remapped.reserve(next.clips.size());
    for (const auto &clip : next.clips)
    {
        const auto found = std::ranges::find(previous.clips, clip.id, &clips::Clip::id);
        const auto index = static_cast<std::size_t>(found - previous.clips.begin());
        remapped.push_back(index < waves.size() ? waves[index] : nullptr);
    }
    return remapped;
}
} // namespace
ClipStudio::Impl::Impl(Session &target, std::filesystem::path path)
    : session(target), root(location(std::move(path)))
{
    start({ClipJob::open, createProject(tr("Montaje 01"), 12000), {}}, "Abriendo Compases…");
}
ClipStudio::ClipStudio(Session &session, std::filesystem::path path)
    : impl(std::make_unique<Impl>(session, std::move(path)))
{
}
ClipStudio::~ClipStudio()
{
    stopPreview();
    cancelExport();
    cancelSamplerRender();
    if (impl->recording)
    {
        // Resolve the race with the last block before collecting its decision.
        // A completed take remains available even if the UI never polled it.
        impl->session.cancelCapture();
        impl->finishCapture();
    }
    // The worker owns copies of its inputs. Its future joins before destruction.
}
auto ClipStudio::Impl::say(const juce::String &text) -> bool
{
    message = text;
    ++revision;
    return false;
}
auto ClipStudio::Impl::start(ClipRequest request, const char *progress) -> bool
{
    if (worker.valid())
        return false;
    try
    {
        worker = std::async(std::launch::async, clipTask, root, std::move(request));
        say(tr(progress));
        return true;
    }
    catch (const std::exception &)
    {
        return say(tr("No se pudo iniciar la tarea. Cierra otras aplicaciones y reintenta."));
    }
}
void ClipStudio::Impl::remember(std::vector<EditSnapshot> &history, EditSnapshot entry)
{
    constexpr auto kHistory = 64U;
    if (history.size() == kHistory)
        history.erase(history.begin());
    history.push_back(std::move(entry));
}

void ClipStudio::Impl::applyEdit(ClipJob job, clips::Project next)
{
    bool metadataOnly = job == ClipJob::metadata;
    ClipWaves nextWaves;
    if (job == ClipJob::metadata || job == ClipJob::edit)
    {
        nextWaves = remapWaves(current(), waves, next);
        future.clear();
    }
    else
    {
        auto &history = job == ClipJob::undo ? past : future;
        metadataOnly = history.back().metadataOnly;
        nextWaves = std::move(history.back().waves);
        history.pop_back();
    }
    if (current().patternId != next.patternId)
        stopListening();
    remember(job == ClipJob::undo ? future : past,
             {std::move(current()), std::move(waves), metadataOnly});
    current() = std::move(next);
    waves = std::move(nextWaves);
    say(tr("Montaje guardado en este equipo."));
    if (!metadataOnly)
        refreshLoop();
}

void ClipStudio::Impl::acceptCapture(ClipResult result)
{
    current() = std::move(result.projects.front());
    waves.push_back(std::move(result.waves.front()));
    // Capture is independent of edits. Keep this take in all restorable versions.
    for (auto *history : {&past, &future})
        for (auto &entry : *history)
        {
            entry.project.clips.push_back(current().clips.back());
            entry.waves.push_back(waves.back());
        }
    say(tr("Toma guardada. Añádela al montaje o arrástrala a un carril."));
    captureVersion = revision;
}

void ClipStudio::Impl::accept(ClipResult result)
{
    if (exporting)
        exporting.reset();
    if (result.job == ClipJob::preservePitch)
        return acceptPitch(std::move(result));
    if (result.job == ClipJob::sampler)
    {
        if (auto callback = std::exchange(samplerResult, {}))
        {
            if (result.error.isNotEmpty())
            {
                say(result.error);
                callback({}, result.error);
                return;
            }
            callback(std::move(result.rendered.track), {});
            say(tr("Muestra preparada."));
        }
        else
            ++revision;
        return;
    }
    if (result.job == ClipJob::audition && !listening)
    {
        // Stopping while rendering changes busy() twice. Publish the end too.
        ++revision;
        return;
    }
    if (result.error.isNotEmpty())
    {
        if (listening && listening->pending)
            stopListening();
        say(result.error);
        return;
    }
    const auto job = result.job;
    if (job == ClipJob::audition)
        return acceptPreview(std::move(result.rendered.track));
    if (job == ClipJob::exportFile)
    {
        say(tr("WAV guardado. Puedes abrirlo desde Biblioteca."));
        return;
    }
    if (job == ClipJob::render)
        return deliver(std::move(result.rendered));
    if (job == ClipJob::capture)
        return acceptCapture(std::move(result));
    if (job == ClipJob::metadata || job == ClipJob::edit || job == ClipJob::undo ||
        job == ClipJob::redo)
        return applyEdit(job, std::move(result.projects.front()));
    if (job == ClipJob::open)
        all = std::move(result.projects);
    if (job == ClipJob::create)
    {
        requested = static_cast<int>(all.size());
        all.push_back(std::move(result.projects.front()));
    }
    index = requested;
    waves = std::move(result.waves);
    anchors = {};
    past.clear();
    future.clear();
    say(std::ranges::find(waves, nullptr) != waves.end()
            ? tr("Hay tomas ausentes o dañadas. Revisa los archivos originales.")
            : tr("Selecciona la fuente en marcha y marca el primer tiempo."));
}
void ClipStudio::update(const ViewState &view)
{
    using namespace std::chrono_literals;
    if (impl->listening && impl->listening->deck)
    {
        const auto current = impl->session.takeSource(*impl->listening->deck);
        if (!current || current->generation != impl->listening->generation)
        {
            stopPreview();
            impl->say(tr("Cambió la pista. Vuelve a abrir la toma."));
        }
    }
    if (impl->listening && (!previewAvailable(impl->listening->route) ||
                            impl->session.clipPreviewEpoch() != impl->listening->epoch))
    {
        stopPreview();
        impl->say(tr("La ruta de escucha cambió. Vuelve a iniciar la reproducción."));
    }
    if (impl->worker.valid() && impl->worker.wait_for(0s) == std::future_status::ready)
        impl->accept(impl->worker.get());
    if (impl->recording)
        impl->finishCapture();
    else
    {
        // The previous studio may have closed before the audio thread acknowledged
        // its cancellation. Release only an aborted slot, never a completed take.
        const auto state = status().state;
        if (state == audio::CaptureState::cancelled || state == audio::CaptureState::failed)
            (void)impl->session.takeCapture();
    }
    if (impl->generation)
        impl->acknowledge(view);
    for (int i = 0; i < 3; ++i)
    {
        auto &anchor = impl->anchors.at(static_cast<std::size_t>(i));
        if (anchor && !marked(i))
        {
            anchor.reset();
            ++impl->revision;
        }
    }
}
auto ClipStudio::project() const -> const clips::Project &
{
    static const clips::Project empty;
    return ready() ? impl->current() : empty;
}
auto ClipStudio::projects() const -> const std::vector<clips::Project> & { return impl->all; }
auto ClipStudio::active() const -> int { return impl->index; }
auto ClipStudio::wave(int clip) const -> const wave::Waveform *
{
    const auto i = static_cast<std::size_t>(clip);
    return i < impl->waves.size() ? impl->waves[i].get() : nullptr;
}
auto ClipStudio::version() const -> std::uint64_t { return impl->revision; }
auto ClipStudio::lastCaptureVersion() const -> std::uint64_t { return impl->captureVersion; }
auto ClipStudio::notice() const -> juce::String { return impl->message; }
auto ClipStudio::busy() const -> bool
{
    return impl->worker.valid() || impl->recording || impl->generation;
}
auto ClipStudio::ready() const -> bool { return active() >= 0; }
auto ClipStudio::canUndo() const -> bool { return !busy() && !impl->past.empty(); }
auto ClipStudio::canRedo() const -> bool { return !busy() && !impl->future.empty(); }
void ClipStudio::create(juce::String name, int bpm100)
{
    if (!ready() || busy())
        return;
    auto next = createProject(name, bpm100);
    if (!clips::valid(next) ||
        std::ranges::any_of(
            impl->all, [&](const auto &p)
            { return name.trim().equalsIgnoreCase(juce::String::fromUTF8(p.name.c_str())); }))
    {
        impl->say(tr("Elige un nombre nuevo y un tempo de 60 a 200 BPM."));
        return;
    }
    stopPreview();
    impl->start({ClipJob::create, std::move(next), {}}, "Guardando proyecto…");
}
void ClipStudio::select(int index)
{
    if (!ready() || busy() || index < 0 || index >= static_cast<int>(impl->all.size()))
        return;
    stopPreview();
    impl->requested = index;
    impl->start({ClipJob::select, impl->all.at(static_cast<std::size_t>(index)), {}},
                "Abriendo proyecto…");
}
auto ClipStudio::place(clips::Part part, int replace) -> bool
{
    if (!ready() || busy())
        return false;
    auto next = project();
    if (!wave(part.clip))
        return impl->say(tr("La toma no está disponible."));
    if (!clips::place(next, part, replace))
        return impl->say(tr("El clip no cabe ahí. Prueba un espacio libre."));
    if (next.parts == project().parts)
        return false;
    return impl->start({ClipJob::edit, std::move(next), {}}, "Guardando posición…");
}
auto ClipStudio::cut(int index, int from, int to) -> bool
{
    if (!ready() || busy())
        return false;
    auto next = project();
    if (!clips::cut(next, index, from, to))
        return impl->say(tr("Elige un tramo dentro del clip."));
    return impl->start({ClipJob::edit, std::move(next), {}}, "Guardando corte…");
}
auto ClipStudio::edit(clips::Project next) -> bool
{
    if (!ready() || busy() || next.id != project().id)
        return false;
    next.clips = project().clips;
    next.name = project().name;
    next.bpm100 = project().bpm100;
    if (!clips::valid(next))
        return impl->say(tr("Revisa la duración, los carriles y el orden."));
    return impl->start({ClipJob::edit, std::move(next), {}}, "Guardando montaje…");
}
void ClipStudio::choosePattern(int id)
{
    if (!ready() || busy() || id == project().patternId)
        return;
    if (clips::switchPattern(impl->current(), id))
    {
        stopPreview();
        impl->say(tr("Patrón seleccionado."));
    }
}
auto ClipStudio::removeClips(std::span<const int> bank, bool includeUsed) -> bool
{
    if (!ready() || busy() || bank.empty() || bank.size() > project().clips.size())
        return false;
    const auto count = static_cast<int>(project().clips.size());
    if (!std::ranges::all_of(
            bank, [&](int clip)
            { return clip >= 0 && clip < count && std::ranges::count(bank, clip) == 1; }))
        return false;
    auto next = project();
    if (!clips::removeClips(next, bank, includeUsed))
        return impl->say(
            tr("Hay tomas en uso. Confirma si también quieres quitar sus apariciones."));
    stopPreview();
    return impl->start({ClipJob::edit, std::move(next), {}}, "Guardando banco de tomas…");
}

void ClipStudio::Impl::restore(ClipJob job)
{
    const auto undoing = job == ClipJob::undo;
    const auto &entry = (undoing ? past : future).back();
    const auto &next = entry.project;
    if (!clips::valid(next))
    {
        say(tr("El banco recuperado no cabe junto a las tomas nuevas."));
        return;
    }
    if (!entry.metadataOnly || current().patternId != next.patternId)
        stopListening();
    start({job, next, {}}, undoing ? "Deshaciendo…" : "Rehaciendo…");
}
void ClipStudio::undo()
{
    if (canUndo())
        impl->restore(ClipJob::undo);
}
void ClipStudio::redo()
{
    if (canRedo())
        impl->restore(ClipJob::redo);
}
} // namespace dj::app
