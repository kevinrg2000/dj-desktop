#include "features/grid/GridPanel.h"

#include "app/GridStudio.h"
#include "app/Text.h"
#include "ui/TempoText.h"

#include <cmath>
#include <optional>

namespace dj::ui
{
namespace
{
void caption(juce::TextButton &button, const juce::String &text)
{
    if (button.getButtonText() == text)
        return;
    button.setButtonText(text);
    button.setTitle(text);
}

auto canEdit(const app::GridEdit &edit) -> bool { return edit.available && !edit.saving; }

auto nudgeFrames(unsigned rate) -> std::int64_t
{
    return std::llround(static_cast<double>(rate) * 0.01);
}
} // namespace

void GridPanel::show(juce::Label &label, const juce::String &text)
{
    if (label.getText() == text)
        return;
    label.setText(text, juce::dontSendNotification);
    label.setTooltip(text);
}

GridPanel::GridPanel(app::GridStudio &model) : studio(model), detail(model)
{
    setComponentID("grid-panel");
    setTitle(tr("Rejilla de tempo"));
    setOpaque(true);
    setLookAndFeel(&look);
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    configureControls();

    collapse.onClick = [this]
    {
        if (onCollapse)
            onCollapse();
    };
    bindTempo();
    bindActions();
    update();
}

void GridPanel::bindTempo()
{
    bpm.onTextChange = [this] { acceptBpm(); };
    bpm.onReturnKey = [this]
    {
        acceptBpm();
        if (!invalidBpm)
            syncBpm();
    };
    bpm.onFocusLost = [this]
    {
        acceptBpm();
        if (!invalidBpm)
            syncBpm();
    };
    bpm.onEscapeKey = [this]
    {
        syncBpm();
        update();
    };

    const auto adjust = [this](auto operation)
    {
        studio.setBpm(operation(studio.current().draft.bpm100));
        syncBpm();
        update();
    };
    minusBpm.onClick = [adjust] { adjust([](int value) { return value - 1; }); };
    plusBpm.onClick = [adjust] { adjust([](int value) { return value + 1; }); };
    half.onClick = [adjust] { adjust([](int value) { return (value + 1) / 2; }); };
    twice.onClick = [adjust] { adjust([](int value) { return value * 2; }); };
    tap.onClick = [this]
    {
        if (juce::ModifierKeys::getCurrentModifiers().isShiftDown())
        {
            const auto detected = studio.current().detectedBpm100;
            if (detected > 0)
                studio.setBpm(detected);
            else
                studio.reset();
            syncBpm();
        }
        else
        {
            studio.tap();
            if (studio.current().taps >= 4)
                syncBpm();
        }
        update();
    };
}

void GridPanel::bindActions()
{
    mark.onClick = [this]
    {
        studio.mark();
        update();
    };
    earlier.onClick = [this]
    {
        studio.nudge(-10);
        update();
    };
    later.onClick = [this]
    {
        studio.nudge(10);
        update();
    };
    clear.onClick = [this]
    {
        studio.clearMark();
        update();
    };
    back.onClick = [this] { detail.step(-1); };
    forward.onClick = [this] { detail.step(1); };
    go.onClick = [this]
    {
        if (const auto first = studio.current().draft.firstFrame)
            studio.seek(*first);
    };
    reset.onClick = [this]
    {
        studio.reset();
        syncBpm();
        update();
    };
    discard.onClick = [this]
    {
        studio.discard();
        syncBpm();
        update();
    };
    apply.onClick = [this]
    {
        if (!invalidBpm)
            studio.apply();
        update();
    };
}

GridPanel::~GridPanel() { setLookAndFeel(nullptr); }

void GridPanel::acceptBpm()
{
    const auto &edit = studio.current();
    if (!canEdit(edit) || inputDeck != studio.deck() || inputGeneration != edit.generation)
        return;
    const auto raw = bpm.getText();
    const auto parsed = parseBpm(raw);
    invalidBpm = !parsed && (raw.isNotEmpty() || displayedBpm != 0);
    if (parsed && *parsed != edit.draft.bpm100)
    {
        studio.setBpm(*parsed);
        displayedBpm = studio.current().draft.bpm100;
    }
    update();
}

void GridPanel::syncBpm()
{
    const auto &edit = studio.current();
    inputDeck = studio.deck();
    inputGeneration = edit.generation;
    displayedBpm = edit.draft.bpm100;
    invalidBpm = false;
    bpm.setText(tempoText(displayedBpm), false);
}

void GridPanel::update()
{
    const auto &edit = studio.current();
    if (inputDeck != studio.deck() || inputGeneration != edit.generation ||
        displayedBpm != edit.draft.bpm100 || (!edit.available && invalidBpm))
        syncBpm();
    refreshHeading(edit);
    refreshTempo(edit);
    refreshAnchor(edit);
    refreshActions(edit);
    detail.update();
}

void GridPanel::refreshTempo(const app::GridEdit &edit)
{
    const auto value = edit.draft.bpm100;
    const auto editable = canEdit(edit);
    const auto adjustable = editable && value >= grid::kMinBpm100;
    bpm.setEnabled(editable);
    minusBpm.setEnabled(adjustable && value > grid::kMinBpm100);
    plusBpm.setEnabled(adjustable && value < grid::kMaxBpm100);
    half.setEnabled(adjustable && value >= grid::kMinBpm100 * 2);
    twice.setEnabled(adjustable && value <= grid::kMaxBpm100 / 2);
    tap.setEnabled(editable);
    caption(tap,
            edit.taps >= 4 ? tr("Tap · Listo") : tr("Tap · ") + juce::String(edit.taps) + "/4");
    show(estimate, edit.detectedBpm100 > 0
                       ? tr("Estimación · ") + tempoText(edit.detectedBpm100) + " BPM"
                       : tr("Sin estimación fiable"));
    const auto hint = invalidBpm ? tr("Usa de 30 a 300 BPM y hasta dos decimales.")
                                 : tr("30–300 BPM · Hasta dos decimales");
    show(tempoHint, hint);
    bpm.setDescription(hint);
    tempoHint.setColour(juce::Label::textColourId, invalidBpm ? style::kDanger : style::kSecondary);
    bpm.setColour(juce::TextEditor::outlineColourId, invalidBpm ? style::kDanger : style::kRule);
}

void GridPanel::refreshAnchor(const app::GridEdit &edit)
{
    const auto first = edit.draft.firstFrame;
    const auto marked = first.has_value() && edit.rate != 0;
    const auto known = edit.draft.bpm100 >= grid::kMinBpm100 && !invalidBpm;
    const auto editable = canEdit(edit);
    const auto delta = nudgeFrames(edit.rate);
    mark.setEnabled(editable && known && edit.position < edit.frames);
    earlier.setEnabled(editable && marked && delta > 0 && *first >= delta);
    later.setEnabled(editable && marked && delta > 0 && *first < edit.frames - delta);
    clear.setEnabled(editable && marked);
    go.setEnabled(editable && marked);
    show(anchorValue, marked ? clock(static_cast<double>(*first) / edit.rate) : tr("Sin ancla"));
    show(anchorHint, !edit.available ? tr("Carga una pista para editar su rejilla.")
                     : !known ? tr("Introduce los BPM o usa Tap antes de marcar el primer tiempo.")
                     : !marked && edit.estimated().firstFrame
                         ? tr("Marca quitada. Restaurar análisis recupera la estimación.")
                     : !marked && edit.waveform && edit.waveform->pulseAtTempo(edit.draft.bpm100)
                         ? tr("Pulso estimado. Pulsa «Marcar aquí» en el primer tiempo.")
                     : !marked ? tr("Sitúa el cabezal en el primer tiempo y pulsa «Marcar aquí».")
                     : first == edit.estimated().firstFrame
                         ? tr("Primer tiempo estimado. Revisa la marca y ajusta con ±10 ms.")
                         : tr("Marca manual. Ajustarla no desplaza el cabezal."));
}

void GridPanel::refreshActions(const app::GridEdit &edit)
{
    const auto letter = style::deckLetter(studio.deck());
    const auto seekable = canEdit(edit) && edit.rate > 0 && edit.frames > 0;
    const auto editable = canEdit(edit);
    back.setEnabled(seekable && edit.position > 0);
    forward.setEnabled(seekable && edit.position < edit.frames);
    reset.setEnabled(editable && (invalidBpm || edit.draft != edit.estimated() ||
                                  (edit.corrected && !edit.resetting)));
    discard.setEnabled(editable && (edit.dirty || invalidBpm));
    apply.setEnabled(editable && (edit.dirty || edit.temporary) && !invalidBpm);
    const auto fill = style::deckColour(studio.deck(), colours);
    apply.setColour(juce::TextButton::buttonColourId, fill);
    apply.setColour(juce::TextButton::textColourOffId, style::textOnDeckColour(fill));
    caption(apply, edit.catalogued ? tr("Guardar en biblioteca") : tr("Aplicar solo a ") + letter);
    show(detailTitle, tr("Detalle ") + letter);
    show(position, seekable ? clock(static_cast<double>(edit.position) / edit.rate) : tr("—"));
    position.setColour(juce::Label::textColourId, style::deckText(studio.deck(), colours));
    show(scopeHint,
         !edit.available  ? juce::String{}
         : edit.temporary ? tr("Pulsa Guardar en biblioteca para conservar este ajuste temporal.")
         : edit.catalogued
             ? tr("La corrección se conserva al volver a cargar esta pista.")
             : tr("El ajuste se conserva en el deck hasta sustituir o recargar la pista."));
    show(notice, edit.notice);
}

auto GridPanel::keyPressed(const juce::KeyPress &key) -> bool
{
    if (!key.isKeyCode(juce::KeyPress::escapeKey) || !onCollapse)
        return false;
    onCollapse();
    return true;
}
} // namespace dj::ui
