#include "features/clips/ClipPanel.h"

#include "app/ClipStudio.h"
#include "app/Text.h"
#include "features/clips/ClipForm.h"
#include "features/clips/StudioForms.h"
#include "features/library/BrowserDialog.h"

#include <algorithm>

namespace dj::ui
{
namespace
{
auto tempoHundredths(juce::String value) -> int
{
    const auto cleaned = value.trim().replaceCharacter(',', '.');
    const auto dot = cleaned.indexOfChar('.');
    const auto integer = dot < 0 ? cleaned : cleaned.substring(0, dot);
    const auto fraction = dot < 0 ? juce::String{} : cleaned.substring(dot + 1);
    if (integer.length() < 2 || integer.length() > 3 || !integer.containsOnly("0123456789") ||
        (dot >= 0 &&
         (fraction.isEmpty() || fraction.length() > 2 || !fraction.containsOnly("0123456789"))))
        return 0;
    return integer.getIntValue() * 100 + fraction.paddedRight('0', 2).getIntValue();
}

struct DeckGuard
{
    std::uint64_t generation{}, activity{};

    [[nodiscard]] auto unchanged(const app::Session &session, audio::Deck deck) const -> bool
    {
        return generation == session.loadGeneration(deck) && activity == session.activity(deck);
    }
};

auto observe(const app::Session &session, audio::Deck deck) -> DeckGuard
{
    return {session.loadGeneration(deck), session.activity(deck)};
}

} // namespace

void ClipPanel::createProject()
{
    if (studio.busy())
        return;
    const auto title = tr("Nuevo proyecto");
    auto form =
        std::make_unique<ClipForm>(title,
                                   tr("De uno a ocho compases por patrón en 4/4 y cuatro carriles. "
                                      "El tempo queda fijo al crear el proyecto."),
                                   tr("Crear proyecto"));
    auto *content = form.get();
    auto &name = content->edits[0];
    auto &tempoInput = content->edits[1];
    name.setComponentID("clips-project-name");
    tempoInput.setComponentID("clips-project-bpm");
    name.setInputRestrictions(30);
    name.setText(tr("Montaje ") +
                 juce::String{static_cast<int>(studio.projects().size() + 1)}.paddedLeft('0', 2));
    name.selectAll();
    tempoInput.setInputRestrictions(6, "0123456789.,");
    tempoInput.setText("120");
    content->field(name, tr("Nombre"));
    content->field(tempoInput, tr("BPM manual · 60 a 200"));
    content->accepted = [safe = SafePointer<ClipPanel>{this}, content]() -> juce::String
    {
        if (!safe)
            return {};
        if (safe->studio.busy())
            return tr("Espera a que termine la operación anterior.");
        const auto nameValue = content->edits[0].getText().trim();
        const auto bpm100 = tempoHundredths(content->edits[1].getText());
        if (nameValue.isEmpty() ||
            std::ranges::any_of(safe->studio.projects(), [&](const auto &project)
                                { return clipText(project.name).equalsIgnoreCase(nameValue); }))
            return tr("Escribe un nombre nuevo.");
        if (bpm100 < 6000 || bpm100 > 20000)
            return tr("Escribe un BPM de 60 a 200 con hasta dos decimales.");
        safe->studio.create(nameValue, bpm100);
        return {};
    };
    openForm(*this, title, std::move(form));
}

void ClipPanel::eject(audio::Deck deck)
{
    if (!session.canEject(deck))
        return;
    const auto guard = observe(session, deck);
    const auto letter = style::deckLetter(deck);
    const auto title = tr("Vaciar deck ") + letter;
    browserDialog::confirm(
        *this, title,
        tr("Se retirará la pista de este deck. El archivo y el proyecto se conservan."), title,
        [safe = SafePointer<ClipPanel>{this}, deck, guard]
        {
            if (!safe)
                return;
            if (!guard.unchanged(safe->session, deck) || !safe->session.canEject(deck) ||
                !safe->session.eject(deck))
                safe->showNotice(
                    tr("El estado del deck cambió. Vuelve a revisar antes de vaciarlo."));
            else
                safe->showNotice(tr("Deck vacío. Ya puedes enviar una mezcla."));
        });
}

void ClipPanel::trimClip()
{
    const auto i = timeline.selected();
    if (i < 0 || studio.busy())
        return;
    const auto &project = studio.project();
    const auto part = project.parts[static_cast<std::size_t>(i)];
    const auto title = tr("Quitar tramo del carril ") + juce::String{part.lane + 1};
    auto form = std::make_unique<ClipForm>(
        title,
        tr("Elige inicio y final. El hueco queda en silencio y la toma original se conserva."),
        tr("Quitar tramo"));
    auto *content = form.get();
    const auto end = part.start + part.length;
    const auto step = timeline.snap();
    content->choices[0].setComponentID("clips-trim-from");
    content->choices[1].setComponentID("clips-trim-to");
    for (int tick = part.start; tick <= end; ++tick)
        if (tick == part.start || tick == end || tick % step == 0)
            for (auto *combo : {&content->choices[0], &content->choices[1]})
                combo->addItem(clipPosition(tick), tick + 1);
    const auto cursor = timeline.tick();
    const auto start =
        cursor >= part.start && cursor < end && cursor % step == 0 ? cursor : part.start;
    content->choices[0].setSelectedId(start + 1);
    content->choices[1].setSelectedId(std::min(end, (start / step + 1) * step) + 1);
    content->field(content->choices[0], tr("Desde"));
    content->field(content->choices[1], tr("Hasta"));
    content->accepted = [safe = SafePointer<ClipPanel>{this}, content, part, i,
                         id = project.id]() -> juce::String
    {
        if (!safe)
            return {};
        const auto &current = safe->studio.project();
        if (safe->studio.busy() || current.id != id || safe->timeline.selected() != i ||
            !juce::isPositiveAndBelow(i, static_cast<int>(current.parts.size())) ||
            current.parts[static_cast<std::size_t>(i)] != part)
            return tr("El montaje cambió. Vuelve a elegir el fragmento.");
        const auto from = content->choices[0].getSelectedId() - 1;
        const auto to = content->choices[1].getSelectedId() - 1;
        if (from < part.start || to <= from || to > part.start + part.length)
            return tr("El final debe ir después del inicio.");
        safe->timeline.cutSelected(from, to);
        return {};
    };
    openForm(*this, title, std::move(form));
}

void ClipPanel::sendMix(audio::Deck deck)
{
    showOutputForm(*this, studio, session, static_cast<int>(deck), scope.getSelectedId() == 2);
}

void ClipPanel::help()
{
    browserDialog::confirm(
        *this, tr("Ayuda de Compases"),
        tr("⌘ + clic añade o quita de la selección. Mayús + clic elige un rango. "
           "Arrastra desde un hueco para seleccionar, con ⌘ para pintar o con Opción para quitar. "
           "Arrastra un clip elegido para mover el grupo o con ⌘ para copiar. Las flechas mueven "
           "el grupo y Mayús + flechas mueve el cursor. Intro añade el Banco al cursor. "
           "Eliminar actúa sobre la colección enfocada. ⌘ + Z deshace."),
        tr("Entendido"), {});
}
void ClipPanel::showNotice(const juce::String &text, bool error)
{
    localNotice = text;
    localError = error;
    refreshNotice();
    if (isShowing())
        juce::AccessibilityHandler::postAnnouncement(
            text, juce::AccessibilityHandler::AnnouncementPriority::medium);
}

void ClipPanel::showDragNotice(const juce::String &text, bool error)
{
    dragNotice = text;
    dragError = error;
    refreshNotice();
}

void ClipPanel::refreshNotice()
{
    const auto preview = dragNotice.isNotEmpty();
    const auto local = localNotice.isNotEmpty();
    const auto showCaptureNotice =
        !piano.isVisible() && captureNotice.isNotEmpty() &&
        (studioNotice.isEmpty() || studioNotice == captureNoticeBaseline);
    const auto showStudioNotice =
        studioNotice.isNotEmpty() &&
        (!piano.isVisible() ||
         studioNotice != tr("Selecciona la fuente en marcha y marca el primer tiempo."));
    const auto editorHelp = piano.isVisible() ? piano.help() : selectionNotice;
    const auto text = preview             ? dragNotice
                      : local             ? localNotice
                      : showCaptureNotice ? captureNotice
                      : showStudioNotice  ? studioNotice
                                          : editorHelp;
    notice.setColour(juce::Label::textColourId,
                     (preview ? dragError : local && localError) ? style::kDanger : style::kFocus);
    notice.setText(text, juce::dontSendNotification);
    notice.setTooltip(text);
}
} // namespace dj::ui
