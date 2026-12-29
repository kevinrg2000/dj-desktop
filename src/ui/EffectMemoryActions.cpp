#include "EffectMemoryPanel.h"

#include "app/LiveControls.h"
#include "app/Text.h"

namespace dj::ui
{
void EffectMemoryPanel::focus(juce::Component *component)
{
    if (component && component->isShowing() && component->isEnabled())
        component->grabKeyboardFocus();
}

void EffectMemoryPanel::requestSave(unsigned slot)
{
    auto &store = live.memories();
    if (store.busy() || store.unavailable(slot) || choicePending())
        return;
    const auto currentEffect = live.currentEffect();
    notice.clear();
    if (const auto saved = store.get(slot))
    {
        priorAction = &rows[slot].save;
        confirmation = Confirmation{slot, *saved, currentEffect};
        refresh();
        focus(&cancelButton);
    }
    else
    {
        if (!store.save(slot, currentEffect))
            notice = tr("No se guardó la memoria. Inténtalo de nuevo.");
        refresh();
    }
}

void EffectMemoryPanel::requestErase(unsigned slot)
{
    const auto &store = live.memories();
    if (store.busy() || store.unavailable(slot))
        return;
    if (const auto saved = store.get(slot))
    {
        notice.clear();
        priorAction = &rows[slot].erase;
        confirmation = Confirmation{slot, *saved, {}};
        refresh();
        focus(&cancelButton);
    }
}

void EffectMemoryPanel::accept()
{
    if (!confirmation)
        return;
    auto &store = live.memories();
    auto &entry = *confirmation;
    if (store.busy() || (entry.replacement && choicePending()))
        return;
    if (store.unavailable(entry.slot) || store.get(entry.slot) != entry.previous)
    {
        cancel();
        notice = tr("La memoria cambió. Revisa el ajuste y vuelve a intentarlo.");
        return refresh();
    }
    if (entry.replacement && live.currentEffect() != *entry.replacement)
    {
        entry.replacement = live.currentEffect();
        notice = tr("El ajuste actual cambió. Revisa los valores y confirma de nuevo.");
        return refresh();
    }
    const auto saving = entry.replacement.has_value();
    const auto accepted =
        saving ? store.save(entry.slot, *entry.replacement) : store.erase(entry.slot);
    cancel();
    if (!accepted)
        notice = saving ? tr("No se guardó la memoria. Inténtalo de nuevo.")
                        : tr("No se borró la memoria. Inténtalo de nuevo.");
    refresh();
}

void EffectMemoryPanel::cancel()
{
    confirmation.reset();
    notice.clear();
    refresh();
    if (priorAction && priorAction->isEnabled() && priorAction->isVisible())
        focus(priorAction.getComponent());
    else
        focusFirst();
    priorAction = nullptr;
}

} // namespace dj::ui
