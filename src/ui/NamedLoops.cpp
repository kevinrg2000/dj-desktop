#include "ui/DeckPads.h"

#include "app/LiveControls.h"
#include "app/Text.h"
#include "features/clips/ClipForm.h"
#include "features/library/BrowserDialog.h"

#include <cmath>

namespace dj::ui
{
namespace
{
using app::NamedLoopEdit;
using audio::Deck;
using io::NamedLoop;

auto entryTime(double seconds) -> juce::String
{
    const auto cents = static_cast<juce::int64>(std::round(seconds * 100.));
    return juce::String(cents / 6000).paddedLeft('0', 2) + ":" +
           juce::String(cents / 100 % 60).paddedLeft('0', 2) + "." +
           juce::String(cents % 100).paddedLeft('0', 2);
}

auto duration(const app::DeckControls &deck, const NamedLoop &loop) -> juce::String
{
    const auto seconds = loop.end - loop.start;
    if (deck.tempo <= 0.)
        return juce::String(seconds, 3) + " " + tr("s");
    const auto beats = grid::beatsBetween(deck.performanceGrid(), loop.start * deck.sourceRate,
                                          loop.end * deck.sourceRate)
                           .value_or(seconds * deck.tempo / 60.);
    return juce::String(beats, beats < .1 ? 3 : 2) + " " + tr("beats");
}

auto buttonLabel(bool active) -> juce::String { return active ? tr("Activo") : tr("Activar"); }

struct LoopRow final : juce::Component
{
    juce::Label number, name, entry, length;
    CabinButton action, menu{tr("…")};

    LoopRow()
    {
        for (auto *label : {&number, &entry, &length})
            style::describeLabel(*label, style::numberFont(13.F), style::kSecondary,
                                 juce::Justification::centredLeft);
        style::describeLabel(name, style::font(14.F, true), style::kText,
                             juce::Justification::centredLeft);
        for (auto *child :
             std::array<juce::Component *, 6>{&number, &name, &entry, &length, &action, &menu})
            addAndMakeVisible(*child);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(4, 2);
        number.setBounds(area.removeFromLeft(21));
        const auto stored = menu.isVisible();
        auto buttons = area.removeFromRight(stored ? 132 : 173);
        if (stored)
        {
            menu.setBounds(buttons.removeFromRight(38));
            buttons.removeFromRight(4);
        }
        action.setBounds(buttons);
        area.removeFromRight(6);
        if (stored)
        {
            length.setBounds(area.removeFromRight(85));
            const auto stampWidth = std::clamp(
                juce::GlyphArrangement::getStringWidthInt(entry.getFont(), entry.getText()) + 8, 77,
                112);
            entry.setBounds(area.removeFromRight(stampWidth));
        }
        name.setBounds(area);
    }
};

class NamedLoopsPanel final : public juce::Component, private juce::Timer
{
  public:
    NamedLoopsPanel(DeckPads &owner, app::LiveControls &controls, Deck deck,
                    std::uint64_t generation);
    ~NamedLoopsPanel() override { setLookAndFeel(nullptr); }

    void resized() override;
    void paint(juce::Graphics &graphics) override { graphics.fillAll(style::kWell); }
    void refresh();
    void focusClose() { close.grabKeyboardFocus(); }

  private:
    void timerCallback() override { refresh(); }
    auto track() const -> const app::DeckControls &
    {
        return live.decks[static_cast<std::size_t>(deck)];
    }
    void choose(std::size_t slot);
    void context(std::size_t slot);
    void rename(NamedLoopEdit edit);
    void confirm(NamedLoopEdit edit, bool deleting);
    auto commit(const NamedLoopEdit &edit) -> bool;
    void dismiss();
    void showStatus(bool current, bool ready, bool busy, bool looping);

    const SafePointer<DeckPads> origin;
    app::LiveControls &live;
    const Deck deck;
    const std::uint64_t generation;
    const juce::String deckTitle{tr("Mis loops · Deck ") + style::deckLetter(deck)};
    CabinLookAndFeel look;
    juce::Label heading, status;
    std::array<LoopRow, io::TrackMarks::kNamedLoopCount> rows;
    CabinButton retry{tr("Reintentar")}, close{tr("Cerrar")};
    std::optional<NamedLoopEdit> failedEdit;
    juce::String activationError;
};

NamedLoopsPanel::NamedLoopsPanel(DeckPads &owner, app::LiveControls &controls, Deck id,
                                 std::uint64_t expected)
    : origin(&owner), live(controls), deck(id), generation(expected)
{
    setLookAndFeel(&look);
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    const auto source = track().markSource;
    auto title = source ? juce::String::fromUTF8(source->title.c_str()) : juce::String{};
    if (source && title.isEmpty() && !source->path.empty())
        title =
            juce::File{juce::String::fromUTF8(source->path.c_str())}.getFileNameWithoutExtension();
    heading.setText(title.isNotEmpty() ? deckTitle + " · " + title : deckTitle,
                    juce::dontSendNotification);
    heading.setTitle(heading.getText());
    style::describeLabel(heading, style::font(18.F, true), style::kText,
                         juce::Justification::centredLeft);
    style::describeLabel(status, style::font(14.F), style::kSecondary,
                         juce::Justification::centredLeft);
    for (auto *child : std::array<juce::Component *, 4>{&heading, &status, &retry, &close})
        addAndMakeVisible(*child);
    style::describeButton(retry, tr("Reintentar guardar el loop"));
    style::describeButton(close, tr("Cerrar ") + deckTitle);
    close.setName("named-loop-close");
    close.onClick = [this] { dismiss(); };
    retry.onClick = [this]
    {
        if (failedEdit)
            commit(*failedEdit);
    };
    int focusOrder = 1;
    for (std::size_t slot = 0; slot < rows.size(); ++slot)
    {
        auto &row = rows[slot];
        const auto index = juce::String(slot + 1);
        row.number.setText(index, juce::dontSendNotification);
        row.action.setName("named-loop-action-" + index);
        row.menu.setName("named-loop-menu-" + index);
        row.action.setExplicitFocusOrder(focusOrder++);
        row.menu.setExplicitFocusOrder(focusOrder++);
        row.action.onClick = [this, slot] { choose(slot); };
        row.menu.onClick = [this, slot] { context(slot); };
        addAndMakeVisible(row);
    }
    retry.setExplicitFocusOrder(focusOrder++);
    close.setExplicitFocusOrder(focusOrder);
    const auto *window = owner.getTopLevelComponent();
    const auto width = window != &owner ? std::clamp(window->getWidth() - 32, 400, 520) : 520;
    setSize(width, 320);
    refresh();
    startTimerHz(10);
}

void NamedLoopsPanel::resized()
{
    auto area = getLocalBounds().reduced(16, 12);
    heading.setBounds(area.removeFromTop(33));
    status.setBounds(area.removeFromTop(34));
    for (auto &row : rows)
        row.setBounds(area.removeFromTop(43));
    auto actions = area.removeFromBottom(36);
    close.setBounds(actions.removeFromRight(94));
    actions.removeFromRight(8);
    retry.setBounds(actions.removeFromRight(115));
}

void NamedLoopsPanel::dismiss()
{
    if (auto *window = findParentComponentOfClass<juce::DialogWindow>())
        window->exitModalState(0);
}

void NamedLoopsPanel::showStatus(bool current, bool ready, bool busy, bool looping)
{
    const auto &error = track().namedLoopError;
    juce::String value;
    if (!current)
        value = tr("La pista cambió. Vuelve a abrir Mis loops.");
    else if (!track().markSource)
        value = tr("Carga un archivo de audio para guardar sus loops.");
    else if (!ready)
        value = track().markRequest
                    ? tr("Leyendo los loops guardados…")
                    : tr("No se pudieron leer los loops. Vuelve a cargar la pista.");
    else if (busy)
        value = tr("Guardando…");
    else if (error.isNotEmpty())
        value = error;
    else if (activationError.isNotEmpty())
        value = activationError;
    else if (!looping)
        value = tr("Activa un loop y vuelve a Mis loops.");
    status.setColour(juce::Label::textColourId, error.isEmpty() && activationError.isEmpty()
                                                    ? style::kSecondary
                                                    : style::kDanger);
    status.setText(value, juce::dontSendNotification);
    retry.setVisible(current && ready && !busy && error.isNotEmpty() && failedEdit.has_value());
}

void NamedLoopsPanel::refresh()
{
    if (!origin)
        return dismiss();
    const bool current = live.namedLoopTrack(deck, generation);
    const auto &d = track();
    const bool ready = current && d.marksReady;
    const bool busy = d.namedLoopRequest != 0;
    const auto loop = live.currentNamedLoop(deck, generation);
    showStatus(current, ready, busy, loop.has_value());
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        auto &row = rows[i];
        const auto saved = current ? d.namedLoops[i] : std::nullopt;
        const auto name = saved ? juce::String::fromUTF8(saved->name.c_str()) : tr("Libre");
        const bool active = saved && loop && std::abs(loop->start - saved->start) < 1.e-8 &&
                            std::abs(loop->end - saved->end) < 1.e-8;
        const auto label = saved ? buttonLabel(active) : tr("Guardar loop actual");
        const auto reference = deckTitle + " · " + juce::String(i + 1) + " · " + name;
        row.name.setText(current ? name : tr("—"), juce::dontSendNotification);
        row.entry.setText(saved ? entryTime(saved->start) : juce::String{},
                          juce::dontSendNotification);
        row.length.setText(saved ? duration(d, *saved) : juce::String{},
                           juce::dontSendNotification);
        row.action.setButtonText(label);
        row.action.setEnabled(ready && !busy && (saved.has_value() || loop.has_value()));
        row.menu.setVisible(saved.has_value());
        row.menu.setEnabled(ready && !busy);
        style::describeButton(row.menu, tr("Opciones · ") + reference);
        style::describeButton(row.action, label + " · " + reference,
                              active ? style::kLoopActive : style::kPanel,
                              active ? style::kWell : style::kText);
        row.resized();
    }
}

auto NamedLoopsPanel::commit(const NamedLoopEdit &edit) -> bool
{
    if (!origin || !live.namedLoopTrack(deck, generation))
        return false;
    activationError.clear();
    failedEdit = edit;
    const auto accepted = live.editNamedLoop(deck, generation, edit);
    refresh();
    return accepted;
}

void NamedLoopsPanel::choose(std::size_t slot)
{
    if (!origin || !live.namedLoopTrack(deck, generation))
        return;
    if (const auto &saved = track().namedLoops[slot])
    {
        activationError = live.activateNamedLoop(deck, generation, slot, *saved);
        refresh();
        return;
    }
    if (const auto loop = live.currentNamedLoop(deck, generation))
        rename({slot,
                {},
                NamedLoop{(tr("Loop ") + juce::String(slot + 1)).toStdString(), loop->start,
                          loop->end}});
}

void NamedLoopsPanel::rename(NamedLoopEdit edit)
{
    const auto title = edit.previous ? tr("Renombrar loop") : tr("Guardar loop actual");
    auto form = std::make_unique<ClipForm>(title, deckTitle + " · " + juce::String(edit.slot + 1),
                                           tr("Guardar"));
    auto &text = form->edits[0];
    text.setInputRestrictions(120);
    text.setComponentID("named-loop-name");
    text.setText(juce::String::fromUTF8(edit.replacement->name.c_str()), false);
    form->field(text, tr("Nombre del loop"));
    form->accepted =
        [safe = SafePointer<NamedLoopsPanel>{this}, &text, edit = std::move(edit)]() mutable
    {
        if (!safe || !safe->origin || !safe->live.namedLoopTrack(safe->deck, safe->generation))
            return tr("La pista cambió. Cancela y vuelve a abrir Mis loops.");
        edit.replacement->name = text.getText().trim().toStdString();
        if (safe->commit(edit))
            return juce::String{};
        const auto &error = safe->track().namedLoopError;
        return error.isNotEmpty() ? error : tr("El loop cambió. Vuelve a elegir la ranura.");
    };
    openForm(*this, title, std::move(form), {});
}

void NamedLoopsPanel::confirm(NamedLoopEdit edit, bool deleting)
{
    const auto title = deleting ? tr("Borrar loop guardado") : tr("Reemplazar loop guardado");
    const auto name = juce::String::fromUTF8(edit.previous->name.c_str());
    browserDialog::confirm(*this, title, deckTitle + " · " + name,
                           deleting ? tr("Borrar") : tr("Reemplazar"),
                           [safe = SafePointer<NamedLoopsPanel>{this}, edit = std::move(edit)]
                           {
                               if (safe)
                                   safe->commit(edit);
                           });
}

void NamedLoopsPanel::context(std::size_t slot)
{
    const auto saved = track().namedLoops[slot];
    if (!origin || !live.namedLoopTrack(deck, generation) || !saved)
        return;
    juce::PopupMenu menu;
    menu.addSectionHeader(deckTitle + " · " + juce::String(slot + 1));
    menu.addItem(1, tr("Renombrar"));
    menu.addItem(2, tr("Reemplazar por el loop actual"),
                 live.currentNamedLoop(deck, generation).has_value());
    menu.addItem(3, tr("Borrar"));
    menu.showMenuAsync(
        juce::PopupMenu::Options{}.withTargetComponent(rows[slot].menu),
        [safe = SafePointer<NamedLoopsPanel>{this}, slot, saved](int choice)
        {
            if (!safe || !safe->origin ||
                !safe->live.namedLoopTrack(safe->deck, safe->generation) ||
                safe->track().namedLoops[slot] != saved)
                return;
            if (choice == 1)
                safe->rename({slot, saved, saved});
            if (choice == 2)
                if (const auto loop = safe->live.currentNamedLoop(safe->deck, safe->generation))
                    safe->confirm({slot, saved, NamedLoop{saved->name, loop->start, loop->end}},
                                  false);
            if (choice == 3)
                safe->confirm({slot, saved, {}}, true);
        });
}
} // namespace

void DeckPads::showNamedLoops()
{
    const auto generation = controls.decks[static_cast<std::size_t>(deck)].generation;
    auto panel = std::make_unique<NamedLoopsPanel>(*this, controls, deck, generation);
    const juce::Component::SafePointer focus{&shortcuts};
    const juce::Component::SafePointer content{panel.get()};
    juce::DialogWindow::LaunchOptions options;
    options.dialogTitle = tr("Mis loops · Deck ") + style::deckLetter(deck);
    options.dialogBackgroundColour = style::kWell;
    options.componentToCentreAround = getTopLevelComponent();
    options.resizable = false;
    options.content.setOwned(panel.release());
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
                content->focusClose();
        });
}
} // namespace dj::ui
