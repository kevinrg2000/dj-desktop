#include "ui/DeckView.h"

#include "app/LiveControls.h"
#include "app/Session.h"
#include "app/Text.h"
#include "ui/DeckTrackDetail.h"

#include <algorithm>
#include <cmath>

namespace dj::ui
{
namespace
{
[[nodiscard]] auto getStateText(audio::State state) -> juce::String
{
    switch (state)
    {
    case audio::State::empty:
        return tr("Vacío");
    case audio::State::ready:
        return tr("Listo");
    case audio::State::playing:
        return tr("Sonando");
    case audio::State::paused:
        return tr("En pausa");
    case audio::State::ended:
        return tr("Fin de pista");
    }
    return {};
}

auto hasActiveSample(const audio::DeckSnapshot &snapshot) -> bool
{
    return std::ranges::any_of(snapshot.sampleActive, [](bool active) { return active; });
}

} // namespace

DeckView::DeckView(app::Session &activeSession, audio::Deck id, app::LiveControls &liveControls)
    : session(activeSession), live(liveControls), deck(id), load(tr("Cargar")), start(tr("Inicio")),
      play(tr("Reproducir")), seek(id, &live), controls(live, id, start, play, surfaceStyle)
{
    setOpaque(true);
    setComponentID(deck == audio::Deck::a ? "deck-a" : "deck-b");
    setTitle(tr("Deck") + " " + letter);
    setFocusContainerType(FocusContainerType::focusContainer);
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(true);
    const auto left = juce::Justification::centredLeft;
    style::describeLabel(deckLetterLabel, style::font(24.0F, true), style::kWell,
                         juce::Justification::centred);
    style::describeLabel(trackTitle, style::font(17.0F, true), style::kText, left);
    trackTitle.setInterceptsMouseClicks(true, false);
    style::describeLabel(trackDetail, style::font(13.0F), style::kSecondary, left);
    trackDetail.setComponentID("track-detail");
    trackDetail.setInterceptsMouseClicks(true, false);
    deckLetterLabel.setAccessible(false);
    deckLetterLabel.setText(letter, juce::dontSendNotification);
    configureTempo();
    style::describeButton(load, tr("Cargar en el deck") + " " + letter);
    style::describeButton(start, tr("Volver al inicio del deck") + " " + letter);
    start.setComponentID("start");
    style::describeButton(play, tr("Reproducir deck") + " " + letter);
    const std::array<juce::Component *, 8> components{
        &deckLetterLabel, &trackTitle, &trackDetail, &tempo, &tempoUnit, &load, &seek, &controls};
    for (auto *component : components)
    {
        addAndMakeVisible(*component);
    }

    load.setLookAndFeel(&surfaceStyle);
    load.setExplicitFocusOrder(1);
    seek.setExplicitFocusOrder(2);
    controls.setExplicitFocusOrder(3);
    play.setTriggeredOnMouseDown(true);
    load.onClick = [this] { loadOrCancel(); };
    start.onClick = [this]
    {
        if (canSeek(shownGeneration))
            session.seek(deck, 0.0);
    };
    play.onClick = [this]
    {
        if (transportPauses)
            session.pause(deck);
        else
            session.play(deck);
    };
    seek.setRange(0.0, 1.0);
    seek.onDragStart = [this]
    {
        positionBeforeDrag = seek.getValue();
        dragGeneration = shownGeneration;
        draggingSeek = true;
    };
    seek.onDragEnd = [this]
    {
        draggingSeek = false;
        if (canSeek(dragGeneration) &&
            !juce::approximatelyEqual(seek.getValue(), positionBeforeDrag))
        {
            session.seek(deck, seek.getValue());
        }
    };
    seek.onValueChange = [this]
    {
        if (!draggingSeek && canSeek(shownGeneration))
            session.seek(deck, seek.getValue());
    };
    seek.textFromValueFunction = formatDeckTime;
    setDeckColours({});
}

void DeckView::setDeckColours(app::DeckColours colours)
{
    accent = style::deckColour(deck, colours);
    const auto text = style::deckText(deck, colours);
    surfaceStyle.setAccent(accent);
    deckLetterLabel.setColour(juce::Label::textColourId, style::textOnDeckColour(accent));
    tempo.setColour(juce::Label::textColourId, text);
    tempoEditor.setColour(juce::TextEditor::focusedOutlineColourId, accent);
    load.setColour(juce::TextButton::textColourOffId, text);
    play.setColour(juce::TextButton::buttonColourId, style::kWell.interpolatedWith(accent, 0.22F));
    play.setColour(juce::TextButton::textColourOffId, text);
    seek.setAccent(accent);
    controls.setAccent(accent, text);
    repaint();
}

void DeckView::show(const audio::DeckSnapshot &snapshot, const app::TrackInfo &track,
                    bool connected)
{
    hasTrack = snapshot.state != audio::State::empty && !track.loading &&
               snapshot.loadGeneration != 0 && snapshot.loadGeneration == track.generation;
    shownGeneration = track.generation;
    loading = track.loading;
    updateControls(snapshot, track, connected);
    showTrackPosition(snapshot, track);
    if (trackDrag)
    {
        if (trackDrag->sourceComponent == nullptr)
            trackDrag.reset();
        repaint();
    }
}

void DeckView::updateControls(const audio::DeckSnapshot &snapshot, const app::TrackInfo &track,
                              bool connected)
{
    transportPauses = snapshot.state == audio::State::playing;
    const auto error = track.error.isNotEmpty();
    trackTitle.setText(track.name.isNotEmpty() ? track.name : tr("Deck") + " " + letter,
                       juce::dontSendNotification);
    trackTitle.setTooltip(track.name);
    detail::showTrackDetail(trackDetail, track, hasTrack && live.adaptiveEq(), getWidth() < 420);
    const auto &performance = live.decks[static_cast<std::size_t>(deck)];
    updateTempo(connected);
    const auto caption = error     ? tr("Error")
                         : loading ? tr("Cargando")
                                   : getStateText(snapshot.state);
    controls.show(hasTrack, snapshot, caption);
    const auto loadCaption = loading ? tr("Cancelar") : tr("Cargar");
    load.setButtonText(loadCaption);
    load.setComponentID(loading ? "cancel" : "load");
    load.setTitle(loadCaption + tr(" · ") + tr("Deck") + " " + letter);
    const auto sampleActive = hasActiveSample(snapshot);
    load.setEnabled(!transportPauses && !snapshot.playRequested && !sampleActive &&
                    !performance.vinylHeld && !choosingFile);
    load.setTooltip(sampleActive      ? tr("Detén el sample para cambiar de archivo.")
                    : transportPauses ? tr("Pausa el deck para cambiar de archivo.")
                                      : juce::String{});
    seek.setEnabled(hasTrack);
    start.setEnabled(hasTrack);
    const auto playCaption = transportPauses ? tr("Pausar") : tr("Reproducir");
    play.setButtonText(playCaption);
    play.setComponentID(transportPauses ? "pause" : "play");
    play.setTitle(playCaption + tr(" · ") + tr("Deck") + " " + letter);
    play.setEnabled(connected && hasTrack);
    setWantsKeyboardFocus(play.isEnabled());
}

void DeckView::showTrackPosition(const audio::DeckSnapshot &snapshot, const app::TrackInfo &track)
{
    const auto position = hasTrack ? snapshot.positionSeconds : 0.0;
    const auto duration = hasTrack ? snapshot.durationSeconds : 0.0;
    if (!draggingSeek || dragGeneration != shownGeneration)
    {
        const auto maximum = duration > 0.0 ? duration : 1.0;
        if (seek.getMaximum() != maximum)
        {
            seek.setRange(0.0, maximum);
        }
        seek.setValue(position, juce::dontSendNotification);
    }
    seek.show(track, live.decks[static_cast<std::size_t>(deck)], position, duration, zoomSeconds);
}

void DeckView::layoutTrackHeader(juce::Rectangle<int> header)
{
    const auto compact = getWidth() < 420;
    const auto large = getWidth() > 620;
    const auto badge = compact ? 28 : large ? 40 : 34;
    deckLetterLabel.setBounds(header.removeFromLeft(badge).withSizeKeepingCentre(badge, badge));
    header.removeFromLeft(compact ? 6 : 10);
    const auto loadWidth = compact ? 54 : large ? 78 : 64;
    load.setBounds(
        header.removeFromRight(loadWidth).withSizeKeepingCentre(loadWidth, compact ? 28 : 32));
    header.removeFromRight(compact ? 6 : 10);
    auto bpm = header.removeFromRight(compact ? 63 : large ? 108 : 84);
    bpm = bpm.withSizeKeepingCentre(bpm.getWidth(), compact ? 32 : large ? 44 : 38);
    tempo.setFont(style::font(compact ? 19.0F : large ? 29.0F : 24.0F, true));
    tempo.setBounds(bpm.removeFromTop(bpm.getHeight() - 13));
    tempoUnit.setBounds(bpm);
    tempoEditor.setBounds(tempo.getBounds());
    header.removeFromRight(6);
    const auto titleHeight = compact ? 18 : large ? 25 : 22;
    auto title = header.withSizeKeepingCentre(header.getWidth(), titleHeight + 16);
    trackTitle.setFont(style::font(compact ? 15.0F : large ? 21.0F : 17.0F, true));
    trackTitle.setBounds(title.removeFromTop(titleHeight));
    trackDetail.setFont(style::font(compact ? 12.0F : 13.0F));
    trackDetail.setMinimumHorizontalScale(compact ? .76F : .85F);
    trackDetail.setBounds(title);
}

void DeckView::resized()
{
    const auto inset = std::clamp((getWidth() - 364) / 32 + 8, 8, 18);
    auto area = getLocalBounds().reduced(inset, 0).withTrimmedBottom(inset);
    layoutTrackHeader(area.removeFromTop(getHeight() * 17 / 100 + 1));
    seek.setBounds(area.removeFromTop(getHeight() / 10));
    controls.setBounds(area.withTrimmedTop(std::clamp(getHeight() / 40, 6, 10)));
}

void DeckView::paint(juce::Graphics &graphics)
{
    graphics.fillAll(style::kDeck);
    graphics.setColour(accent);
    graphics.fillRoundedRectangle(deckLetterLabel.getBounds().toFloat(), 4.0F);
    const auto canDrop = load.isEnabled() && !loading;
    const auto internalDrop = trackDrag && trackDrag->sourceComponent != nullptr &&
                              trackDragGeneration == shownGeneration;
    const auto outline = getLocalBounds().toFloat().reduced(2.0F);
    if (canDrop && (draggingFile || internalDrop))
        graphics.drawRoundedRectangle(outline, 2.0F, 2.0F);
    if (hasKeyboardFocus(false))
        style::drawFocus(graphics, outline);
}

void DeckView::focusGained(FocusChangeType) { repaint(); }

void DeckView::focusLost(FocusChangeType) { repaint(); }

auto DeckView::keyPressed(const juce::KeyPress &key) -> bool
{
    if (key.isKeyCode(juce::KeyPress::escapeKey) && draggingSeek)
    {
        dragGeneration = 0;
        seek.setValue(session.snapshot().decks[static_cast<std::size_t>(deck)].positionSeconds,
                      juce::dontSendNotification);
        return true;
    }
    if (!key.isKeyCode(juce::KeyPress::spaceKey) || !hasKeyboardFocus(false) || !play.isEnabled())
        return false;
    play.triggerClick();
    return true;
}

auto DeckView::isInterestedInFileDrag(const juce::StringArray &files) -> bool
{
    return load.isEnabled() && !loading && files.size() == 1 && canReplaceNow();
}

auto DeckView::canSeek(std::uint64_t generation) const -> bool
{
    return seek.isEnabled() && generation != 0 && shownGeneration == generation &&
           session.loadGeneration(deck) == generation;
}

auto DeckView::canReplaceNow() const -> bool
{
    const auto state = session.snapshot().decks[static_cast<std::size_t>(deck)];
    return !live.decks[static_cast<std::size_t>(deck)].vinylHeld &&
           state.state != audio::State::playing && !state.playRequested && !hasActiveSample(state);
}

void DeckView::fileDragEnter(const juce::StringArray &, int, int)
{
    draggingFile = true;
    repaint();
}

void DeckView::fileDragExit(const juce::StringArray &)
{
    draggingFile = false;
    repaint();
}

void DeckView::filesDropped(const juce::StringArray &files, int, int)
{
    fileDragExit(files);
    if (isInterestedInFileDrag(files))
    {
        loadManual(juce::File{files[0]});
    }
}

auto DeckView::isCurrentTrackDrag(const SourceDetails &details) const -> bool
{
    return trackDrag && trackDrag->sourceComponent == details.sourceComponent &&
           trackDrag->description == details.description;
}

auto DeckView::isInterestedInDragSource(const SourceDetails &details) -> bool
{
    // Keep receiving the exit/drop even when the target becomes unavailable mid-drag.
    return isCurrentTrackDrag(details) ||
           (details.sourceComponent != nullptr && load.isEnabled() && !loading && canReplaceNow() &&
            onTrackDrag && onTrackDrag(details, false));
}

void DeckView::itemDragEnter(const SourceDetails &details)
{
    trackDrag = details;
    trackDragGeneration = session.loadGeneration(deck);
    repaint();
}

void DeckView::itemDragExit(const SourceDetails &details)
{
    if (isCurrentTrackDrag(details))
    {
        trackDrag.reset();
        repaint();
    }
}

void DeckView::itemDropped(const SourceDetails &details)
{
    const auto current = isCurrentTrackDrag(details);
    if (current)
        itemDragExit(details);
    if (current && trackDragGeneration == session.loadGeneration(deck) && load.isEnabled() &&
        !loading && canReplaceNow() && onTrackDrag)
        onTrackDrag(details, true);
}

void DeckView::loadManual(const juce::File &file)
{
    if (!canReplaceNow())
        return;
    const auto generation = session.load(deck, file);
    if (generation != 0 && onManualLoad)
        onManualLoad(deck, file, generation);
}

void DeckView::loadOrCancel()
{
    if (loading)
    {
        session.cancel(deck);
        return;
    }
    if (choosingFile || !canReplaceNow())
    {
        return;
    }
    choosingFile = true;
    picker =
        std::make_unique<juce::FileChooser>(tr("Cargar MP3, M4A o WAV en el deck") + " " + letter,
                                            juce::File{}, "*.mp3;*.m4a;*.wav", true, false, this);
    picker->launchAsync(juce::FileBrowserComponent::openMode |
                            juce::FileBrowserComponent::canSelectFiles,
                        [safe = SafePointer<DeckView>{this}](const juce::FileChooser &chooser)
                        {
                            if (auto *view = safe.getComponent())
                            {
                                view->choosingFile = false;
                                if (const auto file = chooser.getResult(); file != juce::File{})
                                {
                                    view->loadManual(file);
                                }
                                view->load.setEnabled(view->canReplaceNow());
                                if (view->load.isEnabled() && view->load.isShowing())
                                    view->load.grabKeyboardFocus();
                            }
                        });
}
} // namespace dj::ui
