#include "features/library/TrackBrowser.h"

#include "app/Text.h"
#include "features/library/BrowserFavorites.h"

#include <algorithm>
#include <array>

namespace dj::ui
{
namespace
{
constexpr int kHeaderHeight = 32;
const juce::Colour kSelected{0xff304655};

using Sort = library::Sort;
using Column = BrowserTable::Column;

class SortHeader final : public juce::TableHeaderComponent
{
  public:
    SortHeader()
    {
        setWantsKeyboardFocus(true);
        setTitle(tr("Ordenar pistas"));
        setDescription(tr("Flechas para elegir columna, Intro o espacio para ordenar"));
    }

    void focusGained(FocusChangeType) override
    {
        index = std::max(0, getIndexOfColumnId(getSortColumnId(), true));
        announce();
    }
    void focusLost(FocusChangeType) override { repaint(); }

    auto keyPressed(const juce::KeyPress &press) -> bool override
    {
        const auto last = getNumColumns(true) - 1;
        if (last < 0)
            return false;
        index = std::min(index, last);
        if (press.isKeyCode(juce::KeyPress::leftKey))
            move(-1, last);
        else if (press.isKeyCode(juce::KeyPress::rightKey))
            move(1, last);
        else if (press.isKeyCode(juce::KeyPress::returnKey) ||
                 press.isKeyCode(juce::KeyPress::spaceKey))
        {
            const auto id = getColumnIdOfIndex(index, true);
            setSortColumnId(id, id != getSortColumnId() || !isSortedForwards());
        }
        else
            return false;
        announce();
        return true;
    }
    void paintOverChildren(juce::Graphics &g) override
    {
        if (hasKeyboardFocus(false) && index < getNumColumns(true))
            style::drawFocus(g, getColumnPosition(index).toFloat());
    }

  private:
    void move(int delta, int last)
    {
        const auto next = std::clamp(index + delta, 0, last);
        index = getColumnIdOfIndex(next, true) == Column::favoriteStar
                    ? std::clamp(next + delta, 0, last)
                    : next;
    }

    void announce()
    {
        const auto id = getColumnIdOfIndex(index, true);
        auto name = getColumnName(id);
        if (getSortColumnId() == id)
            name += isSortedForwards() ? tr(", ascendente") : tr(", descendente");
        setTitle(name);
        repaint();
    }
    int index{};
};

struct ColumnStyle
{
    int id;
    const char *label;
    Sort sort;
    juce::String BrowserRow::*value;
    int width;
    bool secondary{};
};

constexpr std::array kColumns{
    ColumnStyle{Column::deck, "#", Sort::added, &BrowserRow::decks, 48},
    ColumnStyle{Column::historyTime, "Hora", Sort::added, &BrowserRow::when, 82},
    ColumnStyle{Column::historyDeck, "Deck", Sort::added, &BrowserRow::playedDeck, 48},
    ColumnStyle{Column::title, "Título", Sort::title, &BrowserRow::title, 240},
    ColumnStyle{Column::artist, "Artista", Sort::artist, &BrowserRow::artist, 144},
    ColumnStyle{Column::bpm, "BPM", Sort::bpm, &BrowserRow::bpm, 78},
    ColumnStyle{Column::key, "Tono", Sort::key, &BrowserRow::keyName, 70},
    ColumnStyle{Column::gain, "Gan. dB", Sort::gain, &BrowserRow::gain, 84},
    ColumnStyle{Column::duration, "Duración", Sort::duration, &BrowserRow::duration, 90},
    ColumnStyle{Column::album, "Álbum", Sort::album, &BrowserRow::album, 140, true},
    ColumnStyle{Column::genre, "Género", Sort::genre, &BrowserRow::genre, 96, true},
    ColumnStyle{Column::format, "Formato", Sort::format, &BrowserRow::format, 84, true},
    ColumnStyle{Column::folder, "Carpeta", Sort::folder, &BrowserRow::folder, 104, true},
    ColumnStyle{Column::status, "Estado", Sort::status, &BrowserRow::status, 116, true},
};

auto cellValue(const BrowserRow &row, int column) -> juce::String
{
    const auto found = std::ranges::find(kColumns, column, &ColumnStyle::id);
    return found != kColumns.end() ? row.*found->value : juce::String{};
}

auto spokenKey(const juce::String &name) -> juce::String
{
    if (name == tr("…") || name == tr("—") || name == tr("Error"))
        return name;
    return name.endsWith(tr(" m")) ? name.dropLastCharacters(tr(" m").length()) + tr(" menor")
                                   : name + tr(" mayor");
}

void drawMark(juce::Graphics &graphics, juce::Rectangle<int> area)
{
    const auto x = static_cast<float>(area.getX());
    const auto y = static_cast<float>(area.getCentreY());
    juce::Path check;
    check.startNewSubPath(x + 1.F, y);
    check.lineTo(x + 4.F, y + 3.F);
    check.lineTo(x + 10.F, y - 3.F);
    graphics.setColour(style::kText);
    graphics.strokePath(check, juce::PathStrokeType{1.6F});
}
} // namespace

BrowserTable::BrowserTable() : table(*this)
{
    table.setHeader(std::make_unique<SortHeader>());
    table.setModel(this);
    table.setComponentID("library-results");
    table.setTitle(tr("Resultados de biblioteca"));
    table.setColour(juce::ListBox::backgroundColourId, style::kWell);
    table.getHeader().setColour(juce::TableHeaderComponent::backgroundColourId, style::kPanel);
    table.getHeader().setColour(juce::TableHeaderComponent::textColourId, style::kSecondary);
    table.getHeader().setColour(juce::TableHeaderComponent::outlineColourId, style::kRule);
    table.getHeader().setColour(juce::TableHeaderComponent::highlightColourId, style::kPanel);
    table.setHeaderHeight(kHeaderHeight);
    table.getHeader().setPopupMenuActive(false);
    constexpr int flags =
        juce::TableHeaderComponent::visible | juce::TableHeaderComponent::sortable;
    for (const auto &column : kColumns)
        table.getHeader().addColumn(tr(column.label), column.id, column.width, 22, -1, flags);
    table.getHeader().addColumn({}, favoriteStar, kFavoriteCellWidth, kFavoriteCellWidth,
                                kFavoriteCellWidth, juce::TableHeaderComponent::visible, 3);
    table.getHeader().setColumnVisible(historyTime, false);
    table.getHeader().setColumnVisible(historyDeck, false);
    addAndMakeVisible(table);
}

auto BrowserTable::displayRow(int index) -> const BrowserRow &
{
    const auto offset = static_cast<std::size_t>(index);
    auto &row = rows[offset];
    if (row.pendingFormat && onFormatRow)
        onFormatRow(offset, row);
    return row;
}

auto BrowserTable::getCellTooltip(int row, int column) -> juce::String
{
    if (!juce::isPositiveAndBelow(row, getNumRows()))
        return {};
    const auto &item = displayRow(row);
    if (item.protectedContent && (column == bpm || column == status))
        return protectedFileText();
    if (column == folder && item.markPath.isNotEmpty())
        return item.markPath;
    if (column == deck && item.warning && item.decks.isEmpty())
        return item.status;
    if (column == title && item.measured)
        return displayedTitle(item) + tr(" · Analizada por DJ Desktop");
    return column == title ? displayedTitle(item) : cellValue(item, column);
}

void BrowserTable::setSuggestion(library::Id key, const juce::String &prefix)
{
    if (suggestedKey == key && suggestionPrefix == prefix)
        return;
    suggestedKey = key;
    suggestionPrefix = prefix;
    table.repaint();
}

auto BrowserTable::displayedTitle(const BrowserRow &row) const -> juce::String
{
    return suggestedKey != 0 && row.key == suggestedKey ? suggestionPrefix + " · " + row.title
                                                        : row.title;
}

BrowserTable::~BrowserTable() { table.setModel(nullptr); }

void BrowserTable::setSort(library::Sort sort, bool descending, bool manualPlaylist)
{
    const auto found = std::ranges::find(kColumns, sort, &ColumnStyle::sort);
    sortColumn = historyView ? 0 : manualPlaylist ? deck : found == kColumns.end() ? 0 : found->id;
    sortForwards = sortColumn == 0 || !descending;
    table.getHeader().setSortColumnId(sortColumn, sortForwards);
}

void BrowserTable::sortOrderChanged(int column, bool forwards)
{
    // JUCE coalesces header notifications. Ignore a callback which echoes a sort
    // already installed for the current origin.
    if (historyView)
    {
        if (column != 0)
            table.getHeader().setSortColumnId(0, true);
        return;
    }
    if (column == sortColumn && forwards == sortForwards)
        return;
    const auto found = std::ranges::find(kColumns, column, &ColumnStyle::id);
    if (found == kColumns.end())
        return;
    sortColumn = column;
    sortForwards = forwards;
    if (onSort)
        onSort(found->sort, !forwards);
}

void BrowserTable::resized()
{
    table.setBounds(getLocalBounds());
    auto &header = table.getHeader();
    const auto width = std::max(0, table.getWidth() - 16);
    const auto compact = width < 900;
    const auto wide = width >= 1250;
    const auto narrowFifths = fifthsVisible && width < 550;
    table.setHeaderHeight(docked ? (compact ? 22 : wide ? 29 : 25) : kHeaderHeight);
    table.setRowHeight(docked ? (compact ? 27 : wide ? 34 : 30) : (compact ? 33 : wide ? 41 : 37));
    for (const auto &column : kColumns)
        header.setColumnVisible(
            column.id,
            (column.id == historyTime || column.id == historyDeck) ? historyView
            : historyView
                ? (column.id == deck || column.id == title || column.id == bpm || column.id == key)
                : !column.secondary || wide ||
                      (!compact && (column.id == album || column.id == format)));
    header.setColumnWidth(deck, narrowFifths ? 38 : 48);
    header.setColumnWidth(historyTime, narrowFifths ? 78 : 82);
    header.setColumnWidth(historyDeck, narrowFifths ? 40 : 48);
    header.setColumnWidth(bpm, narrowFifths ? 65 : 78);
    header.setColumnWidth(key, narrowFifths ? 63 : 70);
    header.setColumnWidth(artist, std::clamp(width / 6, narrowFifths ? 64 : 92, 230));
    const auto fixed = header.getTotalWidth() - header.getColumnWidth(title);
    const auto narrowTitle = historyView ? 70 : 96;
    header.setColumnWidth(title,
                          std::max(fifthsVisible && compact ? narrowTitle : 150, width - fixed));
    table.setMinimumContentWidth(header.getTotalWidth());
}

void BrowserTable::setFifthsVisible(bool visible)
{
    if (visible != std::exchange(fifthsVisible, visible))
        resized();
}

void BrowserTable::setHistory(bool enabled)
{
    if (enabled == std::exchange(historyView, enabled))
        return;
    resized();
}

void BrowserTable::setDocked(bool enabled)
{
    docked = enabled;
    resized();
}

void BrowserTable::show(std::vector<BrowserRow> replacement, bool preserve, bool autoSelect,
                        bool keepHiddenMarks)
{
    const auto selectedKey = preserve ? selectionKey() : 0;
    const bool readingElsewhere =
        selectedKey &&
        !table.getRowPosition(selected(), true).intersects(table.getViewport()->getBounds());
    highlights.reset();
    if (!keepHiddenMarks && !markedPaths.empty())
    {
        // A saved playlist or smart list may lose entries during a background refresh.
        decltype(markedPaths) retained;
        for (const auto &row : replacement)
            if (isMarked(row))
                retained.emplace(row.markPath, row.markFolder);
        if (markedPaths.size() == 1 && selectedKey &&
            std::ranges::find(replacement, selectedKey, &BrowserRow::key) == replacement.end())
            retained.clear();
        markedPaths.swap(retained);
        if (!markedPaths.contains(markAnchor))
            markAnchor.clear();
    }
    rows = std::move(replacement);
    table.updateContent();
    const auto found = std::ranges::find(rows, selectedKey, &BrowserRow::key);
    if (found == rows.end())
    {
        table.deselectAllRows();
        if (autoSelect && !rows.empty())
            table.selectRow(0);
    }
    else
        table.selectRow(static_cast<int>(found - rows.begin()), readingElsewhere);
}

auto BrowserTable::selected() const -> int { return table.getSelectedRow(); }

auto BrowserTable::selectionKey() const -> library::Id
{
    const auto row = selected();
    return juce::isPositiveAndBelow(row, static_cast<int>(rows.size()))
               ? rows[static_cast<std::size_t>(row)].key
               : 0;
}

void BrowserTable::select(int row)
{
    if (rows.empty())
        return;
    const int target = std::clamp(row, 0, getNumRows() - 1);
    table.selectRow(target);
    table.scrollToEnsureRowIsOnscreen(target);
}

auto BrowserTable::scrollY() const -> int { return table.getViewport()->getViewPositionY(); }

void BrowserTable::restorePosition(int row, int scrollY)
{
    auto *viewport = table.getViewport();
    viewport->setViewPosition(viewport->getViewPositionX(), scrollY);
    if (juce::isPositiveAndBelow(row, getNumRows()))
    {
        table.selectRow(row, true);
        table.scrollToEnsureRowIsOnscreen(row);
    }
}

void BrowserTable::navigate(int delta)
{
    if (!rows.empty())
    {
        const auto target = static_cast<std::int64_t>(selected()) + delta;
        select(static_cast<int>(
            std::clamp(target, std::int64_t{}, static_cast<std::int64_t>(getNumRows() - 1))));
    }
}

void BrowserTable::focusSelection()
{
    if (table.isShowing())
        table.grabKeyboardFocus();
}

auto BrowserTable::getNumRows() -> int { return static_cast<int>(rows.size()); }

auto BrowserTable::getNameForRow(int row) -> juce::String
{
    if (!juce::isPositiveAndBelow(row, getNumRows()))
        return {};
    const auto &item = displayRow(row);
    juce::StringArray parts{
        displayedTitle(item), item.artist,
        item.album,           item.genre,
        item.duration,        item.format,
        item.folder,          item.protectedContent ? protectedFileText() : item.status};
    if (item.decks.isNotEmpty())
        parts.insert(0, tr("Deck") + " " + item.decks);
    if (isMarked(item))
        parts.add(tr("En selección"));
    if (item.measured)
        parts.add(tr("Analizada por DJ Desktop"));
    if (item.favorite)
        parts.add(tr("Favorita"));
    if (item.analysisState == RowAnalysis::active)
        parts.add(tr("Reanálisis en curso"));
    else if (item.analysisState == RowAnalysis::verified)
        parts.add(tr("Reanálisis guardado en esta pasada"));
    if (item.bpm.isNotEmpty())
        parts.add(tr("BPM") + " " + item.bpm);
    if (item.keyName.isNotEmpty())
        parts.add(tr("Tono") + " " + spokenKey(item.keyName));
    if (item.gain.isNotEmpty())
        parts.add(tr("Ganancia") + " " + item.gain +
                  (item.gain.containsAnyOf("0123456789") ? tr(" decibelios") : juce::String{}));
    parts.removeEmptyStrings();
    return parts.joinIntoString(", ");
}

void BrowserTable::paintRowBackground(juce::Graphics &graphics, int row, int width, int height,
                                      bool selectedRow)
{
    const auto *item = juce::isPositiveAndBelow(row, getNumRows())
                           ? &rows[static_cast<std::size_t>(row)]
                           : nullptr;
    const auto mode = item ? item->analysisState : RowAnalysis::none;
    const auto marked = item && isMarked(*item);
    graphics.fillAll(selectedRow ? kSelected
                     : marked    ? style::kWell.interpolatedWith(kSelected, .72F)
                     : mode == RowAnalysis::active
                         ? style::kWell.interpolatedWith(style::kDeckA, .09F)
                         : style::kWell);
    graphics.setColour(selectedRow ? style::kScale : style::kRule);
    graphics.fillRect(0, height - 1, width, 1);
    if (selectedRow)
        graphics.fillRect(0, 0, width, 1);
    if (mode == RowAnalysis::active)
    {
        graphics.setColour(style::kDeckA.withAlpha(.72F));
        graphics.fillRect(0, 1, 3, std::max(0, height - 2));
    }
    else if (mode == RowAnalysis::verified)
    {
        graphics.setColour(style::kRail.withAlpha(.55F));
        graphics.drawRect(juce::Rectangle<int>{1, 1, width - 2, height - 2});
    }
    if (selectedRow && table.hasKeyboardFocus(true))
        style::drawFocus(graphics, juce::Rectangle<int>{0, 0, width, height}.toFloat());
}

void BrowserTable::paintCell(juce::Graphics &graphics, int row, int column, int width, int height,
                             bool selection)
{
    if (!juce::isPositiveAndBelow(row, getNumRows()))
        return;
    const auto &item = displayRow(row);
    auto area = juce::Rectangle<int>{0, 0, width, height}.reduced(column == deck ? 3 : 8, 0);
    if (historyView && (column == deck || column == historyDeck))
    {
        const auto badge = column == historyDeck;
        graphics.setColour(
            badge ? (style::deckText(item.playedDeck == "A" ? audio::Deck::a : audio::Deck::b,
                                     deckColours))
                  : style::kSecondary);
        graphics.setFont(badge ? style::font(12.F, true) : style::numberFont(12.F));
        graphics.drawText(badge ? item.playedDeck : item.decks, area, juce::Justification::centred);
        return;
    }
    if (column == deck)
    {
        if (item.decks.isEmpty())
        {
            graphics.setColour(style::kSecondary);
            graphics.setFont(style::font(12.0F, true));
            graphics.drawText(juce::String{row + 1}, area, juce::Justification::centred);
        }
        for (const auto deckId : juce::String{"AB"})
        {
            if (!item.decks.containsChar(deckId))
                continue;
            graphics.setColour(
                style::deckText(deckId == 'A' ? audio::Deck::a : audio::Deck::b, deckColours));
            graphics.setFont(style::font(14.0F, true));
            graphics.drawText(juce::String::charToString(deckId),
                              area.removeFromLeft(item.decks.length() == 1 ? area.getWidth() : 18),
                              juce::Justification::centred);
        }
        return;
    }
    if (column == title && item.measured)
    {
        const auto centre = area.removeFromRight(18).getCentre();
        graphics.setColour(selection ? style::kText : style::kSecondary);
        int x = centre.x - 5;
        for (const int length : {5, 12, 8})
        {
            graphics.fillRect(x, centre.y - length / 2, 2, length);
            x += 4;
        }
    }
    if (column == title && isMarked(item))
        drawMark(graphics, area.removeFromLeft(16));
    graphics.setColour((column == status || column == title) && item.warning ? style::kDanger
                       : column == title || selection                        ? style::kText
                                                                             : style::kSecondary);
    const auto fontSize = static_cast<float>(height >= 34 ? 14 : height >= 30 ? 13 : 12);
    const auto numeric =
        column == duration || column == bpm || column == gain || column == historyTime;
    graphics.setFont(numeric ? style::numberFont(fontSize)
                             : style::font(fontSize, column == title));
    graphics.drawText(column == title ? displayedTitle(item) : cellValue(item, column), area,
                      numeric ? juce::Justification::centredRight
                              : juce::Justification::centredLeft);
}

void BrowserTable::selectedRowsChanged(int row)
{
    if (onSelection)
        onSelection(row);
}

auto BrowserTable::getDragSourceDescription(const juce::SparseSet<int> &selection) -> juce::var
{
    if (!docked || !onDrag || selection.size() != 1 ||
        !juce::DragAndDropContainer::findParentDragContainerFor(&table))
        return {};
    return onDrag(selection[0]);
}

auto BrowserTable::ownsDrag(const juce::Component *source) const -> bool
{
    return source == &table;
}

} // namespace dj::ui
