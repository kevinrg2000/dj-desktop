#include "features/library/TrackBrowser.h"

#include "app/Text.h"
#include "features/library/BrowserDialog.h"
#include "infrastructure/MediaInfo.h"

#include <algorithm>

namespace dj::ui
{
namespace
{
constexpr int kReanalyze = 1, kDrop = 2, kRemove = 3;
}

auto TrackBrowser::trackMenuRecord(const juce::File &file) const -> const library::Track *
{
    if (source.kind != Origin::temporary)
        return selectedTrack();
    if (libraryModel.searching || file == juce::File{})
        return nullptr;
    const auto path = file.getFullPathName().toStdString();
    const auto &rows = libraryModel.page.rows;
    const auto found = std::ranges::lower_bound(rows, path, {}, &library::Track::path);
    return found != rows.end() && found->id && found->path == path ? &*found : nullptr;
}

auto TrackBrowser::trackMenuTarget() const -> std::optional<TrackMenuTarget>
{
    auto file = selectedFile();
    const auto *record = trackMenuRecord(file);
    if (record)
        file = juce::File{juce::String::fromUTF8(record->path.c_str())};
    if (file == juce::File{} || sourceCursor)
        return {};
    const auto local =
        record ? library::Track{} : library::inspect(file.getFullPathName().toStdString(), false);
    const auto &stamp = record ? *record : local;
    return TrackMenuTarget{source,     file,           stamp.id,
                           stamp.item, stamp.revision, stamp.identity,
                           stamp.size, stamp.modified, table.selected()};
}

auto TrackBrowser::canReanalyze(const TrackMenuTarget &target, const library::Track *record) const
    -> bool
{
    if (selectedProtected() || libraryModel.importing || analysisBusy() ||
        folderAnalysis.singleRunning() || target.identity.empty() || !target.file.existsAsFile())
        return false;
    if (record)
        return record->status == library::Status::available && !record->identity.empty();
    return source.kind == Origin::temporary && !scanning && !discovering &&
           !libraryModel.searching && folderAnalysis.finished() == folderAnalysis.total();
}

void TrackBrowser::trackMenu(juce::Component *anchor, juce::Rectangle<int> area)
{
    const auto target = trackMenuTarget();
    if (!target)
        return;
    cancelLoadConfirmation();
    clearSuggestion();
    juce::PopupMenu menu;
    const auto *record = trackMenuRecord(target->file);
    const auto enabled = canReanalyze(*target, record);
    menu.addItem(kReanalyze, tr("Reanalizar esta pista"), enabled);
    if (!enabled)
        menu.addSectionHeader(selectedProtected() ? protectedFileText()
                              : !target->file.existsAsFile() ||
                                      (record && record->status != library::Status::available)
                                  ? tr("Archivo no disponible")
                                  : tr("Espera a que termine la preparación"));
    if (source.kind != Origin::temporary)
    {
        menu.addSeparator();
        menu.addItem(kDrop, tr("Quitar de esta lista…"), target->item != 0);
        menu.addItem(kRemove, tr("Retirar de biblioteca…"));
    }
    auto placement = juce::PopupMenu::Options{}.withTargetComponent(anchor ? anchor : &options);
    if (!area.isEmpty())
        placement = placement.withTargetScreenArea(area);
    menu.showMenuAsync(placement,
                       [safe = SafePointer<TrackBrowser>{this}, saved = *target](int id)
                       {
                           if (safe && id)
                               safe->chooseTrackAction(saved, id);
                       });
}

void TrackBrowser::chooseTrackAction(const TrackMenuTarget &target, int choice)
{
    const auto current = trackMenuTarget();
    if (current != target)
    {
        if (choice == kReanalyze && current && current->origin == target.origin &&
            current->file == target.file && current->row == target.row)
        {
            libraryModel.notice = tr("El archivo cambió. Vuelve a abrir el menú de la pista.");
            updateFooter();
        }
        return;
    }
    auto safe = SafePointer<TrackBrowser>{this};
    if (choice == kReanalyze)
    {
        const auto *record = trackMenuRecord(target.file);
        library::Track expected;
        expected.identity = target.identity;
        expected.size = target.size;
        expected.modified = target.modified;
        if (!canReanalyze(target, record) ||
            !(record ? libraryModel.reanalyzeOne(*record)
                     : folderAnalysis.reanalyze(target.file, &expected)))
            libraryModel.notice =
                tr("No se inició el reanálisis. Revisa el archivo o inténtalo de nuevo.");
        else
        {
            clearSuggestion();
            libraryModel.notice.clear();
            showingTemporaryResult = record == nullptr;
            if (showingTemporaryResult)
                return rebuildFolder(true);
        }
        updateFooter();
        return;
    }
    if (choice == kDrop)
        browserDialog::confirm(
            *this, tr("Quitar de esta lista"),
            tr("Se quitará solo esta aparición. Las demás referencias se conservan."), tr("Quitar"),
            [safe, item = target.item]
            {
                if (safe)
                    safe->libraryModel.drop(item);
            });
    if (choice == kRemove)
        browserDialog::confirm(*this, tr("Retirar de biblioteca"),
                               tr("Se quitarán la referencia y sus apariciones en listas. "
                                  "El archivo original y los decks actuales se conservan."),
                               tr("Retirar referencia"),
                               [safe, id = target.id]
                               {
                                   if (safe)
                                       safe->libraryModel.remove(id);
                               });
}
auto BrowserTable::isMarked(const BrowserRow &row) const -> bool
{
    return row.markPath.isNotEmpty() && markedPaths.contains(row.markPath);
}

void BrowserTable::refreshMarks()
{
    table.repaint();
    if (onSelection)
        onSelection(selected());
}

void BrowserTable::clearMarks()
{
    markAnchor.clear();
    plainFolderAnchor = false;
    if (markedPaths.empty())
        return;
    markedPaths.clear();
    refreshMarks();
}

auto BrowserTable::markRange(int first, int last) -> bool
{
    if (last < 0)
        return false;
    const auto [start, end] = std::minmax(first, last);
    bool found = false;
    for (int row = start; row <= end; ++row)
    {
        const auto &item = rows[static_cast<std::size_t>(row)];
        if (item.markPath.isEmpty())
            continue;
        markedPaths.insert_or_assign(item.markPath, item.markFolder);
        found = true;
    }
    return found;
}

void BrowserTable::toggleMark(const BrowserRow &item)
{
    if (plainFolderAnchor && markedPaths.empty() && markAnchor != item.markPath)
    {
        const auto anchor = std::ranges::find(rows, markAnchor, &BrowserRow::markPath);
        if (anchor != rows.end() && anchor->markFolder)
            markedPaths.emplace(anchor->markPath, true);
    }
    if (markedPaths.erase(item.markPath) == 0)
        markedPaths.emplace(item.markPath, item.markFolder);
    markAnchor = item.markPath;
}

void BrowserTable::pickMarkedRow(int row, juce::ModifierKeys modifiers)
{
    const auto &item = rows[static_cast<std::size_t>(row)];
    if (item.markPath.isEmpty())
        return;
    if (modifiers.isShiftDown())
    {
        const auto anchor = std::ranges::find(rows, markAnchor, &BrowserRow::markPath);
        const auto first = markAnchor.isEmpty() || anchor == rows.end()
                               ? row
                               : static_cast<int>(anchor - rows.begin());
        if (first == row)
            markAnchor = item.markPath;
        markRange(first, row);
    }
    else if (modifiers.isCommandDown())
        toggleMark(item);
    else
    {
        // A plain directory click focuses it for navigation. Mark directories with modifiers.
        if (!item.markFolder && (markAnchor != item.markPath || !isMarked(item)))
        {
            markedPaths.clear();
            markedPaths.emplace(item.markPath, false);
        }
        markAnchor = item.markPath;
    }
    plainFolderAnchor = item.markFolder && !modifiers.isShiftDown() && !modifiers.isCommandDown();
    table.repaint();
}

void BrowserTable::cellClicked(int row, int, const juce::MouseEvent &event)
{
    if (!juce::isPositiveAndBelow(row, getNumRows()) || event.getNumberOfClicks() != 1)
        return;
    if (event.mods.isPopupMenu())
    {
        if (onTrackMenu)
        {
            select(row);
            onTrackMenu(table, {event.getScreenPosition(), {1, 1}});
        }
        return;
    }
    if (event.mods.isLeftButtonDown())
        pickMarkedRow(row, event.mods);
    if (onPick)
        onPick();
    else if (onSelection)
        onSelection(row);
}

void BrowserTable::cellDoubleClicked(int row, int, const juce::MouseEvent &event)
{
    if (event.mods.isPopupMenu() || event.mods.isCommandDown() || event.mods.isShiftDown() ||
        !juce::isPositiveAndBelow(row, getNumRows()))
        return;
    if (onPick)
        onPick();
    select(row);
    returnKeyPressed(row);
}

void BrowserTable::returnKeyPressed(int)
{
    plainFolderAnchor = false;
    if (onActivate)
        onActivate();
}

auto BrowserTable::NamedTable::keyPressed(const juce::KeyPress &key) -> bool
{
    if (key.isKeyCode(juce::KeyPress::escapeKey) && !owner.marks().empty())
    {
        owner.clearMarks();
        return true;
    }
    if (key == juce::KeyPress{'a', juce::ModifierKeys::commandModifier, 0} &&
        owner.markRange(0, owner.getNumRows() - 1))
    {
        owner.refreshMarks();
        return true;
    }
    if (key.isKeyCode(juce::KeyPress::F10Key) && key.getModifiers().isShiftDown() &&
        owner.onTrackMenu && getSelectedRow() >= 0)
    {
        owner.onTrackMenu(*this, localAreaToGlobal(getRowPosition(getSelectedRow(), true)));
        return true;
    }
    const auto delta = key.isKeyCode(juce::KeyPress::upKey)     ? -1
                       : key.isKeyCode(juce::KeyPress::downKey) ? 1
                                                                : 0;
    if (delta && owner.onBrowse)
    {
        owner.onBrowse(delta);
        return true;
    }
    return juce::TableListBox::keyPressed(key);
}

} // namespace dj::ui
