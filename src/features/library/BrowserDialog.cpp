#include "features/library/BrowserDialog.h"

#include "app/Text.h"

namespace dj::ui::browserDialog
{
namespace
{
class Sheet final : public juce::Component
{
  public:
    Sheet(const juce::String &title, const juce::String &body, const juce::String &action)
        : cancel(tr("Cancelar")), apply(action)
    {
        setLookAndFeel(&look);
        setFocusContainerType(FocusContainerType::keyboardFocusContainer);
        style::describeLabel(heading, style::font(20.0F, true), style::kText,
                             juce::Justification::centredLeft);
        style::describeLabel(message, style::font(14.0F), style::kSecondary,
                             juce::Justification::centredLeft);
        style::describeButton(cancel, tr("Cancelar"));
        style::describeButton(apply, action, style::kText, style::kWell);
        heading.setText(title, juce::dontSendNotification);
        message.setText(body, juce::dontSendNotification);
        cancel.onClick = [this] { close(); };
        apply.onClick = [this]
        {
            if (accepted)
                accepted();
            close();
        };
        for (auto *child : std::array<juce::Component *, 4>{&heading, &message, &cancel, &apply})
            addAndMakeVisible(*child);
        setSize(480, 222);
    }

    ~Sheet() override { setLookAndFeel(nullptr); }

    void resized() override
    {
        auto area = getLocalBounds().reduced(22, 12);
        heading.setBounds(area.removeFromTop(38));
        message.setBounds(area.removeFromTop(82));
        auto actions = area.removeFromBottom(42);
        apply.setBounds(actions.removeFromRight(177));
        cancel.setBounds(actions.removeFromRight(106));
        if (field)
            field->setBounds(area.reduced(2, 4));
    }

    void addField(juce::Component &component, int height)
    {
        field = &component;
        addAndMakeVisible(component);
        setSize(480, 222 + height);
    }

    void focusField()
    {
        if (field)
            field->grabKeyboardFocus();
        else
            cancel.grabKeyboardFocus();
    }

    CabinLookAndFeel look;
    juce::Label heading, message;
    CabinButton cancel, apply;
    juce::TextEditor editor;
    juce::ComboBox options;
    juce::Component deckGroup;
    std::array<juce::ToggleButton, 2> deckSelection;
    std::function<void()> accepted;

  private:
    void close()
    {
        if (auto *dialog = findParentComponentOfClass<juce::DialogWindow>())
            dialog->exitModalState(0);
    }
    juce::Component *field{};
};

void open(juce::Component &owner, const juce::String &title, std::unique_ptr<Sheet> sheet)
{
    const juce::Component::SafePointer trigger{juce::Component::getCurrentlyFocusedComponent()};
    const juce::Component::SafePointer<Sheet> content{sheet.get()};
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = title;
    options.dialogBackgroundColour = style::kDeck;
    options.componentToCentreAround = owner.getTopLevelComponent();
    options.resizable = false;
    options.content.setOwned(sheet.release());
    auto *window = options.launchAsync();
    juce::ModalComponentManager::getInstance()->attachCallback(
        window, juce::ModalCallbackFunction::create(
                    [trigger](int)
                    {
                        juce::MessageManager::callAsync(
                            [trigger]
                            {
                                if (trigger && trigger->isShowing())
                                    trigger->grabKeyboardFocus();
                            });
                    }));
    juce::MessageManager::callAsync(
        [content]
        {
            if (content && content->isShowing())
                content->focusField();
        });
}
} // namespace

void readOnly(juce::Component &owner, const juce::String &title, const juce::String &name,
              const juce::String &details)
{
    auto sheet = std::make_unique<Sheet>(title, name, tr("Cerrar"));
    sheet->cancel.setVisible(false);
    auto &editor = sheet->editor;
    editor.setComponentID("library-analysis-details");
    editor.setTitle(title);
    editor.setMultiLine(true, true);
    editor.setReadOnly(true);
    editor.setColour(juce::TextEditor::backgroundColourId, style::kPanel);
    editor.setColour(juce::TextEditor::textColourId, style::kText);
    editor.setFont(style::font(15.F));
    editor.setText(details, false);
    editor.setCaretPosition(0);
    sheet->addField(editor, 201);
    open(owner, title, std::move(sheet));
}

void confirm(juce::Component &owner, juce::String title, juce::String message, juce::String action,
             std::function<void()> accepted)
{
    auto sheet = std::make_unique<Sheet>(title, message, action);
    sheet->accepted = std::move(accepted);
    open(owner, title, std::move(sheet));
}

void text(juce::Component &owner, juce::String title, juce::String message, juce::String initial,
          std::function<void(juce::String)> accepted)
{
    auto sheet = std::make_unique<Sheet>(title, message, tr("Guardar lista"));
    auto *field = sheet.get();
    field->editor.setTitle(tr("Nombre de lista"));
    field->editor.setColour(juce::TextEditor::backgroundColourId, style::kPanel);
    field->editor.setColour(juce::TextEditor::textColourId, style::kText);
    field->editor.setColour(juce::TextEditor::focusedOutlineColourId, style::kFocus);
    field->editor.setInputRestrictions(80);
    field->editor.setText(initial, false);
    field->editor.selectAll();
    field->editor.onTextChange = [field]
    { field->apply.setEnabled(field->editor.getText().trim().isNotEmpty()); };
    field->apply.setEnabled(initial.trim().isNotEmpty());
    field->accepted = [field, action = std::move(accepted)]
    { action(field->editor.getText().trim()); };
    field->addField(field->editor, 42);
    open(owner, title, std::move(sheet));
}

void choose(juce::Component &owner, juce::String title, juce::String message,
            juce::StringArray choices, std::function<void(int)> accepted)
{
    auto sheet = std::make_unique<Sheet>(title, message, tr("Confirmar"));
    auto *field = sheet.get();
    field->options.setTitle(tr("Elige una lista"));
    field->options.setTextWhenNothingSelected(tr("Elige una lista"));
    field->options.addItemList(choices, 1);
    field->options.onChange = [field]
    { field->apply.setEnabled(field->options.getSelectedId() != 0); };
    field->apply.setEnabled(false);
    field->accepted = [field, action = std::move(accepted)]
    { action(field->options.getSelectedItemIndex()); };
    field->addField(field->options, 42);
    open(owner, title, std::move(sheet));
}

void decks(juce::Component &owner, juce::String title, juce::String message, juce::String action,
           const std::array<juce::String, 2> &names, const std::array<bool, 2> &enabled,
           std::function<void(bool, bool)> accepted)
{
    auto sheet = std::make_unique<Sheet>(title, message, action);
    auto *field = sheet.get();
    for (std::size_t i = 0; i < names.size(); ++i)
    {
        auto &button = field->deckSelection[i];
        button.setButtonText(juce::String{i == 0 ? "A" : "B"} + tr(" · ") + names[i]);
        button.setEnabled(enabled[i]);
        button.setColour(juce::ToggleButton::textColourId, style::kText);
        button.setBounds(0, static_cast<int>(i) * 28, 430, 28);
        button.onClick = [field]
        {
            field->apply.setEnabled(field->deckSelection[0].getToggleState() ||
                                    field->deckSelection[1].getToggleState());
        };
        field->deckGroup.addAndMakeVisible(button);
    }
    field->apply.setEnabled(false);
    field->accepted = [field, callback = std::move(accepted)]
    {
        callback(field->deckSelection[0].getToggleState(),
                 field->deckSelection[1].getToggleState());
    };
    field->addField(field->deckGroup, 65);
    open(owner, title, std::move(sheet));
}
} // namespace dj::ui::browserDialog
