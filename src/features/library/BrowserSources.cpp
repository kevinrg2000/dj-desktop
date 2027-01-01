#include "features/library/TrackBrowser.h"

#include "app/Text.h"

#include <algorithm>
#include <cstdlib>

namespace dj::ui
{
BrowserSources::BrowserSources()
    : list("library-sources", nullptr), create(tr("Nueva lista…")), folders(tr("Carpeta…"))
{
    list.setModel(this);
    list.setComponentID("library-sources");
    list.setTitle(tr("Orígenes de biblioteca"));
    list.setColour(juce::ListBox::backgroundColourId, style::kDeck);
    style::describeLabel(title, style::font(19.0F, true), style::kText,
                         juce::Justification::centredLeft);
    title.setText(tr("Biblioteca"), juce::dontSendNotification);
    style::describeButton(create, tr("Crear lista manual"));
    style::describeButton(folders, tr("Explorar carpeta temporal"));
    create.setComponentID("library-new-playlist");
    create.onClick = [this]
    {
        if (onCreate)
            onCreate();
    };
    folders.onClick = [this]
    {
        if (onFolder)
            onFolder();
    };
    for (auto *child : std::array<juce::Component *, 4>{&title, &list, &create, &folders})
        addAndMakeVisible(*child);
}

BrowserSources::~BrowserSources() { list.setModel(nullptr); }

void BrowserSources::setDocked(bool enabled)
{
    docked = enabled;
    for (auto *child : std::array<juce::Component *, 3>{&title, &create, &folders})
        child->setVisible(!enabled);
    resized();
}

void BrowserSources::show(std::vector<SourceRow> sources, int current)
{
    const juce::ScopedValueSetter guard(updating, true);
    const auto previous = list.getSelectedRow();
    rows = std::move(sources);
    list.updateContent();
    list.repaint();
    if (!juce::isPositiveAndBelow(current, getNumRows()))
        return list.deselectAllRows();
    list.selectRow(current, true);
    if (current != previous)
        list.scrollToEnsureRowIsOnscreen(current);
}

void BrowserSources::preview(int row, bool focus)
{
    const juce::ScopedValueSetter guard(updating, true);
    if (!juce::isPositiveAndBelow(row, getNumRows()) || rows[static_cast<std::size_t>(row)].heading)
    {
        previewing = false;
        list.deselectAllRows();
        return;
    }
    previewing = focus;
    list.selectRow(row);
    list.scrollToEnsureRowIsOnscreen(row);
    if (focus && list.isShowing())
        list.grabKeyboardFocus();
}

void BrowserSources::resized()
{
    auto area = getLocalBounds().reduced(9, 3);
    if (docked)
    {
        list.setBounds(getLocalBounds().reduced(5, 4));
        list.setRowHeight(getWidth() < 200 ? 27 : getWidth() < 300 ? 30 : 34);
    }
    else
    {
        title.setBounds(area.removeFromTop(48).reduced(7, 0));
        folders.setBounds(area.removeFromBottom(35));
        create.setBounds(area.removeFromBottom(35));
        list.setBounds(area);
        list.setRowHeight(getWidth() >= 220 ? 33 : 30);
    }
    const auto selected = list.getSelectedRow();
    if (selected >= 0)
        list.scrollToEnsureRowIsOnscreen(selected);
}

void BrowserSources::paint(juce::Graphics &g)
{
    g.fillAll(style::kDeck);
    g.setColour(style::kRule);
    g.fillRect(getWidth() - 1, 0, 1, getHeight());
}

auto BrowserSources::getNumRows() -> int { return static_cast<int>(rows.size()); }

auto BrowserSources::getNameForRow(int row) -> juce::String
{
    if (!juce::isPositiveAndBelow(row, getNumRows()))
        return {};
    const auto &source = rows[static_cast<std::size_t>(row)];
    return source.label + (source.count.isNotEmpty() ? ", " + source.count : juce::String{}) +
           (source.activeFolder ? tr(", carpeta abierta") : juce::String{});
}

void BrowserSources::selectedRowsChanged(int row)
{
    if (!updating && juce::isPositiveAndBelow(row, getNumRows()) &&
        !rows[static_cast<std::size_t>(row)].heading && onChoose)
        onChoose(row);
}

void BrowserSources::returnKeyPressed(int row)
{
    if (onActivate && juce::isPositiveAndBelow(row, getNumRows()) &&
        !rows[static_cast<std::size_t>(row)].heading)
        onActivate();
}

void BrowserSources::listBoxItemClicked(int row, const juce::MouseEvent &)
{
    // The dial may have highlighted the clicked row without choosing its source.
    if (previewing && list.getSelectedRow() == row)
        selectedRowsChanged(row);
}

void BrowserSources::listBoxItemDoubleClicked(int row, const juce::MouseEvent &)
{
    returnKeyPressed(row);
}

void BrowserSources::paintListBoxItem(int row, juce::Graphics &g, int width, int height,
                                      bool selected)
{
    if (!juce::isPositiveAndBelow(row, getNumRows()))
        return;
    const auto &source = rows[static_cast<std::size_t>(row)];
    auto area = juce::Rectangle<int>{0, 0, width, height};
    if (source.heading)
    {
        g.setColour(style::kRule);
        g.fillRect(2, 0, width - 4, 1);
    }
    else if (selected)
    {
        g.setColour(juce::Colour{0xff35414b});
        g.fillRoundedRectangle(area.toFloat().reduced(1.5F), 4.0F);
        if (list.hasKeyboardFocus(true))
            style::drawFocus(g, area.toFloat());
    }
    if (source.activeFolder)
    {
        g.setColour(style::kDeckA);
        g.fillRect(4, 5, 3, height - 10);
    }
    area.reduce(10, 0);
    const auto countArea = area.removeFromRight(source.count.isNotEmpty() ? 36 : 0);
    g.setColour(source.heading ? style::kSecondary : style::kText);
    g.setFont(style::font(docked && getWidth() < 200 ? 12.0F : 13.0F,
                          source.heading || selected || source.activeFolder));
    g.drawText(source.label, area, juce::Justification::centredLeft);
    g.setFont(style::numberFont(12.0F));
    g.drawText(source.count, countArea, juce::Justification::centredRight);
}
auto TrackBrowser::sourceTitle() const -> juce::String
{
    switch (source.kind)
    {
    case Origin::temporary:
        return batchRoot() ? tr("Lote temporal") : activeFolder.getFileName();
    case Origin::favorites:
        return tr("Favoritas");
    case Origin::history:
        return historyTitle(true);
    case Origin::smart:
        if (const auto found = std::ranges::find(libraryModel.sources.smartLists, source.id,
                                                 &library::SmartList::id);
            found != libraryModel.sources.smartLists.end())
            return juce::String::fromUTF8(found->name.c_str());
        break;
    case Origin::upNext:
        return tr("A continuación");
    case Origin::issues:
        return tr("Por revisar");
    case Origin::folder:
        return juce::File{juce::String::fromUTF8(source.folder.c_str())}.getFileName();
    case Origin::playlist:
        if (const auto found =
                std::ranges::find(libraryModel.sources.lists, source.id, &library::Playlist::id);
            found != libraryModel.sources.lists.end())
            return juce::String::fromUTF8(found->name.c_str());
        break;
    default:
        break;
    }
    return tr("Todas las pistas");
}

void TrackBrowser::changeSource(int index)
{
    if (!juce::isPositiveAndBelow(index, static_cast<int>(origins.size())))
        return;
    const auto next = origins[static_cast<std::size_t>(index)];
    leaveSources();
    sources.preview(index, false);
    updateFooter();
    if (next == source)
        return;
    drag.token.clear();
    table.clearMarks();
    folderAnalysis.cancel();
    libraryModel.preview({});
    discovering = false;
    source = next;
    restoreToneRow = 0;
    toneReturn.reset();
    query.sort = library::Sort::bpm;
    query.descending = false;
    query.playlistSort = false;
    ordering = false;
    query.playlist =
        source.kind == Origin::playlist || source.kind == Origin::upNext ? source.id : 0;
    if (source.kind == Origin::upNext || source.kind == Origin::smart ||
        source.kind == Origin::history)
        query.genre.clear();
    query.folder = source.kind == Origin::folder ? source.folder : std::string{};
    query.issues = source.kind == Origin::issues;
    query.smartList = source.kind == Origin::smart ? source.id : 0;
    query.history = source.kind == Origin::history ? historySelection : 0;
    query.favorites = source.kind == Origin::favorites;
    query.available = false;
    if (source.kind == Origin::temporary)
    {
        seenLibraryNotice = libraryModel.notice;
        libraryNoticeUntil = 0.;
        query.genre.clear();
        searchPreview();
        beginPreview();
    }
    search.setText({}, false);
    table.show({}, false);
    searchPage();
}

void TrackBrowser::browse(int delta)
{
    if (query.text != search.getText().trim().toRawUTF8())
        return;
    if (delta != 0 && (libraryModel.suggesting || libraryModel.suggestion.ticket))
    {
        clearSuggestion();
        updateFooter();
    }
    if (browseSources(delta))
    {
        drag.token.clear();
        return;
    }
    if (source.kind == Origin::temporary)
    {
        if (!scanning && delta != 0)
            preferred = juce::File{};
        return table.navigate(delta);
    }
    if (source.kind == Origin::history && !query.history)
        return;
    if ((libraryModel.searching && pendingRow < 0) || libraryModel.page.total <= 0 || delta == 0)
        return;
    // While switching pages, query.offset belongs to the pending selection, not the visible table.
    const auto row = pendingRow >= 0 ? pendingRow : std::max(0, table.selected());
    const auto cursor = static_cast<std::int64_t>(query.offset) + row;
    const auto target = static_cast<int>(std::clamp(
        cursor + delta, std::int64_t{}, static_cast<std::int64_t>(libraryModel.page.total - 1)));
    const auto offset = target / 100 * 100;
    if (offset == query.offset && !libraryModel.searching)
        return table.select(target - offset);
    pendingRow = target - offset;
    if (offset == query.offset)
        return;
    query.offset = offset;
    searchPage(false);
}

void TrackBrowser::toggleBrowseSources()
{
    if (!docked)
        return;
    if (sourceCursor)
    {
        leaveSources();
        updateFooter();
        return table.focusSelection();
    }
    const auto stableRoot = source.kind == Origin::temporary
                                ? !canGoUp() && !scanning
                                : libraryModel.ready && !libraryModel.searching && !ordering;
    if (!stableRoot || !query.text.empty() || search.getText().trim().isNotEmpty() ||
        pendingRow >= 0 || movingItem != 0)
        return;
    const auto current = std::ranges::find(origins, source);
    if (current == origins.end())
        return;

    cancelLoadConfirmation();
    clearSuggestion();
    drag.token.clear();
    sourceSelection = selectedFile();
    sourceCursor = source;
    sources.preview(static_cast<int>(current - origins.begin()));
    updateFooter();
}

auto TrackBrowser::browseSources(int delta) -> bool
{
    if (!docked || !sourceCursor || delta == 0)
        return false;

    const auto current = std::ranges::find(origins, *sourceCursor);
    if (current == origins.end())
    {
        leaveSources();
        updateFooter();
        return true;
    }
    auto row = static_cast<int>(current - origins.begin());
    const int direction = delta < 0 ? -1 : 1;
    auto steps = std::abs(
        std::clamp(delta, -static_cast<int>(origins.size()), static_cast<int>(origins.size())));
    for (int next = row + direction;
         steps > 0 && juce::isPositiveAndBelow(next, static_cast<int>(origins.size()));
         next += direction)
    {
        if (origins[static_cast<std::size_t>(next)].kind == Origin::heading)
            continue;
        row = next;
        --steps;
    }
    sourceCursor = origins[static_cast<std::size_t>(row)];
    sources.preview(row);
    return true;
}

void TrackBrowser::enterSource()
{
    const auto chosen = sourceCursor.value_or(source);
    const auto match = std::ranges::find(origins, chosen);
    leaveSources();
    if (match == origins.end())
    {
        updateFooter();
        return;
    }
    if (chosen.kind == Origin::folder)
        return openFolder(juce::File{juce::String::fromUTF8(chosen.folder.c_str())});
    if (chosen != source)
        changeSource(static_cast<int>(match - origins.begin()));
    else
        updateFooter();
    table.focusSelection();
}

auto TrackBrowser::activeOrigin() const -> Source
{
    if (source.kind == Origin::temporary && !batchRoot())
    {
        const Source saved{Origin::folder, 0, source.folder};
        if (std::ranges::find(origins, saved) != origins.end())
            return saved;
    }
    return source;
}

void TrackBrowser::leaveSources()
{
    if (!sourceCursor)
        return;
    sourceCursor.reset();
    sourceSelection = juce::File{};
    const auto current = std::ranges::find(origins, activeOrigin());
    sources.preview(current == origins.end() ? -1 : static_cast<int>(current - origins.begin()),
                    false);
}

} // namespace dj::ui
