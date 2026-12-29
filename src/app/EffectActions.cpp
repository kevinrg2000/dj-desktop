#include "LiveControls.h"
#include "Text.h"

namespace dj::app
{
namespace
{
auto enabled(const DeckControls &deck) -> bool
{
    return deck.held || deck.locked || deck.paddleUp || deck.paddleDown;
}
auto setting(const audio::Performance &sound) -> EffectMemory
{
    return {sound.effect, sound.beats, sound.wet};
}
void assign(audio::Performance &sound, const EffectMemory &preset)
{
    sound.effect = preset.effect;
    sound.beats = preset.beats;
    sound.wet = preset.wet;
}
} // namespace

auto LiveControls::currentEffect() const -> EffectMemory { return setting(decks.front().sound); }

auto LiveControls::effectBlocker() const -> String
{
    const auto left = enabled(decks[0]);
    const auto right = enabled(decks[1]);
    if (left && right)
        return tr("Suelta o desactiva los FX de A y B para preparar otra memoria.");
    if (left)
        return tr("Suelta o desactiva los FX de A para preparar otra memoria.");
    if (right)
        return tr("Suelta o desactiva los FX de B para preparar otra memoria.");
    return {};
}

auto LiveControls::prepareEffect(unsigned slot) -> bool
{
    const auto reason = effectBlocker();
    const auto preset = memories().get(slot);
    if (reason.isNotEmpty() || memories().busy() || !preset)
    {
        inform(reason.isNotEmpty() ? reason : tr("La memoria de efectos no está disponible."));
        return false;
    }
    for (std::size_t i = 0; i < decks.size(); ++i)
    {
        auto &sound = decks[i].sound;
        if (!tailSettings[i])
            tailSettings[i] = setting(sound);
        assign(sound, *preset);
    }
    rearm("wet");
    inform(tr("Memoria ") + String(slot + 1) + tr(" preparada en A y B."));
    return true;
}

auto LiveControls::publishSound(Deck id) -> bool
{
    auto &deck = state(id);
    auto request = deck.sound;
    auto &previous = tailSettings[static_cast<std::size_t>(id)];
    // EQ or transport changes must not retune a decaying effect. Each deck
    // hands over its new parameters only on its own next activation.
    if (previous && !request.fx)
        assign(request, *previous);
    if (!session.performance(id, request))
        return false;
    if (request.fx)
        previous.reset();
    return true;
}
} // namespace dj::app
