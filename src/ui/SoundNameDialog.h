#pragma once

#include "app/Text.h"
#include "domain/Arrangement.h"
#include "ui/CabinetStyle.h"

#include <functional>
#include <memory>
#include <utility>

namespace dj::ui
{
class SoundNameDialog final : public juce::Component
{
  public:
    using Submit = std::function<juce::String(juce::String)>;

    static void launch(juce::Component &anchor, const juce::String &title,
                       const juce::String &original, Submit submit,
                       std::function<void()> finished = {})
    {
        auto editor =
            std::unique_ptr<SoundNameDialog>(new SoundNameDialog(original, std::move(submit)));
        const SafePointer<SoundNameDialog> content{editor.get()};
        const SafePointer<juce::Component> focus{&anchor};
        juce::DialogWindow::LaunchOptions options;
        options.dialogTitle = title;
        options.dialogBackgroundColour = style::kDeck;
        options.componentToCentreAround = anchor.getTopLevelComponent();
        options.resizable = false;
        options.content.setOwned(editor.release());
        auto *window = options.launchAsync();
        juce::ModalComponentManager::getInstance()->attachCallback(
            window, juce::ModalCallbackFunction::create(
                        [focus, done = std::move(finished)](int)
                        {
                            if (done)
                                done();
                            if (focus && focus->isShowing() && focus->isEnabled())
                                focus->grabKeyboardFocus();
                        }));
        juce::MessageManager::callAsync(
            [content]
            {
                if (content && content->isShowing())
                    content->focusName();
            });
    }

    ~SoundNameDialog() override { setLookAndFeel(nullptr); }

  private:
    SoundNameDialog(const juce::String &original, Submit submit)
        : confirm(tr("Guardar")), cancel(tr("Cancelar")), originalName(original),
          onSubmit(std::move(submit))
    {
        setLookAndFeel(&look);
        setComponentID("sound-rename-dialog");
        setFocusContainerType(FocusContainerType::keyboardFocusContainer);
        style::describeLabel(label, style::font(14.F, true), style::kText,
                             juce::Justification::centredLeft);
        label.setText(tr("Nombre"), juce::dontSendNotification);
        addAndMakeVisible(label);
        editor.setComponentID("sound-rename-name");
        editor.setTitle(tr("Nombre"));
        editor.setText(original, false);
        editor.setHighlightedRegion({0, original.length()});
        editor.setSelectAllWhenFocused(true);
        editor.onReturnKey = [this] { save(); };
        editor.onEscapeKey = [this] { dismiss(); };
        editor.setExplicitFocusOrder(1);
        addAndMakeVisible(editor);
        message.setComponentID("sound-rename-error");
        style::describeLabel(message, style::font(12.F), style::kDanger,
                             juce::Justification::centredLeft);
        addAndMakeVisible(message);
        configure(confirm, "sound-rename-save", 2);
        confirm.onClick = [this] { save(); };
        configure(cancel, "sound-rename-cancel", 3);
        cancel.onClick = [this] { dismiss(); };
        setSize(420, 159);
    }

    void configure(CabinButton &button, const char *id, int order)
    {
        button.setComponentID(id);
        button.setExplicitFocusOrder(order);
        style::describeButton(button, button.getButtonText());
        addAndMakeVisible(button);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(14);
        label.setBounds(area.removeFromTop(22));
        editor.setBounds(area.removeFromTop(32));
        area.removeFromTop(4);
        message.setBounds(area.removeFromTop(29));
        auto buttons = area.removeFromBottom(34);
        confirm.setBounds(buttons.removeFromRight(94));
        buttons.removeFromRight(8);
        cancel.setBounds(buttons.removeFromRight(94));
    }

    void focusName()
    {
        editor.grabKeyboardFocus();
        editor.selectAll();
    }

    void save()
    {
        const auto value = editor.getText();
        if (value.trim().isEmpty() || !clips::validSoundName(value.toStdString()))
            return error(tr("Escribe de 1 a 120 bytes en UTF-8, sin caracteres de control."));
        if (value == originalName)
            return dismiss();
        const auto result = onSubmit(value);
        if (result.isNotEmpty())
            return error(result);
        dismiss();
    }

    void error(const juce::String &text)
    {
        message.setText(text, juce::dontSendNotification);
        juce::AccessibilityHandler::postAnnouncement(
            text, juce::AccessibilityHandler::AnnouncementPriority::medium);
    }

    void dismiss()
    {
        if (auto *window = findParentComponentOfClass<juce::DialogWindow>())
            window->exitModalState(0);
    }

    CabinLookAndFeel look;
    juce::Label label, message;
    juce::TextEditor editor;
    CabinButton confirm, cancel;
    juce::String originalName;
    Submit onSubmit;
};
} // namespace dj::ui
