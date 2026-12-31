#include "app/Text.h"
#include "features/library/BrowserDialog.h"
#include "features/library/TrackBrowser.h"

namespace dj::ui
{
namespace
{
auto bpmLabel(int tempo) -> juce::String
{
    return tempo ? juce::String(tempo / 100., 2).replaceCharacter('.', ',') + tr(" BPM") : tr("—");
}

auto keyLabel(int tone) -> juce::String { return tone < 0 ? tr("—") : keyText(tone); }

auto summary(const library::Track &track) -> juce::String
{
    if (!track.analysis)
        return tr("Sin análisis disponible");
    const auto &a = *track.analysis;
    const auto &s = a.sources;
    const bool prefer = s && s->preferFile;
    const auto tempo = track.grid ? track.grid->bpm100 : a.bpm100;
    const auto source = track.grid                             ? tr("Manual")
                        : prefer && (s->fileBpm || s->gridBpm) ? tr("Archivo")
                        : tempo                                ? tr("DJ Desktop")
                                                               : juce::String{};
    const auto tone = prefer && s->fileKey >= 0 ? tr("Archivo")
                      : a.key >= 0              ? tr("DJ Desktop")
                                                : juce::String{};
    auto text = bpmLabel(tempo) + " " + source + tr(" · ") + keyLabel(a.key) + " " + tone;
    if (s && s->fileEnergy)
        text += tr(" · Energía del archivo ") + juce::String(s->fileEnergy) + "/10";
    return text.trim();
}

auto cueDetails(const library::AnalysisSources &s) -> juce::String
{
    auto text = tr("\nHot Cues del archivo · ") + juce::String(s.cueCount);
    for (std::size_t i = 0; i < s.cues.size(); ++i)
    {
        const auto &cue = s.cues[i];
        if (!cue)
            continue;
        text += tr("\nPad ") + juce::String(static_cast<int>(i) + 1) + tr(" · ") +
                juce::String(cue->seconds, 3).replaceCharacter('.', ',') + tr(" s");
        if (!cue->name.empty())
            text += tr(" · ") + juce::String::fromUTF8(cue->name.c_str());
        // The two supported payloads have distinct layouts. Every Serato CUE
        // carries an RGB field (including black). Mixed In Key has no such field.
        text += cue->colour ? tr(" · Serato") : tr(" · Mixed In Key");
        if (cue->colour)
            text += tr(" · #") + juce::String::toHexString(static_cast<int>(*cue->colour))
                                     .paddedLeft('0', 6)
                                     .toUpperCase();
    }
    return text;
}

auto padChanges(const library::Library::LoadedCues &active, const library::Track &track)
    -> juce::String
{
    juce::String text;
    for (std::size_t i = 0; i < active.positions.size(); ++i)
    {
        if (active.imported & (1U << i))
            continue;
        const auto &pos = active.positions[i];
        const auto &a = track.analysis;
        const bool embedded = a && a->sources && i < a->sources->cues.size() && a->sources->cues[i];
        if (!pos && !embedded)
            continue;
        text += tr("\nPad ") + juce::String(static_cast<int>(i) + 1);
        text +=
            pos ? tr(" · Manual · ") + juce::String(*pos, 3).replaceCharacter('.', ',') + tr(" s")
                : tr(" · Borrado en el deck");
    }
    return text.isEmpty() ? text : tr("\n\nCambios en el deck") + text;
}

auto comparison(const library::Track &track) -> juce::String
{
    if (!track.analysis)
        return tr("Sin analizar · Elige Reanalizar esta pista");
    const auto &a = *track.analysis;
    const auto &s = a.sources;
    const auto origin = track.grid                         ? tr("Manual")
                        : s && s->fileGrid                 ? tr("Archivo")
                        : a.pulseFrame || a.firstBeatFrame ? tr("DJ Desktop")
                                                           : tr("Sin confirmar");
    auto text = tr("Analizada por DJ Desktop\n") + summary(track) + tr("\nRejilla · ") + origin;
    const auto anchor = track.grid     ? track.grid->firstFrame
                        : a.pulseFrame ? a.pulseFrame
                                       : a.firstBeatFrame;
    if (anchor && a.rate > 0)
        text += tr(" · Pulso en ") +
                juce::String(static_cast<double>(*anchor) / a.rate, 3).replaceCharacter('.', ',') +
                tr(" s");
    text += tr("\nGanancia de DJ Desktop · ") + gainText(a.gainDb) + tr(" dB");
    if (s)
    {
        text += tr("\n\nDJ Desktop · ") + bpmLabel(s->ownBpm) + tr(" · ") + keyLabel(s->ownKey);
        text += tr("\nArchivo · ") + bpmLabel(s->fileBpm) + tr(" · ") + keyLabel(s->fileKey);
        if (s->gridBpm)
            text += tr("\nRejilla del archivo · ") + bpmLabel(s->gridBpm);
        if (s->rejectedGrid)
            text += tr("\nRejilla del archivo incompatible");
        text += cueDetails(*s);
    }
    else
        text += tr("\n\nSin datos externos registrados.");
    return text;
}
} // namespace

void TrackBrowser::setAnalysisSource(bool prefer)
{
    if (session.setPreferFileAnalysis(prefer))
    {
        libraryModel.setAnalysisSource(prefer);
        folderAnalysis.setAnalysisSource(prefer);
        libraryModel.notice = prefer ? tr("Próximas cargas y análisis · Preferir archivo")
                                     : tr("Próximas cargas y análisis · DJ Desktop");
    }
    else
        libraryModel.notice = tr("No se pudo guardar la fuente. Revisa el espacio y los permisos.");
    updateFooter();
}

void TrackBrowser::showAnalysisDetails(const juce::File &file)
{
    const auto *track = source.kind == Origin::temporary ? folderTrack(file) : selectedTrack();
    if (!track)
        return;
    auto data = *track;
    juce::String message;
    if (track->status == library::Status::missing)
    {
        message = tr("Archivo desconectado · Localizar…\n");
        const auto &saved = libraryModel.page.offlineDetails;
        if (auto it = saved.find(track->id); it != saved.end())
        {
            data.analysis = it->second;
            message += tr("Datos guardados\n");
        }
    }
    else if (track->status != library::Status::available)
        return;
    message += comparison(data);
    if (const auto active = libraryModel.loadedCues(data))
        message += padChanges(*active, data);
    else if (data.analysis && data.analysis->sources && data.analysis->sources->cueCount)
        message += tr("\n\nAl cargar, tus cambios y borrados tienen prioridad.");
    browserDialog::readOnly(*this, tr("Datos de la pista"), file.getFileName(), message);
}

void TrackBrowser::describeSelection(const library::Track *track)
{
    const auto name = selection.getText();
    if (!track || !track->analysis || track->status != library::Status::available)
        return selection.setTooltip(name);
    const auto text = summary(*track);
    selection.setTooltip(name + "\n" + text);
    if (selection.getWidth() > 500)
        selection.setText(text + tr(" · ") + name, juce::dontSendNotification);
}
} // namespace dj::ui
