#include "features/grid/GridPanel.h"

#include "app/GridStudio.h"
#include "app/Text.h"

namespace dj::ui
{
namespace
{
constexpr int kInset = 12;
constexpr int kGap = 6;
constexpr int kHeading = 42;
constexpr int kFields = 110;
constexpr int kDetailHead = 42;
constexpr int kActions = 52;
constexpr int kFooter = 28;
constexpr int kButton = 32;

void place(juce::Component &control, juce::Rectangle<int> &row, int width)
{
    control.setBounds(row.removeFromLeft(width).withSizeKeepingCentre(width, kButton));
    row.removeFromLeft(kGap);
}

void placeRight(juce::Component &control, juce::Rectangle<int> &row, int width)
{
    control.setBounds(row.removeFromRight(width).withSizeKeepingCentre(width, kButton));
    row.removeFromRight(kGap);
}
} // namespace

void GridPanel::refreshHeading(const app::GridEdit &edit)
{
    const auto letter = style::deckLetter(studio.deck());
    const auto ink = style::deckText(studio.deck(), colours);
    track.setColour(juce::Label::textColourId, ink);
    mark.setColour(juce::TextButton::textColourOffId, ink);
    const auto name = letter + " · " + (edit.name.isEmpty() ? tr("Deck vacío") : edit.name);
    if (track.getText() != name)
    {
        show(track, name);
        layoutHeading(getLocalBounds().removeFromTop(kHeading));
    }
    show(scope, !edit.available   ? juce::String{}
                : edit.catalogued ? tr("Biblioteca")
                                  : tr("Temporal"));
    show(state, !edit.available   ? tr("Carga una pista")
                : edit.saving     ? tr("Guardando…")
                : edit.dirty      ? tr("Sin aplicar")
                : edit.temporary  ? tr("Ajuste temporal")
                : !edit.corrected ? tr("Análisis original")
                : edit.catalogued ? tr("Guardado en biblioteca")
                                  : tr("Aplicado a ") + letter);
}

void GridPanel::configureControls()
{
    const auto label = [this](juce::Label &item, const char *text, const juce::Font &font,
                              juce::Colour ink, bool right = false)
    {
        style::describeLabel(item, font, ink,
                             right ? juce::Justification::centredRight
                                   : juce::Justification::centredLeft);
        item.setText(tr(text), juce::dontSendNotification);
        addAndMakeVisible(item);
    };
    const auto titleFont = style::font(16.0F, true);
    const auto hintFont = style::font(13.0F);
    const auto number = style::numberFont(15.0F);
    label(heading, "Rejilla de tempo", style::font(19.0F, true), style::kText);
    label(track, "", titleFont, style::kDeckA);
    label(scope, "", hintFont, style::kSecondary);
    label(state, "", hintFont, style::kFocus, true);
    label(tempoTitle, "Tempo de la pista", titleFont, style::kText);
    label(estimate, "", hintFont, style::kSecondary, true);
    label(tempoHint, "", hintFont, style::kSecondary);
    label(anchorTitle, "Primer tiempo del compás", titleFont, style::kText);
    label(anchorValue, "", number, style::kFocus, true);
    label(anchorHint, "", hintFont, style::kSecondary);
    label(detailTitle, "", titleFont, style::kText);
    label(detailHint, "Arrastra la onda para colocar el cabezal · Ventana de 2 s", hintFont,
          style::kSecondary);
    label(position, "", number, style::kDeckA, true);
    label(scopeHint, "", hintFont, style::kSecondary);
    label(sync, "Sync iguala el tempo una vez. No alinea los tiempos ni la fase.", hintFont,
          style::kSecondary);
    label(notice, "", hintFont, style::kFocus, true);
    tempoHint.setComponentID("grid-tempo-hint");
    notice.setComponentID("grid-status");
    configureButtons();
}

void GridPanel::configureButtons()
{
    bpm.setComponentID("grid-bpm");
    bpm.setTitle(tr("Tempo de la pista en BPM"));
    bpm.setJustification(juce::Justification::centred);
    bpm.setSelectAllWhenFocused(true);
    bpm.setFont(style::numberFont(18.0F));
    bpm.setTextToShowWhenEmpty(tr("BPM"), style::kScale);
    bpm.setColour(juce::TextEditor::backgroundColourId, style::kWell);
    bpm.setColour(juce::TextEditor::textColourId, style::kText);
    bpm.setColour(juce::TextEditor::focusedOutlineColourId, style::kFocus);
    addAndMakeVisible(bpm);
    addAndMakeVisible(detail);

    const auto button = [this](juce::TextButton &item, const char *id, int order, const char *text,
                               const char *voice)
    {
        item.setComponentID(id);
        item.setExplicitFocusOrder(order);
        item.setButtonText(tr(text));
        style::describeButton(item, tr(voice));
        item.setTooltip(tr(voice));
        addAndMakeVisible(item);
    };
    button(collapse, "grid-collapse", 1, "Plegar", "Plegar la rejilla de tempo");
    button(minusBpm, "grid-minus-bpm", 2, "−", "Restar 0,01 BPM");
    bpm.setExplicitFocusOrder(3);
    button(plusBpm, "grid-plus-bpm", 4, "+", "Sumar 0,01 BPM");
    button(half, "grid-half", 5, "½", "Dividir BPM entre dos");
    button(twice, "grid-double", 6, "×2", "Duplicar BPM");
    button(tap, "grid-tap", 7, "Tap · 0/4", "Tap para estimar el tempo");
    tap.setDescription(
        tr("Pulsa cuatro veces a ritmo estable. Mayús y Tap recuperan la estimación."));
    tap.setTooltip(tap.getDescription());
    button(mark, "grid-mark", 8, "Marcar aquí", "Marcar el primer tiempo en el cabezal");
    button(earlier, "grid-earlier", 9, "−10 ms", "Mover el primer tiempo 10 milisegundos antes");
    button(later, "grid-later", 10, "+10 ms", "Mover el primer tiempo 10 milisegundos después");
    button(clear, "grid-clear", 11, "Quitar marca", "Quitar la marca del primer tiempo");
    button(back, "grid-back", 12, "‹", "Retroceder 1 milisegundo");
    button(forward, "grid-forward", 13, "›", "Avanzar 1 milisegundo");
    button(go, "grid-go", 14, "Ir a la marca", "Ir a la marca del primer tiempo");
    detail.setExplicitFocusOrder(15);
    button(reset, "grid-reset", 16, "Restaurar análisis", "Restaurar análisis en el borrador");
    button(discard, "grid-discard", 17, "Descartar", "Descartar el borrador");
    button(apply, "grid-apply", 18, "Aplicar", "Aplicar los cambios de la rejilla");
    apply.setColour(juce::TextButton::textColourOffId, style::kWell);
}

void GridPanel::paint(juce::Graphics &graphics)
{
    graphics.fillAll(style::kWell);
    graphics.setColour(style::kDeck);
    graphics.fillRect(0, kHeading, getWidth(), kFields);
    graphics.setColour(style::kRule);
    for (int y :
         {0, kHeading, kHeading + kFields, getHeight() - kFooter - kActions, getHeight() - kFooter})
        graphics.drawHorizontalLine(y, 0.0F, static_cast<float>(getWidth()));
    graphics.drawVerticalLine(getWidth() / 2, static_cast<float>(kHeading),
                              static_cast<float>(kHeading + kFields));
}

void GridPanel::resized()
{
    auto area = getLocalBounds();
    layoutHeading(area.removeFromTop(kHeading));

    auto fields = area.removeFromTop(kFields);
    layoutTempo(fields.removeFromLeft(fields.getWidth() / 2).reduced(kInset, 8));
    layoutAnchor(fields.reduced(kInset, 8));

    auto footer = area.removeFromBottom(kFooter).reduced(kInset, 0);
    sync.setBounds(footer.removeFromLeft(footer.getWidth() / 2));
    notice.setBounds(footer.reduced(kGap, 0));
    layoutActions(area.removeFromBottom(kActions).reduced(kInset, 0));
    layoutDetail(area.reduced(kInset, 0));
}

void GridPanel::layoutHeading(juce::Rectangle<int> row)
{
    row.reduce(kInset, 0);
    heading.setBounds(row.removeFromLeft(150));
    placeRight(collapse, row, 82);
    state.setBounds(row.removeFromRight(162));
    row.removeFromRight(kGap);
    const auto naturalWidth =
        juce::GlyphArrangement::getStringWidthInt(track.getFont(), track.getText());
    const auto room = std::max(0, row.getWidth() - 70 - kGap);
    track.setBounds(row.removeFromLeft(std::min(naturalWidth + kGap, room)));
    row.removeFromLeft(kGap);
    scope.setBounds(row.removeFromLeft(70));
}

void GridPanel::layoutTempo(juce::Rectangle<int> area)
{
    auto headings = area.removeFromTop(25);
    tempoTitle.setBounds(headings.removeFromLeft(150));
    estimate.setBounds(headings);
    auto row = area.removeFromTop(39);
    place(minusBpm, row, 32);
    place(bpm, row, 92);
    place(plusBpm, row, 32);
    place(half, row, 32);
    place(twice, row, 38);
    place(tap, row, 78);
    tempoHint.setBounds(area.removeFromTop(24));
}

void GridPanel::layoutAnchor(juce::Rectangle<int> area)
{
    auto headings = area.removeFromTop(25);
    anchorTitle.setBounds(headings.removeFromLeft(240));
    anchorValue.setBounds(headings);
    auto row = area.removeFromTop(39);
    place(mark, row, 114);
    place(earlier, row, 64);
    place(later, row, 64);
    place(clear, row, 96);
    anchorHint.setBounds(area.removeFromTop(24));
}

void GridPanel::layoutDetail(juce::Rectangle<int> area)
{
    auto row = area.removeFromTop(kDetailHead);
    placeRight(go, row, 110);
    placeRight(forward, row, 32);
    position.setBounds(row.removeFromRight(88).reduced(kGap, 0));
    placeRight(back, row, 32);
    detailTitle.setBounds(row.removeFromLeft(76));
    detailHint.setBounds(row);
    detail.setBounds(area);
}

void GridPanel::layoutActions(juce::Rectangle<int> row)
{
    placeRight(apply, row, 166);
    placeRight(discard, row, 92);
    placeRight(reset, row, 132);
    scopeHint.setBounds(row);
}
} // namespace dj::ui
