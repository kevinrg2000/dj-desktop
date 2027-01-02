#include "ui/DeckPads.h"

#include "app/LiveControls.h"
#include "app/Text.h"

#include <algorithm>
#include <cmath>

namespace dj::ui
{
namespace
{
auto percent(double value) -> juce::String
{
    const auto rounded = std::round(value * 100.0) / 100.0;
    return (rounded > 0.0 ? juce::String("+") : juce::String{}) +
           juce::String(rounded == 0.0 ? 0.0 : rounded, 2).replaceCharacter('.', ',') + " %";
}

auto basePercent(const app::DeckControls &state, double position) -> double
{
    const auto extent = app::LiveControls::kRanges[static_cast<std::size_t>(state.range)];
    return (position * 2.0 - 1.0) * extent * 100.0;
}
} // namespace

void DeckPads::PitchReadout::paintButton(juce::Graphics &g, bool hovered, bool down)
{
    if (hovered || down)
    {
        g.setColour(style::kPanel);
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 3.F);
    }
    g.setColour(findColour(juce::TextButton::textColourOffId));
    g.setFont(style::numberFont(12.F));
    g.drawFittedText(getButtonText(), getLocalBounds(), juce::Justification::centred, 1);
    if (hasKeyboardFocus(false))
        style::drawFocus(g, getLocalBounds().toFloat());
}

void DeckPads::FinePitchPanel::paint(juce::Graphics &g)
{
    const auto bounds = getLocalBounds().toFloat().reduced(.5F);
    g.setColour(style::kDeck);
    g.fillRoundedRectangle(bounds, 5.F);
    g.setColour(style::kRail);
    g.drawRoundedRectangle(bounds, 5.F, 1.F);
}

DeckPads::PitchSlider::PitchSlider(DeckPads &pads)
    : CabinSlider(tr("Ajuste de tempo") + " " + style::deckLetter(pads.deck),
                  juce::Slider::LinearVertical, pads.accent),
      owner(pads)
{
}

void DeckPads::PitchSlider::mouseDown(const juce::MouseEvent &event)
{
    dragging = isEnabled() && event.mods.isLeftButtonDown() && !event.mods.isPopupMenu() &&
               event.getNumberOfClicks() == 1;
    if (!dragging)
        return;
    const auto &state = owner.controls.decks[static_cast<std::size_t>(owner.deck)];
    origin = lastPitch = state.pitch;
    generation = state.generation;
    range = state.range;
    distancePerPoint = state.finePitchDistance();
    precise = event.mods.isAltDown();
}

void DeckPads::PitchSlider::mouseDrag(const juce::MouseEvent &event)
{
    if (!dragging)
        return;
    const auto &state = owner.controls.decks[static_cast<std::size_t>(owner.deck)];
    if (!isEnabled() || generation != state.generation || range != state.range ||
        state.pitch != lastPitch || distancePerPoint != state.finePitchDistance())
    {
        dragging = false;
        return;
    }

    // Compute from the press, so coalesced events and retracing a drag give the same BPM.
    constexpr double kFinePoints = 32.;
    constexpr double kTravel = 160.;
    const double points = -static_cast<double>(event.getDistanceFromDragStartY());
    const double beyond = precise ? 0. : std::max(0., std::abs(points) - kFinePoints) / kTravel;
    const auto position =
        origin + points * distancePerPoint + std::copysign(beyond * beyond, points);
    setValue(std::abs(position - .5) < 1.e-12 ? .5 : std::clamp(position, 0., 1.),
             juce::sendNotificationSync);
    lastPitch = state.pitch;
}

void DeckPads::PitchSlider::mouseUp(const juce::MouseEvent &) { dragging = false; }

void DeckPads::PitchSlider::focusLost(FocusChangeType cause)
{
    dragging = false;
    CabinSlider::focusLost(cause);
}

void DeckPads::configureFinePitch()
{
    pitch.setComponentID("pitch");
    pitch.setRange(0.0, 1.0);
    pitch.setDoubleClickReturnValue(true, .5);
    pitch.onValueChange = [this]
    {
        controls.movePitch(deck, pitch.getValue());
        refreshFinePitch();
    };
    pitch.textFromValueFunction = [this](double value)
    { return percent(basePercent(controls.decks[static_cast<std::size_t>(deck)], value)); };
    pitch.setTooltip(
        tr("Ajuste de tempo. Opción o Alt + flecha arriba o abajo ajusta 0,01 puntos."));
    pitchValue.setComponentID("pitch-fine-open");
    style::describeButton(pitchValue, tr("Ajuste fino del tempo"), style::kDeck);
    pitchValue.setTooltip(
        tr("Abre el ajuste fino. El porcentaje incluye la variación temporal del bend."));
    pitchValue.onClick = [this] { showFinePitch(!finePitch.isVisible()); };
    pitch.addKeyListener(this);
    pitchValue.addKeyListener(this);

    finePitch.setComponentID("pitch-fine-panel");
    finePitch.setTitle(tr("Ajuste fino del tempo"));
    finePitch.setAlwaysOnTop(true);
    const auto wire = [&](CabinButton &button, const char *id, const juce::String &title,
                          const juce::String &text)
    {
        button.setComponentID(id);
        style::describeButton(button, title);
        button.setButtonText(text);
        button.addKeyListener(this);
        finePitch.addAndMakeVisible(button);
    };
    wire(fineDown, "pitch-fine-down", tr("Bajar el tempo 0,01 puntos"), tr("−0,01 %"));
    wire(fineUp, "pitch-fine-up", tr("Subir el tempo 0,01 puntos"), tr("+0,01 %"));
    wire(fineCenter, "pitch-fine-center", tr("Centrar el fader de tempo"), tr("Centrar"));
    fineDown.setRepeatSpeed(340, 80);
    fineUp.setRepeatSpeed(340, 80);
    fineDown.onClick = [this]
    {
        controls.nudgePitch(deck, -1);
        refreshFinePitch();
    };
    fineUp.onClick = [this]
    {
        controls.nudgePitch(deck, 1);
        refreshFinePitch();
    };
    fineCenter.onClick = [this]
    {
        controls.centerPitch(deck);
        refreshFinePitch();
    };
    fineValue.setComponentID("pitch-fine-base");
    style::describeLabel(fineValue, style::numberFont(13.F), style::kText,
                         juce::Justification::centred);
    fineValue.setTooltip(
        tr("Posición del fader de tempo. El bend temporal no modifica este valor."));
    finePitch.addAndMakeVisible(fineValue);
    addChildComponent(finePitch);
}

void DeckPads::refreshFinePitch()
{
    const auto &state = controls.decks[static_cast<std::size_t>(deck)];
    const auto visible = percent((static_cast<double>(state.speed()) - 1.0) * 100.0);
    if (pitchValue.getButtonText() != visible)
    {
        pitchValue.setButtonText(visible);
        pitchValue.setTitle(tr("Ajuste fino del tempo") + " " + style::deckLetter(deck) +
                            tr(" · ") + visible);
    }
    if (finePitch.isVisible())
        fineValue.setText(percent(basePercent(state, state.pitch)), juce::dontSendNotification);
    pitch.setValue(state.pitch, juce::dontSendNotification);
}

void DeckPads::layoutFinePitch()
{
    const auto available =
        deck == audio::Deck::a ? bankDivider.getX() : getWidth() - bankDivider.getRight();
    const auto width = std::clamp(available - 2, 0, 228);
    const auto x = std::clamp(pitchValue.getX(), 0, std::max(0, getWidth() - width));
    finePitch.setBounds(x, pitchValue.getBottom() + 2, width, 70);
    auto area = finePitch.getLocalBounds().reduced(5);
    auto row = area.removeFromTop(31);
    const auto buttonWidth = std::min(70, row.getWidth() / 3);
    fineDown.setBounds(row.removeFromLeft(buttonWidth));
    fineUp.setBounds(row.removeFromRight(buttonWidth));
    fineValue.setBounds(row);
    fineCenter.setBounds(area.withSizeKeepingCentre(94, area.getHeight()));
}

void DeckPads::showFinePitch(bool open)
{
    finePitch.setVisible(open);
    refreshFinePitch();
    auto &target = open ? static_cast<juce::Component &>(fineDown)
                        : static_cast<juce::Component &>(pitchValue);
    if (target.isShowing())
        target.grabKeyboardFocus();
}

auto DeckPads::keyPressed(const juce::KeyPress &key, juce::Component *origin) -> bool
{
    const auto code = key.getKeyCode();
    if (code == juce::KeyPress::escapeKey && finePitch.isVisible())
    {
        showFinePitch(false);
        return true;
    }
    if (origin == &pitchValue &&
        (code == juce::KeyPress::returnKey || code == juce::KeyPress::spaceKey))
    {
        showFinePitch(!finePitch.isVisible());
        return true;
    }
    const auto alt = key.getModifiers().isAltDown();
    const auto step =
        code == juce::KeyPress::upKey || (!alt && code == juce::KeyPress::rightKey)    ? 1
        : code == juce::KeyPress::downKey || (!alt && code == juce::KeyPress::leftKey) ? -1
                                                                                       : 0;
    if (step == 0)
        return false;
    if (alt)
        controls.nudgePitch(deck, step);
    else if (origin == &pitch)
        controls.stepPitch(deck, step);
    else
        return false;
    refreshFinePitch();
    return true;
}
} // namespace dj::ui
