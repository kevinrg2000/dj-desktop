#include "features/library/TrackBrowser.h"

#include "app/Text.h"
#include "features/library/BrowserDialog.h"
#include "features/library/FolderScan.h"

#include <algorithm>
#include <iterator>
#include <set>
#include <utility>

namespace dj::ui
{
namespace
{
auto supportedItem(const juce::File &item) -> bool
{
    if (library::FolderScan::excluded(item))
        return false;
    if (item.isDirectory())
        return library::FolderScan::safeDirectory(item);
    return item.hasFileExtension("wav;mp3;m4a;flac") && item.existsAsFile() &&
           library::FolderScan::safeDirectory(item.getParentDirectory());
}

auto describe(const library::ImportSelection &items) -> juce::String
{
    juce::StringArray counts;
    const int directories = static_cast<int>(items.folders.size());
    const int files = static_cast<int>(items.files.size());
    if (directories)
        counts.add(juce::String(directories) +
                   (directories == 1 ? tr(" carpeta") : tr(" carpetas")));
    if (files)
        counts.add(juce::String(files) + (files == 1 ? tr(" pista") : tr(" pistas")));
    return counts.joinIntoString(tr(" y ")) +
           (directories ? tr(", incluidas las subcarpetas. ") : tr(". "));
}
} // namespace

auto TrackBrowser::isInterestedInFileDrag(const juce::StringArray &files) -> bool
{
    return std::ranges::any_of(
        files, [](const juce::String &path)
        { return juce::File::isAbsolutePath(path) && supportedItem(juce::File{path}); });
}

void TrackBrowser::filesDropped(const juce::StringArray &files, int, int)
{
    std::vector<juce::File> items;
    for (const auto &path : files)
        if (juce::File::isAbsolutePath(path))
            items.emplace_back(path);
    openItems(std::move(items));
}

void TrackBrowser::openFolder(const juce::File &path)
{
    if (path == juce::File{})
        return;
    table.clearMarks();
    folderReturns.clear();
    returningFolder.reset();
    batch = {{path.getFullPathName().toStdString()}, {}};
    multiple = false;
    rootFolder = path;
    openLocation(rootFolder, {});
    beginPreview();
}

void TrackBrowser::openItems(std::vector<juce::File> items)
{
    library::ImportSelection picked;
    std::set<juce::String> seen;
    for (const auto &file : items)
    {
        const auto path = file.getFullPathName();
        if (supportedItem(file) && seen.insert(path).second)
            (file.isDirectory() ? picked.folders : picked.files).push_back(path.toStdString());
    }
    if (seen.empty())
        return;
    const juce::File first{*seen.begin()};
    if (seen.size() == 1 && !picked.folders.empty())
        return openFolder(first);
    table.clearMarks();
    folderReturns.clear();
    returningFolder.reset();
    batch = std::move(picked);
    multiple = seen.size() > 1;
    rootFolder = multiple ? juce::File{} : first.getParentDirectory();
    const auto activeTone = query.tone;
    query = {};
    query.tone = activeTone;
    openLocation(rootFolder, multiple ? juce::File{} : first, !multiple);
    beginPreview();
}

void TrackBrowser::searchPreview()
{
    library::Query lookup;
    lookup.folderPreview = true;
    lookup.folder = source.folder;
    if (batchRoot())
    {
        constexpr std::size_t kPreviewLimit = 4096;
        const auto countPaths = std::min(kPreviewLimit, batch.files.size());
        lookup.previewPaths.assign(
            batch.files.begin(),
            std::next(batch.files.begin(), static_cast<std::ptrdiff_t>(countPaths)));
    }
    libraryModel.search(std::move(lookup));
}

void TrackBrowser::loadBatchRoot()
{
    scan->cancel();
    for (const auto &name : batch.files)
    {
        const juce::File file{juce::String::fromUTF8(name.c_str())};
        if (file.existsAsFile() && !library::FolderScan::excluded(file))
            tracks.push_back(file);
    }
    for (const auto &name : batch.folders)
    {
        const juce::File directory{juce::String::fromUTF8(name.c_str())};
        if (directory.isDirectory() && !library::FolderScan::excluded(directory))
            folders.push_back(directory);
    }
}

void TrackBrowser::beginPreview()
{
    folderAnalysis.cancel();
    skippedEntries = 0;
    showingTemporaryResult = false;
    includeTemporary = false;
    discovering = true;
    if (!multiple && !batch.folders.empty() && !batch.files.empty())
        libraryModel.preview({batch.folders, {}});
    else
        libraryModel.preview(batch);
}

auto TrackBrowser::selectedItems() const -> library::ImportSelection
{
    library::ImportSelection items;
    for (const auto &[path, directory] : table.marks())
        (directory ? items.folders : items.files).push_back(path.toStdString());
    if (table.marks().empty())
    {
        if (const auto file = selectedFile(); file != juce::File{})
            items.files.push_back(file.getFullPathName().toStdString());
        else if (const auto dir = selectedDirectory();
                 dir != juce::File{} && table.selectionKey() != -1)
            items.folders.push_back(dir.getFullPathName().toStdString());
    }
    return items;
}

void TrackBrowser::confirmImport(bool all)
{
    if (source.kind != Origin::temporary || (all && (scanning || unavailable)))
        return;
    if (!all)
        return confirmBatch(selectedItems(), table.marks().empty() && selectedFile() != juce::File{}
                                                 ? tr("Guardar pista en Biblioteca")
                                                 : tr("Guardar selección en Biblioteca"));
    if (batchRoot())
        return confirmBatch(batch, tr("Guardar lote completo"));
    confirmBatch({{activeFolder.getFullPathName().toStdString()}, {}},
                 tr("Guardar carpeta en Biblioteca"));
}

void TrackBrowser::confirmBatch(library::ImportSelection items, const juce::String &title)
{
    if (!libraryModel.ready || libraryModel.importing ||
        (items.files.empty() && items.folders.empty()))
        return;
    auto detail = describe(items);
    if (items.folders.size() + items.files.size() == 1)
    {
        const auto &path = items.files.empty() ? items.folders.front() : items.files.front();
        detail =
            juce::File{juce::String::fromUTF8(path.c_str())}.getFileName() + tr(" · ") + detail;
    }
    detail += tr("Se guardan referencias por carpeta sin copiar archivos ni repetir pistas.");
    browserDialog::confirm(
        *this, title, detail, tr("Guardar referencias"),
        [safe = SafePointer<TrackBrowser>{this}, items = std::move(items)]() mutable
        {
            if (!safe)
                return;
            safe->folderAnalysis.collect(items.folders, items.files, items.measured);
            safe->libraryModel.addSelection(std::move(items));
        });
}
} // namespace dj::ui
