#include "features/recording/MasterPanel.h"

#include "app/Text.h"

#include <algorithm>
#include <array>

namespace dj::ui
{
namespace
{
constexpr int kInset = 12;
constexpr int kHeading = 43;
constexpr int kTransport = 76;
constexpr int kFooter = 28;

void caption(juce::Component &owner, juce::Label &label, const char *id, juce::String text,
             float fontSize, bool prominent = false)
{
    label.setComponentID(id);
    style::describeLabel(label, style::font(fontSize, prominent),
                         prominent ? style::kText : style::kSecondary,
                         juce::Justification::centredLeft);
    label.setText(std::move(text), juce::dontSendNotification);
    owner.addAndMakeVisible(label);
}

void button(juce::Component &owner, CabinButton &button, const char *id, const juce::String &text)
{
    button.setComponentID(id);
    button.setButtonText(text);
    style::describeButton(button, text);
    owner.addAndMakeVisible(button);
}
} // namespace

void MasterPanel::configureControls()
{
    caption(*this, title, "recording-title", tr("Grabación del máster"), 19.0F, true);
    caption(*this, subtitle, "recording-source",
            tr("Mezcla estéreo final · Sin preescucha ni micrófono"), 14.0F);
    caption(*this, elapsed, "recording-elapsed", "00:00:00", 33.0F, true);
    elapsed.setTitle(tr("Duración de la grabación"));
    elapsed.setFont(style::numberFont(34.0F));
    caption(*this, state, "recording-state", {}, 17.0F, true);
    caption(*this, notice, "recording-notice", {}, 14.0F);

    caption(*this, destinationTitle, "recording-destination-title", tr("Destino"), 17.0F, true);
    caption(*this, folderName, "recording-folder-name", {}, 15.0F, true);
    caption(*this, sessionName, "recording-session-name", {}, 13.0F);
    caption(*this, formatLabel, "recording-format-label", tr("Formato"), 13.0F);
    caption(*this, rateLabel, "recording-rate-label", tr("Frecuencia"), 13.0F);
    caption(*this, spaceLabel, "recording-space-label", tr("Espacio libre"), 13.0F);
    caption(*this, timeLabel, "recording-time-label", tr("Tiempo estimado"), 13.0F);
    caption(*this, format, "recording-format", tr("WAV · 32 bits flotantes"), 13.0F, true);
    caption(*this, rate, "recording-rate", {}, 13.0F, true);
    caption(*this, space, "recording-space", {}, 13.0F, true);
    caption(*this, remaining, "recording-time-available", {}, 13.0F, true);
    for (auto *label : {&format, &rate, &space, &remaining})
        label->setJustificationType(juce::Justification::centredRight);
    caption(*this, storageHint, "recording-space-note", tr("El tiempo restante puede variar."),
            12.0F);

    caption(*this, partsTitle, "recording-parts-title", tr("Partes de la sesión"), 17.0F, true);
    caption(*this, partCount, "recording-part-count", {}, 13.0F);
    partCount.setJustificationType(juce::Justification::centredRight);
    partCount.setFont(style::numberFont(13.0F));
    caption(*this, emptyTimeline, "recording-empty-timeline", tr("La duración aparecerá aquí"),
            12.0F);
    emptyTimeline.setJustificationType(juce::Justification::centred);
    caption(*this, partsHint, "recording-parts-note", tr("Cada WAV ocupa menos de 2 GiB."), 12.0F);
    button(*this, collapse, "recording-collapse", tr("Plegar"));
    button(*this, choose, "recording-folder", tr("Elegir carpeta…"));
    button(*this, begin, "recording-start", tr("Iniciar grabación"));
    button(*this, stop, "recording-stop", tr("Detener y guardar"));
    style::describeButton(begin, tr("Iniciar grabación"), style::kWarningBackground,
                          style::kWarningText);
    style::describeButton(stop, tr("Detener y guardar"), style::kWarningBackground,
                          style::kWarningText);
    button(*this, recover, "recording-recover", tr("Revisar recuperación…"));
    button(*this, reset, "recording-reset", tr("Nueva sesión"));
    int order = 1;
    for (auto *control : std::array<juce::Component *, 7>{&choose, &begin, &stop, &parts, &recover,
                                                          &reset, &collapse})
        control->setExplicitFocusOrder(order++);
}

void MasterPanel::configureParts()
{
    parts.setModel(this);
    parts.setComponentID("recording-parts");
    parts.setTitle(tr("Partes de la sesión y archivos recuperables"));
    parts.setRowHeight(33);
    parts.setHeaderHeight(29);
    parts.setColour(juce::ListBox::backgroundColourId, style::kWell);
    auto &header = parts.getHeader();
    header.setPopupMenuActive(false);
    header.setColour(juce::TableHeaderComponent::backgroundColourId, style::kPanel);
    header.setColour(juce::TableHeaderComponent::textColourId, style::kSecondary);
    header.setColour(juce::TableHeaderComponent::outlineColourId, style::kRule);
    header.setColour(juce::TableHeaderComponent::highlightColourId, style::kPanel);
    const std::array names{tr("Archivo"), tr("Inicio"), tr("Duración"), tr("Tamaño"), tr("Estado")};
    for (int index = 0; index < static_cast<int>(names.size()); ++index)
        header.addColumn(names[static_cast<std::size_t>(index)], index + 1, 110, 40, -1,
                         juce::TableHeaderComponent::visible);
    addAndMakeVisible(parts);
    caption(*this, emptyParts, "recording-empty-parts", tr("No hay partes de esta sesión."), 13.0F);
}

void MasterPanel::layoutHead(juce::Rectangle<int> &area)
{
    auto heading = area.removeFromTop(kHeading).reduced(kInset, 0);
    collapse.setBounds(heading.removeFromRight(82).withSizeKeepingCentre(82, 34));
    title.setBounds(heading.removeFromLeft(207));
    subtitle.setBounds(heading.reduced(5, 0));

    transportArea = area.removeFromTop(kTransport);
    auto strip = transportArea.reduced(kInset, 8);
    elapsed.setBounds(strip.removeFromLeft(getWidth() < 1100 ? 148 : 193));
    strip.removeFromLeft(12);
    auto *other = reset.isVisible() ? &reset : begin.isVisible() ? &begin : &stop;
    const auto second = recover.isVisible() && other->isVisible();
    auto controls = strip.removeFromRight(second ? 380 : 203);
    if (second)
    {
        other->setBounds(controls.removeFromRight(175).withSizeKeepingCentre(175, 37));
        recover.setBounds(controls.withSizeKeepingCentre(205, 37));
    }
    else
    {
        controls = controls.withSizeKeepingCentre(203, 37);
        for (auto *control : {&begin, &stop, &recover, &reset})
            control->setBounds(controls);
    }
    strip.removeFromRight(8);
    state.setBounds(strip.removeFromTop(25));
    notice.setBounds(strip);
}

void MasterPanel::layoutDestination(juce::Rectangle<int> area)
{
    destinationArea = area;
    area.reduce(kInset, 0);
    auto heading = area.removeFromTop(46);
    choose.setBounds(heading.removeFromRight(152).withSizeKeepingCentre(152, 34));
    destinationTitle.setBounds(heading);
    folderName.setBounds(area.removeFromTop(26));
    sessionName.setBounds(area.removeFromTop(23));
    sessionName.setMinimumHorizontalScale(0.64F);
    area.removeFromTop(7);
    const std::array<std::pair<juce::Label *, juce::Label *>, 4> detail{{
        {&formatLabel, &format},
        {&rateLabel, &rate},
        {&spaceLabel, &space},
        {&timeLabel, &remaining},
    }};
    for (const auto &[label, value] : detail)
    {
        auto row = area.removeFromTop(27);
        label->setBounds(row.removeFromLeft(std::min(118, row.getWidth() / 2)));
        value->setBounds(row);
    }
    storageHint.setBounds(area.removeFromTop(27));
}

void MasterPanel::layoutParts(juce::Rectangle<int> area)
{
    auto heading = area.removeFromTop(46).reduced(kInset, 0);
    partCount.setBounds(heading.removeFromRight(202));
    partsTitle.setBounds(heading);
    timelineArea = area.removeFromTop(32).reduced(kInset, 0);
    emptyTimeline.setBounds(timelineArea);
    area.removeFromTop(8);

    auto tableArea = area.reduced(kInset, 0);
    parts.setBounds(tableArea);
    tableArea.removeFromTop(parts.getHeaderHeight());
    emptyParts.setBounds(tableArea.removeFromTop(38).reduced(8, 0));
    auto &header = parts.getHeader();
    const auto columnWidth = getWidth() < 1100 ? 76 : 106;
    const auto statusWidth = getWidth() < 1100 ? 111 : 145;
    const auto remainingWidth = std::max(40, parts.getWidth() - 17 - 3 * columnWidth - statusWidth);
    header.setColumnWidth(1, remainingWidth);
    for (int column = 2; column <= 4; ++column)
        header.setColumnWidth(column, columnWidth);
    header.setColumnWidth(5, statusWidth);
    parts.setMinimumContentWidth(header.getTotalWidth());
}

void MasterPanel::resized()
{
    auto area = getLocalBounds();
    layoutHead(area);
    partsHint.setBounds(area.removeFromBottom(kFooter).reduced(kInset, 0));
    layoutDestination(area.removeFromLeft(std::clamp(getWidth() * 30 / 100, 296, 510)));
    layoutParts(area);
}

void MasterPanel::paint(juce::Graphics &g)
{
    g.fillAll(style::kWell);
    g.setColour(style::kDeck);
    g.fillRect(transportArea);
    g.fillRect(destinationArea);
    g.setColour(style::kRule);
    g.fillRect(0, transportArea.getY(), getWidth(), 1);
    g.fillRect(0, transportArea.getBottom() - 1, getWidth(), 1);
    g.fillRect(destinationArea.getRight() - 1, destinationArea.getY(), 1,
               destinationArea.getHeight());
    g.fillRect(0, getHeight() - kFooter, getWidth(), 1);
    paintTimeline(g);
}

void MasterPanel::paintTimeline(juce::Graphics &g)
{
    const auto bounds = timelineArea.toFloat();
    g.setColour(style::kPanel);
    g.fillRoundedRectangle(bounds, 4.0F);
    juce::Graphics::ScopedSaveState clip(g);
    g.reduceClipRegion(timelineArea.reduced(1));
    double total = 0.0;
    for (const auto &row : rows)
        if (row.journal.empty())
            total += static_cast<double>(row.frames);
    if (total == 0.0)
        return;
    auto left = bounds.getX();
    for (const auto &row : rows)
    {
        if (!row.journal.empty() || row.frames == 0)
            continue;
        const auto width =
            bounds.getWidth() * static_cast<float>(static_cast<double>(row.frames) / total);
        const auto segment =
            juce::Rectangle<float>{left, bounds.getY(), width, bounds.getHeight()}.reduced(1.0F);
        left += width;
        if (segment.isEmpty())
            continue;
        const auto colour = ink(row.tone);
        g.setColour(style::kPanel.interpolatedWith(colour, 0.18F));
        g.fillRect(segment);
        g.setColour(colour);
        g.drawRect(segment, 1.0F);
        if (width > 96.0F)
        {
            g.setFont(style::numberFont(12.0F));
            g.drawText(row.duration, segment, juce::Justification::centred);
        }
    }
}

auto MasterPanel::getNumRows() -> int { return static_cast<int>(rows.size()); }

auto MasterPanel::getCellTooltip(int index, int column) -> juce::String
{
    if (!juce::isPositiveAndBelow(index, getNumRows()))
        return {};
    const auto &row = rows[static_cast<std::size_t>(index)];
    switch (column)
    {
    case 1:
        return row.name;
    case 2:
        return row.start;
    case 3:
        return row.duration;
    case 4:
        return row.size;
    case 5:
        return row.status;
    default:
        return {};
    }
}

void MasterPanel::paintRowBackground(juce::Graphics &g, int, int width, int height, bool selected)
{
    g.fillAll(selected ? style::kPanel : style::kWell);
    g.setColour(style::kRule);
    g.drawHorizontalLine(height - 1, 0.0F, static_cast<float>(width));
}

void MasterPanel::paintCell(juce::Graphics &g, int index, int column, int width, int height, bool)
{
    if (!juce::isPositiveAndBelow(index, getNumRows()))
        return;
    const auto &row = rows[static_cast<std::size_t>(index)];
    g.setColour(column == 5 ? ink(row.tone) : column == 1 ? style::kText : style::kSecondary);
    g.setFont(column == 1 || column == 5 ? style::font(13.0F, column == 1)
                                         : style::numberFont(12.0F));
    g.drawText(getCellTooltip(index, column), 7, 0, std::max(0, width - 14), height,
               column == 4 ? juce::Justification::centredRight : juce::Justification::centredLeft);
}

auto MasterPanel::partName(int row) const -> juce::String
{
    if (!juce::isPositiveAndBelow(row, static_cast<int>(rows.size())))
        return {};
    const auto &part = rows[static_cast<std::size_t>(row)];
    return part.name + ", " + part.status + ", " + tr("duración ") + part.duration;
}

auto MasterPanel::selectedPart() const -> const PartRow *
{
    const auto row = parts.getSelectedRow();
    return juce::isPositiveAndBelow(row, static_cast<int>(rows.size()))
               ? &rows[static_cast<std::size_t>(row)]
               : nullptr;
}
} // namespace dj::ui
