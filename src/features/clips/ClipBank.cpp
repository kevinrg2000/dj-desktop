#include "features/clips/ClipPanel.h"

#include "app/ClipStudio.h"
#include "app/Text.h"

#include <algorithm>

namespace dj::ui
{
void ClipPanel::setDeckColours(app::DeckColours pair)
{
    deckColours = pair;
    for (std::size_t i = 0; i < send.size(); ++i)
    {
        const auto deck = static_cast<audio::Deck>(i);
        const auto solid = style::deckColour(deck, pair);
        style::describeButton(send[i], send[i].getButtonText(), solid,
                              style::textOnDeckColour(solid));
        style::describeButton(play[i], play[i].getButtonText(), style::kPanel,
                              style::deckText(deck, pair));
    }
    timeline.setDeckColours(pair);
    bank.repaint();
    repaint();
}

namespace
{
class BankRemovalDialog final : public juce::Component
{
  public:
    BankRemovalDialog(const juce::String &title, const juce::String &names,
                      const juce::String &action, std::function<juce::String()> submit)
        : cancel(submit ? tr("Cancelar") : tr("Cerrar")), confirm(action)
    {
        setLookAndFeel(&look);
        style::describeLabel(heading, style::font(16.F, true), style::kText,
                             juce::Justification::centredLeft);
        heading.setText(title, juce::dontSendNotification);
        heading.setComponentID("clips-bank-delete-message");
        addAndMakeVisible(heading);
        details.setMultiLine(true);
        details.setReadOnly(true);
        details.setScrollbarsShown(true);
        details.setText(names, false);
        details.setCaretPosition(0);
        details.setTitle(tr("Tomas y patrones"));
        details.setComponentID("clips-bank-delete-details");
        addAndMakeVisible(details);
        setupButton(cancel, "clips-cancel");
        cancel.onClick = [this] { dismiss(); };
        if (submit)
        {
            setupButton(confirm, "clips-confirm");
            confirm.onClick = [this, submit = std::move(submit)]
            {
                const auto error = submit();
                if (error.isEmpty())
                    dismiss();
                else
                    heading.setText(error, juce::dontSendNotification);
            };
        }
        setSize(490, 295);
    }

    ~BankRemovalDialog() override { setLookAndFeel(nullptr); }
    void focusCancel() { cancel.grabKeyboardFocus(); }

    void resized() override
    {
        auto area = getLocalBounds().reduced(16);
        heading.setBounds(area.removeFromTop(58));
        auto buttons = area.removeFromBottom(34);
        if (confirm.isVisible())
        {
            confirm.setBounds(buttons.removeFromRight(156));
            buttons.removeFromRight(8);
        }
        cancel.setBounds(buttons.removeFromRight(92));
        details.setBounds(area.withTrimmedBottom(8));
    }

  private:
    void setupButton(CabinButton &button, const char *id)
    {
        style::describeButton(button, button.getButtonText());
        button.setComponentID(id);
        addAndMakeVisible(button);
    }
    void dismiss()
    {
        if (auto *window = findParentComponentOfClass<juce::DialogWindow>())
            window->exitModalState(0);
    }

    CabinLookAndFeel look;
    juce::Label heading;
    juce::TextEditor details;
    CabinButton cancel, confirm;
};

auto patternNames(const clips::Project &project, int index) -> juce::StringArray
{
    juce::StringArray labels;
    const auto contains = [index](const auto &parts)
    {
        return std::ranges::any_of(parts, [index](const auto &part) { return part.clip == index; });
    };
    if (contains(project.parts))
        labels.add(clipText(project.title));
    for (const auto &pattern : project.others)
        if (contains(pattern.parts))
            labels.add(clipText(pattern.title));
    return labels;
}

void showRemovalDialog(juce::Component &owner, juce::Component &bank,
                       std::unique_ptr<BankRemovalDialog> dialog)
{
    const juce::Component::SafePointer<BankRemovalDialog> content{dialog.get()};
    const juce::Component::SafePointer<juce::Component> focus{&bank};
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = tr("Borrar tomas del Banco");
    options.dialogBackgroundColour = style::kDeck;
    options.componentToCentreAround = owner.getTopLevelComponent();
    options.resizable = false;
    options.content.setOwned(dialog.release());
    auto *window = options.launchAsync();
    juce::ModalComponentManager::getInstance()->attachCallback(
        window, juce::ModalCallbackFunction::create(
                    [focus](int)
                    {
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
                content->focusCancel();
        });
}
} // namespace

void ClipPanel::configureBank()
{
    wire(deleteBank, "clips-bank-delete", tr("Borrar…"), [this] { confirmBankRemoval(); });
    deleteBank.setTitle(tr("Borrar tomas seleccionadas del Banco"));
    bank.setComponentID("clips-bank");
    bank.setTitle(tr("Banco. Intro añade las tomas. Eliminar abre la confirmación."));
    bank.setMultipleSelectionEnabled(true);
    bank.setColour(juce::ListBox::backgroundColourId, style::kDeck);
    addAndMakeVisible(bank);
    bankEmpty.toFront(false);
}

auto ClipPanel::bankRows(const juce::SparseSet<int> &rows) const -> std::vector<int>
{
    std::vector<int> result;
    const auto count = static_cast<int>(studio.project().clips.size());
    for (int i = 0; i < rows.size(); ++i)
        if (juce::isPositiveAndBelow(rows[i], count))
            result.push_back(rows[i]);
    return result;
}

void ClipPanel::refreshBank(bool switched)
{
    const juce::ScopedValueSetter guard(refreshingBank, true);
    bank.updateContent();
    bank.repaint();
    const auto size = getNumRows();
    if (switched)
    {
        bank.deselectAllRows();
        if (size)
            bank.selectRow(0);
    }
    else if (pendingBankRow >= 0 && !studio.busy())
    {
        if (pendingBankSize == size)
        {
            bank.deselectAllRows();
            if (size)
                bank.selectRow(std::min(pendingBankRow, size - 1));
        }
        pendingBankRow = -1;
        pendingBankSize = -1;
    }
    else if (size > bankSize)
        bank.selectRow(size - 1);
    bankSize = size;
    bankTitle.setText(tr("Banco · ") + juce::String(size), juce::dontSendNotification);
    timeline.setBankClips(bankRows(bank.getSelectedRows()));
}

void ClipPanel::confirmBankRemoval()
{
    const auto rows = bankRows(bank.getSelectedRows());
    if (!studio.ready() || studio.busy() || rows.empty())
        return;
    const auto &project = studio.project();
    juce::StringArray lines;
    bool inUse = false;
    for (const auto row : rows)
    {
        const auto &clip = project.clips[static_cast<std::size_t>(row)];
        const auto patternsInUse = patternNames(project, row);
        inUse |= !patternsInUse.isEmpty();
        lines.add(clipText(clip.name) +
                  (patternsInUse.isEmpty()
                       ? juce::String{}
                       : tr(" · Se usa en ") + patternsInUse.joinIntoString(", ")));
    }
    const auto count = juce::String(static_cast<int>(rows.size())) +
                       (rows.size() == 1 ? tr(" toma") : tr(" tomas"));
    const auto title = inUse ? tr("No se borró ninguna toma. Revisa los patrones donde se usan.")
                             : tr("¿Borrar ") + count + tr(" del Banco de ") +
                                   clipText(project.name) + tr("? Los archivos se conservan.");
    if (inUse)
        return showRemovalDialog(
            *this, bank,
            std::make_unique<BankRemovalDialog>(title, lines.joinIntoString("\n"), juce::String{},
                                                std::function<juce::String()>{}));
    const auto submit = [safe = SafePointer<ClipPanel>{this}, rows,
                         revision = studio.version()]() -> juce::String
    {
        if (!safe)
            return {};
        if (safe->studio.version() != revision || safe->studio.busy() ||
            rows != safe->bankRows(safe->bank.getSelectedRows()))
            return tr("El Banco cambió. Cierra y selecciona las tomas de nuevo.");
        if (!safe->studio.removeClips(rows))
            return tr("No se pudo guardar. Reintenta.");
        safe->pendingBankRow = rows.front();
        safe->pendingBankSize = safe->getNumRows() - static_cast<int>(rows.size());
        return {};
    };
    showRemovalDialog(*this, bank,
                      std::make_unique<BankRemovalDialog>(title, lines.joinIntoString("\n"),
                                                          tr("Borrar ") + count, submit));
}

auto ClipPanel::getNumRows() -> int { return static_cast<int>(studio.project().clips.size()); }

auto ClipPanel::getNameForRow(int row) -> juce::String
{
    if (!juce::isPositiveAndBelow(row, getNumRows()))
        return {};
    const auto &clip = studio.project().clips[static_cast<std::size_t>(row)];
    const auto origin = clip.source == 3   ? tr("Percusión")
                        : clip.source == 0 ? tr("Deck A")
                        : clip.source == 1 ? tr("Deck B")
                                           : tr("Máster");
    return clipText(clip.name) + tr(" · ") + origin +
           (studio.wave(row) ? tr(" · ") + (clip.steps ? juce::String(clip.steps) + tr(" pasos")
                                                       : juce::String(clip.bars) + tr(" compases"))
                             : tr(" · Toma no disponible"));
}

auto ClipPanel::getTooltipForRow(int row) -> juce::String { return getNameForRow(row); }

auto ClipPanel::getDragSourceDescription(const juce::SparseSet<int> &rows) -> juce::var
{
    const auto chosen = bankRows(rows);
    if (studio.busy() || chosen.empty() ||
        std::ranges::any_of(chosen, [this](int index) { return !studio.wave(index); }))
        return {};
    return clipBankDrag(studio.version(), chosen);
}

void ClipPanel::paintListBoxItem(int row, juce::Graphics &g, int width, int height, bool selected)
{
    if (!juce::isPositiveAndBelow(row, getNumRows()))
        return;
    const auto &clip = studio.project().clips[static_cast<std::size_t>(row)];
    const auto available = studio.wave(row) != nullptr;
    const auto accent = available ? clipColour(clip.source, deckColours) : style::kScale;
    auto bounds = juce::Rectangle<float>{0.5F, 0.5F, static_cast<float>(width) - 2.F,
                                         static_cast<float>(height) - 5.F};
    g.setColour(clipFill(clip.source, available, deckColours));
    g.fillRoundedRectangle(bounds, 3.F);
    g.setColour(selected ? style::kFocus : accent);
    g.drawRoundedRectangle(bounds, 3.F, selected ? 2.F : 1.F);
    auto inner = bounds.getLargestIntegerWithin().reduced(8, 0);
    const auto duration = available ? clipSource(clip.source) + tr(" · ") +
                                          (clip.steps ? juce::String(clip.steps) + tr(" p.")
                                                      : juce::String(clip.bars) + tr(" c."))
                                    : tr("No disponible");
    auto suffix = inner.removeFromRight(available ? 55 : 79);
    g.setFont(style::font(13.F, true));
    g.setColour(available ? clipInk(clip.source, deckColours) : style::kScale);
    g.drawFittedText(clipText(clip.name), inner, juce::Justification::centredLeft, 1);
    g.drawFittedText(duration, suffix, juce::Justification::centredRight, 1);
}

void ClipPanel::selectedRowsChanged(int)
{
    if (refreshingBank)
        return;
    timeline.setBankClips(bankRows(bank.getSelectedRows()));
    refreshEditor();
    refreshOutput();
}
void ClipPanel::listBoxItemDoubleClicked(int, const juce::MouseEvent &) { addSelected(); }
void ClipPanel::returnKeyPressed(int) { addSelected(); }
void ClipPanel::deleteKeyPressed(int) { confirmBankRemoval(); }
void ClipPanel::addSelected()
{
    const auto rows = bankRows(bank.getSelectedRows());
    if (!studio.busy() && !rows.empty())
        timeline.addClips(rows);
}
} // namespace dj::ui
