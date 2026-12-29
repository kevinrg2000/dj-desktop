#include "EffectMemoryPanel.h"

#include "app/LiveControls.h"
#include "app/Text.h"

#include <algorithm>
#include <cmath>

namespace dj::ui
{
namespace
{
constexpr std::array kTimes{"1/16", "1/8", "1/4", "1/2", "1 beat", "2 beats", "4 beats", "8 beats"};
constexpr std::array kNames{"HPF", "LPF", "Flanger", "Echo", "Reverb", "Phaser"};

auto summaryOf(app::EffectMemory memory) -> juce::String
{
    const auto effect = static_cast<std::size_t>(memory.effect);
    const auto beats = std::isfinite(memory.beats) ? std::clamp(memory.beats, 0.0625F, 8.F) : 1.F;
    const auto wet = std::isfinite(memory.wet) ? std::clamp(memory.wet, 0.F, 1.F) : 0.F;
    const auto index = juce::roundToInt(std::log2(beats)) + 4;
    const auto name = effect < kNames.size() ? juce::String{kNames[effect]} : tr("Efecto");
    return name + " · " + kTimes[static_cast<std::size_t>(index)] + " · " +
           juce::String(juce::roundToInt(wet * 100.F)) + " %";
}

void label(juce::Label &item, float height, juce::Colour colour = style::kText, bool bold = false)
{
    style::describeLabel(item, style::font(height, bold), colour, juce::Justification::centredLeft);
}

void button(CabinButton &item, const juce::String &id, const juce::String &caption, int order)
{
    item.setComponentID(id);
    item.setButtonText(caption);
    style::describeButton(item, caption);
    item.setExplicitFocusOrder(order);
}

} // namespace

EffectMemoryPanel::EffectMemoryPanel(app::LiveControls &controller) : live(controller)
{
    setComponentID("fx-memory-panel");
    setTitle(tr("Memorias FX · A y B"));
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    setAlwaysOnTop(true);
    setWantsKeyboardFocus(true);
    label(heading, 16.F, style::kText, true);
    label(current, 13.F, style::kSecondary);
    label(status, 12.F, style::kSecondary);
    label(question, 14.F, style::kText, true);
    label(before, 13.F);
    label(after, 13.F);
    heading.setText(getTitle(), juce::dontSendNotification);
    current.setComponentID("fx-memory-current");
    status.setComponentID("fx-memory-status");
    status.setMinimumHorizontalScale(1.F);
    button(dismiss, "fx-memory-close", tr("Cerrar"), 17);
    button(cancelButton, "fx-memory-cancel", tr("Cancelar"), 1);
    button(confirm, "fx-memory-confirm", tr("Confirmar"), 2);
    dismiss.onClick = [this] { close(true); };
    cancelButton.onClick = [this] { cancel(); };
    confirm.onClick = [this] { accept(); };
    for (auto *item :
         std::array<juce::Component *, 9>{&heading, &current, &status, &question, &before, &after,
                                          &dismiss, &cancelButton, &confirm})
        addAndMakeVisible(*item);
    for (unsigned slot = 0; slot < rows.size(); ++slot)
        configureRow(slot);
}

void EffectMemoryPanel::configureRow(unsigned slot)
{
    auto &row = rows[slot];
    const auto number = juce::String(slot + 1);
    const auto order = static_cast<int>(slot * 4) + 1;
    label(row.number, 13.F, style::kSecondary);
    label(row.summary, 13.F);
    row.number.setText(number, juce::dontSendNotification);
    row.number.setAccessible(false);
    row.summary.setComponentID("fx-memory-summary-" + number);
    button(row.prepare, "fx-memory-prepare-" + number, tr("Preparar"), order);
    button(row.save, "fx-memory-save-" + number, tr("Guardar"), order + 1);
    button(row.erase, "fx-memory-erase-" + number, tr("Borrar…"), order + 2);
    button(row.retry, "fx-memory-retry-" + number, tr("Reintentar"), order + 3);
    row.prepare.onClick = [this, slot] { prepare(slot); };
    row.save.onClick = [this, slot] { requestSave(slot); };
    row.erase.onClick = [this, slot] { requestErase(slot); };
    row.retry.onClick = [this, slot]
    {
        if (!live.memories().retry(slot))
            notice = tr("No se pudo reintentar. Comprueba el acceso a los ajustes.");
        else
            notice.clear();
        refresh();
    };
    for (auto *item : std::array<juce::Component *, 6>{&row.number, &row.summary, &row.prepare,
                                                       &row.save, &row.erase, &row.retry})
        addAndMakeVisible(*item);
}

void EffectMemoryPanel::showFrom(juce::Component &buttonAnchor, juce::Component &opener)
{
    if (isVisible())
    {
        source = &opener;
        focusFirst();
        return;
    }
    anchor = &buttonAnchor;
    source = &opener;
    notice.clear();
    lastAnnouncement.clear();
    buttonAnchor.getTopLevelComponent()->addChildComponent(this);
    place();
    setVisible(true);
    refresh();
    focusFirst();
}

void EffectMemoryPanel::close(bool restoreFocus)
{
    confirmation.reset();
    priorAction = nullptr;
    setVisible(false);
    if (auto *parent = getParentComponent())
        parent->removeChildComponent(this);
    if (restoreFocus)
        focus(source.getComponent());
    source = nullptr;
    anchor = nullptr;
}

void EffectMemoryPanel::refresh()
{
    if (!isVisible())
        return;
    current.setText(tr("Ajuste actual") + "   " + summaryOf(live.currentEffect()),
                    juce::dontSendNotification);
    const auto block = blocker();
    const auto &store = live.memories();
    bool hasMemory = false;
    for (unsigned slot = 0; slot < rows.size(); ++slot)
    {
        hasMemory = hasMemory || store.get(slot).has_value();
        refreshRow(slot, block.isNotEmpty());
    }
    refreshConfirmation();
    refreshStatus(block, hasMemory);
}

void EffectMemoryPanel::refreshRow(unsigned slot, bool blocked)
{
    auto &row = rows[slot];
    const auto &store = live.memories();
    const auto value = store.get(slot);
    const auto unavailable = store.unavailable(slot);
    const auto visible = !confirmation.has_value();
    const auto enabled = !store.busy();
    const auto description = unavailable ? tr("No disponible")
                             : value     ? summaryOf(*value)
                                         : tr("Libre");
    row.summary.setText(description, juce::dontSendNotification);
    const auto suffix = tr(" · Memoria ") + juce::String(slot + 1) + " · " + description;
    row.summary.setTitle(tr("Memoria ") + juce::String(slot + 1));
    row.prepare.setTitle(tr("Preparar") + suffix);
    row.save.setTitle(tr("Guardar") + suffix);
    row.erase.setTitle(tr("Borrar") + suffix);
    row.retry.setTitle(tr("Reintentar") + suffix);
    row.save.setButtonText(value ? tr("Guardar…") : tr("Guardar"));
    row.number.setVisible(visible);
    row.summary.setVisible(visible);
    row.prepare.setVisible(visible && value.has_value() && !unavailable);
    row.prepare.setEnabled(enabled && !blocked);
    row.save.setVisible(visible && !unavailable);
    row.save.setEnabled(enabled && !choicePending());
    row.erase.setVisible(visible && value.has_value() && !unavailable);
    row.erase.setEnabled(enabled);
    row.retry.setVisible(visible && unavailable);
    row.retry.setEnabled(enabled);
}

void EffectMemoryPanel::refreshConfirmation()
{
    const auto open = confirmation.has_value();
    for (auto *item :
         std::array<juce::Component *, 5>{&question, &before, &after, &cancelButton, &confirm})
        item->setVisible(open);
    if (!open)
        return;
    const auto &entry = *confirmation;
    const auto number = juce::String(entry.slot + 1);
    const auto caption = entry.replacement ? tr("Reemplazar") : tr("Borrar");
    question.setText(
        (entry.replacement ? tr("¿Reemplazar la memoria ") : tr("¿Borrar la memoria ")) + number +
            "?",
        juce::dontSendNotification);
    before.setText(summaryOf(entry.previous), juce::dontSendNotification);
    after.setText(entry.replacement ? tr("Nuevo ajuste") + "   " + summaryOf(*entry.replacement)
                                    : juce::String{},
                  juce::dontSendNotification);
    confirm.setTitle(caption + tr(" la memoria ") + number);
    confirm.setButtonText(caption);
    confirm.setEnabled(!live.memories().busy() && (!entry.replacement || !choicePending()));
}

void EffectMemoryPanel::refreshStatus(const juce::String &block, bool hasMemory)
{
    const auto operation = live.memories().status();
    const auto fallback = hasMemory ? tr("Para aplicar el efecto, usa Mantén o Fijar en el deck.")
                                    : tr("Ajusta el efecto en A o B y elige Guardar en una fila.");
    const auto message = notice.isNotEmpty()      ? notice
                         : operation.isNotEmpty() ? operation
                         : block.isNotEmpty()     ? block
                                                  : fallback;
    const auto context = block.isNotEmpty() && block != message ? "\n" + block : juce::String{};
    status.setText(message + context, juce::dontSendNotification);
    if (message != lastAnnouncement)
    {
        lastAnnouncement = message;
        if (isShowing() && message != fallback)
            juce::AccessibilityHandler::postAnnouncement(
                message, juce::AccessibilityHandler::AnnouncementPriority::medium);
    }
}

auto EffectMemoryPanel::choicePending() const -> bool { return pendingChoice && pendingChoice(); }

auto EffectMemoryPanel::blocker() const -> juce::String
{
    if (choicePending())
        return tr("Espera a que termine el cambio de efecto.");
    return live.effectBlocker();
}

void EffectMemoryPanel::prepare(unsigned slot)
{
    if (blocker().isEmpty() && live.prepareEffect(slot))
    {
        close(true);
        if (onPrepared)
            onPrepared();
    }
    else
        refresh();
}

void EffectMemoryPanel::focusFirst()
{
    for (auto &row : rows)
        for (auto *item :
             std::array<CabinButton *, 4>{&row.prepare, &row.save, &row.erase, &row.retry})
            if (item->isVisible() && item->isEnabled())
                return focus(item);
    focus(&dismiss);
}

auto EffectMemoryPanel::keyPressed(const juce::KeyPress &key) -> bool
{
    if (!key.isKeyCode(juce::KeyPress::escapeKey))
        return juce::Component::keyPressed(key);
    if (confirmation)
        cancel();
    else
        close(true);
    return true;
}

} // namespace dj::ui
