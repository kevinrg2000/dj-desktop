#include "ui/DeckPads.h"

#include "app/LiveControls.h"
#include "app/Text.h"

#include <algorithm>
#include <cmath>

namespace dj::ui
{
namespace
{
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

constexpr std::array kRollLabels{"1/32", "1/16", "1/8", "1/4", "1/2", "1", "2", "4"};
constexpr std::array kRollDescriptions{"un treintaidosavo de tiempo",
                                       "un dieciseisavo de tiempo",
                                       "un octavo de tiempo",
                                       "un cuarto de tiempo",
                                       "medio tiempo",
                                       "un tiempo",
                                       "dos tiempos",
                                       "cuatro tiempos"};

auto rollAvailability(const app::DeckControls &state, bool hasTrack,
                      const audio::DeckSnapshot &snapshot) -> juce::String
{
    if (!hasTrack || !state.trackReady || state.generation != snapshot.loadGeneration)
        return snapshot.state == audio::State::empty ? tr("Carga una pista para usar Roll.")
                                                     : tr("Espera a que termine la carga.");
    if (!state.performanceGrid().bpm100)
        return tr("Falta el BPM. Usa Rejilla o Tap.");
    if (snapshot.state != audio::State::playing || !snapshot.playRequested || state.audition)
        return tr("Inicia la reproducción para usar Roll.");
    return {};
}
} // namespace

void DeckPads::ActionButton::updateHighlight(const DeckPads &parent)
{
    const auto fill =
        solidHighlight ? parent.accent : style::kPanel.interpolatedWith(parent.accent, 0.16F);
    setColour(juce::TextButton::buttonOnColourId, fill);
    const auto ink = solidHighlight ? style::textOnDeckColour(fill) : style::kText;
    setColour(juce::TextButton::textColourOnId, ink);
}

void DeckPads::ActionButton::showSelected(bool active, const DeckPads &parent, bool solid)
{
    if (solidHighlight != solid)
    {
        solidHighlight = solid;
        updateHighlight(parent);
    }
    setToggleState(active, juce::dontSendNotification);
}

void DeckPads::ActionButton::showCueDetails(const juce::String &title, const library::FileCue *cue)
{
    setTitle(title);
    if (!cue)
    {
        setDescription({});
        setTooltip(title);
        showCueColour({});
        return;
    }
    auto details = tr("Archivo") + tr(" · ") + app::transitionTime(cue->seconds);
    if (!cue->name.empty())
        details += tr(" · ") +
                   juce::String::fromUTF8(cue->name.data(), static_cast<int>(cue->name.size()));
    setDescription(details);
    setTooltip(title + tr(" · ") + details);
    showCueColour(cue->colour ? std::optional{juce::Colour{0xFF000000U | *cue->colour}}
                              : std::nullopt);
}

void DeckPads::ActionButton::showCueColour(std::optional<juce::Colour> colour)
{
    if (cueColour == colour)
        return;
    cueColour = colour;
    repaint();
}

void DeckPads::ActionButton::paintOverChildren(juce::Graphics &graphics)
{
    if (!cueColour || !isEnabled() || getWidth() < 26 || getHeight() < 14)
        return;
    const auto centre = getLocalBounds().toFloat().getCentre();
    const juce::Rectangle<float> swatch{centre.x - 12.F, centre.y - 4.5F, 4.F, 9.F};
    graphics.setColour(*cueColour);
    graphics.fillRoundedRectangle(swatch, 1.F);
    graphics.setColour(style::kText.withAlpha(0.45F));
    graphics.drawRoundedRectangle(swatch, 1.F, 0.6F);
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
    shift.showSelected(state.shift, *this);
    scratch.showSelected(state.scratch, *this);
    refreshSync(hasTrack, state);
    keyLock.showSelected(state.sound.keyLock, *this);
    cue.showSelected(state.audition, *this);
    loop.setToggleState(hasTrack && state.sound.loop, juce::dontSendNotification);
    showBank(state, hasTrack, snapshot);
    for (auto *control : std::array<juce::Component *, 6>{&jog, &cue, &loop, &half, &twice, &tap})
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
        pads[i].showSelected(enabled && state.activePad(i), *this, true);
        pads[i].setEnabled(enabled);
    }
}

void DeckPads::showBank(const app::DeckControls &state, bool hasTrack,
                        const audio::DeckSnapshot &snapshot)
{
    refreshPadModes(state);
    const auto showImportedCues = state.mode == app::PadMode::hot && hasTrack && state.trackReady &&
                                  state.generation == snapshot.loadGeneration;
    if (!showImportedCues)
        for (auto &pad : pads)
            pad.showCueColour({});
    if (state.mode == app::PadMode::sampler)
        return showSamplerPads(hasTrack, snapshot);
    for (auto &pad : pads)
        pad.showSampleMarker(ActionButton::SampleMarker::none);
    if (state.mode == app::PadMode::roll)
        return showRollPads(state, hasTrack, snapshot);
    showPadHeading(tr("Pads"));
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
        const auto padTitle = tr("Pad") + " " + number + " · " + operation + tr(" · Deck") + " " +
                              style::deckLetter(deck);
        pads[i].showCueDetails(padTitle, showImportedCues ? state.importedCue(i) : nullptr);
        pads[i].showSelected(state.activePad(i), *this);
        pads[i].setEnabled(hasTrack);
    }
}

void DeckPads::showPadHeading(const juce::String &title)
{
    if (padsTitle != title)
    {
        padsTitle = title;
        repaint(padsHeading);
    }
}

void DeckPads::showRollPads(const app::DeckControls &state, bool hasTrack,
                            const audio::DeckSnapshot &snapshot)
{
    const auto status = rollAvailability(state, hasTrack, snapshot);
    const auto active = status.isEmpty() ? snapshot.rollSlot : std::nullopt;
    showPadHeading(active && *active < kRollLabels.size() ? tr("Roll · ") + kRollLabels[*active]
                                                          : tr("Pads"));
    const auto help = tr("Al soltar vuelves a la posición de la mezcla.");
    mode.setDescription(status.isEmpty() ? help : status);
    mode.setTooltip(mode.getDescription());

    for (std::size_t i = 0; i < pads.size(); ++i)
    {
        auto &pad = pads[i];
        const auto reason = status.isEmpty() && state.rollExceedsLoop(static_cast<unsigned>(i))
                                ? tr("Supera el loop activo.")
                                : status;
        const auto title = tr("Deck") + " " + style::deckLetter(deck) +
                           tr(" · Mantén para repetir ") + tr(kRollDescriptions[i]);
        pad.setButtonText(kRollLabels[i]);
        pad.setTitle(title);
        pad.setDescription(reason.isEmpty() ? help : reason);
        pad.setTooltip(reason.isEmpty() ? title + ". " + help : reason);
        pad.showSelected(active == i && reason.isEmpty(), *this, true);
        pad.setEnabled(reason.isEmpty());
    }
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
    graphics.drawText(padsTitle, padsHeading, juce::Justification::centredLeft);
    graphics.setColour(style::kRule);
    const auto loopLine = loopHeading.withTrimmedLeft(
        juce::GlyphArrangement::getStringWidthInt(graphics.getCurrentFont(), loopLabel) + 6);
    graphics.fillRect(loopLine.withSizeKeepingCentre(loopLine.getWidth(), 1));
    const auto padsIndent =
        juce::GlyphArrangement::getStringWidthInt(graphics.getCurrentFont(), padsTitle) + 6;
    const auto padsLine = padsHeading.withTrimmedLeft(std::min(padsIndent, padsHeading.getWidth()));
    graphics.fillRect(padsLine.withSizeKeepingCentre(padsLine.getWidth(), 1));
}
} // namespace dj::ui
