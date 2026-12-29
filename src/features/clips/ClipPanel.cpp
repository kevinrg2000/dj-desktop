#include "features/clips/ClipPanel.h"

#include "app/ClipStudio.h"
#include "app/Text.h"
#include "ui/WaveDrawing.h"

#include <algorithm>
#include <cmath>

namespace dj::ui
{
namespace
{
auto captureActive(audio::CaptureState state) -> bool
{
    return state == audio::CaptureState::waiting || state == audio::CaptureState::recording;
}

auto tempoCaption(double bpm) -> juce::String
{
    return juce::String(bpm, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".").replaceCharacter(
               '.', ',') +
           tr(" BPM");
}

auto gridCaptureNotice(const app::GridTake &take, double projectBpm, const juce::String &deck)
    -> juce::String
{
    if (take.reason.isNotEmpty())
        return take.reason;
    const auto pitchHelp = tr("Después puedes activar Conservar tono en el Banco");
    if (std::abs(take.bpm - projectBpm) < .005)
        return pitchHelp;
    return deck + " " + tempoCaption(take.bpm) + tr(" · Proyecto ") + tempoCaption(projectBpm) +
           tr(". El patrón cambia la velocidad y puede variar el tono. ") + pitchHelp;
}

} // namespace

ClipPanel::ClipPanel(app::ClipStudio &model, app::Session &target)
    : studio(model), session(target), timeline(studio), bank({}, this), progressBar(progress)
{
    setComponentID("clips-panel");
    setTitle(tr("Compases"));
    setLookAndFeel(&look);
    progressBar.setComponentID("clips-progress");
    progressBar.setTitle(tr("Progreso de la toma"));
    configureControls();
    refreshProject();
    refreshCapture();
}

ClipPanel::~ClipPanel()
{
    studio.stopPreview();
    bank.setModel(nullptr);
    setLookAndFeel(nullptr);
}

void ClipPanel::update(const app::ViewState &view)
{
    refreshDecks(view);
    if (version != studio.version())
    {
        version = studio.version();
        const auto message = studio.notice();
        if (message != studioNotice)
        {
            studioNotice = message;
            if (message.isNotEmpty())
                localNotice.clear();
        }
        refreshProject();
    }
    refreshCapture();
    timeline.refreshPlayhead();
    refreshOutput();
    refreshNotice();
}

void ClipPanel::refreshProject()
{
    const auto &all = studio.projects();
    bool changed = projects.getNumItems() != static_cast<int>(all.size());
    for (std::size_t i = 0; !changed && i < all.size(); ++i)
        changed = projects.getItemText(static_cast<int>(i)) != clipText(all[i].name);
    if (changed)
    {
        projects.clear(juce::dontSendNotification);
        for (std::size_t i = 0; i < all.size(); ++i)
            projects.addItem(clipText(all[i].name), static_cast<int>(i + 1));
    }
    projects.setSelectedId(studio.active() + 1, juce::dontSendNotification);
    const auto switched = activeProject != studio.active();
    activeProject = studio.active();
    if (switched)
    {
        blockIndex = 0;
        previewDestination.setSelectedId(1, juce::dontSendNotification);
        resized();
    }
    if (switched || playbackPattern != studio.project().patternId)
    {
        playbackPattern = studio.project().patternId;
        clearPlaybackRange();
    }
    refreshBank(switched);
    refreshPatterns();
    tempo.setText(tempoCaption(studio.project().bpm100 / 100.) + tr(" · 4/4"),
                  juce::dontSendNotification);
    bankEmpty.setVisible(getNumRows() == 0);
    timeline.updateProject(switched);
    refreshEditor();
}

void ClipPanel::refreshEditor()
{
    const auto &project = studio.project();
    const auto editable = studio.ready() && !studio.busy();
    const auto picked = timeline.selected();
    const auto count = timeline.selectionCount();
    const auto hidden = timeline.hiddenSelectionCount();
    auto countText = juce::String(count) + (count == 1 ? tr(" clip") : tr(" clips"));
    if (hidden)
        countText += tr(" · ") + juce::String(hidden) + tr(" fuera");
    summary.setText(countText, juce::dontSendNotification);
    summary.setTitle(countText);
    const auto gesture = timeline.gestureHint();
    hint.setText(gesture, juce::dontSendNotification);
    hint.setTooltip(gesture);
    const auto at = timeline.tick();
    const auto row = tr("carril ") + juce::String{timeline.lane() + 1};
    const auto position = row + tr(" · ") + clipPosition(at);
    cursorValue.setText(tr("Cursor · ") + position, juce::dontSendNotification);
    selectionNotice = tr("Sin clip seleccionado");
    split.setEnabled(false);
    if (picked >= 0)
    {
        const auto &part = project.parts[static_cast<std::size_t>(picked)];
        selectionNotice = clipText(project.clips[static_cast<std::size_t>(part.clip)].name) +
                          tr(" · ") + position;
        split.setEnabled(editable && at > part.start && at < part.start + part.length);
    }
    trim.setEnabled(editable && picked >= 0);
    const auto removeLabel = count > 1 ? tr("Quitar ") + juce::String(count) : tr("Quitar clip");
    remove.setButtonText(removeLabel);
    remove.setTitle(count > 1 ? removeLabel + tr(" clips del patrón. Conservar las tomas.")
                              : tr("Quitar el clip del patrón. Conservar la toma."));
    remove.setEnabled(editable && count > 0);
    const auto single = tr("Elige un solo clip.");
    split.setTooltip(count == 1 ? juce::String{} : single);
    trim.setTooltip(count == 1 ? juce::String{} : single);
    split.setDescription(split.getTooltip());
    trim.setDescription(trim.getTooltip());
    undo.setEnabled(editable && studio.canUndo());
    redo.setEnabled(editable && studio.canRedo());
    const auto rows = bankRows(bank.getSelectedRows());
    add.setEnabled(
        editable && !rows.empty() &&
        std::ranges::all_of(rows, [this](int clip) { return studio.wave(clip) != nullptr; }));
    deleteBank.setEnabled(editable && !rows.empty());
    duplicate.setEnabled(editable && count > 0);
    refreshDestinations();
    newProject.setEnabled(editable);
    projects.setEnabled(editable);
    refreshNotice();
}

void ClipPanel::refreshCapture()
{
    using enum audio::CaptureState;
    const auto status = studio.status();
    const auto active = captureActive(status.state);
    const auto index = static_cast<std::size_t>(sourceIndex());
    const auto grid = useGridCapture();
    const auto deck = index == 0 ? juce::String("A") : juce::String("B");
    const auto editable = studio.ready() && !studio.busy() && status.state == idle;
    const auto available = connected && liveSource[index];
    const auto checkGrid = grid && editable && available;
    const auto take = checkGrid ? studio.gridTake(sourceIndex(), captureBars()) : app::GridTake{};
    const auto ready = grid ? checkGrid && take.reason.isEmpty() : studio.marked(sourceIndex());
    captureNotice =
        checkGrid ? gridCaptureNotice(take, studio.project().bpm100 / 100., deck) : juce::String{};
    source.setEnabled(editable);
    lengths.setEnabled(editable);
    startMode.setEnabled(editable && index < 2);
    mark.setEnabled(editable && available && !grid);
    capture.setEnabled(active || (editable && available && ready));
    const auto action = active ? tr("Cancelar captura") : tr("Grabar desde el próximo 1");
    capture.setButtonText(action);
    capture.setTitle(action);
    const auto caption = captureCaption(status.state, ready);
    captureInfo.setText(caption, juce::dontSendNotification);
    captureInfo.setTooltip(captureNotice.isEmpty() ? caption : caption + "\n" + captureNotice);
    if (capturePhase != status.state && active && isShowing())
        juce::AccessibilityHandler::postAnnouncement(
            caption, juce::AccessibilityHandler::AnnouncementPriority::medium);
    capturePhase = status.state;
    const auto projectSeconds = 1500. * clips::kBar * captureBars() / studio.project().bpm100;
    auto duration = !grid ? waveDrawing::secondsText(projectSeconds) : juce::String{};
    if (grid && ready)
        duration = juce::String(take.seconds, 2).replaceCharacter('.', ',') + tr(" s · ") +
                   tempoCaption(take.bpm);
    refreshCaptureTiming(status, duration);
}

auto ClipPanel::captureCaption(audio::CaptureState phase, bool ready) const -> juce::String
{
    using enum audio::CaptureState;
    const auto index = static_cast<std::size_t>(sourceIndex());
    const auto grid = useGridCapture();
    const auto deck = style::deckLetter(static_cast<audio::Deck>(index));
    if (phase == waiting)
        return grid ? tr("Esperando el 1 de ") + deck : tr("Esperando el primer tiempo");
    if (phase == recording)
        return grid ? tr("Grabando ") + deck : tr("Grabando");
    if (phase == complete)
        return tr("Guardando toma…");
    if (phase == idle && studio.busy())
        return studioNotice;
    if (!connected)
        return tr("Configura la salida");
    if (!loadedSource[index])
        return tr("Carga una pista primero");
    if (!liveSource[index])
        return grid ? tr("Reproduce ") + deck : tr("Reproduce la fuente elegida");
    if (grid)
        return ready ? deck + tr(" · 1 confirmado") : tr("Rejilla no disponible");
    return ready ? tr("Primer tiempo marcado") : tr("Marca el primer tiempo");
}

void ClipPanel::refreshCaptureTiming(const audio::CaptureStatus &status,
                                     const juce::String &estimate)
{
    auto duration = estimate;
    const auto active = captureActive(status.state);
    if (active && status.end > status.start && status.rate > 0)
    {
        const auto samples = std::clamp(status.clock, status.start, status.end) - status.start;
        const auto length = status.end - status.start;
        const auto fraction = static_cast<double>(samples) / static_cast<double>(length);
        if (fraction != progress)
        {
            progress = fraction;
            progressBar.repaint();
        }
        if (status.state == audio::CaptureState::waiting && status.start >= status.clock)
            duration =
                tr("En ") + waveDrawing::secondsText(
                                static_cast<double>(status.start - status.clock) / status.rate);
        else
            duration = waveDrawing::secondsText(static_cast<double>(samples) / status.rate) +
                       " / " + waveDrawing::secondsText(static_cast<double>(length) / status.rate);
    }
    const auto index = sourceIndex();
    progressBar.setColour(
        juce::ProgressBar::foregroundColourId,
        index < 2 ? style::deckColour(static_cast<audio::Deck>(index), deckColours) : style::kText);
    next.setText(duration, juce::dontSendNotification);
    progressBar.setVisible(active);
}

void ClipPanel::captureSelectionChanged()
{
    captureNoticeBaseline = studioNotice;
    localNotice.clear();
    resized();
    refreshCapture();
    refreshNotice();
}

void ClipPanel::refreshDecks(const app::ViewState &view)
{
    connected = view.engine.connected;
    monitorName = session.clipPreviewRoute();
    for (std::size_t i = 0; i < playing.size(); ++i)
    {
        const auto deck = static_cast<audio::Deck>(i);
        const auto &state = view.engine.decks[i];
        const auto &track = view.tracks[i];
        const auto letter = style::deckLetter(deck);
        loadedSource[i] = !track.loading && state.state != audio::State::empty;
        const bool sampling = std::ranges::any_of(state.sampleActive, [](bool on) { return on; });
        liveSource[i] = (state.state == audio::State::playing && state.playRequested) || sampling;
        playing[i] = state.playRequested;
        const auto title = (playing[i] ? tr("Pausar ") : tr("Reproducir ")) + letter;
        play[i].setButtonText(title);
        play[i].setTitle(title);
        play[i].setEnabled(connected && !track.loading && state.state != audio::State::empty);
        empty[i].setEnabled(session.canEject(deck));
        take[i].setEnabled(loadedSource[i] && !playing[i] && !sampling && !studio.busy() &&
                           studio.ready());
        const auto stateText = track.loading                        ? tr("Cargando…")
                               : track.error.isNotEmpty()           ? tr("Error de carga")
                               : state.state == audio::State::empty ? tr("Deck vacío")
                               : playing[i]                         ? tr("Reproduciendo")
                                                                    : tr("En pausa");
        const auto caption = letter + tr(" · ") + stateText +
                             (track.name.isNotEmpty() ? tr(" · ") + track.name : juce::String{});
        play[i].setDescription(caption);
        play[i].setTooltip(track.error.isNotEmpty() ? track.error : caption);
    }
    liveSource[2] = liveSource[0] || liveSource[1];
    loadedSource[2] = loadedSource[0] || loadedSource[1];
    refreshDestinations();
}

void ClipPanel::refreshDestinations()
{
    const bool editable = studio.ready() && !studio.busy();
    const bool hasParts = hasAudio;
    for (const auto deck : {audio::Deck::a, audio::Deck::b})
    {
        const auto i = static_cast<std::size_t>(deck);
        const bool free = session.canRestore(deck);
        send[i].setEnabled(editable && hasParts && free);
        const auto message = !hasParts ? tr("Añade un clip para preparar la mezcla.")
                             : !free   ? tr("Para enviar, vacía primero el deck detenido.")
                                       : tr("Elegir compases y cargar en pausa");
        if (send[i].getTooltip() != message)
            send[i].setTooltip(message);
    }
}

auto ClipPanel::sourceIndex() const -> int { return std::clamp(source.getSelectedId() - 1, 0, 2); }
auto ClipPanel::captureBars() const -> int { return std::max(1, lengths.getSelectedId()); }

auto ClipPanel::useGridCapture() const -> bool
{
    return sourceIndex() < 2 && startMode.getSelectedId() == kGridCapture;
}

void ClipPanel::triggerMark()
{
    if (useGridCapture() || studio.busy())
        return;
    refreshCapture();
    if (mark.isEnabled())
        studio.mark(sourceIndex());
    else
        showNotice(tr("Reproduce la fuente para marcar el primer tiempo."));
}

void ClipPanel::triggerCapture()
{
    refreshCapture();
    const auto phase = studio.status().state;
    if (captureActive(phase))
        return studio.cancel();
    if (phase != audio::CaptureState::idle || studio.busy())
        return;
    if (useGridCapture())
    {
        if (capture.isEnabled())
            studio.armGrid(sourceIndex(), captureBars());
        else
            showNotice(captureNotice.isEmpty() ? captureInfo.getText() : captureNotice);
    }
    else if (capture.isEnabled())
        studio.arm(sourceIndex(), captureBars());
    else
        showNotice(tr("Reproduce la fuente y marca el primer tiempo antes de grabar."));
}

void ClipPanel::showNotice(const juce::String &text, bool error)
{
    localNotice = text;
    localError = error;
    refreshNotice();
    if (isShowing())
        juce::AccessibilityHandler::postAnnouncement(
            text, juce::AccessibilityHandler::AnnouncementPriority::medium);
}

void ClipPanel::showDragNotice(const juce::String &text, bool error)
{
    dragNotice = text;
    dragError = error;
    refreshNotice();
}

void ClipPanel::refreshNotice()
{
    const auto preview = dragNotice.isNotEmpty();
    const auto local = localNotice.isNotEmpty();
    const auto showCaptureNotice =
        captureNotice.isNotEmpty() &&
        (studioNotice.isEmpty() || studioNotice == captureNoticeBaseline);
    const auto text = preview                     ? dragNotice
                      : local                     ? localNotice
                      : showCaptureNotice         ? captureNotice
                      : studioNotice.isNotEmpty() ? studioNotice
                                                  : selectionNotice;
    notice.setColour(juce::Label::textColourId,
                     (preview ? dragError : local && localError) ? style::kDanger : style::kFocus);
    notice.setText(text, juce::dontSendNotification);
    notice.setTooltip(text);
}
} // namespace dj::ui
