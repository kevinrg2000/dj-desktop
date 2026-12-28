#include "ui/WaveOverview.h"

#include "app/LiveControls.h"
#include "app/Text.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace dj::ui
{
namespace
{
enum Choice
{
    kSetEntry = 1,
    kSetExit,
    kRemoveEntry,
    kRemoveExit
};

auto contextClick(const juce::MouseEvent &event) -> bool
{
    return event.mods.isPopupMenu() || (event.mods.isCtrlDown() && event.mods.isLeftButtonDown());
}

auto markHint() -> juce::String
{
    return tr("Clic derecho o Mayús + F10 para marcar entrada o salida.");
}

void addActions(juce::PopupMenu &menu, const waveDrawing::Markers &marks, double seconds)
{
    const auto entryAllowed = !marks.exit || seconds < *marks.exit;
    const auto exitAllowed = !marks.entry || seconds > *marks.entry;
    menu.addItem(kSetEntry, tr("Marcar entrada aquí"), entryAllowed);
    menu.addItem(kSetExit, tr("Marcar salida aquí"), exitAllowed);
    if (!entryAllowed || !exitAllowed)
        menu.addSectionHeader(tr("La entrada debe quedar antes de la salida"));
    menu.addSeparator();
    menu.addItem(kRemoveEntry,
                 tr("Quitar entrada") +
                     (marks.entry ? tr(" · ") + app::transitionTime(*marks.entry) : juce::String{}),
                 marks.entry.has_value());
    menu.addItem(kRemoveExit,
                 tr("Quitar salida") +
                     (marks.exit ? tr(" · ") + app::transitionTime(*marks.exit) : juce::String{}),
                 marks.exit.has_value());
}
} // namespace

void WaveOverview::updateMarkContext(const app::TrackInfo &track, const app::DeckControls &controls)
{
    const auto next = track.loading ? 0 : track.generation;
    if (next != markGeneration)
    {
        closeTransitionMenu();
        trackName = track.name;
        markGeneration = next;
    }
    const auto identified = next && controls.markSource && !controls.markSource->identity.empty() &&
                            controls.generation == next;
    const auto ready = identified && controls.marksReady && !controls.transitionRequest;
    if (markIdentified != identified || markReady != ready)
    {
        markIdentified = identified;
        markReady = ready;
        describeMarks();
    }
}

void WaveOverview::describeMarks()
{
    auto description = tr("Usa las flechas para avanzar o retroceder un segundo.");
    if (live)
        description += " " + markHint();
    if (marks.entry)
        description += tr(" Entrada · ") + app::transitionTime(*marks.entry);
    if (marks.exit)
        description += tr(" Salida · ") + app::transitionTime(*marks.exit);
    setDescription(description);
    if (live)
        setTooltip(markHint());
}

auto WaveOverview::timeAt(float x) const -> double
{
    const auto area = getLocalBounds().toFloat().reduced(4.F, 2.F);
    return area.getWidth() > 0.F
               ? duration *
                     std::clamp(static_cast<double>((x - area.getX()) / area.getWidth()), 0., 1.)
               : position;
}

void WaveOverview::closeTransitionMenu()
{
    if (menuWindow)
        menuWindow->exitModalState(0);
    menuWindow = nullptr;
}

void WaveOverview::openTransitionMenu(double seconds, juce::Rectangle<int> anchor)
{
    if (!live || !isEnabled() || duration <= 0. || !markGeneration ||
        !live->namedLoopTrack(deck, markGeneration) || menuWindow)
        return;
    const auto time =
        marks.sampleRate > 0.
            ? std::clamp(std::round(seconds * marks.sampleRate) / marks.sampleRate, 0., duration)
            : seconds;
    juce::PopupMenu menu;
    menu.addSectionHeader(tr("Deck") + " " + style::deckLetter(deck) + tr(" · ") +
                          app::transitionTime(time));
    menu.addSectionHeader(trackName.substring(0, 44));
    if (markReady)
        addActions(menu, marks, time);
    else
    {
        const auto &controls = live->decks[static_cast<std::size_t>(deck)];
        if (!markIdentified)
            menu.addItem(5, tr("Guarda la pista para conservar marcas"), false, false);
        else if (controls.markRequest || controls.transitionRequest)
            menu.addItem(5, tr("Marcas en preparación"), false, false);
        else
            menu.addItem(5, tr("No se pudieron leer las marcas. Vuelve a cargar la pista."), false,
                         false);
    }
    const auto *modalBefore = getCurrentlyModalComponent();
    const auto generation = markGeneration;
    menu.showMenuAsync(
        juce::PopupMenu::Options{}.withTargetComponent(this).withTargetScreenArea(anchor),
        [safe = SafePointer<WaveOverview>{this}, generation, time, previousEntry = marks.entry,
         previousExit = marks.exit](int action)
        {
            if (!safe || safe->markGeneration != generation)
                return;
            safe->menuWindow = nullptr;
            if (action >= kSetEntry && action <= kRemoveExit)
            {
                const auto mark = action == kSetEntry || action == kRemoveEntry
                                      ? app::TransitionMark::entry
                                      : app::TransitionMark::exit;
                const auto next =
                    action == kSetEntry || action == kSetExit ? std::optional{time} : std::nullopt;
                safe->live->editTransitionMark(safe->deck, generation,
                                               {mark, next, previousEntry, previousExit});
            }
            if (safe->isShowing() && safe->getPeer() != nullptr && safe->isEnabled())
                safe->grabKeyboardFocus();
        });
    if (auto *modal = getCurrentlyModalComponent(); modal != modalBefore)
        menuWindow = modal;
}

void WaveOverview::mouseDown(const juce::MouseEvent &event)
{
    markGesture = contextClick(event);
    if (!markGesture)
    {
        juce::Slider::mouseDown(event);
        return;
    }

    const auto screen = event.getScreenPosition();
    openTransitionMenu(timeAt(event.position.x), {screen.x, screen.y, 1, 1});
}

void WaveOverview::mouseDrag(const juce::MouseEvent &event)
{
    if (!markGesture)
        juce::Slider::mouseDrag(event);
}

void WaveOverview::mouseUp(const juce::MouseEvent &event)
{
    if (!std::exchange(markGesture, false))
        juce::Slider::mouseUp(event);
}

void WaveOverview::mouseMove(const juce::MouseEvent &event)
{
    juce::Slider::mouseMove(event);
    if (!live)
        return;
    const auto width = getLocalBounds().toFloat().reduced(4.F, 2.F).getWidth();
    const auto tolerance = width > 0.F ? duration * 5. / width : 0.;
    auto visible = marks;
    if (!drawSavedLoops)
    {
        visible.savedLoop.reset();
        visible.namedLoops = {};
    }
    const auto help = waveDrawing::referenceHelp(visible, timeAt(event.position.x), tolerance);
    setTooltip(help.isNotEmpty() ? help : markHint());
}
} // namespace dj::ui
