#include "EffectBar.h"
#include "app/Text.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace dj::ui
{
namespace
{
constexpr std::array kEffectIds{"hpf", "lpf", "flanger", "echo", "reverb", "phaser"};
constexpr std::array kEffectNames{"HPF", "LPF", "Flanger", "Echo", "Reverb", "Phaser"};

void tint(juce::TextButton &button, juce::Colour colour)
{
    button.setColour(juce::TextButton::buttonOnColourId, colour);
    button.setColour(juce::TextButton::textColourOnId, style::kWell);
    button.setColour(juce::TextButton::buttonColourId, style::kPanel);
    button.setColour(juce::TextButton::textColourOffId, colour);
}
void configureChoice(juce::ComboBox &box, const juce::String &id, const juce::String &title)
{
    box.setComponentID(id);
    box.setTitle(title);
    box.setTooltip(title);
    box.setColour(juce::ComboBox::backgroundColourId, style::kPanel);
}

auto beatsIndex(float beats) -> int { return juce::roundToInt(std::log2(beats)) + 4; }

void showChoice(juce::ComboBox &box, int &shown, int current)
{
    // JUCE exposes the selection before dispatching onChange. Preserve a pending user edit.
    if (box.getSelectedId() != shown || current == shown)
        return;
    shown = current;
    box.setSelectedId(current, juce::dontSendNotification);
}
} // namespace

auto EffectBar::HoldButton::keyPressed(const juce::KeyPress &key) -> bool
{
    if (!isEnabled() ||
        (!key.isKeyCode(juce::KeyPress::spaceKey) && !key.isKeyCode(juce::KeyPress::returnKey)))
        return false;
    setKeyboardHeld(true);
    return true;
}

auto EffectBar::HoldButton::keyStateChanged(bool down) -> bool
{
    if (down || !keyboardHeld || juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::spaceKey) ||
        juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::returnKey))
        return false;
    setKeyboardHeld(false);
    return true;
}

void EffectBar::HoldButton::focusLost(FocusChangeType cause)
{
    release();
    juce::TextButton::focusLost(cause);
}

void EffectBar::HoldButton::release()
{
    setKeyboardHeld(false);
    setState(juce::Button::buttonNormal);
}

void EffectBar::HoldButton::setKeyboardHeld(bool enabled)
{
    if (enabled == keyboardHeld)
        return;
    keyboardHeld = enabled;
    if (onStateChange)
        onStateChange();
}

auto EffectBar::EffectChoice::keyPressed(const juce::KeyPress &key) -> bool
{
    if (isEnabled() && onMemories && key.getKeyCode() == juce::KeyPress::F10Key &&
        key.getModifiers().isShiftDown())
    {
        onMemories();
        return true;
    }
    return FocusedComboBox::keyPressed(key);
}

void EffectBar::EffectChoice::mouseDown(const juce::MouseEvent &event)
{
    if (isEnabled() && event.mods.isPopupMenu() && onMemories)
        onMemories();
    else
        FocusedComboBox::mouseDown(event);
}

EffectBar::EffectBar(app::LiveControls &controller) : live(controller), memoryPanel(controller)
{
    setTitle(tr("Efectos y ecualización"));
    setFocusContainerType(FocusContainerType::focusContainer);
    configureEq();
    configureHotCue();
    configureMemories();
    for (std::size_t i = 0; i < decks.size(); ++i)
        configureDeck(i);
    setDeckColours({});
    show();
}

EffectBar::~EffectBar()
{
    memoryPanel.close();
    for (auto &deck : decks)
    {
        deck.hold.release();
        deck.hold.onStateChange = {};
    }
}

void EffectBar::configureEq()
{
    configureChoice(eq, "eq-mode", tr("Modo de ecualización global"));
    eq.setTooltip(tr("EQ Clásico conserva el ajuste manual. EQ Adaptativo añade los recortes del "
                     "análisis de cada pista."));
    eq.setExplicitFocusOrder(6);
    eq.addItem(tr("EQ Clásico"), 1);
    eq.addItem(tr("EQ Adaptativo"), 2);
    shownAdaptive = live.adaptiveEq();
    eq.setSelectedId(shownAdaptive ? 2 : 1, juce::dontSendNotification);
    eq.onChange = [this]
    {
        if (const auto choice = eq.getSelectedId(); choice == 1 || choice == 2)
            live.setAdaptiveEq(choice == 2);
    };
    addAndMakeVisible(eq);
}

void EffectBar::configureHotCue()
{
    hotCue.setComponentID("fx-hot-cue-loop");
    style::describeButton(hotCue, tr("Hot Cue con loop activo en A y B"));
    hotCue.setColour(juce::TextButton::buttonOnColourId, style::kText);
    hotCue.setExplicitFocusOrder(7);
    hotCue.setClickingTogglesState(true);
    hotCue.onClick = [this]
    {
        live.exitLoopOnHotCue = hotCue.getToggleState();
        showHotCue();
    };
    addAndMakeVisible(hotCue);
    showHotCue();
}

void EffectBar::configureMemories()
{
    memories.setComponentID("fx-memories");
    memories.setButtonText(tr("Memorias FX"));
    style::describeButton(memories, tr("Memorias de efectos compartidas entre A y B"));
    memories.setTooltip(memories.getTitle());
    memories.setExplicitFocusOrder(8);
    memories.onClick = [this] { showMemories(memories); };
    memoryPanel.pendingChoice = [this] { return hasPendingChoice(); };
    memoryPanel.onPrepared = [this] { show(); };
    addAndMakeVisible(memories);
}

void EffectBar::showMemories(juce::Component &source)
{
    if (memoryPanel.isVisible() && &source == &memories)
        return memoryPanel.close(true);
    if (isVisible())
        memoryPanel.showFrom(memories, source);
}

auto EffectBar::hasPendingChoice() const -> bool
{
    return std::ranges::any_of(decks,
                               [](const auto &deck)
                               {
                                   return deck.choice.getSelectedId() != deck.shownEffect ||
                                          deck.beats.getSelectedId() != deck.shownBeats;
                               });
}

void EffectBar::configureDeck(std::size_t i)
{
    auto &d = decks[i];
    const auto deck = static_cast<audio::Deck>(i);
    const auto tag = style::deckLetter(deck);
    const juce::String suffix = i == 0 ? "-a" : "-b";
    style::describeLabel(d.section, style::font(11.F, true), style::kText,
                         juce::Justification::centredLeft);
    d.section.setText("FX " + tag, juce::dontSendNotification);
    style::describeLabel(d.wetLabel, style::font(10.F), style::kText, juce::Justification::centred);
    d.wetLabel.setText(tr("Wet/Dry"), juce::dontSendNotification);
    d.section.setAccessible(false);
    d.wetLabel.setAccessible(false);
    configureParameters(i, tag, suffix);
    configureSwitches(i, tag, suffix);
    auto order = i == 0 ? 1 : 9;
    for (auto *control :
         std::array<juce::Component *, 5>{&d.choice, &d.beats, &d.wet, &d.hold, &d.latch})
    {
        control->setExplicitFocusOrder(order++);
        addAndMakeVisible(*control);
    }
    addAndMakeVisible(d.section);
    addAndMakeVisible(d.wetLabel);
}

void EffectBar::configureParameters(std::size_t i, const juce::String &tag,
                                    const juce::String &suffix)
{
    auto &d = decks[i];
    const auto shared = tr(" compartido · Deck ") + tag;
    configureChoice(d.choice, "fx-choice" + suffix, tr("Efecto") + shared);
    d.choice.setTooltip(d.choice.getTitle() +
                        tr(" · Clic secundario o Mayús + F10 abre Memorias FX."));
    d.choice.onMemories = [this, i] { showMemories(decks[i].choice); };
    configureChoice(d.beats, "fx-beats" + suffix, tr("Tiempo del efecto") + shared);
    for (std::size_t index = 0; index < kEffectNames.size(); ++index)
        d.choice.addItem(kEffectNames[index], static_cast<int>(index + 1));
    d.beats.addItemList({"1/16", "1/8", "1/4", "1/2", "1 beat", "2 beats", "4 beats", "8 beats"},
                        1);
    d.choice.onChange = [this, i]
    {
        auto &target = decks[i];
        const auto index = target.choice.getSelectedItemIndex();
        if (juce::isPositiveAndBelow(index, static_cast<int>(kEffectIds.size())))
        {
            target.shownEffect = index + 1;
            live.dispatch(kEffectIds[static_cast<std::size_t>(index)], 1.F);
            show();
        }
    };
    d.beats.onChange = [this, i]
    {
        auto &target = decks[i];
        const auto index = target.beats.getSelectedItemIndex();
        if (juce::isPositiveAndBelow(index, target.beats.getNumItems()))
        {
            target.shownBeats = index + 1;
            live.dispatch("beats",
                          static_cast<float>(index - beatsIndex(live.decks[0].sound.beats)));
            show();
        }
    };
    d.wet.connect(live, "wet", tr("Wet/Dry"), .4F, style::kText);
    d.wet.setComponentID(i == 0 ? "fx-wet" : "fx-wet-b");
    d.wet.setTitle(tr("Wet/Dry") + shared);
    d.wet.setTooltip(d.wet.getTitle() +
                     tr(" · Arrastra para ajustar. Doble clic para restablecer."));
    d.wet.setPresentation(ConsoleKnob::Presentation::horizontal);
}

void EffectBar::configureSwitches(std::size_t i, const juce::String &tag,
                                  const juce::String &suffix)
{
    auto &d = decks[i];
    const juce::String prefix = i == 0 ? "a." : "b.";
    d.hold.setComponentID("fx-hold" + suffix);
    d.latch.setComponentID("fx-latch" + suffix);
    d.hold.setButtonText(tr("Mantén"));
    d.hold.setTitle(tr("Mantener FX en ") + tag);
    d.hold.setTooltip(tr("Mantén pulsado para aplicar el efecto a este deck."));
    d.hold.onStateChange = [this, i, prefix]
    {
        auto &target = decks[i];
        const bool down = target.hold.held();
        if (down != std::exchange(target.holding, down))
            live.dispatchFromUi(prefix + "fxHold", down ? 1.F : 0.F);
    };
    d.latch.setButtonText(tr("Fijar ") + tag);
    d.latch.setTitle(tr("Fijar efecto en ") + tag);
    d.latch.onClick = [this, prefix] { live.dispatch(prefix + "fxLock", 1.F); };
}

void EffectBar::show()
{
    if (shownAdaptive != live.adaptiveEq())
    {
        shownAdaptive = live.adaptiveEq();
        eq.setSelectedId(shownAdaptive ? 2 : 1, juce::dontSendNotification);
    }
    for (std::size_t i = 0; i < decks.size(); ++i)
        showDeck(i);
    if (hotCue.getToggleState() != live.exitLoopOnHotCue)
        showHotCue();
    memoryPanel.refresh();
    memoryPanel.place();
}

void EffectBar::showHotCue()
{
    const bool exit = live.exitLoopOnHotCue;
    const auto caption = exit ? tr("Hot Cue · Salir") : tr("Hot Cue · Mover");
    const auto action = exit ? tr("saltar y apagar el loop") : tr("mover el loop a la marca");
    hotCue.setToggleState(exit, juce::dontSendNotification);
    hotCue.setButtonText(caption);
    hotCue.setTitle(tr("Hot Cue con loop en A y B · ") + action);
    hotCue.setTooltip(exit ? tr("El próximo Hot Cue saltará a la marca y apagará el loop activo. "
                                "El loop guardado se conserva.")
                           : tr("El próximo Hot Cue moverá el loop activo a la marca."));
    repaint(hotCue.getBounds());
}

void EffectBar::showDeck(std::size_t i)
{
    auto &d = decks[i];
    const auto &fx = live.decks[0].sound;
    showChoice(d.choice, d.shownEffect, static_cast<int>(fx.effect) + 1);
    showChoice(d.beats, d.shownBeats, beatsIndex(fx.beats) + 1);
    d.wet.show(fx.wet);
    const auto &state = live.decks[i];
    d.latch.setToggleState(state.locked || state.paddleUp, juce::dontSendNotification);
    d.hold.setToggleState(state.held || state.paddleDown, juce::dontSendNotification);
}

void EffectBar::visibilityChanged()
{
    if (!isVisible())
    {
        memoryPanel.close();
        for (auto &deck : decks)
            deck.hold.release();
    }
}

void EffectBar::setDeckColours(app::DeckColours colours)
{
    for (std::size_t i = 0; i < decks.size(); ++i)
    {
        auto &deck = decks[i];
        const auto ink = style::deckText(static_cast<audio::Deck>(i), colours);
        deck.section.setColour(juce::Label::textColourId, ink);
        for (auto *button : std::array<juce::TextButton *, 2>{&deck.hold, &deck.latch})
            tint(*button, ink);
    }
}

void EffectBar::setMixerWidth(int width)
{
    if (std::exchange(mixerWidth, width) != width)
    {
        resized();
        repaint();
    }
}

auto EffectBar::centreWidth() const -> int
{
    if (mixerWidth > 0)
        return mixerWidth;
    const auto width = getWidth();
    if (width <= 1280)
        return juce::jmap(std::clamp(width, 960, 1280), 960, 1280, 232, 294);
    return juce::jmap(std::min(width, 1920), 1280, 1920, 294, 380);
}

void EffectBar::paint(juce::Graphics &g)
{
    g.fillAll(style::kPanel);
    g.setColour(style::kRule);
    g.fillRect(0, 0, getWidth(), 1);
    g.fillRect(0, getHeight() - 1, getWidth(), 1);
    const auto cut = (getWidth() - centreWidth()) / 2;
    g.fillRect(cut, 0, 1, getHeight());
    g.fillRect(cut + centreWidth(), 0, 1, getHeight());
}

void EffectBar::resized()
{
    auto area = getLocalBounds();
    const auto centre = std::min(centreWidth(), area.getWidth());
    layoutDeck(decks[0], area.removeFromLeft((area.getWidth() - centre) / 2));
    layoutCentre(area.removeFromLeft(centre).reduced(6, 3));
    layoutDeck(decks[1], area);
    memoryPanel.place();
}

void EffectBar::layoutCentre(juce::Rectangle<int> controls)
{
    constexpr int kGap = 4;
    const auto width = controls.getWidth();
    const auto standard = std::clamp(width, 220, 282);
    const auto wide = std::clamp(width, 282, 368);
    const auto eqWidth =
        juce::jmap(standard, 220, 282, 76, 106) + juce::jmap(wide, 282, 368, 0, 42);
    const auto cueWidth =
        juce::jmap(standard, 220, 282, 68, 100) + juce::jmap(wide, 282, 368, 0, 4);
    auto group = controls.withSizeKeepingCentre(std::min(width, 368), controls.getHeight());
    eq.setBounds(group.removeFromLeft(width < 220 ? width / 3 : eqWidth));
    group.removeFromLeft(kGap);
    hotCue.setBounds(group.removeFromLeft(width < 220 ? width / 3 : cueWidth));
    group.removeFromLeft(kGap);
    memories.setBounds(group);
    const auto caption = tr("Memorias FX");
    const auto type = style::font(13.F, true);
    const auto textWidth = juce::GlyphArrangement::getStringWidthInt(type, caption);
    memories.setButtonText(textWidth + 16 <= group.getWidth() ? caption : tr("Mem. FX"));
    const auto cueTextWidth =
        std::max(juce::GlyphArrangement::getStringWidthInt(type, tr("Hot Cue · Mover")),
                 juce::GlyphArrangement::getStringWidthInt(type, tr("Hot Cue · Salir")));
    compactHotCue = cueTextWidth + 8 > hotCue.getWidth();
    hotCue.setColour(juce::TextButton::textColourOffId,
                     compactHotCue ? juce::Colours::transparentBlack : style::kText);
    hotCue.setColour(juce::TextButton::textColourOnId,
                     compactHotCue ? juce::Colours::transparentBlack : style::kWell);
}

void EffectBar::paintOverChildren(juce::Graphics &g)
{
    if (!compactHotCue)
        return;
    auto caption = hotCue.getBounds().reduced(2, 3);
    g.setColour(live.exitLoopOnHotCue ? style::kWell : style::kText);
    g.setFont(style::font(11.F, true));
    g.drawFittedText(tr("Hot Cue"), caption.removeFromTop(caption.getHeight() / 2),
                     juce::Justification::centred, 1);
    g.drawFittedText(live.exitLoopOnHotCue ? tr("Salir") : tr("Mover"), caption,
                     juce::Justification::centred, 1);
}

void EffectBar::layoutDeck(DeckEffects &d, juce::Rectangle<int> area)
{
    auto row = area.reduced(6, 3);
    const auto extra = std::max(0, row.getWidth() - 352);
    d.section.setBounds(row.removeFromLeft(25 + std::min(extra / 6, 8)));
    d.choice.setBounds(row.removeFromLeft(62 + extra / 5));
    row.removeFromLeft(4);
    d.beats.setBounds(row.removeFromLeft(54 + extra / 6));
    row.removeFromLeft(4);
    const auto buttonWidth = 46 + extra / 6;
    d.latch.setBounds(row.removeFromRight(buttonWidth));
    row.removeFromRight(4);
    d.hold.setBounds(row.removeFromRight(buttonWidth));
    row.removeFromRight(8);
    d.wetLabel.setBounds(row.removeFromTop(12));
    d.wet.setBounds(row);
}

} // namespace dj::ui
