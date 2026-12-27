#include "features/recording/MasterPanel.h"

#include "app/MasterStudio.h"
#include "app/Text.h"
#include "features/library/BrowserDialog.h"

#include <algorithm>

namespace dj::ui
{
void MasterPanel::selectFolder(const juce::File &folder)
{
    studio.selectFolder(folder);
    update();
}

void MasterPanel::chooseFolder()
{
    if (studio.busy() || chooser)
        return;
    chooser =
        std::make_unique<juce::FileChooser>(tr("Elige una carpeta para tus grabaciones"),
                                            studio.folder(), juce::String{}, true, false, this);
    choose.setEnabled(false);
    const SafePointer<MasterPanel> safe{this};
    chooser->launchAsync(juce::FileBrowserComponent::openMode |
                             juce::FileBrowserComponent::canSelectDirectories,
                         [safe](const juce::FileChooser &dialog)
                         {
                             if (!safe)
                                 return;
                             const auto folder = dialog.getResult();
                             juce::MessageManager::callAsync(
                                 [safe, folder]
                                 {
                                     if (!safe)
                                         return;
                                     safe->chooser.reset();
                                     if (folder != juce::File{})
                                         safe->selectFolder(folder);
                                     else
                                         safe->update();
                                 });
                         });
}

void MasterPanel::refreshRecovery()
{
    const auto *row = selectedPart();
    const auto selected = recoveryAllowed && row && !row->journal.empty();
    const auto free = studio.freeBytes();
    constexpr auto header = recording::MasterRun::kHeaderBytes;
    constexpr auto frame = recording::MasterRun::kFrameBytes;
    const auto fits =
        selected && free && *free >= header && row->frames <= (*free - header) / frame;
    recover.setEnabled(fits);
    const auto warning = selected && !fits;
    const auto reason = tr("Revisa el espacio libre y vuelve a elegir la carpeta para recuperar.");
    recover.setTooltip(warning ? reason : juce::String{});
    const auto hint = warning ? reason : tr("Cada WAV ocupa menos de 2 GiB.");
    if (partsHint.getText() != hint)
    {
        partsHint.setText(hint, juce::dontSendNotification);
        partsHint.setTooltip(hint);
    }
}

void MasterPanel::selectedRowsChanged(int) { refreshRecovery(); }

void MasterPanel::returnKeyPressed(int)
{
    if (recover.isEnabled())
        requestRecovery();
}

void MasterPanel::requestRecovery()
{
    const auto *row = selectedPart();
    if (!recover.isEnabled() || studio.busy() || !row || row->journal.empty() ||
        juce::Component::getCurrentlyModalComponent() != nullptr)
        return;
    const auto &available = studio.recoveries();
    const auto candidate =
        std::ranges::find(available, row->journal, &app::RecoveryChoice::journal);
    if (candidate == available.end())
        return;
    const auto &choice = *candidate;
    const auto details = choice.label + " · " + row->duration + " · " + row->size + "\n\n" +
                         tr("Se guardará el prefijo verificado en la carpeta elegida. "
                            "El archivo original se conserva.");
    const SafePointer<MasterPanel> safe{this};
    browserDialog::confirm(*this, tr("Recuperar en un WAV nuevo"), details, tr("Guardar copia"),
                           [safe, choice]
                           {
                               if (!safe || safe->studio.busy())
                                   return;
                               safe->studio.recover(choice);
                               safe->update();
                           });
}
} // namespace dj::ui
