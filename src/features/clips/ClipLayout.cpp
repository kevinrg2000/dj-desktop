#include "features/clips/ClipPanel.h"

#include "app/ClipStudio.h"
#include "app/Text.h"

namespace dj::ui
{
namespace
{
auto panelInset(int width) -> int { return std::clamp(width / 106, 8, 18); }
auto headerHeight(int width) -> int { return std::clamp(width / 26, 42, 56); }

void put(juce::Component &component, juce::Rectangle<int> &row, int width, int gap = 6)
{
    component.setBounds(row.removeFromLeft(width));
    row.removeFromLeft(gap);
}

void putRight(juce::Component &component, juce::Rectangle<int> &row, int width, int gap = 6)
{
    component.setBounds(row.removeFromRight(width));
    row.removeFromRight(gap);
}

auto sourceName(int index) -> juce::String
{
    return index == 0 ? tr("Deck A") : index == 1 ? tr("Deck B") : tr("Máster");
}
} // namespace

void ClipPanel::wire(juce::TextButton &control, const juce::String &id, const juce::String &text,
                     std::function<void()> action)
{
    control.setComponentID(id);
    control.setButtonText(text);
    style::describeButton(control, text);
    control.onClick = std::move(action);
    addAndMakeVisible(control);
}

void ClipPanel::caption(juce::Label &control, const juce::String &text, bool prominent)
{
    style::describeLabel(control, style::font(prominent ? 16.F : 13.F, prominent),
                         prominent ? style::kText : style::kSecondary,
                         juce::Justification::centredLeft);
    control.setText(text, juce::dontSendNotification);
    addAndMakeVisible(control);
}

void ClipPanel::configureControls()
{
    configureProject();
    configureDecks();
    configureCapture();
    configureEditor();
    configureStudio();
    int order = 1;
    const auto tabOrder = std::to_array<juce::Component *>({&projects,
                                                            &newProject,
                                                            &helpButton,
                                                            &play[0],
                                                            &play[1],
                                                            &send[0],
                                                            &send[1],
                                                            &collapse,
                                                            &source,
                                                            &lengths,
                                                            &startMode,
                                                            &mark,
                                                            &capture,
                                                            &empty[0],
                                                            &empty[1],
                                                            &snap,
                                                            &deleteBank,
                                                            &bank,
                                                            &timeline,
                                                            &split,
                                                            &duplicate,
                                                            &trim,
                                                            &remove,
                                                            &undo,
                                                            &redo,
                                                            &add,
                                                            &back,
                                                            &scope,
                                                            &previewDestination,
                                                            &listen,
                                                            &previewRangeButton,
                                                            &samplerSend});
    for (auto *component : tabOrder)
        component->setExplicitFocusOrder(order++);
    forward.setExplicitFocusOrder(order);
}

void ClipPanel::configureProject()
{
    wire(newProject, "clips-new", tr("Nuevo proyecto…"), [this] { createProject(); });
    wire(helpButton, "clips-help", tr("Ayuda"), [this] { help(); });
    caption(heading, tr("Compases"), true);
    caption(sourceLabel, tr("Fuente"));
    caption(tempo, {});
    caption(captureInfo, {});
    captureInfo.setComponentID("clips-capture-state");
    caption(next, {});
    next.setComponentID("clips-capture-time");
    caption(bankTitle, tr("Banco"));
    bankTitle.setColour(juce::Label::textColourId, style::kText);
    bankTitle.setFont(style::font(13.F, true));
    caption(bankEmpty, tr("Crea un sonido o graba una toma."));
    caption(snapLabel, tr("Ajuste"));
    caption(cursorValue, {});
    cursorValue.setJustificationType(juce::Justification::centredRight);
    cursorValue.setComponentID("clips-cursor");
    caption(summary, {});
    summary.setComponentID("clips-selection-count");
    caption(hint, {});
    hint.setComponentID("clips-gesture-hint");
    hint.setJustificationType(juce::Justification::centredRight);
    caption(notice, {});
    notice.setComponentID("clips-notice");
    addAndMakeVisible(projects);
    projects.setComponentID("clips-projects");
    projects.setTitle(tr("Proyecto de compases"));
    projects.onChange = [this] { studio.select(projects.getSelectedId() - 1); };
    wire(collapse, "clips-back-to-cabin", tr("Volver a cabina"),
         [this]
         {
             if (onCollapse)
                 onCollapse();
         });
}

void ClipPanel::configureDecks()
{
    for (std::size_t i = 0; i < play.size(); ++i)
    {
        const auto deck = static_cast<audio::Deck>(i);
        const auto letter = style::deckLetter(deck);
        const juce::String suffix{i == 0 ? "a" : "b"};
        wire(play[i], ("clips-play-" + suffix).toRawUTF8(), tr("Reproducir ") + letter,
             [this, deck, i]
             {
                 if (playing[i])
                     session.pause(deck);
                 else
                     session.play(deck);
             });
        wire(send[i], ("clips-send-" + suffix).toRawUTF8(), tr("Enviar a ") + letter + tr("…"),
             [this, deck] { sendMix(deck); });
        style::describeButton(send[i], send[i].getButtonText(), style::deckColour(deck),
                              style::kWell);
        wire(empty[i], ("clips-eject-" + suffix).toRawUTF8(), tr("Vaciar ") + letter + tr("…"),
             [this, deck] { eject(deck); });
        style::describeButton(play[i], play[i].getButtonText(), style::kPanel,
                              style::deckColour(deck));
    }
}

void ClipPanel::configureCapture()
{
    wire(mark, "clips-mark", tr("Marcar 1"), [this] { triggerMark(); });
    wire(capture, "clips-capture", tr("Grabar desde el próximo 1"), [this] { triggerCapture(); });
    style::describeButton(capture, capture.getButtonText(), style::kWarningBackground,
                          style::kWarningText);

    addAndMakeVisible(lengths);
    lengths.setComponentID("clips-length");
    lengths.setTitle(tr("Duración de captura"));
    for (const auto bars : kCaptureBars)
        lengths.addItem(juce::String{bars} + (bars == 1 ? tr(" compás") : tr(" compases")), bars);
    lengths.setSelectedId(2, juce::dontSendNotification);
    lengths.onChange = [this] { captureSelectionChanged(); };
    addAndMakeVisible(source);
    source.setComponentID("clips-source");
    source.setTitle(tr("Fuente de grabación"));
    for (int i = 0; i < 3; ++i)
        source.addItem(sourceName(i), i + 1);
    source.setSelectedId(1, juce::dontSendNotification);
    source.onChange = [this]
    {
        startMode.setSelectedId(kManualCapture, juce::dontSendNotification);
        startMode.setTitle(tr("Inicio de captura del deck ") +
                           style::deckLetter(static_cast<audio::Deck>(sourceIndex())));
        captureSelectionChanged();
    };
    addAndMakeVisible(startMode);
    startMode.setComponentID("clips-start-mode");
    startMode.setTitle(tr("Inicio de captura del deck A"));
    startMode.addItem(tr("Manual"), kManualCapture);
    startMode.addItem(tr("Rejilla"), kGridCapture);
    startMode.setSelectedId(kManualCapture, juce::dontSendNotification);
    startMode.onChange = [this] { captureSelectionChanged(); };
    addAndMakeVisible(progressBar);
    progressBar.setTextToDisplay({});
    progressBar.setPercentageDisplay(false);
    progressBar.setColour(juce::ProgressBar::foregroundColourId, style::kDeckA);
    progressBar.setColour(juce::ProgressBar::backgroundColourId, style::kRule);
}

void ClipPanel::configureEditor()
{
    wire(add, "clips-add", tr("Añadir en el cursor"), [this] { addSelected(); });
    wire(undo, "clips-undo", tr("Deshacer"), [this] { timeline.undo(); });
    wire(redo, "clips-redo", tr("Rehacer"), [this] { timeline.redo(); });
    wire(back, "clips-back", tr("‹"), [this] { timeline.moveCursor(-1); });
    wire(forward, "clips-forward", tr("›"), [this] { timeline.moveCursor(1); });
    back.setTitle(tr("Retroceder cursor"));
    forward.setTitle(tr("Avanzar cursor"));
    wire(split, "clips-divide", tr("Dividir"),
         [this] { timeline.cutSelected(timeline.tick(), timeline.tick()); });
    wire(trim, "clips-trim", tr("Quitar tramo…"), [this] { trimClip(); });
    wire(remove, "clips-remove", tr("Quitar clip"), [this] { timeline.deleteSelected(); });
    wire(duplicate, "clips-duplicate", tr("Duplicar"), [this] { timeline.duplicateSelected(); });
    duplicate.setTooltip(tr("Repetir a continuación en este carril"));
    addAndMakeVisible(snap);
    snap.setComponentID("clips-snap");
    snap.setTitle(tr("Ajuste de compases"));
    snap.addItemList({tr("1 compás"), tr("1 tiempo"), tr("½ tiempo"), tr("¼ tiempo")}, 1);
    snap.setSelectedId(3, juce::dontSendNotification);
    snap.onChange = [this]
    {
        const auto index = snap.getSelectedId() - 1;
        if (juce::isPositiveAndBelow(index, static_cast<int>(kSnapSteps.size())))
            timeline.setSnap(kSnapSteps[static_cast<std::size_t>(index)]);
    };
    configureBank();
    addAndMakeVisible(timeline);
    timeline.onNotice = [this](const juce::String &text, bool error) { showNotice(text, error); };
    timeline.onPreview = [this](const juce::String &text, bool error)
    { showDragNotice(text, error); };
    timeline.onSelection = [this] { refreshEditor(); };
}

void ClipPanel::layoutHeader(juce::Rectangle<int> row, bool compact)
{
    const auto height = compact ? 26 : 30;
    row = row.withSizeKeepingCentre(row.getWidth(), height);
    putRight(collapse, row, compact ? 102 : 116);
    putRight(take[1], row, compact ? 84 : 98);
    putRight(take[0], row, compact ? 84 : 98);
    putRight(play[1], row, compact ? 108 : 114);
    putRight(play[0], row, compact ? 108 : 114);
    heading.setVisible(!compact);
    if (!compact)
        put(heading, row, 75, 3);
    put(projects, row, std::clamp(row.getWidth() - 270, 108, 248));
    put(tempo, row, 100, 4);
    put(newProject, row, 112, 4);
    helpButton.setBounds(row.removeFromLeft(44));
}

void ClipPanel::layoutCapture(juce::Rectangle<int> row, bool compact)
{
    const auto height = compact ? 26 : 30;
    const auto narrow = getWidth() < 1024;
    const auto gap = narrow ? 3 : 6;
    row = row.withSizeKeepingCentre(row.getWidth(), height);
    sourceLabel.setVisible(!narrow);
    if (!narrow)
        put(sourceLabel, row, 40, 4);
    put(source, row, 79, gap);
    put(lengths, row, 102, gap);
    startMode.setVisible(sourceIndex() < 2);
    if (startMode.isVisible())
        put(startMode, row, narrow ? 86 : 94, gap);
    mark.setVisible(!useGridCapture());
    if (mark.isVisible())
        put(mark, row, 72, gap);
    put(capture, row, compact ? 172 : 186, gap);
    putRight(snap, row, 108, gap);
    putRight(snapLabel, row, 41, 2);
    putRight(empty[1], row, 67, gap);
    putRight(empty[0], row, 67, gap);
    if (!narrow)
        row.removeFromRight(3);
    row = row.withSizeKeepingCentre(row.getWidth(), 36);
    captureInfo.setBounds(row.removeFromTop(15));
    progressBar.setBounds(row.removeFromBottom(4));
    next.setBounds(row);
}

void ClipPanel::layoutTools(juce::Rectangle<int> row)
{
    const auto height = std::min(row.getHeight() - 2, getWidth() < 1120 ? 26 : 30);
    row = row.withSizeKeepingCentre(row.getWidth(), height);
    put(split, row, 58);
    put(duplicate, row, 72);
    put(trim, row, 104);
    put(remove, row, 80);
    put(undo, row, 77);
    put(redo, row, 72);
    put(add, row, 132);
    put(back, row, 28, 4);
    put(forward, row, 28);
    cursorValue.setBounds(row);
}

void ClipPanel::resized()
{
    const auto inset = panelInset(getWidth());
    const auto compact = getWidth() < 1120 || getHeight() < 510;
    auto area = getLocalBounds().reduced(inset, 0);
    layoutHeader(area.removeFromTop(compact ? 36 : headerHeight(getWidth())), compact);
    layoutCapture(area.removeFromTop(compact ? 37 : 45), compact);
    auto status = area.removeFromBottom(compact ? 23 : 30);
    notice.setBounds(status);
    layoutStudio(area, compact);
}

void ClipPanel::layoutStudio(juce::Rectangle<int> area, bool compact)
{
    const int h = compact ? 30 : 38;
    auto output = area.removeFromBottom(h + 4).reduced(0, 3);
    put(scope, output, 125);
    put(previewDestination, output, compact ? 118 : 158);
    put(listen, output, compact ? 88 : 104);
    put(previewRangeButton, output, 78);
    putRight(send[1], output, 102);
    putRight(send[0], output, 102);
    if (!compact)
        putRight(samplerSend, output, 158);
    putRight(saveWav, output, 128, 13);
    if (playbackRoute() == audio::PreviewRoute::master)
    {
        route.setBounds(output.removeFromTop(output.getHeight() / 2));
        publicNotice.setBounds(output);
    }
    else
        route.setBounds(output);
    auto scenes =
        area.removeFromBottom(std::clamp(area.getHeight() - 3 * h - 150, 36, 62)).reduced(0, 3);
    put(duration, scenes, compact ? 125 : 160);
    for (auto &button : blocks)
        put(button, scenes, (getWidth() - (compact ? 304 : 360)) / 4);
    put(prevBlock, scenes, 28, 3);
    put(nextBlock, scenes, 28, 3);
    unlink.setBounds(scenes);
    auto actions = area.removeFromBottom(h).reduced(0, 2);
    put(patterns, actions, compact ? 170 : 240);
    put(shorten, actions, 100);
    put(repeat, actions, 88);
    put(variation, actions, 143);
    put(newPattern, actions, 113);
    if (compact)
        putRight(samplerSend, actions, 158);
    auto toolsRow = area.removeFromBottom(h);
    layoutTools(toolsRow);
    auto bankArea = area.removeFromLeft(std::clamp(getWidth() / 5, 175, 325));
    area.removeFromLeft(10);
    auto bankHeader = bankArea.removeFromTop(26);
    putRight(deleteBank, bankHeader, 72, 4);
    bankTitle.setBounds(bankHeader);
    auto buttons = bankArea.removeFromBottom(h).reduced(0, 2);
    putRight(hearSound, buttons, 52);
    makeSound.setBounds(buttons);
    bank.setRowHeight(compact ? 32 : 40);
    bank.setBounds(bankArea);
    bankEmpty.setBounds(bankArea.removeFromTop(48));
    auto modes = area.removeFromTop(h).reduced(0, 2);
    put(visibleBar, modes, compact ? 148 : 187);
    put(summary, modes, compact ? 122 : 180, 4);
    hint.setBounds(modes);
    timeline.setBounds(area);
}

void ClipPanel::paint(juce::Graphics &g)
{
    g.fillAll(style::kDeck);
    g.setColour(style::kRule);
    const auto inset = panelInset(getWidth());
    for (const auto y :
         {(getWidth() < 1120 || getHeight() < 510 ? 36 : headerHeight(getWidth())) - 1,
          notice.getY()})
        g.drawHorizontalLine(y, static_cast<float>(inset), static_cast<float>(getWidth() - inset));
}

auto ClipPanel::keyPressed(const juce::KeyPress &key) -> bool
{
    if (bank.hasKeyboardFocus(true) && key.isKeyCode(juce::KeyPress::escapeKey))
    {
        bank.deselectAllRows();
        return true;
    }
    if (timeline.hasKeyboardFocus(true) && key.getModifiers().isCommandDown() &&
        !key.getModifiers().isShiftDown() && (key.isKeyCode('D') || key.isKeyCode('d')))
    {
        timeline.duplicateSelected();
        return true;
    }
    if (!key.getModifiers().isCommandDown() ||
        (key.getTextCharacter() != 'z' && key.getTextCharacter() != 'Z'))
        return false;
    if (key.getModifiers().isShiftDown())
        timeline.redo();
    else
        timeline.undo();
    return true;
}

} // namespace dj::ui
