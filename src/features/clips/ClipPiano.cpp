#include "features/clips/ClipPanel.h"

#include "app/ClipStudio.h"
#include "app/Text.h"

namespace dj::ui
{
void ClipPanel::configurePiano()
{
    wire(openPiano, "clips-open-piano", tr("Piano"), [this] { showPiano(true); });
    addChildComponent(piano);
    piano.onClose = [this] { showPiano(false); };
    piano.onNotice = [this](const auto &message, bool error) { showNotice(message, error); };
    piano.onPreview = [this](const auto &message, bool error) { showDragNotice(message, error); };
}

void ClipPanel::showPiano(bool open)
{
    if (piano.isVisible() == open || (open && !studio.ready()))
        return;
    const auto &project = studio.project();
    if (!open)
    {
        const auto bar = piano.bar();
        timeline.returnFromPiano(piano.lane(),
                                 bar == pianoEntryBar ? std::nullopt : std::optional{bar},
                                 piano.selected());
    }
    piano.setVisible(open);
    refreshPianoVisibility();
    resized();
    if (open)
    {
        const auto index = timeline.selected();
        const auto selection = index < 0
                                   ? std::nullopt
                                   : std::optional{project.parts[static_cast<std::size_t>(index)]};
        const auto currentBar = timeline.visibleBar() > 0
                                    ? timeline.visibleBar()
                                    : std::min(timeline.tick() / clips::kBar + 1, project.bars);
        pianoEntryBar = currentBar;
        piano.open(timeline.lane(), currentBar, timeline.tick(), selection,
                   bank.getNumSelectedRows() == 1 ? bank.getSelectedRow() : -1);
        piano.focusScore();
    }
    else if (openPiano.isShowing())
        openPiano.grabKeyboardFocus();
    refreshNotice();
}

void ClipPanel::refreshPianoVisibility()
{
    const auto overview = !piano.isVisible();
    const auto controls = std::to_array<juce::Component *>(
        {&sourceLabel, &source,    &lengths,     &startMode,  &mark,          &capture,
         &empty[0],    &empty[1],  &captureInfo, &next,       &progressBar,   &snapLabel,
         &snap,        &bankTitle, &bank,        &bankEmpty,  &preservePitch, &deleteBank,
         &makeSound,   &hearSound, &patterns,    &visibleBar, &summary,       &hint,
         &openPiano,   &timeline,  &split,       &duplicate,  &trim,          &remove,
         &undo,        &redo,      &add,         &back,       &forward,       &cursorValue,
         &duration,    &prevBlock, &nextBlock,   &unlink,     &shorten,       &repeat,
         &variation,   &newPattern});
    for (auto *control : controls)
        control->setVisible(overview);
    if (overview)
    {
        refreshCapture();
        refreshPatterns();
        bankEmpty.setVisible(getNumRows() == 0);
    }
    else
        for (auto &block : blocks)
            block.setVisible(false);
}
} // namespace dj::ui
