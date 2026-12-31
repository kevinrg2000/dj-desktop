#include "ClipJobs.h"
#include "Text.h"
#include <algorithm>
#include <utility>

namespace dj::app
{
namespace
{
using audio::CaptureState;
auto validSource(int index) -> bool { return index >= 0 && index < 3; }
auto running(const audio::DeckSnapshot &deck) -> bool
{
    return deck.state == audio::State::playing ||
           std::ranges::any_of(deck.sampleActive, [](bool on) { return on; });
}
} // namespace
auto ClipStudio::status() const -> audio::CaptureStatus { return impl->session.captureStatus(); }
auto ClipStudio::savingPitch() const -> bool { return impl->pitchIndex >= 0; }

auto ClipStudio::renameClip(int bankIndex, juce::String name) -> bool
{
    if (!ready() || busy() ||
        !juce::isPositiveAndBelow(bankIndex, static_cast<int>(project().clips.size())))
        return false;
    const auto value = name.trim().toStdString();
    if (!clips::validSoundName(value))
        return false;
    const auto index = static_cast<std::size_t>(bankIndex);
    if (project().clips[index].name == value)
        return true;
    auto next = project();
    next.clips[index].name = value;
    return impl->start({ClipJob::metadata, std::move(next), {}}, "Guardando nombre…");
}

auto ClipStudio::setRootNote(int bankIndex, int note) -> bool
{
    if (!ready() || busy() || !clips::validNote(note) ||
        !juce::isPositiveAndBelow(bankIndex, static_cast<int>(project().clips.size())))
        return false;
    const auto index = static_cast<std::size_t>(bankIndex);
    if (project().clips[index].rootNote == note)
        return false;
    auto next = project();
    next.clips[index].rootNote = note;
    if (!clips::valid(next))
        return impl->say(tr("Esa referencia deja notas fuera del piano. Elige otra octava."));
    // Like a take name, this is metadata shared by all patterns. Leave playback intact.
    return impl->start({ClipJob::metadata, std::move(next), {}}, "Guardando nota de referencia…");
}

auto ClipStudio::setPreservePitch(int bankIndex, bool enabled) -> bool
{
    if (!ready() || busy())
        return false;
    if (!juce::isPositiveAndBelow(bankIndex, static_cast<int>(project().clips.size())))
        return impl->say(tr("Elige una toma de Rejilla del Banco"));
    const auto index = static_cast<std::size_t>(bankIndex);
    const auto &clip = project().clips[index];
    if (!wave(bankIndex))
        return impl->say(tr("Toma no disponible"));
    if (!clip.synced)
        return impl->say(tr("Elige una toma de Rejilla del Banco"));
    if (clip.preservePitch == enabled)
        return false;
    if (enabled && !clips::canPreservePitch(clip, project().bpm100))
        return impl->say(tr("No se puede conservar el tono con esta duración. "
                            "Desmarca Conservar tono para ajustar por velocidad"));
    ClipRequest request{ClipJob::preservePitch, project(), {}};
    request.bankIndex = bankIndex;
    request.project.clips[index].preservePitch = enabled;
    if (!impl->start(std::move(request), "Guardando ajuste de tono…"))
        return false;
    impl->pitchIndex = bankIndex;
    return true;
}

void ClipStudio::Impl::acceptPitch(ClipResult result)
{
    const auto index = static_cast<std::size_t>(std::exchange(pitchIndex, -1));
    if (result.error.isNotEmpty() && !result.takeUnavailable)
    {
        say(result.error);
        return;
    }
    auto &clip = current().clips[index];
    if (result.takeUnavailable)
        waves[index].reset();
    else
        clip.preservePitch = result.projects.front().clips[index].preservePitch;
    // Bank preferences outlive the arrangement edit that produced each snapshot.
    for (auto *history : {&past, &future})
        for (auto &entry : *history)
        {
            auto &bank = entry.project.clips;
            const auto found = std::ranges::find(bank, clip.id, &clips::Clip::id);
            if (found == bank.end())
                continue;
            if (result.takeUnavailable)
                entry.waves[static_cast<std::size_t>(found - bank.begin())].reset();
            else
                found->preservePitch = clip.preservePitch;
        }
    say(result.takeUnavailable ? result.error : tr("Ajuste de tono guardado."));
}
auto ClipStudio::Impl::sourceAvailable(int source) const -> bool
{
    const auto state = session.snapshot();
    if (!state.connected || !validSource(source))
        return false;
    const auto &[a, b] = state.decks;
    if (source == 2)
        return running(a) || running(b);
    return running(source == 0 ? a : b);
}
auto ClipStudio::marked(int source) const -> bool
{
    if (!validSource(source))
        return false;
    const auto &anchor = impl->anchors[static_cast<std::size_t>(source)];
    if (!anchor || anchor->epoch != status().epoch || !impl->sourceAvailable(source))
        return false;
    if (source == 2)
        return true;
    const auto i = static_cast<std::size_t>(source);
    return anchor->activities[i] == impl->session.activity(static_cast<audio::Deck>(source));
}
void ClipStudio::mark(int source)
{
    if (!ready() || busy())
        return;
    if (!impl->sourceAvailable(source))
    {
        impl->say(tr("Pon en marcha la fuente antes de marcar el primer tiempo."));
        return;
    }
    const auto now = status();
    if (now.rate != 44100 && now.rate != 48000)
    {
        impl->say(tr("Compases requiere una salida a 44,1 o 48 kHz."));
        return;
    }
    impl->anchors[static_cast<std::size_t>(source)] = Impl::Anchor{
        now.clock,
        now.epoch,
        {impl->session.activity(audio::Deck::a), impl->session.activity(audio::Deck::b)}};
    impl->say(tr("Primer tiempo marcado. Grabar comenzará en el siguiente compás."));
}
void ClipStudio::arm(int source, int bars, juce::String name)
{
    if (!ready() || busy())
        return;
    if (!marked(source))
    {
        impl->say(tr("Marca el primer tiempo con la fuente en marcha."));
        return;
    }
    name = name.trim();
    if (name.isEmpty())
        name = tr("Toma ") + juce::String(static_cast<int>(project().clips.size()) + 1);
    if (project().clips.size() >= clips::kMaxBankSize)
    {
        impl->say(tr("Banco lleno. Crea otro proyecto."));
        return;
    }
    auto title = name.toStdString();
    if (!clips::validName(title))
    {
        impl->say(tr("Usa un nombre corto y sin caracteres de control."));
        return;
    }
    const auto at = impl->anchors[static_cast<std::size_t>(source)]->clock;
    if (!impl->session.armCapture(static_cast<audio::CaptureSource>(source), at, project().bpm100,
                                  bars))
    {
        impl->say(tr("No se pudo armar. Comprueba la fuente, la salida y la duración."));
        return;
    }
    impl->recording = Impl::Recording{source, bars, std::move(title)};
    impl->cancelling = false;
    impl->say(tr("Mantén la fuente en marcha hasta terminar la toma."));
}
void ClipStudio::cancel()
{
    if (!impl->recording || impl->cancelling)
        return;
    impl->session.cancelCapture();
    const auto state = status().state;
    if (state == CaptureState::complete || state == CaptureState::failed)
        return;
    impl->cancelling = true;
    impl->say(tr("Cancelando toma…"));
}
void ClipStudio::Impl::finishCapture()
{
    const auto state = session.captureStatus().state;
    if (state == CaptureState::waiting || state == CaptureState::recording)
        return;
    const auto take = std::move(*recording);
    recording.reset();
    auto pcm = session.takeCapture();
    if (!pcm)
    {
        if (cancelling)
            say(tr("Toma cancelada."));
        else if (take.synced)
            say(tr("Toma descartada. Revisa la pista, la rejilla, el tempo y la salida."));
        else
            say(tr("Se interrumpió la captura. Revisa la fuente y la salida."));
        return;
    }
    auto next = current();
    next.clips.push_back({juce::Uuid().toString().toStdString(), take.name, take.source, take.bars,
                          static_cast<int>(pcm->sampleRateHz), pcm->left.size(), 0, take.synced});
    start({ClipJob::capture, std::move(next), std::move(pcm)}, "Guardando toma…");
}
auto ClipStudio::saveSound(juce::String name, int steps, const SoundSource &source) -> juce::String
{
    if (!ready() || busy())
        return tr("Espera a que termine la operación.");
    if (project().clips.size() >= 256)
        return tr("Banco lleno. Crea otro proyecto.");
    name = name.trim();
    if (name.isEmpty() || name.getNumBytesAsUTF8() > 120)
        return tr("Escribe un nombre corto.");
    ClipRequest request{ClipJob::capture, project(), {}};
    if (auto error = impl->prepareSound(request, steps, source); error.isNotEmpty())
        return error;
    auto &next = request.project;
    const auto rate = request.take ? static_cast<int>(request.take->sampleRateHz) : 48000;
    const auto origin = source.deck ? static_cast<int>(*source.deck) : 3;
    next.clips.push_back({juce::Uuid().toString().toStdString(), name.toStdString(), origin, 1,
                          rate, clips::framesAt(steps, rate, next.bpm100), steps});
    if (!clips::valid(next))
        return tr("Revisa el nombre y la duración.");
    if (!impl->start(std::move(request), "Guardando sonido…"))
        return notice();
    return {};
}

auto ClipStudio::Impl::prepareSound(ClipRequest &request, int steps, const SoundSource &source)
    -> juce::String
{
    if (!clips::validSteps(steps, source.deck.has_value()))
        return tr("Elige la duración en pasos.");

    auto &next = request.project;

    if (source.startFrame && (!source.deck || source.projectId != next.id))
        return tr("Cambió el proyecto. Vuelve a abrir la toma.");
    if (source.deck && source.startFrame)
    {
        const auto info = session.takeSource(*source.deck);
        if (!info || info->generation != source.generation)
            return tr("Cambió la pista. Vuelve a abrir la toma.");
        const auto frames =
            clips::framesAt(steps, static_cast<int>(info->waveform->sampleRate()), next.bpm100);
        request.take =
            session.copySourceSlice(*source.deck, source.generation, *source.startFrame, frames);
        if (!request.take)
            return tr("Revisa el inicio y la duración del recorte.");
    }
    else if (source.deck)
    {
        const auto index = static_cast<std::size_t>(*source.deck);
        if (index >= audio::kDeckCount ||
            session.snapshot().decks[index].positionSeconds != source.position)
            return tr("La posición cambió. Vuelve a abrir Crear sonido.");
        request.take = session.copyPausedSlice(*source.deck, source.generation, steps, next.bpm100);
        if (!request.take)
            return tr("Revisa la pausa y el audio restante.");
    }
    else
        request.hit = source.hit;

    request.first = steps;
    return {};
}
void ClipStudio::send(audio::Deck deck, int first, int last, bool sequence)
{
    if (!ready() || busy())
        return;
    if (!impl->session.canRestore(deck))
    {
        impl->say(tr("Elige un deck vacío. Vaciar un deck requiere confirmación."));
        return;
    }
    if (first < 1 || first > last || last > outputBars(sequence))
    {
        impl->say(tr("Elige un intervalo válido."));
        return;
    }
    impl->destination = deck;
    impl->activity = impl->session.activity(deck);
    impl->renderName = juce::String::fromUTF8(project().name.c_str()) + tr(" · Compases ") +
                       juce::String(first) + tr("–") + juce::String(last);
    ClipRequest request{ClipJob::render, project(), {}, first, last};
    request.sequence = sequence;
    impl->start(std::move(request), "Preparando la mezcla…");
}
void ClipStudio::Impl::deliver(RenderedMix mix)
{
    if (session.activity(destination) == activity && session.canRestore(destination))
    {
        generation = session.loadMix(destination, std::move(mix), renderName);
        activity = session.activity(destination);
    }
    say(generation ? tr("Cargando el montaje en pausa…")
                   : tr("El destino cambió. Se conserva tu elección."));
}
void ClipStudio::Impl::acknowledge(const ViewState &view)
{
    const auto i = static_cast<std::size_t>(destination);
    const auto &d = view.engine.decks[i];
    const auto &track = view.tracks[i];
    if (session.loadGeneration(destination) == generation &&
        session.activity(destination) == activity)
    {
        // The publication can predate the asynchronous render result in this update.
        if (track.generation != generation || track.loading || d.commandPending)
            return;
        if (track.waveform && d.loadGeneration == generation && d.state == audio::State::paused &&
            !d.playRequested && d.positionSeconds == 0)
            say(i == 0 ? tr("Montaje en A · En pausa.") : tr("Montaje en B · En pausa."));
        else
            say(track.error.isNotEmpty() ? track.error : tr("No se confirmó el envío al deck."));
    }
    else
        say(tr("Envío cancelado por otra acción en el deck."));
    generation = 0;
}
} // namespace dj::app
