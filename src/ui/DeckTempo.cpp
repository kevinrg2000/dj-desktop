#include "ui/DeckView.h"

#include "app/LiveControls.h"
#include "app/Session.h"
#include "app/Text.h"
#include "ui/TempoText.h"

#include <algorithm>
#include <cmath>

namespace dj::ui
{
namespace
{
void showTempo(juce::Label &value, juce::Label &unit, const juce::String &bpm,
               const app::DeckControls *sync, audio::Deck deck)
{
    const auto phase = sync && sync->phaseSynced;
    const auto following = sync && sync->following;
    const auto correcting = following && sync->correcting;
    const auto ratio = sync ? sync->syncRatio : 1.0;
    const auto full = !sync        ? tr("BPM")
                      : correcting ? tr("Ajustando")
                      : phase      ? (following ? tr("Fase") : tr("BPM · Fase"))
                                   : tr("Solo BPM");
    const auto compact = correcting ? tr("Ajuste") : phase ? tr("Fase") : tr("BPM");
    const auto multiplier = ratio < 1.0 ? tr(" ÷2") : ratio > 1.0 ? tr(" ×2") : juce::String{};
    auto caption = full + multiplier;
    const auto available = unit.getWidth() - unit.getBorderSize().getLeftAndRight();
    const auto required = juce::GlyphArrangement::getStringWidthInt(unit.getFont(), caption);
    if (required > available || (ratio != 1.0 && unit.getWidth() <= 63))
        caption = compact + multiplier;
    auto description = bpm + " " + full;
    if (ratio != 1.0)
    {
        const auto reference = deck == audio::Deck::a ? audio::Deck::b : audio::Deck::a;
        description +=
            (ratio < 1.0 ? tr(" · Mitad del tempo del deck") : tr(" · Doble del tempo del deck")) +
            " " + style::deckLetter(reference);
    }
    value.setText(bpm, juce::dontSendNotification);
    value.setTitle(description);
    value.setTooltip(description);
    value.setDescription(description);
    unit.setText(caption, juce::dontSendNotification);
    unit.setTitle(description);
    unit.setTooltip(description);
}

} // namespace

void DeckView::configureTempo()
{
    style::describeLabel(tempo, style::font(24.0F, true), style::kText,
                         juce::Justification::centredRight);
    tempo.setComponentID("tempo-value");
    tempo.setInterceptsMouseClicks(true, false);
    tempo.setMouseClickGrabsKeyboardFocus(true);
    style::describeLabel(tempoUnit, style::font(12.0F), style::kSecondary,
                         juce::Justification::centredRight);
    tempoUnit.setText(tr("BPM"), juce::dontSendNotification);
    tempoUnit.setComponentID("tempo-unit");
    tempoUnit.setMinimumHorizontalScale(.78F);
    tempoUnit.setAccessible(false);
    tempoUnit.setInterceptsMouseClicks(true, false);

    tempoEditor.setComponentID("tempo-editor");
    tempoEditor.setTitle(tr("Editar BPM efectivos"));
    tempoEditor.setDescription(
        tr("Coma o punto. Flechas ajustan 0,01 BPM. Intro aplica y Escape cancela."));
    tempoEditor.setColour(juce::TextEditor::backgroundColourId, style::kPanel);
    tempoEditor.setColour(juce::TextEditor::textColourId, style::kText);
    tempoEditor.setColour(juce::TextEditor::outlineColourId, style::kRail);
    tempoEditor.setFont(style::numberFont(13.F));
    tempoEditor.setJustification(juce::Justification::centredRight);
    tempoEditor.setIndents(3, 0);
    tempoEditor.setAlwaysOnTop(true);
    addChildComponent(tempoEditor);
}

void DeckView::updateTempo(bool connected)
{
    const auto &performance = live.decks[static_cast<std::size_t>(deck)];
    const auto effective = performance.effectiveTempo();
    const auto available = hasTrack && std::isfinite(effective) && effective > 0.0;
    tempoEditable = connected && available;
    if (!tempoEditable || shownGeneration != tempoEditGeneration)
        closeTempoEditor(false);
    tempo.setWantsKeyboardFocus(tempoEditable);
    const auto bpm = available ? juce::String(effective, 2) : tr("—");
    const auto synced = hasTrack && (performance.sync || performance.following);
    showTempo(tempo, tempoUnit, bpm, synced ? &performance : nullptr, deck);
    if (tempoEditable)
        tempo.setTooltip(tempo.getTooltip() + tr(" · F2 o doble clic para editar"));
}

auto DeckView::openTempoEditor() -> bool
{
    if (!tempoEditable || !shownGeneration || session.loadGeneration(deck) != shownGeneration)
        return false;
    tempoEditGeneration = shownGeneration;
    tempoEditor.setText(tempo.getText().replaceCharacter('.', ','), false);
    tempoEditor.setVisible(true);
    if (tempoEditor.isShowing())
        tempoEditor.grabKeyboardFocus();
    tempoEditor.selectAll();
    return true;
}

void DeckView::closeTempoEditor(bool restoreFocus)
{
    if (!tempoEditGeneration)
        return;
    tempoEditGeneration = 0;
    tempoEditor.setVisible(false);
    if (restoreFocus && tempoEditable && tempo.isShowing())
        tempo.grabKeyboardFocus();
}

void DeckView::confirmTempo()
{
    if (!tempoEditGeneration)
        return;
    if (session.loadGeneration(deck) != tempoEditGeneration)
        return closeTempoEditor(false);
    const auto bpm = parseBpm(tempoEditor.getText());
    if (!bpm)
        return live.inform(
            tr("Escribe de 30 a 300 BPM con hasta dos decimales. Usa coma o punto."));
    if (live.setTargetBpm(deck, tempoEditGeneration, *bpm))
    {
        closeTempoEditor(true);
        updateTempo(true);
    }
}

void DeckView::stepTempoDraft(int cents)
{
    if (const auto bpm = parseBpm(tempoEditor.getText()))
    {
        const auto next = std::clamp(*bpm + cents, grid::kMinBpm100, grid::kMaxBpm100);
        tempoEditor.setText(tempoText(next), false);
        tempoEditor.selectAll();
    }
}

auto DeckView::TempoLabel::keyPressed(const juce::KeyPress &key) -> bool
{
    if (key.isKeyCode(juce::KeyPress::F2Key))
        return view.openTempoEditor();
    return juce::Label::keyPressed(key);
}

void DeckView::TempoLabel::mouseDoubleClick(const juce::MouseEvent &event)
{
    if (event.mods.isLeftButtonDown() && !event.mods.isPopupMenu())
        view.openTempoEditor();
}

void DeckView::TempoLabel::paintOverChildren(juce::Graphics &graphics)
{
    if (hasKeyboardFocus(false))
        style::drawFocus(graphics, getLocalBounds().toFloat());
}

auto DeckView::TempoEditor::keyPressed(const juce::KeyPress &key) -> bool
{
    if (key.isKeyCode(juce::KeyPress::escapeKey))
        view.closeTempoEditor(true);
    else if (key.isKeyCode(juce::KeyPress::returnKey))
        view.confirmTempo();
    else if (key.isKeyCode(juce::KeyPress::upKey))
        view.stepTempoDraft(1);
    else if (key.isKeyCode(juce::KeyPress::downKey))
        view.stepTempoDraft(-1);
    else if (key.isKeyCode(juce::KeyPress::tabKey))
        return false;
    else
        juce::TextEditor::keyPressed(key);
    return true;
}

void DeckView::TempoEditor::focusLost(FocusChangeType cause)
{
    juce::TextEditor::focusLost(cause);
    view.closeTempoEditor(false);
}
} // namespace dj::ui
