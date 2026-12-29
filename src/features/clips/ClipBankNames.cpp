#include "features/clips/ClipPanel.h"

#include "app/ClipStudio.h"
#include "app/Text.h"
#include "ui/SoundNameDialog.h"

namespace dj::ui
{
namespace
{
// JUCE selects an unselected row before its click callback. Intercept only the
// context gesture and forward ordinary gestures to the native list row.
class BankNameRow final : public juce::Component
{
  public:
    std::function<void(const juce::MouseEvent &)> context;

  private:
    void mouseDown(const juce::MouseEvent &event) override
    {
        popup = event.mods.isPopupMenu();
        if (popup)
        {
            if (context)
                context(event);
        }
        else if (auto *row = getParentComponent())
            row->mouseDown(event.getEventRelativeTo(row));
    }

    void mouseUp(const juce::MouseEvent &event) override
    {
        if (auto *row = getParentComponent(); row && !popup)
            row->mouseUp(event.getEventRelativeTo(row));
    }

    void mouseDrag(const juce::MouseEvent &event) override
    {
        if (auto *row = getParentComponent(); row && !popup)
            row->mouseDrag(event.getEventRelativeTo(row));
    }

    void mouseDoubleClick(const juce::MouseEvent &event) override
    {
        if (auto *row = getParentComponent(); row && !popup)
            row->mouseDoubleClick(event.getEventRelativeTo(row));
    }

    bool popup{};
};
} // namespace

auto ClipPanel::refreshComponentForRow(int row, bool, juce::Component *existing)
    -> juce::Component *
{
    auto fresh = existing ? std::unique_ptr<BankNameRow>{} : std::make_unique<BankNameRow>();
    auto *child = existing ? static_cast<BankNameRow *>(existing) : fresh.release();
    child->setAccessible(false);
    child->setWantsKeyboardFocus(false);
    child->context = [this, row](const juce::MouseEvent &event) { showBankNameMenu(row, event); };
    return child;
}

void ClipPanel::showBankNameMenu(int row, const juce::MouseEvent &event)
{
    if (!studio.ready() || !juce::isPositiveAndBelow(row, getNumRows()))
        return;
    juce::PopupMenu menu;
    menu.addItem(1, tr("Renombrar…"), !studio.busy());
    menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetScreenArea(juce::Rectangle<int>{
                           event.getScreenPosition().x, event.getScreenPosition().y, 1, 1}),
                       [safe = SafePointer<ClipPanel>{this}, row, version = studio.version(),
                        project = studio.project().id,
                        id = studio.project().clips[static_cast<std::size_t>(row)].id](int result)
                       {
                           if (!safe || result != 1 || safe->studio.version() != version ||
                               safe->studio.project().id != project ||
                               !juce::isPositiveAndBelow(row, safe->getNumRows()) ||
                               safe->studio.project().clips[static_cast<std::size_t>(row)].id != id)
                               return;
                           safe->renameBankClip(row);
                       });
}

void ClipPanel::renameBankClip(int row)
{
    if (!studio.ready() || studio.busy() || !juce::isPositiveAndBelow(row, getNumRows()))
        return;
    const auto &project = studio.project();
    const auto &clip = project.clips[static_cast<std::size_t>(row)];
    SoundNameDialog::launch(
        bank, tr("Renombrar toma"), clipText(clip.name),
        [safe = SafePointer<ClipPanel>{this}, row, version = studio.version(),
         active = studio.active(), projectId = project.id, clipId = clip.id](juce::String value)
        {
            if (!safe || safe->studio.active() != active || safe->studio.version() != version ||
                safe->studio.project().id != projectId ||
                !juce::isPositiveAndBelow(row, safe->getNumRows()) ||
                safe->studio.project().clips[static_cast<std::size_t>(row)].id != clipId)
                return tr("El Banco cambió. Vuelve a elegir la toma.");
            if (!safe->studio.renameClip(row, std::move(value)))
                return tr("No se pudo guardar el nombre. Reintenta.");
            return juce::String{};
        });
}
} // namespace dj::ui
