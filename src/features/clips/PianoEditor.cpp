#include "features/clips/PianoEditor.h"

#include "app/ClipStudio.h"
#include "app/Text.h"
#include "features/clips/ClipTimeline.h"

#include <algorithm>

namespace dj::ui
{
namespace
{
constexpr auto kQuiet = juce::dontSendNotification;

void button(juce::Component &parent, CabinButton &control, const juce::String &id,
            const juce::String &text, std::function<void()> action)
{
    control.setComponentID(id);
    control.setButtonText(text);
    style::describeButton(control, text);
    control.onClick = std::move(action);
    parent.addAndMakeVisible(control);
}

void label(juce::Component &parent, juce::Label &control, const juce::String &text,
           bool heading = false)
{
    style::describeLabel(control, style::font(heading ? 14.F : 12.F, heading),
                         heading ? style::kText : style::kSecondary,
                         juce::Justification::centredLeft);
    control.setText(text, kQuiet);
    parent.addAndMakeVisible(control);
}

void combo(juce::Component &parent, FocusedComboBox &control, const char *id,
           const juce::String &title)
{
    control.setComponentID(id);
    control.setTitle(title);
    parent.addAndMakeVisible(control);
}

} // namespace

PianoEditor::PianoEditor(app::ClipStudio &model) : studio(model), score(studio)
{
    setComponentID("clips-piano-editor");
    setTitle(tr("Piano del carril"));
    configureHeader();
    configureSidebar();
    configureScore();
    int order = 1;
    const auto tabOrder = std::to_array<juce::Component *>(
        {&overview, &bars, &undo, &redo, &lanes[0], &lanes[1], &lanes[2], &lanes[3], &laneName,
         &saveName, &take, &root, &score, &centre, &duration, &remove});
    for (auto *control : tabOrder)
        control->setExplicitFocusOrder(order++);
}

void PianoEditor::configureHeader()
{
    button(*this, overview, "clips-piano-overview", tr("Ver carriles"),
           [this]
           {
               if (onClose)
                   onClose();
           });
    label(*this, heading, {}, true);
    combo(*this, bars, "clips-piano-bar", tr("Compás visible"));
    bars.onChange = [this] { score.setBar(bars.getSelectedId()); };
    button(*this, undo, "clips-piano-undo", tr("Deshacer"),
           [this]
           {
               score.cancel();
               studio.undo();
           });
    button(*this, redo, "clips-piano-redo", tr("Rehacer"),
           [this]
           {
               score.cancel();
               studio.redo();
           });
}

void PianoEditor::configureSidebar()
{
    label(*this, lanesLabel, tr("Carriles"), true);
    for (std::size_t i = 0; i < lanes.size(); ++i)
    {
        button(*this, lanes[i], "clips-piano-lane-" + juce::String(static_cast<int>(i) + 1), {},
               [this, i] { chooseLane(static_cast<int>(i)); });
        lanes[i].setColour(juce::TextButton::buttonOnColourId, style::kLoopActive);
        lanes[i].setColour(juce::TextButton::textColourOnId, style::kWell);
    }
    label(*this, nameLabel, tr("Nombre del carril"));
    laneName.setComponentID("clips-piano-name");
    laneName.setTitle(nameLabel.getText());
    laneName.setInputRestrictions(24);
    laneName.onReturnKey = [this] { renameLane(); };
    laneName.onEscapeKey = [this] { laneName.setText(clipText(displayedName)); };
    laneName.onTextChange = [this]
    {
        saveName.setEnabled(studio.ready() && !studio.busy() &&
                            laneName.getText().trim() != clipText(displayedName));
    };
    addAndMakeVisible(laneName);
    button(*this, saveName, "clips-piano-rename", tr("Guardar"), [this] { renameLane(); });
    saveName.setTitle(tr("Guardar nombre del carril"));
    label(*this, bankLabel, tr("Banco"), true);
    label(*this, takeLabel, tr("Toma para la próxima nota"));
    combo(*this, take, "clips-piano-take", takeLabel.getText());
    take.setTextWhenNothingSelected(tr("Sin tomas"));
    take.onChange = [this]
    {
        const auto index = take.getSelectedId() - 1;
        if (!juce::isPositiveAndBelow(index, static_cast<int>(studio.project().clips.size())))
            return;
        takeIds[static_cast<std::size_t>(score.lane())] =
            studio.project().clips[static_cast<std::size_t>(index)].id;
        refreshTake();
    };
    label(*this, rootLabel, tr("Nota de referencia"));
    combo(*this, root, "clips-piano-root", rootLabel.getText());
    for (int note = 0; note <= clips::kMaxNote; ++note)
        root.addItem(pianoNoteName(note), note + 1);
    root.onChange = [this]
    {
        score.cancel();
        studio.setRootNote(take.getSelectedId() - 1, root.getSelectedId() - 1);
        refreshTake();
    };
    label(*this, referenceLabel, {});
}

void PianoEditor::configureScore()
{
    viewport.setComponentID("clips-piano-scroll");
    viewport.setViewedComponent(&score, false);
    viewport.setScrollBarsShown(true, false);
    viewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
    addAndMakeVisible(viewport);
    score.onNotice = [this](const auto &message, bool error)
    {
        if (onNotice)
            onNotice(message, error);
    };
    score.onPreview = [this](const auto &message, bool error)
    {
        if (onPreview)
            onPreview(message, error);
    };
    score.onChange = [this] { refreshScoreControls(); };
    score.revealRow = [this](int row, bool centred) { reveal(row, centred); };
    label(*this, readout, {});
    readout.setComponentID("clips-piano-readout");
    readout.setColour(juce::Label::textColourId, style::kLoopActive);
    button(*this, centre, "clips-piano-centre", tr("Centrar referencia"),
           [this]
           {
               score.centre();
               focusScore();
           });
    label(*this, durationLabel, tr("Duración"));
    combo(*this, duration, "clips-piano-duration", durationLabel.getText());
    duration.onChange = [this]
    {
        score.changeDuration(duration.getSelectedId());
        refreshScoreControls();
    };
    button(*this, remove, "clips-piano-remove", tr("Quitar nota"), [this] { score.remove(); });
}

void PianoEditor::focusScore()
{
    if (score.isShowing())
        score.grabKeyboardFocus();
}

void PianoEditor::open(int lane, int bar, int tick, std::optional<clips::Part> part, int bankIndex)
{
    const auto &project = studio.project();
    if (projectId != project.id)
    {
        projectId = project.id;
        takeIds = {};
    }
    if (juce::isPositiveAndBelow(bankIndex, static_cast<int>(project.clips.size())) &&
        takeIds[static_cast<std::size_t>(lane)].empty())
        takeIds[static_cast<std::size_t>(lane)] =
            project.clips[static_cast<std::size_t>(bankIndex)].id;
    score.open(lane, bar, tick, part);
    displayedName.clear();
    refresh();
}

void PianoEditor::chooseLane(int lane)
{
    open(lane, score.bar(), (score.bar() - 1) * clips::kBar, {}, -1);
    focusScore();
}

void PianoEditor::renameLane()
{
    const auto name = laneName.getText().trim().toStdString();
    if (!clips::validSoundName(name))
    {
        if (onNotice)
            onNotice(tr("Escribe un nombre válido para el carril."), true);
        return;
    }
    if (name == displayedName)
        return;
    auto project = studio.project();
    project.laneNames[static_cast<std::size_t>(score.lane())] = name;
    if (studio.edit(std::move(project)))
        saveName.setEnabled(false);
}

auto PianoEditor::help() const -> juce::String
{
    return score.selected() ? tr("Arrastra para mover. Borde derecho o Mayús y flechas para "
                                 "duración. Alt y borde izquierdo para recortar.")
                            : tr("Clic o Intro para colocar. Arrastra hacia la derecha para "
                                 "alargar. Esc cancela el gesto.");
}

void PianoEditor::refresh()
{
    refreshSidebar();
    refreshTake();
    score.refresh();
}

void PianoEditor::refreshSidebar()
{
    const auto &project = studio.project();
    for (std::size_t i = 0; i < lanes.size(); ++i)
    {
        auto &lane = lanes[i];
        const auto name =
            juce::String(static_cast<int>(i) + 1) + " · " + clipText(project.laneNames[i]);
        lane.setButtonText(name);
        lane.setTitle(tr("Abrir piano de ") + name);
        lane.setTooltip(lane.getTitle());
        lane.setToggleState(static_cast<int>(i) == score.lane(), kQuiet);
    }
    const auto enabled = studio.ready() && !studio.busy();
    const auto &name = project.laneNames[static_cast<std::size_t>(score.lane())];
    if (displayedName != name)
    {
        displayedName = name;
        laneName.setText(clipText(name), false);
    }
    laneName.setReadOnly(!enabled);
    saveName.setEnabled(enabled && laneName.getText().trim() != clipText(displayedName));
    heading.setText(tr("Piano · ") + clipText(name) + " / " + clipText(project.title), kQuiet);
    heading.setTooltip(heading.getText());
    undo.setEnabled(enabled && studio.canUndo());
    redo.setEnabled(enabled && studio.canRedo());
}

void PianoEditor::refreshTake()
{
    const auto &clips = studio.project().clips;
    const auto count = static_cast<int>(clips.size());
    bool changed = count != take.getNumItems();
    for (int i = 0; !changed && i < count; ++i)
        changed = take.getItemText(i) != clipText(clips[static_cast<std::size_t>(i)].name);
    if (changed)
    {
        take.clear(kQuiet);
        for (int i = 0; i < count; ++i)
            take.addItem(clipText(clips[static_cast<std::size_t>(i)].name), i + 1);
    }
    auto &id = takeIds[static_cast<std::size_t>(score.lane())];
    const auto found = std::ranges::find(clips, id, &clips::Clip::id);
    const auto index =
        found == clips.end() ? (clips.empty() ? -1 : 0) : static_cast<int>(found - clips.begin());
    id = index < 0 ? std::string{} : clips[static_cast<std::size_t>(index)].id;
    take.setSelectedId(index + 1, kQuiet);
    take.setEnabled(index >= 0);
    score.setTake(index);
    const auto available = index >= 0 && studio.wave(index);
    root.setEnabled(available && studio.ready() && !studio.busy());
    root.setSelectedId(index < 0 ? 0 : score.reference() + 1, kQuiet);
    const auto capacity = index < 0 ? 0 : clips[static_cast<std::size_t>(index)].ticks();
    const auto text = available ? tr("Toma original · ") + juce::String(capacity) +
                                      (capacity == 1 ? tr(" paso") : tr(" pasos"))
                      : index < 0 ? tr("Crea o graba una toma en el Banco.")
                                  : tr("Toma no disponible.");
    referenceLabel.setText(text, kQuiet);
    referenceLabel.setTooltip(text);
    root.setTooltip(tr("La nota de referencia reproduce la toma sin transposición."));
}

void PianoEditor::refreshCombo(juce::ComboBox &control, int count)
{
    if (control.getNumItems() == count)
        return;
    control.clear(kQuiet);
    for (int value = 1; value <= count; ++value)
        control.addItem((&control == &bars ? tr("Compás ") : juce::String{}) + juce::String(value),
                        value);
}

void PianoEditor::refreshScoreControls()
{
    refreshCombo(bars, studio.project().bars);
    bars.setSelectedId(score.bar(), kQuiet);
    const auto part = score.selected();
    refreshCombo(duration, score.durationLimit());
    duration.setSelectedId(part ? part->length : 0, kQuiet);
    const auto enabled = part && studio.ready() && !studio.busy();
    duration.setEnabled(enabled && studio.wave(part->clip) && score.durationLimit() > 1);
    remove.setEnabled(enabled);
    readout.setText(score.readout(), kQuiet);
}

void PianoEditor::visibilityChanged()
{
    if (!isVisible())
        score.cancel();
}

auto PianoEditor::keyPressed(const juce::KeyPress &key) -> bool
{
    if (key.isKeyCode(juce::KeyPress::escapeKey) && !laneName.hasKeyboardFocus(true))
    {
        if (onClose)
            onClose();
        return true;
    }
    return false;
}
} // namespace dj::ui
