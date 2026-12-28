#include "Session.h"
#include "Text.h"
#include "ui/CabinetStyle.h"
#include "ui/OutputPanel.h"

namespace dj::app
{
void Session::showOutputMenu(juce::Component &button)
{
    if (dialog && dialog->isCurrentlyModal())
        return;
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = tr("Salida estéreo");
    options.dialogBackgroundColour = ui::style::kDeck;
    options.componentToCentreAround = button.getTopLevelComponent();
    options.resizable = false;
    auto panel = std::make_unique<ui::OutputPanel>(output());
    panel->onApplied = [this](const auto &choice) { return rememberOutput(choice); };
    const juce::Component::SafePointer panelPointer{panel.get()};
    options.content.setOwned(panel.release());
    dialog.reset(options.create());
    dialog->enterModalState(
        true,
        juce::ModalCallbackFunction::create(
            [safe = juce::Component::SafePointer<juce::Component>(&button),
             window = juce::Component::SafePointer<juce::Component>(dialog.get())](int)
            {
                if (window)
                    window->setVisible(false);
                juce::MessageManager::callAsync(
                    [safe]
                    {
                        if (auto *owner = safe.getComponent();
                            owner && owner->isShowing() &&
                            !owner->isCurrentlyBlockedByAnotherModalComponent())
                            owner->grabKeyboardFocus();
                    });
            }),
        false);
    if (panelPointer)
        panelPointer->focusInitialControl();
    juce::MessageManager::callAsync(
        [panelPointer, window = juce::Component::SafePointer{dialog.get()}]
        {
            if (window && window->isCurrentlyModal() && panelPointer &&
                !panelPointer->hasKeyboardFocus(true))
                panelPointer->focusInitialControl();
        });
}
} // namespace dj::app
