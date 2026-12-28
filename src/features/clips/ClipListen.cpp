#include "features/clips/ClipPanel.h"

#include "app/ClipStudio.h"
#include "app/Text.h"
#include "features/clips/StudioForms.h"

namespace dj::ui
{
namespace
{
auto publicHelp() -> juce::String
{
    return tr("El montaje se oirá junto con los decks en el máster. Queda fuera de la "
              "grabación y de las capturas.");
}

auto rangeLabel(clips::BarRange range) -> juce::String
{
    const auto first = juce::String(range.first);
    return range.first == range.last ? tr("Compás ") + first
                                     : tr("Compases ") + first + "–" + juce::String(range.last);
}

auto fitDestination(const juce::String &path, const juce::Font &font, int width) -> juce::String
{
    const auto fits = [&](const juce::String &text)
    { return juce::GlyphArrangement::getStringWidthInt(font, text) <= width; };
    if (fits(path))
        return path;
    const auto space = path.lastIndexOfChar(' ');
    if (space < 0)
        return path;
    const auto pair = path.substring(space);
    auto name = path.substring(0, space).trimEnd();
    while (name.isNotEmpty() && !fits(name + "…" + pair))
        name = name.dropLastCharacters(1);
    return name.isEmpty() ? pair.trim() : name + "…" + pair;
}
} // namespace

void ClipPanel::configurePlayback()
{
    previewDestination.setComponentID("clips-preview-destination");
    previewDestination.addItem(tr("Audífonos (PFL)"), 1);
    previewDestination.addSectionHeading(tr("Público · Sin REC ni captura"));
    previewDestination.addItem(tr("Máster"), 2);
    previewDestination.setSelectedId(1, juce::dontSendNotification);
    previewDestination.onChange = [this]
    {
        studio.stopPreview();
        ++playbackContext;
        resized();
        refreshOutput();
    };
    addAndMakeVisible(previewDestination);
    wire(listen, "clips-pfl", tr("▶ Play"), [this] { togglePlayback(); });
    wire(previewRangeButton, "clips-preview-range", tr("Rango…"),
         [this] { reviewPlaybackRange(); });
    caption(publicNotice, tr("Público · Sin REC ni captura"));
    publicNotice.setComponentID("clips-preview-public");
    publicNotice.setColour(juce::Label::textColourId, style::kDanger);
    publicNotice.setFont(style::font(12.F));
    publicNotice.setDescription(publicHelp());
    publicNotice.setTooltip(publicHelp());
    publicNotice.setVisible(false);
}

auto ClipPanel::playbackRoute() const -> audio::PreviewRoute
{
    return previewDestination.getSelectedId() == 2 ? audio::PreviewRoute::master
                                                   : audio::PreviewRoute::headphones;
}

auto ClipPanel::playbackRange() const -> std::optional<clips::BarRange> { return availableRange; }

void ClipPanel::clearPlaybackRange()
{
    studio.stopPreview();
    requestedRange.reset();
    availableRange.reset();
    playableRange = false;
    ++playbackContext;
}

void ClipPanel::togglePlayback()
{
    if (studio.previewingMontage())
        return studio.stopPreview();
    const auto destination = playbackRoute();
    if (!studio.previewAvailable(destination))
        return session.showOutputMenu(listen);
    if (const auto range = playbackRange(); range && playableRange && !studio.previewing())
        studio.preview(range->first, range->last, scope.getSelectedId() == 2, destination);
}

void ClipPanel::reviewPlaybackRange()
{
    if (!studio.ready() || studio.busy())
        return;
    showPreviewRangeForm(
        *this, studio, scope.getSelectedId() == 2, requestedRange,
        [safe = SafePointer<ClipPanel>{this}, context = playbackContext](auto selected)
        {
            if (!safe || !safe->isVisible() || safe->playbackContext != context)
                return tr("El ámbito cambió. Vuelve a revisar el rango.");
            safe->clearPlaybackRange();
            safe->requestedRange = selected;
            safe->refreshPlaybackRange();
            safe->refreshOutput();
            return juce::String{};
        });
}

void ClipPanel::refreshPlaybackRange()
{
    const auto sequence = scope.getSelectedId() == 2;
    if (requestedRange &&
        !studio.outputReady(sequence, requestedRange->first, requestedRange->last))
        clearPlaybackRange();
    availableRange = requestedRange ? requestedRange : studio.outputRange(sequence);
    playableRange =
        availableRange && studio.outputReady(sequence, availableRange->first, availableRange->last);
}

void ClipPanel::refreshPlayback()
{
    const auto sequence = scope.getSelectedId() == 2;
    const auto destination = playbackRoute();
    const bool master = destination == audio::PreviewRoute::master;
    const bool available = studio.previewAvailable(destination);
    const auto path = available ? session.clipPreviewRoute(destination)
                      : master  ? tr("Máster sin salida")
                                : tr("Sin ruta de audífonos");
    route.setText(fitDestination(path, route.getFont(), route.getWidth() - 4),
                  juce::dontSendNotification);
    route.setTooltip(path);
    route.setDescription(path);
    publicNotice.setVisible(master);
    const auto routeName = master ? tr("Máster") : tr("Audífonos (PFL)");
    previewDestination.setTitle(tr("Destino de escucha · ") + routeName);
    previewDestination.setDescription(master ? publicHelp() : tr("Solo audífonos."));
    previewDestination.setTooltip(previewDestination.getDescription());

    const auto range = playbackRange();
    const bool montage = studio.previewingMontage();
    const bool privateTest = studio.previewing() && !montage;
    const auto label = montage     ? (studio.previewPending() ? tr("Cancelar") : tr("■ Detener"))
                       : available ? tr("▶ Play")
                                   : tr("Salida…");
    auto help = range      ? rangeLabel(*range)
                : sequence ? tr("Añade contenido a la secuencia.")
                           : tr("Añade un clip al patrón.");
    if (privateTest)
        help = tr("Detén la prueba en audífonos para escuchar el montaje.");
    else if (master)
        help += ". " + publicHelp();
    listen.setButtonText(label);
    listen.setTitle(label + tr(" · ") + help);
    listen.setTooltip(help);
    listen.setEnabled(montage || !available || (playableRange && !privateTest && !studio.busy()));
    previewRangeButton.setEnabled(studio.ready() && !studio.busy() && range.has_value());
    previewRangeButton.setDescription(help);
    previewRangeButton.setTooltip(help);
}
} // namespace dj::ui
