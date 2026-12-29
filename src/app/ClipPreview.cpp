#include "ClipJobs.h"
#include "Text.h"
#include "domain/Sequence.h"
#include <algorithm>

namespace dj::app
{
auto ClipStudio::outputRange(bool sequence, int first, int last) const
    -> std::optional<clips::BarRange>
{
    return clips::occupied(clips::arrange(project(), sequence), first, last);
}
auto ClipStudio::outputBars(bool sequence) const -> int
{
    return clips::arrange(project(), sequence).bars;
}
auto ClipStudio::outputReady(bool sequence, int first, int last) const -> bool
{
    const auto scope = clips::arrange(project(), sequence);
    if (first < 1 || last > scope.bars || !clips::occupied(scope, first, last))
        return false;
    return std::ranges::all_of(scope.regions,
                               [&](const auto &region)
                               {
                                   const auto &p = region.part;
                                   return p.start >= last * clips::kBar ||
                                          p.start + p.length <= (first - 1) * clips::kBar ||
                                          wave(p.clip);
                               });
}
void ClipStudio::Impl::stopListening()
{
    if (!listening)
        return;
    listening.reset();
    session.stopClipPreview();
    say(tr("Preescucha detenida."));
}
void ClipStudio::stopPreview() { impl->stopListening(); }
auto ClipStudio::previewAvailable(audio::PreviewRoute route) const -> bool
{
    return impl->session.clipPreviewAvailable(route);
}
auto ClipStudio::previewing() const -> bool
{
    return impl->listening && (impl->listening->pending || impl->session.clipPreviewActive());
}
auto ClipStudio::previewingMontage() const -> bool
{
    return previewing() && impl->listening->last > 0;
}
auto ClipStudio::previewPending() const -> bool
{
    return impl->listening && impl->listening->pending && !impl->listening->replacing;
}
auto ClipStudio::previewTick() const -> int
{
    if (!impl->listening || !impl->listening->last || !impl->session.clipPreviewActive())
        return -1;
    const auto &state = *impl->listening;
    const auto &p = project();
    int tick = (state.first - 1) * clips::kBar +
               static_cast<int>(impl->session.clipPreviewSeconds() * p.bpm100 / 1500.);
    if (!state.sequence)
        return tick;
    for (const auto id : p.sequence)
    {
        const auto size = (id == p.patternId ? p.bars : clips::pattern(p, id).bars) * clips::kBar;
        if (tick < size)
            return id == p.patternId ? tick : -1;
        tick -= size;
    }
    return -1;
}
auto ClipStudio::Impl::audition(ClipRequest request, audio::PreviewRoute route, bool replacing)
    -> bool
{
    if (!request.last && route != audio::PreviewRoute::headphones)
        return say(tr("Las tomas se prueban solo en audífonos."));
    if (!replacing && listening && (listening->pending || session.clipPreviewActive()))
        return say(tr("Detén la escucha en curso antes de iniciar otra."));
    if (!session.clipPreviewAvailable(route))
        return say(tr("Configura el destino de escucha en Salida."));
    listening = Listen{request.first, request.last, request.sequence,
                       true,          replacing,    session.clipPreviewEpoch(),
                       route};
    if (start(std::move(request), "Preparando…"))
        return true;
    stopListening();
    return false;
}
void ClipStudio::Impl::acceptPreview(std::unique_ptr<audio::Track> track)
{
    if (!listening)
        return;
    listening->pending = false;
    if (listening->epoch != session.clipPreviewEpoch() ||
        !session.clipPreviewAvailable(listening->route) ||
        !session.previewClip(std::move(track), listening->last != 0, listening->replacing,
                             listening->route))
    {
        stopListening();
        say(tr("No hay preescucha disponible. Revisa Salida."));
        return;
    }
    say(listening->replacing ? tr("Cambios en la siguiente vuelta.")
        : listening->route == audio::PreviewRoute::master
            ? tr("Público · Sin REC ni captura")
            : tr("Solo audífonos · Revisa Cue mix y Cue vol."));
}
void ClipStudio::Impl::refreshLoop()
{
    if (!listening || !listening->last)
        return;
    const auto &s = *listening;
    const auto scope = clips::arrange(current(), s.sequence);
    if (!session.clipPreviewActive() || s.last > scope.bars ||
        !clips::occupied(scope, s.first, s.last))
    {
        stopListening();
        return;
    }
    ClipRequest request{ClipJob::audition, current(), {}, s.first, s.last};
    request.sequence = s.sequence;
    audition(std::move(request), s.route, true);
}
void ClipStudio::preview(int first, int last, bool sequence, audio::PreviewRoute route)
{
    if (!ready() || busy() || !outputReady(sequence, first, last))
        return;
    ClipRequest request{ClipJob::audition, project(), {}, first, last};
    request.sequence = sequence;
    impl->audition(std::move(request), route);
}
auto ClipStudio::previewSound(int steps, const SoundSource &source) -> juce::String
{
    if (previewingMontage())
        return tr("Detén el montaje para probar una toma.");
    if (!ready() || busy())
        return tr("Espera a que termine la operación.");
    ClipRequest request{ClipJob::audition, project(), {}};
    if (auto error = impl->prepareSound(request, steps, source); error.isNotEmpty())
        return error;
    if (!impl->audition(std::move(request)))
        return notice();
    if (source.deck && source.startFrame)
    {
        impl->listening->deck = source.deck;
        impl->listening->generation = source.generation;
    }
    return {};
}
void ClipStudio::listenTo(int clip)
{
    if (!ready() || busy() || !wave(clip))
        return;
    ClipRequest request{ClipJob::audition, project(), {}};
    request.bankIndex = clip;
    impl->audition(std::move(request));
}
auto ClipStudio::renderSampler(int first, int last, bool sequence, SamplerResult result) -> bool
{
    if (!ready() || busy() || !result || first < 1 || last < first ||
        last - first >= clips::kMaxBars || !outputReady(sequence, first, last))
        return false;
    ClipRequest request{ClipJob::sampler, project(), {}, first, last};
    request.sequence = sequence;
    if (!impl->start(std::move(request), "Preparando muestra…"))
        return false;
    impl->samplerResult = std::move(result);
    return true;
}

void ClipStudio::cancelSamplerRender()
{
    if (impl->samplerResult)
    {
        impl->samplerResult = {};
        impl->say(tr("Preparación de la muestra cancelada."));
    }
}

auto ClipStudio::exporting() const -> bool { return impl->exporting.has_value(); }
void ClipStudio::cancelExport()
{
    if (exporting())
        impl->exporting->request_stop();
}
void ClipStudio::exportWav(std::filesystem::path path, int first, int last, bool sequence)
{
    if (!ready() || busy() || !outputReady(sequence, first, last))
        return;
    ClipRequest request{ClipJob::exportFile, project(), {}, first, last};
    request.sequence = sequence;
    request.destination = std::move(path);
    request.cancel = impl->exporting.emplace().get_token();
    if (!impl->start(std::move(request), "Exportando WAV…"))
        impl->exporting.reset();
}
} // namespace dj::app
