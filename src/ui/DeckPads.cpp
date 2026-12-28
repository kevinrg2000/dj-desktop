#include "ui/DeckPads.h"

#include "app/LiveControls.h"
#include "app/Text.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace dj::ui
{
namespace
{
template <typename Button, std::size_t count>
void placeRow(juce::Rectangle<int> area, const std::array<Button *, count> &buttons)
{
    constexpr int kGap{4};
    const auto width = std::max(0, area.getWidth() - kGap * static_cast<int>(count - 1));
    for (std::size_t i = 0; i < count; ++i)
    {
        const auto before = width * static_cast<int>(i) / static_cast<int>(count);
        const auto after = width * static_cast<int>(i + 1) / static_cast<int>(count);
        buttons[i]->setBounds(area.removeFromLeft(after - before));
        area.removeFromLeft(kGap);
    }
}

void selected(juce::TextButton &button, bool active, juce::Colour accent, bool held = false)
{
    button.setColour(juce::TextButton::buttonOnColourId,
                     held ? accent : style::kPanel.interpolatedWith(accent, 0.32F));
    button.setColour(juce::TextButton::textColourOnId, held ? style::kWell : accent);
    button.setToggleState(active, juce::dontSendNotification);
}
constexpr std::array kModeIds{"hot", "auto", "cuts", "sampler", "jump"};
constexpr std::array kShortcutIds{"stutter", "previous", "back5", "forward5"};

auto formatBeats(double beats) -> juce::String
{
    if (beats == 0.03125)
        return tr("1/32 beat");
    if (beats == 0.0625)
        return tr("1/16 beat");
    if (beats == 0.125)
        return tr("⅛ beat");
    if (beats == 0.25)
        return tr("¼ beat");
    if (beats == 0.5)
        return tr("½ beat");
    const auto number = juce::String{beats, 2}.trimCharactersAtEnd("0").trimCharactersAtEnd(".");
    return number + (beats == 1.0 ? tr(" beat") : tr(" beats"));
}
} // namespace

void DeckPads::ActionButton::bind(std::function<void(bool)> callback, bool hold)
{
    send = std::move(callback);
    momentary = hold;
    onClick = [this]
    {
        if (!momentary)
            triggerClick();
    };
    onStateChange = [this]
    {
        if (momentary && !juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::spaceKey) &&
            !juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::returnKey))
            setHeld(isDown());
    };
}

void DeckPads::ActionButton::triggerClick()
{
    if (isEnabled() && send)
    {
        send(true);
        send(false);
    }
}

auto DeckPads::ActionButton::keyPressed(const juce::KeyPress &key) -> bool
{
    if (!isEnabled() ||
        (!key.isKeyCode(juce::KeyPress::spaceKey) && !key.isKeyCode(juce::KeyPress::returnKey)))
        return false;
    if (momentary)
        setHeld(true);
    else
        triggerClick();
    return true;
}

auto DeckPads::ActionButton::keyStateChanged(bool down) -> bool
{
    if (!down && momentary && held &&
        !juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::spaceKey) &&
        !juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::returnKey))
    {
        setHeld(false);
        return true;
    }
    return false;
}

void DeckPads::ActionButton::focusLost(FocusChangeType cause)
{
    setHeld(false);
    juce::TextButton::focusLost(cause);
}

void DeckPads::ActionButton::enablementChanged()
{
    if (!isEnabled())
        setHeld(false);
    juce::TextButton::enablementChanged();
}

void DeckPads::ActionButton::setHeld(bool down)
{
    if (held != down && send)
    {
        held = down;
        send(down);
    }
}

DeckPads::DeckPads(app::LiveControls &sessionControls, audio::Deck deckId,
                   juce::TextButton &startButton, juce::TextButton &playButton,
                   DeckSurfaceLookAndFeel &surfaceStyle)
    : controls(sessionControls), deck(deckId), start(startButton), play(playButton),
      pitch(tr("Ajuste de tempo") + " " + style::deckLetter(deck), juce::Slider::LinearVertical,
            accent)
{
    setLookAndFeel(&surfaceStyle);
    setFocusContainerType(FocusContainerType::focusContainer);
    setTitle(tr("Controles del deck") + " " + style::deckLetter(deck));
    const auto setup =
        [this](ActionButton &button, const juce::String &text, const char *id, bool hold = false)
    {
        button.setButtonText(text);
        button.setComponentID(id);
        style::describeButton(button, text + tr(" · ") + tr("Deck") + " " + style::deckLetter(deck),
                              style::kPanel.interpolatedWith(style::kRail, 0.13F));
        button.bind([this, action = juce::String{id}](bool down)
                    { send(action, down ? 1.0F : 0.0F); }, hold);
        addAndMakeVisible(button);
    };
    setup(shift, tr("Shift"), "shift", true);
    shift.setTooltip(tr("Mantén Mayús en el teclado mientras pulsas otro control del deck."));
    setup(scratch, tr("Scratch"), "scratch");
    setup(sync, tr("SYNC"), "sync");
    setup(tap, tr("Tap"), "tap");
    setup(cue, tr("CUE"), "cue", true);
    setup(loop, tr("Loop"), "loop");
    loop.setColour(juce::TextButton::buttonOnColourId, style::kLoopActive);
    loop.setColour(juce::TextButton::textColourOnId, style::kWell);
    setup(half, tr("½"), "half");
    setup(twice, tr("×2"), "double");
    setup(bendDown, tr("–"), "bendMinus", true);
    setup(bendUp, "+", "bendPlus", true);
    setup(range, tr("Rango"), "range");
    setup(keyLock, tr("Key"), "keyLock");
    const auto suffix = tr(" · Deck") + " " + style::deckLetter(deck);
    half.setTitle(tr("Reducir longitud de loop a la mitad") + suffix);
    twice.setTitle(tr("Duplicar longitud de loop") + suffix);
    bendDown.setTitle(tr("Frenar tempo momentáneamente") + suffix);
    bendUp.setTitle(tr("Acelerar tempo momentáneamente") + suffix);
    keyLock.setTitle(tr("Mantener tonalidad al variar el tempo") + suffix);

    const std::array modeLabels{tr("Hot Cue"), tr("Auto Loop"), tr("Cuts"), tr("Sampler"),
                                tr("Beat Jump")};
    for (std::size_t i = 0; i < modeLabels.size(); ++i)
        mode.addItem(modeLabels[i], static_cast<int>(i + 1));
    mode.setTitle(tr("Modo de pads") + suffix);
    mode.setComponentID("mode");
    mode.setColour(juce::ComboBox::backgroundColourId, style::kPanel);
    mode.setColour(juce::ComboBox::textColourId, accent);
    mode.setColour(juce::ComboBox::outlineColourId, style::kRail);
    mode.setColour(juce::ComboBox::arrowColourId, accent);
    mode.onChange = [this]
    {
        const auto selectedMode = mode.getSelectedItemIndex();
        if (selectedMode >= 0)
            send(kModeIds[static_cast<std::size_t>(selectedMode)], 1.0F);
    };
    shortcuts.setButtonText(tr("Atajos"));
    shortcuts.setComponentID("pad-shortcuts");
    style::describeButton(shortcuts, tr("Atajos de transporte") + suffix, style::kPanel);
    shortcuts.onClick = [this] { showShortcuts(); };
    for (std::size_t i = 0; i < pads.size(); ++i)
    {
        const auto number = juce::String{static_cast<int>(i + 1)};
        const auto id = "pad" + number;
        setup(pads[i], number, id.toRawUTF8(), true);
    }
    jog.setTitle(tr("Jog del deck") + " " + style::deckLetter(deck));
    jog.setDescription(tr("Arrastra o usa las flechas para mover la posición o el tempo."));
    jog.setWantsKeyboardFocus(true);
    jog.setComponentID("jog");
    jog.setMouseCursor(juce::MouseCursor::DraggingHandCursor);
    configureFinePitch();
    const std::array<juce::Component *, 20> focusOrder{
        &pitchValue, &pitch, &range,     &bendDown, &bendUp, &tap,    &keyLock,
        &scratch,    &start, &jog,       &cue,      &play,   &sync,   &half,
        &loop,       &twice, &shortcuts, &mode,     &shift,  &pads[0]};
    for (std::size_t i = 0; i < focusOrder.size(); ++i)
        focusOrder[i]->setExplicitFocusOrder(static_cast<int>(i + 1));
    for (std::size_t i = 1; i < pads.size(); ++i)
        pads[i].setExplicitFocusOrder(static_cast<int>(focusOrder.size() + i));
    for (auto *component : std::array<juce::Component *, 7>{&jog, &pitch, &pitchValue, &mode,
                                                            &shortcuts, &start, &play})
        addAndMakeVisible(*component);
    show(false, {}, tr("Vacío"));
}

void DeckPads::send(const juce::String &id, float value)
{
    const auto held = controls.decks[static_cast<std::size_t>(deck)].shift;
    const bool keyboard = id != "shift" && value != 0 && !held &&
                          juce::ModifierKeys::getCurrentModifiers().isShiftDown();
    if (keyboard)
        controls.dispatch(prefix + "shift", 1);
    controls.dispatch(prefix + id, value);
    if (keyboard)
        controls.dispatch(prefix + "shift", 0);
}

void DeckPads::showShortcuts()
{
    juce::PopupMenu menu;
    const std::array labels{tr("Stutter"), tr("Anterior"), tr("−5 s"), tr("+5 s")};
    for (std::size_t i = 0; i < labels.size(); ++i)
        menu.addItem(static_cast<int>(i + 1), labels[i], i == 1 || jog.isEnabled());
    menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(shortcuts),
                       [safe = SafePointer<DeckPads>{this}](int choice)
                       {
                           if (safe && choice > 0 &&
                               choice <= static_cast<int>(kShortcutIds.size()))
                               safe->send(kShortcutIds[static_cast<std::size_t>(choice - 1)], 1.F);
                       });
}

void DeckPads::show(bool hasTrack, const audio::DeckSnapshot &snapshot, const juce::String &caption)
{
    const auto &state = controls.decks[static_cast<std::size_t>(deck)];

    refreshFinePitch();
    const auto extent = app::LiveControls::kRanges[static_cast<std::size_t>(state.range)];
    range.setButtonText(tr("±") + juce::String{juce::roundToInt(extent * 100.)} + "%");
    const auto length =
        state.tempo <= 0 && state.sound.loopEnd > state.sound.loopStart
            ? juce::String(state.sound.loopEnd - state.sound.loopStart, 2) + tr(" s")
            : formatBeats(state.loopBeats);
    loop.setButtonText(length);
    const auto saved = hasTrack && state.hasSavedLoop();
    const auto title = (state.sound.loop ? tr("Loop activo")
                        : saved          ? tr("Loop guardado")
                                         : tr("Loop")) +
                       tr(" · ") + length;
    if (loop.getTitle() != title)
    {
        loop.setTitle(title);
        repaint(loopHeading);
    }
    loop.setTooltip(
        saved ? tr("Mayús + Loop recupera el último intervalo guardado.")
              : tr("Activa o desactiva el loop. Mayús + Loop recupera un intervalo guardado."));
    range.setTitle(tr("Rango de pitch") + " · " + range.getButtonText());
    selected(shift, state.shift, accent);
    selected(scratch, state.scratch, accent);
    selected(sync, state.sync, accent);
    selected(keyLock, state.sound.keyLock, accent);
    selected(cue, state.audition, accent);
    loop.setToggleState(hasTrack && state.sound.loop, juce::dontSendNotification);
    showBank(state, hasTrack, snapshot);
    for (auto *control :
         std::array<juce::Component *, 7>{&jog, &cue, &loop, &half, &twice, &sync, &tap})
        control->setEnabled(hasTrack);
    jog.show(snapshot, state, state.vinylHeld ? tr("Retenido") : caption);
}

void DeckPads::showJumpPads(const app::DeckControls &state, bool hasTrack)
{
    const bool missingTempo = hasTrack && !state.performanceGrid().bpm100;
    const bool enabled = hasTrack && state.trackReady && !missingTempo;
    const auto help = missingTempo ? tr("Falta el BPM. Usa Rejilla o Tap.") : juce::String{};
    mode.setTooltip(help);
    mode.setDescription(help);
    for (std::size_t i = 0; i < pads.size(); ++i)
    {
        const auto jump = app::DeckControls::kJumpPads[i];
        const auto count = juce::String{std::abs(jump)};
        pads[i].setButtonText((jump < 0 ? tr("−") : juce::String{"+"}) + count);
        const auto title = tr("Deck") + " " + style::deckLetter(deck) + " · " +
                           (jump < 0 ? tr("Retroceder") : tr("Avanzar")) + " " + count +
                           (std::abs(jump) == 1 ? tr(" tiempo") : tr(" tiempos"));
        pads[i].setTitle(title);
        pads[i].setDescription(help);
        pads[i].setTooltip(missingTempo ? help : title);
        selected(pads[i], enabled && state.activePad(i), accent, true);
        pads[i].setEnabled(enabled);
    }
}

void DeckPads::showBank(const app::DeckControls &state, bool hasTrack,
                        const audio::DeckSnapshot &snapshot)
{
    mode.setSelectedItemIndex(static_cast<int>(state.mode), juce::dontSendNotification);
    if (state.mode == app::PadMode::jump)
        return showJumpPads(state, hasTrack && state.generation == snapshot.loadGeneration);
    mode.setTooltip({});
    mode.setDescription({});
    for (std::size_t i = 0; i < pads.size(); ++i)
    {
        const auto number = juce::String{static_cast<int>(i + 1)};
        auto label = number;
        if (state.mode == app::PadMode::automatic)
            label = formatBeats(app::DeckControls::kLoopPads[i]);
        else if (state.mode == app::PadMode::cuts)
            label = juce::String{juce::roundToInt(app::DeckControls::kCutPads[i] * 100.F)} + "%";
        const auto compactFraction =
            state.mode == app::PadMode::automatic && app::DeckControls::kLoopPads[i] < 1.;
        pads[i].setButtonText(compactFraction ? label.upToFirstOccurrenceOf(" ", false, false)
                                              : label);
        const auto operation = label == number ? mode.getText() : mode.getText() + " · " + label;
        const auto savedSample =
            state.mode == app::PadMode::sampler && state.samples[i].has_value();
        const auto heldSample = savedSample && state.pads[i] && snapshot.sampleActive[i];
        auto padTitle = tr("Pad") + " " + number + " · " + operation + tr(" · Deck") + " " +
                        style::deckLetter(deck);
        if (savedSample)
            padTitle += heldSample ? tr(" · En reproducción") : tr(" · Punto guardado");
        pads[i].setTitle(padTitle);
        pads[i].setDescription({});
        pads[i].setTooltip(state.mode == app::PadMode::sampler
                               ? padTitle +
                                     tr(". Mantén para repetir. Suelta para parar. Mayús borra.")
                               : padTitle);
        selected(pads[i], state.activePad(i), accent, heldSample);
        pads[i].setEnabled(hasTrack);
    }
}

void DeckPads::resized()
{
    auto area = getLocalBounds();
    const auto pitchWidth = std::clamp(area.getWidth() / 6, 60, 84);
    const auto padWidth = std::clamp(area.getWidth() * 40 / 100, 136, 300);
    const auto left = deck == audio::Deck::a;
    auto pitchArea = left ? area.removeFromLeft(pitchWidth) : area.removeFromRight(pitchWidth);
    auto padsArea = left ? area.removeFromRight(padWidth) : area.removeFromLeft(padWidth);
    layoutPitch(pitchArea);
    bankDivider = left ? padsArea.removeFromLeft(1) : padsArea.removeFromRight(1);
    if (left)
        padsArea.removeFromLeft(5);
    else
        padsArea.removeFromRight(5);
    layoutPads(padsArea);
    layoutWheel(area.reduced(4, 0));
    layoutFinePitch();
}

void DeckPads::layoutPitch(juce::Rectangle<int> area)
{
    const auto row = std::clamp(area.getHeight() / 8, 22, 34);
    tempoHeading = area.removeFromTop(14);
    pitchValue.setBounds(area.removeFromTop(15));
    keyLock.setBounds(area.removeFromBottom(row));
    area.removeFromBottom(3);
    tap.setBounds(area.removeFromBottom(row));
    area.removeFromBottom(3);
    placeRow(area.removeFromBottom(row), std::array{&bendDown, &bendUp});
    area.removeFromBottom(3);
    range.setBounds(area.removeFromBottom(row));
    pitch.setBounds(area);
}

void DeckPads::layoutWheel(juce::Rectangle<int> area)
{
    const auto row = std::clamp(area.getHeight() / 9, 22, 33);
    placeRow(area.removeFromTop(row), std::array<juce::TextButton *, 2>{&scratch, &start});
    area.removeFromTop(3);
    auto transport = area.removeFromBottom(row + 4);
    auto platter = area.withTrimmedBottom(3);
    const auto size = std::min({platter.getHeight(), platter.getWidth(), 244});
    jog.setBounds(platter.withSizeKeepingCentre(size, size));
    const auto width = std::max(0, transport.getWidth() - 8);
    cue.setBounds(transport.removeFromLeft(width * 31 / 100));
    transport.removeFromLeft(4);
    sync.setBounds(transport.removeFromRight(width * 33 / 100));
    play.setBounds(transport.withTrimmedRight(4));
}

void DeckPads::layoutPads(juce::Rectangle<int> area)
{
    constexpr int kGap{4};
    const auto shortRow = std::clamp(area.getHeight() / 6, 24, 42);
    loopHeading = area.removeFromTop(14);
    auto row = area.removeFromTop(shortRow);
    const auto edge = row.getWidth() / 5;
    half.setBounds(row.removeFromLeft(edge));
    twice.setBounds(row.removeFromRight(edge));
    loop.setBounds(row.reduced(2, 0));
    area.removeFromTop(std::clamp(area.getHeight() / 14, 6, 12));
    padsHeading = area.removeFromTop(21);
    shortcuts.setBounds(padsHeading.removeFromRight(58).reduced(0, 1));
    padsHeading.removeFromRight(kGap);
    row = area.removeFromTop(shortRow);
    shift.setBounds(row.removeFromRight(row.getWidth() / 3));
    mode.setBounds(row.withTrimmedRight(kGap));
    area.removeFromTop(kGap);
    placeRow(area.removeFromTop((area.getHeight() - kGap) / 2),
             std::array{&pads[0], &pads[1], &pads[2], &pads[3]});
    area.removeFromTop(kGap);
    placeRow(area, std::array{&pads[4], &pads[5], &pads[6], &pads[7]});
}

void DeckPads::paint(juce::Graphics &graphics)
{
    graphics.setColour(style::kRule);
    graphics.fillRect(bankDivider);
    graphics.setFont(style::font(10.F, true));
    graphics.setColour(style::kSecondary);
    graphics.drawText(tr("Tempo"), tempoHeading, juce::Justification::centred);
    const auto saved =
        loop.isEnabled() && controls.decks[static_cast<std::size_t>(deck)].hasSavedLoop();
    const auto active = loop.getToggleState();
    const auto loopLabel = active ? tr("Loop activo") : saved ? tr("Loop guardado") : tr("Loop");
    graphics.setColour(active ? style::kLoopActive : style::kSecondary);
    graphics.drawText(loopLabel, loopHeading, juce::Justification::centredLeft);
    graphics.setColour(style::kSecondary);
    graphics.drawText(tr("Pads"), padsHeading, juce::Justification::centredLeft);
    graphics.setColour(style::kRule);
    const auto loopLine = loopHeading.withTrimmedLeft(
        juce::GlyphArrangement::getStringWidthInt(graphics.getCurrentFont(), loopLabel) + 6);
    graphics.fillRect(loopLine.withSizeKeepingCentre(loopLine.getWidth(), 1));
    graphics.fillRect(padsHeading.withTrimmedLeft(31).withSizeKeepingCentre(
        std::max(0, padsHeading.getWidth() - 31), 1));
}
} // namespace dj::ui
