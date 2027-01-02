#include "features/library/TrackBrowser.h"

#include "app/Text.h"
#include "features/library/BrowserDialog.h"
#include "infrastructure/MediaInfo.h"

#include <algorithm>
#include <utility>

namespace dj::ui
{
namespace
{
constexpr int kReanalyze = 1, kDrop = 2, kRemove = 3, kEnqueue = 4, kDropQueue = 5, kDetails = 6;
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
    return TrackMenuTarget{source,           file,           stamp.id,   stamp.item,
                           stamp.revision,   stamp.identity, stamp.size, stamp.modified,
                           table.selected(), selectionEpoch};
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

auto TrackBrowser::canEnqueue(const TrackMenuTarget &target, const library::Track *record) const
    -> bool
{
    return source.kind != Origin::temporary && !libraryModel.queueEditing() && libraryModel.ready &&
           record && record->status == library::Status::available && !target.identity.empty() &&
           target.file.existsAsFile();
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
    auto group = analysisTargets();
    const auto multipleTracks =
        group.size() > 1 && table.marks().contains(target->file.getFullPathName());
    const auto enabled =
        multipleTracks ? canAnalyzeSelection(group) : canReanalyze(*target, record);
    menu.addItem(kReanalyze, multipleTracks ? selectionTitle(group) : tr("Reanalizar esta pista"),
                 enabled);
    if (source.kind == Origin::temporary)
        menu.addSectionHeader(tr("Guarda la pista en Biblioteca para añadirla a la cola"));
    else
        menu.addItem(kEnqueue, tr("Añadir a continuación"), canEnqueue(*target, record));
    if (source.kind == Origin::upNext)
        menu.addItem(kDropQueue, tr("Quitar de la cola"),
                     target->item != 0 && !libraryModel.queueEditing());
    if (!enabled && !multipleTracks)
        menu.addSectionHeader(selectedProtected() ? protectedFileText()
                              : !target->file.existsAsFile() ||
                                      (record && record->status != library::Status::available)
                                  ? tr("Archivo no disponible")
                                  : tr("Espera a que termine la preparación"));
    if (source.kind != Origin::temporary && source.kind != Origin::upNext &&
        source.kind != Origin::smart && source.kind != Origin::history)
    {
        menu.addSeparator();
        menu.addItem(kDrop, tr("Quitar de esta lista…"), target->item != 0);
        menu.addItem(kRemove, tr("Retirar de biblioteca…"));
    }
    const auto *details = source.kind == Origin::temporary ? folderTrack(target->file) : record;
    if (details && (details->status == library::Status::available ||
                    details->status == library::Status::missing))
    {
        menu.addSeparator();
        menu.addItem(kDetails, tr("Datos de la pista"));
    }
    auto placement = juce::PopupMenu::Options{}.withTargetComponent(anchor ? anchor : &options);
    if (!area.isEmpty())
        placement = placement.withTargetScreenArea(area);
    menu.showMenuAsync(placement,
                       [safe = SafePointer<TrackBrowser>{this}, saved = *target,
                        group = std::move(group), multipleTracks](int id) mutable
                       {
                           if (safe && id == kReanalyze && multipleTracks)
                               return safe->runSelection(std::move(group));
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
    if (choice == kDetails)
        return showAnalysisDetails(target.file);
    if (choice == kEnqueue || choice == kDropQueue)
        return chooseQueueAction(target, choice == kEnqueue);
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
            includeTemporary = false;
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
void TrackBrowser::chooseQueueAction(const TrackMenuTarget &target, bool enqueue)
{
    if (enqueue)
    {
        const auto *record = trackMenuRecord(target.file);
        if (source.kind != Origin::temporary && record &&
            record->status == library::Status::available)
            libraryModel.enqueue(*record);
    }
    else if (source.kind == Origin::upNext && target.item)
    {
        const auto ticket = libraryModel.dropFromQueue(target.item);
        if (ticket)
            queueRemoval = QueueRemoval{ticket, selectionEpoch, target.item, target.row};
    }
    updateFooter();
}

void TrackBrowser::applyQueueReceipt()
{
    if (!queueRemoval || queueRemoval->ticket != libraryModel.queueReceipt.ticket)
        return;
    const auto removal = *std::exchange(queueRemoval, std::nullopt);
    if (!libraryModel.queueReceipt.saved || source.kind != Origin::upNext ||
        selectionEpoch != removal.epoch || table.selectionKey() != removal.item || sourceCursor ||
        libraryModel.page.total == 0)
        return;
    const auto target = std::min(removal.index, libraryModel.page.total - 1);
    pendingRow = target;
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
        if (!item.markFolder &&
            (item.trackId > 0 || markAnchor != item.markPath || !isMarked(item)))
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
            const auto &item = rows[static_cast<std::size_t>(row)];
            if (!item.markFolder && !isMarked(item))
                clearMarks();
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

void BrowserTable::cellDoubleClicked(int row, int column, const juce::MouseEvent &event)
{
    if (column == favoriteStar || event.mods.isPopupMenu() || event.mods.isCommandDown() ||
        event.mods.isShiftDown() || !juce::isPositiveAndBelow(row, getNumRows()))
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
