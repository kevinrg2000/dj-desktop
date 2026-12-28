#pragma once

#include "app/Text.h"
#include "ui/CabinetStyle.h"

#include <algorithm>
#include <array>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace dj::ui
{
class ClipForm final : public juce::Component
{
  public:
    ClipForm(juce::String title, juce::String message, juce::String action)
        : cancel(tr("Cancelar")), confirm(action)
    {
        setLookAndFeel(&look);
        heading.setText(title, juce::dontSendNotification);
        setMessage(message);
        body.setComponentID("clips-form-message");
        error.setComponentID("clips-form-error");
        cancel.setComponentID("clips-cancel");
        confirm.setComponentID("clips-confirm");
        style::describeLabel(heading, style::font(20.F, true), style::kText,
                             juce::Justification::centredLeft);
        style::describeLabel(body, style::font(14.F), style::kSecondary,
                             juce::Justification::centredLeft);
        style::describeLabel(error, style::font(14.F), style::kDanger,
                             juce::Justification::centredLeft);
        style::describeButton(cancel, tr("Cancelar"));
        style::describeButton(confirm, action, style::kText, style::kWell);
        cancel.onClick = [this] { dismiss(); };
        confirm.onClick = [this]
        {
            if (confirmAction)
            {
                confirmAction();
                return;
            }
            if (!accepted)
                return;
            const auto problem = accepted();
            if (problem.isEmpty())
                dismiss();
            else
                error.setText(problem, juce::dontSendNotification);
        };
        for (auto *component :
             std::array<juce::Component *, 5>{&heading, &body, &error, &cancel, &confirm})
            addAndMakeVisible(component);
        resizeToFields();
    }

    ~ClipForm() override { setLookAndFeel(nullptr); }

    void field(juce::Component &component, const juce::String &name, int height = 33)
    {
        auto label = std::make_unique<juce::Label>();
        label->setText(name, juce::dontSendNotification);
        style::describeLabel(*label, style::font(14.F), style::kSecondary,
                             juce::Justification::centredLeft);
        component.setTitle(name);
        addAndMakeVisible(*label);
        addAndMakeVisible(component);
        fields.push_back({std::move(label), &component, height});
        resizeToFields();
    }

    void setMessage(const juce::String &message)
    {
        body.setText(message, juce::dontSendNotification);
        error.setText({}, juce::dontSendNotification);
    }

    void submit()
    {
        if (confirm.isEnabled())
            confirm.onClick();
    }

    void setSecondaryEnabled(bool enabled) { secondary.setEnabled(enabled); }
    void setConfirmEnabled(bool enabled) { confirm.setEnabled(enabled); }
    void setCancelEnabled(bool enabled) { cancel.setEnabled(enabled); }
    void setConfirmLabel(const juce::String &label)
    {
        confirm.setButtonText(label);
        confirm.setTitle(label);
    }
    void setError(const juce::String &message)
    {
        error.setText(message, juce::dontSendNotification);
    }

    void setSecondaryAction(const juce::String &label, std::function<void()> action)
    {
        secondary.setButtonText(label);
        style::describeButton(secondary, label);
        secondary.setComponentID("clips-secondary");
        secondary.onClick = std::move(action);
        addAndMakeVisible(secondary);
        resized();
    }

    void setSecondaryLabel(const juce::String &label)
    {
        secondary.setButtonText(label);
        secondary.setTitle(label);
    }

    void dismiss()
    {
        if (auto *dialog = findParentComponentOfClass<juce::DialogWindow>())
            dialog->exitModalState(0);
    }

    void setFieldVisible(juce::Component &component, bool visible)
    {
        const auto found = std::ranges::find(fields, &component, &Field::component);
        if (found == fields.end() || component.isVisible() == visible)
            return;
        found->label->setVisible(visible);
        component.setVisible(visible);
        resizeToFields();
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(18, 12);
        heading.setBounds(area.removeFromTop(37));
        body.setBounds(area.removeFromTop(67));
        area.removeFromTop(5);
        for (auto &row : fields)
        {
            if (!row.component->isVisible())
                continue;
            row.label->setBounds(area.removeFromTop(19));
            row.component->setBounds(area.removeFromTop(row.height));
            area.removeFromTop(5);
        }
        auto actions = area.removeFromBottom(36);
        confirm.setBounds(actions.removeFromRight(171));
        actions.removeFromRight(8);
        cancel.setBounds(actions.removeFromRight(96));
        if (secondary.isVisible())
        {
            actions.removeFromRight(8);
            secondary.setBounds(actions);
        }
        error.setBounds(area);
    }

    void focusFirst()
    {
        const auto first = std::ranges::find_if(fields, [](const Field &row)
                                                { return row.component->isVisible(); });
        if (first != fields.end())
            first->component->grabKeyboardFocus();
        else
            cancel.grabKeyboardFocus();
    }

    bool keyPressed(const juce::KeyPress &key) override
    {
        if (!key.isKeyCode(juce::KeyPress::escapeKey))
            return false;
        if (cancel.isEnabled())
            dismiss();
        return true;
    }

    std::array<juce::TextEditor, 2> edits;
    std::array<FocusedComboBox, 5> choices;
    std::array<CabinSlider, 2> sliders{
        CabinSlider{{}, juce::Slider::LinearHorizontal, style::kLoopActive},
        CabinSlider{{}, juce::Slider::LinearHorizontal, style::kLoopActive}};
    std::function<juce::String()> accepted;
    std::function<void()> confirmAction;

  private:
    struct Field
    {
        std::unique_ptr<juce::Label> label;
        juce::Component *component{};
        int height{};
    };
    void resizeToFields()
    {
        int height = 211;
        for (const auto &row : fields)
            if (row.component->isVisible())
                height += 24 + row.height;
        setSize(493, height);
    }

    CabinLookAndFeel look;
    juce::Label heading, body, error;
    CabinButton cancel, confirm, secondary;
    std::vector<Field> fields;
};

inline void openForm(juce::Component &owner, const juce::String &title,
                     std::unique_ptr<ClipForm> form, std::function<void()> dismissed = {})
{
    const juce::Component::SafePointer focus{juce::Component::getCurrentlyFocusedComponent()};
    const juce::Component::SafePointer<ClipForm> content{form.get()};
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = title;
    options.dialogBackgroundColour = style::kDeck;
    options.componentToCentreAround = owner.getTopLevelComponent();
    options.resizable = false;
    options.content.setOwned(form.release());
    auto *window = options.launchAsync();
    juce::ModalComponentManager::getInstance()->attachCallback(
        window, juce::ModalCallbackFunction::create(
                    [focus, dismissed = std::move(dismissed)](int)
                    {
                        if (dismissed)
                            dismissed();
                        juce::MessageManager::callAsync(
                            [focus]
                            {
                                if (focus && focus->isShowing())
                                    focus->grabKeyboardFocus();
                            });
                    }));
    juce::MessageManager::callAsync(
        [content]
        {
            if (content && content->isShowing())
                content->focusFirst();
        });
}
} // namespace dj::ui
