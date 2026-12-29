#include "ui/DeckPads.h"

#include "app/LiveControls.h"
#include "app/Text.h"

#include <utility>

namespace dj::ui
{
namespace
{
constexpr std::array kModeIds{"hot", "auto", "cuts", "sampler", "jump", "roll"};
constexpr std::array kShortcutIds{"stutter", "previous", "back5", "forward5"};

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
            setHeld(isVisible() && isDown());
    };
}

void DeckPads::ActionButton::triggerClick()
{
    if (!isVisible() || !isEnabled() || !send || (onAccessibleClick && onAccessibleClick()))
        return;
    send(true);
    send(false);
}

auto DeckPads::ActionButton::keyPressed(const juce::KeyPress &key) -> bool
{
    if (!isVisible() || !isEnabled() ||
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

void DeckPads::ActionButton::visibilityChanged()
{
    if (!isVisible())
        setHeld(false);
    juce::TextButton::visibilityChanged();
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
    setComponentID("deck-controls");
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

    const std::array modeLabels{tr("Hot Cue"), tr("Auto Loop"), tr("Cuts"),
                                tr("Sampler"), tr("Beat Jump"), tr("Roll")};
    for (std::size_t i = 0; i < modeLabels.size(); ++i)
        mode.addItem(modeLabels[i], static_cast<int>(i + 1));
    mode.setTitle(tr("Modo de pads") + suffix);
    mode.setComponentID("mode");
    mode.setColour(juce::ComboBox::backgroundColourId, style::kPanel);
    mode.setColour(juce::ComboBox::outlineColourId, style::kRail);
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
        pads[i].onAccessibleClick = [this, slot = static_cast<unsigned>(i)]
        {
            if (controls.decks[static_cast<std::size_t>(deck)].mode != app::PadMode::roll)
                return false;
            controls.triggerRoll(deck, slot);
            return true;
        };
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
    setAccent(accent, style::deckText(deck, {}));
    show(false, {}, tr("Vacío"));
}

void DeckPads::setAccent(juce::Colour colour, juce::Colour text)
{
    accent = colour;
    accentText = text;
    mode.setColour(juce::ComboBox::textColourId, accentText);
    mode.setColour(juce::ComboBox::arrowColourId, accentText);
    pitchValue.setColour(juce::TextButton::textColourOffId, accentText);
    fineValue.setColour(juce::Label::textColourId, accentText);
    for (auto *button : {&shift, &scratch, &sync, &keyLock, &cue})
        button->updateHighlight(*this);
    for (auto &pad : pads)
        pad.updateHighlight(*this);
    repaint();
}

void DeckPads::send(const juce::String &id, float value)
{
    const auto held = controls.decks[static_cast<std::size_t>(deck)].shift;
    const bool keyboard = id != "shift" && value != 0 && !held &&
                          juce::ModifierKeys::getCurrentModifiers().isShiftDown();
    if (keyboard)
        controls.dispatchFromUi(prefix + "shift", 1);
    controls.dispatchFromUi(prefix + id, value);
    if (keyboard)
        controls.dispatchFromUi(prefix + "shift", 0);
}

void DeckPads::showShortcuts()
{
    juce::PopupMenu menu;
    const std::array labels{tr("Stutter"), tr("Anterior"), tr("−5 s"), tr("+5 s")};
    for (std::size_t i = 0; i < labels.size(); ++i)
        menu.addItem(static_cast<int>(i + 1), labels[i], i == 1 || jog.isEnabled());
    constexpr auto kNamedLoops = 5;
    menu.addSeparator();
    menu.addItem(kNamedLoops, tr("Mis loops…"));
    menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(shortcuts),
                       [safe = SafePointer<DeckPads>{this}](int choice)
                       {
                           if (!safe || !safe->shortcuts.isVisible())
                               return;
                           if (choice == kNamedLoops)
                               safe->showNamedLoops();
                           else if (choice > 0 && choice <= static_cast<int>(kShortcutIds.size()))
                               safe->send(kShortcutIds[static_cast<std::size_t>(choice - 1)], 1.F);
                       });
}

} // namespace dj::ui
