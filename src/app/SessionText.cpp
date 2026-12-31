#include "SessionText.h"
#include "Text.h"
#include "audio/devices/StereoOutput.h"

namespace dj::app::detail
{
namespace
{
auto formatName(const io::DecodeResult &result) -> juce::String
{
    switch (result.format)
    {
    case io::TrackFormat::wav:
        return tr("WAV PCM ") + juce::String(result.bits) + tr(" bits");
    case io::TrackFormat::wavFloat:
        return tr("WAV Float32");
    case io::TrackFormat::flac:
        return tr("FLAC");
    case io::TrackFormat::mp3:
        return tr("MP3");
    case io::TrackFormat::m4a:
        return tr("M4A");
    }
    return {};
}

auto routeName(const audio::OutputSettings &settings) -> juce::String
{
    if (settings.name.isEmpty())
        return tr("Sin salida");
    const auto monitor = settings.headphones.isNotEmpty()
                             ? tr("PFL ") + settings.headphones + " " +
                                   channelPair(settings.headphoneFirstChannel) + tr("   ·   ")
                         : settings.monitor ? tr("PFL 3–4   ·   ")
                                            : juce::String{};
    return settings.name + tr("   ·   Máster ") + channelPair(settings.firstChannel) +
           tr("   ·   ") + monitor + frequencyText(settings.rate) + tr("   ·   ") +
           juce::String(settings.frames) + " frames";
}
} // namespace

auto restorationMessage(const std::array<int, 2> &states) -> juce::String
{
    juce::StringArray parts;
    for (std::size_t i = 0; i < states.size(); ++i)
    {
        const auto name = i == 0 ? tr("A · ") : tr("B · ");
        if (states[i] == 1)
            parts.add(name + tr("Recuperando…"));
        if (states[i] == 2)
            parts.add(name + tr("En pausa"));
        if (states[i] == 3)
            parts.add(name + tr("No se recuperó. Revisa el deck y el archivo."));
    }
    return parts.joinIntoString("    ");
}

auto retrySummary(int incomplete, int errors) -> juce::String
{
    if (!errors)
        return juce::String(incomplete) + tr(" sin BPM o tono");
    return juce::String(incomplete) + tr(" sin datos · ") + juce::String(errors) +
           (errors == 1 ? tr(" error") : tr(" errores"));
}

auto trackError(io::ReadError error) -> juce::String
{
    switch (error)
    {
    case io::ReadError::unavailable:
        return tr("Comprueba el archivo, los permisos y la conexión de la unidad USB.");
    case io::ReadError::changed:
        return tr("El archivo ha cambiado. Revisa la pista en la biblioteca.");
    case io::ReadError::damaged:
        return tr("Audio incompleto o dañado. Elige otro archivo.");
    case io::ReadError::protectedContent:
        return tr("Archivo protegido (DRM)");
    case io::ReadError::unsupported:
        return tr("Elige MP3, M4A, WAV o FLAC sin protección a 44,1 o 48 kHz.");
    case io::ReadError::tooLong:
        return tr("El archivo supera el límite. Elige una pista más corta.");
    case io::ReadError::outOfMemory:
        return tr("Memoria insuficiente. Prueba un archivo más corto.");
    case io::ReadError::cancelled:
        return tr("Carga cancelada.");
    case io::ReadError::none:
        return {};
    }
    return {};
}

auto trackDetail(const io::DecodeResult &result, bool automaticGain) -> juce::String
{
    juce::String preparation;
    if (result.source && result.source->analysis)
    {
        const auto &data = *result.source->analysis;
        preparation = keyText(data.key) + tr(" · ");
        preparation +=
            automaticGain ? tr("Auto ") + gainText(data.gainDb) + tr(" dB") : tr("Manual");
        preparation += tr(" · ");
    }
    return preparation + formatName(result) + tr(" · ") +
           frequencyText(result.track->sampleRateHz) + tr(" · ") +
           (result.channels == 1 ? tr("Mono") : tr("Estéreo"));
}

auto sessionView(const audio::StereoOutput &output, const audio::Snapshot &snapshot,
                 const std::array<TrackInfo, 2> &tracks, std::array<bool, 2> replacing,
                 const juce::String &warning) -> ViewState
{
    ViewState view{snapshot,
                   tracks,
                   routeName(output.settings()),
                   warning,
                   output.diagnostics(),
                   output.settings().hasMonitor()};
    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        if (!replacing[i])
            continue;
        auto &deck = view.engine.decks[i];
        auto &track = view.tracks[i];
        track.waveform.reset();
        deck.state = audio::State::empty;
        deck.positionSeconds = deck.durationSeconds = 0;
        track.loading = track.name.isNotEmpty() && track.error.isEmpty();
    }
    return view;
}

} // namespace dj::app::detail
