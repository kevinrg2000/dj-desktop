#include "app/ClipStudio.h"
#include "app/Text.h"
#include "domain/Sequence.h"
#include "features/clips/ClipForm.h"
#include "features/clips/ClipPanel.h"

namespace dj::ui
{
void ClipPanel::patternForm(int mode)
{
    if (studio.busy() || !studio.ready())
        return;
    const auto &p = studio.project();
    const auto title = mode == 0   ? tr("Duración del patrón")
                       : mode == 1 ? tr("Duplicar patrón")
                                   : tr("Nuevo patrón");
    auto form = std::make_unique<ClipForm>(
        title,
        mode == 0
            ? tr("Acortar conserva todas las piezas. Mueve o quita antes las que queden fuera.")
        : p.sequence.size() == 4 ? tr("La secuencia está llena. El patrón se guardará en la lista "
                                      "para añadirlo más tarde.")
                                 : tr("Se añadirá un patrón independiente a la secuencia. Las "
                                      "tomas del banco se conservan."),
        tr("Aplicar"));
    auto *content = form.get();
    auto &name = content->edits[0];
    name.setInputRestrictions(24);
    name.setText(mode == 0 ? clipText(p.title)
                           : (mode == 1 ? tr("Variación ") : tr("Patrón ")) +
                                 juce::String(static_cast<int>(p.others.size() + 2)));
    name.selectAll();
    content->field(name, tr("Nombre"));
    auto &first = content->choices[0];
    auto &last = content->choices[1];
    first.setComponentID("clips-pattern-bars");
    for (int bar = 1; bar <= (mode == 1 ? p.bars : 8); ++bar)
    {
        first.addItem(juce::String(bar), bar);
        last.addItem(juce::String(bar), bar);
    }
    first.setSelectedId(mode == 0 ? p.bars : 1, juce::dontSendNotification);
    last.setSelectedId(p.bars, juce::dontSendNotification);
    content->field(first, mode == 1 ? tr("Desde el compás") : tr("Compases"));
    if (mode == 1)
        content->field(last, tr("Hasta el compás"));
    content->accepted = [safe = SafePointer<ClipPanel>{this}, content, mode,
                         versionAtOpen = studio.version()]() -> juce::String
    {
        if (!safe)
            return {};
        auto &model = safe->studio;
        if (model.busy() || model.version() != versionAtOpen)
            return tr("El proyecto cambió. Vuelve a abrir la edición.");
        auto next = model.project();
        const auto text = content->edits[0].getText().trim().toStdString();
        const auto count = content->choices[0].getSelectedId();
        if (text.empty())
            return tr("Escribe un nombre.");
        if (mode == 0)
        {
            next.bars = count;
            next.title = text;
        }
        else
        {
            std::optional<clips::BarRange> range;
            if (mode == 1)
                range = clips::BarRange{count, content->choices[1].getSelectedId()};
            if (!clips::addPattern(next, text, range, safe->blockIndex))
                return tr("Revisa el rango y el nombre del patrón.");
            if (mode == 2)
                next.bars = count;
        }
        if (!model.edit(std::move(next)))
            return tr("Hay piezas fuera del rango. Revisa los compases.");
        return {};
    };
    openForm(*this, title, std::move(form));
}
} // namespace dj::ui
