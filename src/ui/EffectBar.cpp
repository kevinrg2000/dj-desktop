#include "EffectBar.h"
#include "app/Text.h"
#include <algorithm>
#include <cmath>

namespace dj::ui
{
namespace
{
void tint(juce::TextButton &button, juce::Colour colour)
{
    button.setColour(juce::TextButton::buttonOnColourId, colour);
    button.setColour(juce::TextButton::textColourOnId, style::kWell);
    button.setColour(juce::TextButton::buttonColourId, style::kPanel);
    button.setColour(juce::TextButton::textColourOffId, style::kText);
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
    setKeyboardHeld(false);
    juce::TextButton::focusLost(cause);
}

void EffectBar::HoldButton::setKeyboardHeld(bool enabled)
{
    if (enabled == keyboardHeld)
        return;
    keyboardHeld = enabled;
    if (onStateChange)
        onStateChange();
}

EffectBar::EffectBar(app::LiveControls &controller) : live(controller)
{
    setTitle(tr("Efectos"));
    setFocusContainerType(FocusContainerType::focusContainer);
    eq.setComponentID("eq-mode");
    eq.setTitle(tr("Modo de ecualización global"));
    eq.setTooltip(tr("EQ Clásico conserva el ajuste manual. EQ Adaptativo añade los recortes del "
                     "análisis de cada pista."));
    eq.setColour(juce::ComboBox::backgroundColourId, style::kPanel);
    eq.setExplicitFocusOrder(1);
    eq.addItem(tr("EQ Clásico"), 1);
    eq.addItem(tr("EQ Adaptativo"), 2);
    shownAdaptive = live.adaptiveEq();
    eq.setSelectedId(shownAdaptive ? 2 : 1, juce::dontSendNotification);
    eq.onChange = [this]
    {
        if (const auto selected = eq.getSelectedId(); selected == 1 || selected == 2)
            live.setAdaptiveEq(selected == 2);
    };
    addAndMakeVisible(eq);
    style::describeLabel(section, style::font(12.F), style::kSecondary,
                         juce::Justification::centred);
    style::describeLabel(wetLabel, style::font(12.F), style::kText,
                         juce::Justification::centredRight);
    section.setText("FX", juce::dontSendNotification);
    wetLabel.setText(tr("Wet/Dry"), juce::dontSendNotification);
    section.setAccessible(false);
    wetLabel.setAccessible(false);
    addAndMakeVisible(section);
    addAndMakeVisible(wetLabel);
    constexpr std::array ids{"hpf", "lpf", "flanger", "echo", "reverb", "phaser"};
    constexpr std::array names{"HPF", "LPF", "Flanger", "Echo", "Reverb", "Phaser"};
    for (std::size_t i = 0; i < choices.size(); ++i)
    {
        auto &button = choices[i];
        button.setButtonText(names[i]);
        button.setTitle(tr("Efecto ") + names[i]);
        button.setExplicitFocusOrder(4 + static_cast<int>(i));
        tint(button, style::kText);
        button.onClick = [this, id = ids[i]] { live.dispatch(id, 1); };
        addAndMakeVisible(button);
    }
    for (std::size_t i = 0; i < 2; ++i)
    {
        const juce::String prefix = i == 0 ? "a." : "b.";
        const juce::String tag = i == 0 ? "A" : "B";
        const auto ink = style::deckColour(static_cast<audio::Deck>(i));
        tint(hold[i], ink);
        tint(latch[i], ink);
        hold[i].setColour(juce::TextButton::textColourOffId, ink);
        hold[i].setExplicitFocusOrder(i == 0 ? 2 : 13);
        latch[i].setExplicitFocusOrder(i == 0 ? 3 : 12);
        hold[i].setButtonText(tr("Mantén"));
        hold[i].setTitle(tr("Mantener FX en ") + tag);
        hold[i].setTooltip(tr("Mantén pulsado para aplicar el efecto a este deck."));
        hold[i].onStateChange = [this, i, prefix]
        {
            const bool down = hold[i].held();
            if (down == holding[i])
                return;
            holding[i] = down;
            live.dispatch(prefix + "fxHold", down ? 1.F : 0.F);
        };
        latch[i].setButtonText(tr("Fijar ") + tag);
        latch[i].setTitle(tr("Fijar efecto en ") + tag);
        latch[i].onClick = [this, prefix] { live.dispatch(prefix + "fxLock", 1); };
        addAndMakeVisible(hold[i]);
        addAndMakeVisible(latch[i]);
    }
    wet.connect(live, "wet", tr("Wet/Dry"), .4F, style::kText);
    wet.setComponentID("fx-wet");
    wet.setPresentation(ConsoleKnob::Presentation::horizontal);
    wet.setExplicitFocusOrder(11);
    addAndMakeVisible(wet);
    beats.setTitle(tr("Duración del efecto en beats"));
    beats.setExplicitFocusOrder(10);
    beats.addItemList({"1/16", "1/8", "1/4", "1/2", "1 beat", "2 beats", "4 beats", "8 beats"}, 1);
    beats.setColour(juce::ComboBox::backgroundColourId, style::kPanel);
    beats.onChange = [this]
    {
        const auto old = juce::roundToInt(std::log2(live.decks[0].sound.beats)) + 4;
        live.dispatch("beats", static_cast<float>(beats.getSelectedItemIndex() - old));
    };
    addAndMakeVisible(beats);
}
void EffectBar::show()
{
    // A native ComboBox sends its change asynchronously. Preserve a pending choice on redraw.
    if (shownAdaptive != live.adaptiveEq())
    {
        shownAdaptive = live.adaptiveEq();
        eq.setSelectedId(shownAdaptive ? 2 : 1, juce::dontSendNotification);
    }
    const auto &fx = live.decks[0].sound;
    wet.show(fx.wet);
    beats.setSelectedItemIndex(juce::roundToInt(std::log2(fx.beats)) + 4,
                               juce::dontSendNotification);
    for (std::size_t i = 0; i < choices.size(); ++i)
        choices[i].setToggleState(static_cast<std::size_t>(fx.effect) == i,
                                  juce::dontSendNotification);
    for (std::size_t i = 0; i < 2; ++i)
    {
        latch[i].setToggleState(live.decks[i].locked || live.decks[i].paddleUp,
                                juce::dontSendNotification);
        hold[i].setToggleState(live.decks[i].held || live.decks[i].paddleDown,
                               juce::dontSendNotification);
    }
}
void EffectBar::paint(juce::Graphics &g)
{
    g.fillAll(style::kPanel);
    g.setColour(style::kRule);
    g.fillRect(0, 0, getWidth(), 1);
    g.fillRect(0, getHeight() - 1, getWidth(), 1);
}
void EffectBar::resized()
{
    auto r = getLocalBounds().reduced(8, 2);
    const auto width = std::min(r.getWidth(), std::clamp(getWidth() * 7 / 10, 944, 1170));
    r = r.withSizeKeepingCentre(std::min(r.getWidth(), width + 44), std::min(40, r.getHeight()));
    eq.setBounds(r.removeFromLeft(136).reduced(0, 4));
    r.removeFromLeft(8);
    const int w = std::clamp(width / 14, 54, 82);
    hold[0].setBounds(r.removeFromLeft(w).reduced(1, 0));
    latch[0].setBounds(r.removeFromLeft(w).reduced(1, 0));
    hold[1].setBounds(r.removeFromRight(w).reduced(1, 0));
    latch[1].setBounds(r.removeFromRight(w).reduced(1, 0));
    r.removeFromRight(getWidth() <= 960 ? 8 : 12);
    section.setBounds(r.removeFromLeft(24));
    if (width < 1000)
    {
        auto compactWet = r.removeFromRight(96);
        wetLabel.setJustificationType(juce::Justification::centred);
        wetLabel.setBounds(compactWet.removeFromTop(15));
        wet.setBounds(compactWet);
    }
    else
    {
        wetLabel.setJustificationType(juce::Justification::centredRight);
        wet.setBounds(r.removeFromRight(std::clamp(width / 10, 72, 112) + 32));
        wetLabel.setBounds(r.removeFromRight(53));
    }
    beats.setBounds(r.removeFromRight(std::clamp(width / 11, 96, 106)).reduced(3, 4));
    for (std::size_t i = 0; i < choices.size(); ++i)
        choices[i].setBounds(
            r.removeFromLeft(r.getWidth() / static_cast<int>(choices.size() - i)).reduced(1, 0));
}
} // namespace dj::ui
