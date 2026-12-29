#include "ui/DeckPads.h"

#include "app/LiveControls.h"
#include "app/PadShelf.h"
#include "app/Text.h"

#include <algorithm>
#include <utility>

namespace dj::ui
{
namespace
{
constexpr std::array kModeIds{"hot", "auto", "cuts", "sampler", "jump", "roll"};
constexpr int kBankChoiceBase = 20;

auto bankNumber(unsigned bank) -> juce::String { return juce::String(bank + 1); }

auto samplerLabel(unsigned bank) -> juce::String { return tr("Sampler") + " " + bankNumber(bank); }

auto samplerStatus(const app::PadShelf &shelf, audio::Deck deck) -> juce::String
{
    if (shelf.recovering())
        return tr("Recuperando muestras…");
    if (const auto loading = shelf.loadingBank(deck))
        return tr("Cargando banco ") + bankNumber(*loading) + tr("…");
    return {};
}

auto sampleLabel(const app::PadInfo &info, bool active) -> juce::String
{
    if (info.unavailable)
        return tr("No disponible");
    const auto playback = tr(" · En reproducción");
    if (info.name.isNotEmpty())
    {
        const auto duration = juce::String(info.seconds, 2).replaceCharacter('.', ',');
        const auto level =
            info.level == 0 ? tr("Silenciado") : tr("Nivel ") + juce::String(info.level) + " %";
        return tr("Guardado · ") + info.name + " · " + duration + tr(" s · ") + level +
               (active ? playback : juce::String{});
    }
    if (info.position)
        return tr("Temporal") + (active ? playback : tr(" · Punto guardado"));
    return tr("Libre");
}
} // namespace

void DeckPads::configurePadModes()
{
    mode.setComponentID("mode");
    mode.setColour(juce::ComboBox::backgroundColourId, style::kPanel);
    mode.setColour(juce::ComboBox::outlineColourId, style::kRail);
    mode.onChange = [this]
    {
        const auto choice = mode.getSelectedId();
        if (choice >= kBankChoiceBase &&
            choice < kBankChoiceBase + static_cast<int>(app::PadShelf::kBanks))
            controls.chooseBank(deck, static_cast<unsigned>(choice - kBankChoiceBase));
        else if (juce::isPositiveAndBelow(choice - 1, static_cast<int>(kModeIds.size())))
            send(kModeIds[static_cast<std::size_t>(choice - 1)], 1.F);
        refreshPadModes(controls.decks[static_cast<std::size_t>(deck)]);
    };
}

void DeckPads::rebuildPadMenu(unsigned bank)
{
    mode.clear(juce::dontSendNotification);
    const std::array labels{tr("Hot Cue"),      tr("Auto Loop"), tr("Cuts"),
                            samplerLabel(bank), tr("Beat Jump"), tr("Roll")};
    for (std::size_t i = 0; i < labels.size(); ++i)
        mode.addItem(labels[i], static_cast<int>(i + 1));
    mode.addSectionHeading(tr("Otros bancos de Sampler"));
    for (unsigned other = 0; other < app::PadShelf::kBanks; ++other)
        if (other != bank)
            mode.addItem(samplerLabel(other), kBankChoiceBase + static_cast<int>(other));
    menuBank = bank;
}

void DeckPads::refreshPadModes(const app::DeckControls &state)
{
    const auto &shelf = controls.sampler();
    const auto bank = shelf.selected(deck);
    if (menuBank != bank)
    {
        mode.hidePopup();
        rebuildPadMenu(bank);
    }
    if (!mode.isVisible())
        mode.hidePopup();
    mode.setSelectedItemIndex(static_cast<int>(state.mode), juce::dontSendNotification);
    mode.setTitle(tr("Modo de pads · Deck ") + style::deckLetter(deck) + " · " + mode.getText() +
                  tr(" · Banco ") + bankNumber(bank));
    const auto status = samplerStatus(shelf, deck);
    if (status != samplerNotice)
    {
        samplerNotice = status;
        if (status.isNotEmpty() && (!shelf.recovering() || deck == audio::Deck::a))
            controls.inform(status);
    }
    sampleLevel.refresh();
}

void DeckPads::showSamplerPads(bool hasTrack, const audio::DeckSnapshot &snapshot)
{
    auto &shelf = controls.sampler();
    const auto bank = shelf.selected(deck);
    const auto status = samplerStatus(shelf, deck);
    const auto bankLabel = tr("Banco ") + bankNumber(bank);
    const auto loading = shelf.loadingBank(deck);
    showPadHeading(shelf.recovering() ? tr("Recuperando…")
                   : loading          ? tr("Cargando ") + bankNumber(*loading) + tr("…")
                                      : bankLabel);
    mode.setDescription(status);
    mode.setTooltip(status);
    if (status.isNotEmpty())
        mode.setTitle(mode.getTitle() + " · " + status);
    for (unsigned slot = 0; slot < pads.size(); ++slot)
    {
        auto &pad = pads[slot];
        const auto &info = shelf.state(deck, slot);
        const auto active = snapshot.sampleActive[slot];
        const auto title = tr("Pad ") + juce::String(slot + 1) + " · " + samplerLabel(bank) +
                           tr(" · Deck ") + style::deckLetter(deck) + " · " +
                           sampleLabel(info, active);
        auto help = status.isNotEmpty() ? status
                    : info.unavailable  ? tr("Clic secundario o Mayús + F10 para reintentar.")
                    : !info.used() && !hasTrack
                        ? tr("Carga una pista o envía una muestra desde Compases.")
                        : tr("Mantén para repetir. Suelta para parar. Mayús borra.");
        if (status.isEmpty() && !info.unavailable && info.name.isNotEmpty())
            help += tr(" Clic secundario o Mayús + F10 ajusta el nivel.");
        using Marker = ActionButton::SampleMarker;
        pad.setButtonText(juce::String(slot + 1));
        pad.setTitle(title);
        pad.setDescription(help);
        pad.setTooltip(title + ". " + help);
        pad.showSampleMarker(info.unavailable         ? Marker::unavailable
                             : info.name.isNotEmpty() ? Marker::saved
                             : info.position          ? Marker::temporary
                                                      : Marker::none);
        pad.showSelected(active, *this, true);
        pad.setEnabled(!shelf.blocked(deck));
    }
}

auto DeckPads::showSampleContext(unsigned slot) -> bool
{
    if (controls.decks[static_cast<std::size_t>(deck)].mode != app::PadMode::sampler)
        return false;
    const auto &shelf = controls.sampler();
    if (shelf.blocked(deck))
        return true;

    const SampleTarget target{slot, shelf.selected(deck), shelf.state(deck, slot).revision};
    const auto &info = shelf.state(deck, slot);
    if (info.unavailable)
    {
        juce::PopupMenu menu;
        menu.addItem(1, tr("Reintentar"));
        menu.showMenuAsync(
            juce::PopupMenu::Options{}.withTargetComponent(&pads[slot]),
            [safe = SafePointer<DeckPads>(this), target](int result)
            {
                if (result != 1 || !safe)
                    return;
                auto &store = safe->controls.sampler();
                if (store.selected(safe->deck) == target.bank &&
                    store.state(safe->deck, target.slot).revision == target.revision &&
                    store.state(safe->deck, target.slot).unavailable &&
                    !store.retry(safe->deck, target.slot))
                    safe->controls.inform(tr("No se pudo reintentar la carga de la muestra."));
            });
    }
    else if (info.name.isEmpty())
    {
        const auto help = tr("El nivel se ajusta en muestras guardadas desde Compases.");
        controls.inform(help);
        juce::AccessibilityHandler::postAnnouncement(
            help, juce::AccessibilityHandler::AnnouncementPriority::medium);
    }
    else
        sampleLevel.open(target);
    return true;
}

void DeckPads::ActionButton::mouseDown(const juce::MouseEvent &event)
{
    popupGesture = event.mods.isPopupMenu() && onContextMenu && onContextMenu();
    if (!popupGesture)
        juce::TextButton::mouseDown(event);
}

void DeckPads::ActionButton::mouseDrag(const juce::MouseEvent &event)
{
    if (!popupGesture)
        juce::TextButton::mouseDrag(event);
}

void DeckPads::ActionButton::mouseUp(const juce::MouseEvent &event)
{
    if (!std::exchange(popupGesture, false))
        juce::TextButton::mouseUp(event);
}

void DeckPads::ActionButton::showSampleMarker(SampleMarker next)
{
    if (sampleMarker == next)
        return;
    sampleMarker = next;
    repaint();
}

void DeckPads::ActionButton::paintButton(juce::Graphics &g, bool hovered, bool down)
{
    juce::TextButton::paintButton(g, hovered, down);
    if (sampleMarker == SampleMarker::none)
        return;
    const auto ink = getToggleState() ? findColour(textColourOnId) : style::kSecondary;
    g.setColour(sampleMarker == SampleMarker::unavailable ? style::kDanger : ink);
    const auto margin = 7;
    auto row = getLocalBounds()
                   .withSizeKeepingCentre(std::min(18, getWidth()), 2)
                   .withY(getHeight() - margin);
    if (sampleMarker == SampleMarker::temporary)
    {
        g.fillRect(row.removeFromLeft(5));
        g.fillRect(row.removeFromRight(5));
    }
    else
        g.fillRect(row);
}
} // namespace dj::ui
