#include "ui/Cabin.h"
#include "ui/WaveDrawing.h"

#include "app/Session.h"
#include "app/Text.h"
#include "ui/ControlIcon.h"

#include <algorithm>
#include <cmath>

namespace dj::ui
{
Cabin::Cabin(app::Session &activeSession, bool useHardware, std::filesystem::path catalog)
    : session(activeSession), live(session), waves(session), browser(session, catalog),
      grid(session, live, browser.library()), gridPanel(grid), effects(live),
      deckA(session, audio::Deck::a, live), deckB(session, audio::Deck::b, live), mixer(live),
      cabinButton(tr("Cabina")), output(tr("Salida")), midiButton(tr("MIDI")),
      clipsButton(tr("Compases")), recordingButton(tr("Grabación")), masterStudio(session),
      recordingPanel(masterStudio),
      clipPath(catalog.empty() ? std::filesystem::path{} : catalog.parent_path() / "Compases"),
      input(useHardware)
{
    setOpaque(true);
    setLookAndFeel(&look);
    style::describeLabel(productName, style::font(19.0F, true), style::kText,
                         juce::Justification::centredLeft);
    productName.setText("DJ Desktop", juce::dontSendNotification);
    style::describeLabel(route, style::font(14.0F), style::kSecondary,
                         juce::Justification::centredRight);
    style::describeLabel(warning, style::font(14.0F, true), style::kWarningText,
                         juce::Justification::centred);
    style::describeLabel(diagnostics, style::numberFont(13.0F), style::kSecondary,
                         juce::Justification::centredLeft);
    style::describeButton(cabinButton, tr("Volver a los decks y al mezclador"));
    cabinButton.setComponentID("cabin-tab");
    cabinButton.onClick = [this] { showClips(false); };
    addAndMakeVisible(cabinButton);
    style::describeButton(output, tr("Configurar salida estéreo"));
    output.setComponentID("output");
    output.onClick = [this] { session.showOutputMenu(output); };
    output.setExplicitFocusOrder(1);
    deckA.setExplicitFocusOrder(2);
    mixer.setExplicitFocusOrder(3);
    deckB.setExplicitFocusOrder(4);
    for (auto *component : std::array<juce::Component *, 8>{
             &productName, &route, &warning, &diagnostics, &output, &deckA, &mixer, &deckB})
    {
        addAndMakeVisible(*component);
    }
    style::describeLabel(midiMessage, style::font(13.F, true), style::kSecondary,
                         juce::Justification::centredLeft);
    style::describeButton(clipsButton, tr("Abrir o cerrar el editor de compases"));
    clipsButton.setComponentID("clips-toggle");
    clipsButton.onClick = [this] { showClips(!clips || !clips->isVisible()); };
    style::describeButton(recordingButton, tr("Abrir o plegar la grabación del máster"));
    recordingButton.setComponentID("recording-toggle");
    recordingButton.onClick = [this] { showRecording(!recordingPanel.isVisible()); };
    recordingPanel.onCollapse = [this] { showRecording(false); };
    addAndMakeVisible(recordingButton);
    addChildComponent(recordingPanel);
    addAndMakeVisible(clipsButton);
    style::describeButton(midiButton, tr("Monitor y asignación MIDI"));
    midiButton.onClick = [this] { input.showPanel(midiButton); };
    input.onAction = [this](const auto &id, float value) { dispatch(id, value); };
    input.onReset = [this]
    {
        browser.cancelLoadConfirmation();
        live.release();
    };
    const auto showLayout = [this](app::DeckLayout layout)
    {
        deckA.setLayout(layout);
        deckB.setLayout(layout);
        effects.setLayout(layout);
    };
    showLayout(session.deckLayout());
    effects.onLayout = [this, showLayout](app::DeckLayout layout)
    {
        showLayout(layout);
        session.setDeckLayout(layout);
    };
    configureZoom();
    waves.onEdit = [this](audio::Deck deck) { showGrid(deck); };
    gridPanel.onCollapse = [this] { showGrid(std::nullopt); };
    addChildComponent(gridPanel);
    browser.library().setLiveControls(live);
    waves.setControls(live);
    addAndMakeVisible(trace);
    live.browse = [this](int steps)
    {
        if (recordingPanel.isVisible() || gridPanel.isVisible())
            showClips(false);
        browser.browse(steps);
    };
    live.pressBrowse = [this]
    {
        const auto shifted = live.decks[0].shift || live.decks[1].shift;
        if (shifted && !browser.isVisible())
            return;
        if (recordingPanel.isVisible() || gridPanel.isVisible())
            showClips(false);
        browser.pressBrowse(shifted);
    };
    live.load = [this](audio::Deck deck) { browser.loadFromController(deck, input.receivedMs()); };
    live.previous = [this](audio::Deck deck) { browser.previous(deck); };
    deckA.onManualLoad = deckB.onManualLoad =
        [this](audio::Deck deck, const juce::File &file, std::uint64_t generation)
    { browser.noteManualLoad(deck, file, generation); };
    browser.setDocked(true);
    deckA.onTrackDrag = [this](const auto &details, bool drop)
    { return browser.trackDrag(audio::Deck::a, details, drop); };
    deckB.onTrackDrag = [this](const auto &details, bool drop)
    { return browser.trackDrag(audio::Deck::b, details, drop); };
    browser.onLayout = [this] { resized(); };
    for (auto *part : std::array<juce::Component *, 6>{&midiMessage, &zoom, &midiButton, &waves,
                                                       &effects, &browser})
        addAndMakeVisible(part);
    lastFrame = -100;
    timerCallback();
    startTimerHz(100);
}

Cabin::~Cabin()
{
    stopTimer();
    releaseRolls();
    setLookAndFeel(nullptr);
}

void Cabin::paint(juce::Graphics &graphics)
{
    graphics.fillAll(style::kWell);
    graphics.setColour(style::kRule);
    graphics.fillRect(0, footerTop, getWidth(), 1);
    drawIdentity(graphics);
    waveDrawing::beatLights(graphics, rhythmLights, activeBeats, trace.getWidth() == 0, guides);
}

auto Cabin::keyPressed(const juce::KeyPress &key) -> bool
{
    if (key.getModifiers().isCommandDown() && key.isKeyCode('F'))
    {
        if (recordingPanel.isVisible() || gridPanel.isVisible())
            showClips(false);
        browser.focusSearch();
        return true;
    }
    return false;
}

void Cabin::showClips(bool visible)
{
    if (visible && !studio)
    {
        studio = std::make_unique<app::ClipStudio>(session, clipPath);
        studio->bindGrid(grid, live);
        clips = std::make_unique<ClipPanel>(*studio, session);
        clips->onCollapse = [this] { showClips(false); };
        addChildComponent(*clips);
    }
    recordingPanel.setVisible(false);
    gridPanel.setVisible(false);
    refreshGrid();
    if (visible)
        releaseRolls();
    editing = visible;
    browser.restoreDock();
    resized();
    repaint();
}
void Cabin::dispatch(const midi::Action &action, float value)
{
    // Pulse bindings have no physical release edge to confirm a second press.
    if (action.mapping && action.mapping->encoding == midi::Encoding::pulse &&
        (action.id == "a.load" || action.id == "b.load"))
    {
        browser.cancelLoadConfirmation();
        if (value > 0)
            browser.load(action.id == "a.load" ? audio::Deck::a : audio::Deck::b);
        return;
    }
    if (!action.id.startsWith("clips"))
        return live.dispatchMidi(action, value, input.receivedMs());
    if (value <= 0 || juce::Component::getCurrentlyModalComponent() != nullptr)
        return;
    if (action.id == "clipsView")
        return showClips(!clips || !clips->isVisible());
    if (!clips || !clips->isVisible())
        return;
    if (action.id == "clipsMark")
        clips->triggerMark();
    if (action.id == "clipsRecord")
        clips->triggerCapture();
}

void Cabin::showGrid(std::optional<audio::Deck> deck)
{
    if (deck)
    {
        if (!grid.edit(*deck).available)
            return;
        recordingPanel.setVisible(false);
        grid.select(*deck);
    }
    gridPanel.setVisible(deck.has_value());
    refreshGrid();
    resized();
    if (isShowing())
    {
        if (deck)
            gridPanel.grabKeyboardFocus();
        else
            waves.grabKeyboardFocus();
    }
    repaint();
}

void Cabin::refreshGrid()
{
    if (gridPanel.isVisible())
        gridPanel.update();
    for (auto id : {audio::Deck::a, audio::Deck::b})
    {
        const auto &edit = grid.edit(id);
        const bool preview = gridPanel.isVisible() && grid.deck() == id;
        auto active = preview ? edit.draft : edit.applied;
        const auto tempo = live.decks[static_cast<std::size_t>(id)].tempo;
        if (!preview && edit.available && tempo >= 30 && tempo <= 300)
        {
            const auto bpm = static_cast<int>(std::lround(tempo * 100.));
            if (active.bpm100 != bpm)
                active = {bpm}; // Tap changes the pulse period, not the stored grid.
        }
        waves.setGrid(id, active, preview, edit.available);
        (id == audio::Deck::a ? deckA : deckB).setGrid(active);
    }
    refreshLights();
}

void Cabin::refreshLights()
{
    const auto beats = waves.activeBeats();
    if (activeBeats != beats || guides != waves.guides())
    {
        guides = waves.guides();
        activeBeats = beats;
        repaint(rhythmLights);
    }
}

void Cabin::showRecording(bool visible)
{
    gridPanel.setVisible(false);
    refreshGrid();
    recordingPanel.setVisible(visible);
    if (visible)
        recordingPanel.update();
    else if (isShowing())
        recordingButton.grabKeyboardFocus();
    resized();
    repaint();
}

void Cabin::updateRecording()
{
    using recording::Stage;
    masterStudio.update();
    if (recordingPanel.isVisible())
        recordingPanel.update();
    const auto &result = masterStudio.result();
    const auto stage = result.stage;
    const bool warning = stage == Stage::fault || stage == Stage::interrupted;
    const bool active = stage == Stage::recording;
    const auto label = active && result.rate
                           ? tr("REC ") + MasterPanel::clockText(result.frames / result.rate)
                       : warning                  ? tr("Revisar toma")
                       : stage == Stage::closing  ? tr("Finalizando")
                       : stage == Stage::saved    ? tr("Guardada")
                       : masterStudio.recording() ? tr("Preparando")
                                                  : tr("Grabación");
    if (recordingButton.getButtonText() != label)
    {
        recordingButton.setButtonText(label);
        recordingButton.setTitle(tr("Grabación del máster · ") + label);
    }
    const auto colour = active || warning ? style::kWarningBackground : style::kPanel;
    if (recordingButton.findColour(juce::TextButton::buttonColourId) != colour)
        recordingButton.setColour(juce::TextButton::buttonColourId, colour);
}

void Cabin::timerCallback()
{
    input.poll();
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (now - lastFrame < 1000.0 / style::kTimerHz - 4)
        return live.updatePlatters();
    lastFrame = now;
    const auto view = session.poll();
    updateRecording();
    live.update(view);
    input.feedback(live, view.engine);
    browser.show(view);
    grid.update(view);
    refreshGrid();
    if (studio)
    {
        studio->update(view);
        if (editing)
            clips->update(view);
        const auto state = studio->status().state;
        const bool recording = state == audio::CaptureState::recording;
        const bool armed = state == audio::CaptureState::waiting;
        clipsButton.setButtonText(recording ? tr("Grabando")
                                  : armed   ? tr("Armado")
                                            : tr("Compases"));
        const auto colour = recording || armed ? style::kWarningBackground : style::kPanel;
        if (clipsButton.findColour(juce::TextButton::buttonColourId) != colour)
            clipsButton.setColour(juce::TextButton::buttonColourId, colour);
    }
    waves.show(view);
    refreshLights();
    trace.show(session, view);
    effects.show();
    const auto loading = browser.loadFeedback();
    const auto message = loading.isNotEmpty()              ? loading
                         : live.notice.isNotEmpty()        ? live.notice
                         : live.pickupMessage.isNotEmpty() ? live.pickupMessage
                                                           : input.status();
    midiMessage.setText(message, juce::dontSendNotification);
    midiButton.setColour(juce::TextButton::textColourOffId,
                         input.connected() ? style::kDeckA : style::kText);
    route.setTooltip(view.route);
    const bool preparing = view.tracks[0].loading || view.tracks[1].loading;
    const auto unavailable =
        std::ranges::any_of(view.tracks, [](const auto &track)
                            { return track.generation && !track.loading && !track.waveform; });
    if (preparing != preparingBands || unavailable != unavailableBands)
        describeWaveMode(preparing, unavailable);
    deckA.show(view.engine.decks[0], view.tracks[0], view.engine.connected);
    deckB.show(view.engine.decks[1], view.tracks[1], view.engine.connected);
    mixer.show(view.engine);
    const auto summary = view.route.replace("   ·   ", " · ").replace(" frames", " fr");
    route.setText(summary, juce::dontSendNotification);
    const auto issue = browser.isVisible() ? browser.selectionIssue() : juce::String{};
    diagnostics.setText(view.diagnostics.isNotEmpty() ? view.diagnostics : issue,
                        juce::dontSendNotification);
    const auto alert =
        view.warning.isEmpty() && masterStudio.recording() && masterStudio.lowSpace()
            ? tr("Poco espacio libre · Abre REC para detener y guardar la grabación.")
            : view.warning;
    warning.setText(alert.isNotEmpty() && loading.isNotEmpty() ? loading + " · " + alert : alert,
                    juce::dontSendNotification);
    if (const auto visible = alert.isNotEmpty(); visible != warning.isVisible())
    {
        warning.setVisible(visible);
        midiMessage.setVisible(!visible);
        diagnostics.setVisible(!visible);
        repaint();
    }
}

} // namespace dj::ui
