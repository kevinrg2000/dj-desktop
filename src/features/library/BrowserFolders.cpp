#include "features/library/TrackBrowser.h"

#include "app/Text.h"
#include "features/library/FolderScan.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <type_traits>
#include <utility>

#if JUCE_MAC
#include <CoreFoundation/CoreFoundation.h>
#elif JUCE_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace dj::ui
{
namespace
{
using Fragments = std::array<juce::String, 8>;

auto fragmentCharacter(juce::juce_wchar character, bool continuing) -> bool
{
#if JUCE_MAC
    const auto codePoint = static_cast<UTF32Char>(character);
    if (CFCharacterSetIsLongCharacterMember(CFCharacterSetGetPredefined(kCFCharacterSetNonBase),
                                            codePoint))
        return continuing;
    return CFCharacterSetIsLongCharacterMember(
        CFCharacterSetGetPredefined(kCFCharacterSetAlphaNumeric), codePoint);
#elif JUCE_WINDOWS
    const auto text = juce::String::charToString(character);
    const auto *wide = text.toWideCharPointer();
    const int count = character > 0xffff ? 2 : 1;
    std::array<WORD, 2> type{};
    if (GetStringTypeW(CT_CTYPE3, wide, count, type.data()) && (type[0] & C3_NONSPACING))
        return continuing;
    return GetStringTypeW(CT_CTYPE1, wide, count, type.data()) && (type[0] & (C1_ALPHA | C1_DIGIT));
#else
    static_cast<void>(continuing);
    return juce::CharacterFunctions::isLetterOrDigit(character);
#endif
}

auto searchFragments(const juce::String &query) -> Fragments
{
    Fragments fragments;
    std::size_t index{};
    for (const auto character : query)
    {
        auto &fragment = fragments[index];
        if (fragmentCharacter(character, fragment.isNotEmpty()))
            fragment += character;
        else if (fragment.isNotEmpty() && ++index == fragments.size())
            break;
    }
    return fragments;
}

auto matchesFragments(const juce::File &file, const library::Track *track,
                      const Fragments &fragments, bool empty) -> bool
{
    if (empty || fragments.front().isEmpty())
        return empty;
    juce::StringArray fields{file.getFileName(), file.getParentDirectory().getFileName()};
    if (track)
        for (const auto *value : {&track->title, &track->artist, &track->album, &track->genre})
            fields.add(juce::String::fromUTF8(value->c_str()));
    const auto text = fields.joinIntoString(" ");
#if JUCE_MAC
    using NativeString = std::unique_ptr<std::remove_pointer_t<CFStringRef>, decltype(&CFRelease)>;
    const NativeString nativeText(text.toCFString(), CFRelease);
    const auto contains = [&](const juce::String &fragment)
    {
        const NativeString nativeFragment(fragment.toCFString(), CFRelease);
        return nativeText && nativeFragment &&
               CFStringFind(nativeText.get(), nativeFragment.get(),
                            kCFCompareCaseInsensitive | kCFCompareDiacriticInsensitive |
                                kCFCompareNonliteral)
                       .location != kCFNotFound;
    };
#elif JUCE_WINDOWS
    const auto contains = [&](const juce::String &fragment)
    {
        return FindNLSStringEx(LOCALE_NAME_INVARIANT,
                               FIND_FROMSTART | NORM_IGNORECASE | NORM_IGNORENONSPACE,
                               text.toWideCharPointer(), -1, fragment.toWideCharPointer(), -1,
                               nullptr, nullptr, nullptr, 0) >= 0;
    };
#else
    const auto contains = [&](const juce::String &fragment)
    { return text.containsIgnoreCase(fragment); };
#endif
    return std::ranges::all_of(fragments, [&](const auto &fragment)
                               { return fragment.isEmpty() || contains(fragment); });
}
} // namespace

void TrackBrowser::openLocation(const juce::File &path, const juce::File &selectionTarget,
                                bool singleFile)
{
    leaveSources();
    searchReturn.reset();
    searchScroll = -1;
    drag.token.clear();
    preferred = selectionTarget;
    if (returningFolder && (returningFolder->parent != path || returningFolder->child != preferred))
        returningFolder.reset();
    const bool restoring = returningFolder.has_value();
    analysisFile = singleFile ? selectionTarget : juce::File{};
    cancelLoadConfirmation();
    seenLibraryNotice = libraryModel.notice;
    libraryNoticeUntil = 0.;
    activeFolder = path;
    folder.setTooltip(path.getFullPathName());
    source = {Origin::temporary, 0, path.getFullPathName().toStdString()};
    scanning = !batchRoot();
    limited = unavailable = false;
    tracks.clear();
    folders.clear();
    const auto previous = query;
    query = {};
    query.tone = previous.tone;
    restoreToneRow = 0;
    toneReturn.reset();
    if (restoring)
    {
        query.sort = returningFolder->sort;
        query.descending = returningFolder->descending;
    }
    else if (multiple)
    {
        query.sort = previous.sort;
        query.descending = previous.descending;
    }
    if (batchRoot())
        loadBatchRoot();
    searchPreview();
    search.setText(
        restoring ? juce::String::fromUTF8(returningFolder->text.c_str()) : juce::String{}, false);
    rebuildSources();
    searchPage();
    if (scanning)
        scan->request(path, preferred);
    if (docked && !restoring)
        table.focusSelection();
}

auto TrackBrowser::folderProgress() const -> juce::String
{
    if (source.kind != Origin::temporary || scanning || unavailable || libraryModel.importing ||
        analysisBusy())
        return {};
    const auto total = folderAnalysis.total();
    const auto finished = folderAnalysis.finished();
    const auto errors = folderAnalysis.errors() + skippedEntries;
    const auto protectedFiles = folderAnalysis.protectedCount();
    if (discovering)
        return tr("Buscando pistas · ") + juce::String(total);
    if (total == 0)
        return skippedEntries ? tr("Sin acceso · ") + juce::String(skippedEntries)
                              : tr("Sin pistas para analizar");
    if (finished < total)
        return tr("Analizando ") + juce::String(finished) + "/" + juce::String(total);
    if (protectedFiles || errors)
    {
        const auto ready = finished - folderAnalysis.errors() - protectedFiles;
        auto counts = juce::String(ready) + (ready == 1 ? tr(" lista") : tr(" listas"));
        if (protectedFiles)
            counts += tr(" · ") + juce::String(protectedFiles) +
                      (protectedFiles == 1 ? tr(" protegida") : tr(" protegidas"));
        if (errors)
            counts +=
                tr(" · ") + juce::String(errors) + (errors == 1 ? tr(" error") : tr(" errores"));
        return counts;
    }
    return juce::String(finished) + (finished == 1 ? tr(" analizada") : tr(" analizadas"));
}

auto TrackBrowser::folderProgressDetail() const -> juce::String
{
    if (folderAnalysis.total() == 0)
        return tr(" · Guardar carpeta incluye las subcarpetas.");
    return tr(" · ") + juce::String(folderAnalysis.incomplete()) + tr(" sin BPM o tono") +
           (limited ? tr(" · Carpeta parcial") : juce::String{});
}

auto TrackBrowser::recentLibraryNotice() -> bool
{
    constexpr double kNoticeMs = 4000.;
    const auto now = juce::Time::getMillisecondCounterHiRes();
    const auto queueTicket = libraryModel.queueReceipt.ticket;
    if (seenLibraryNotice != libraryModel.notice || seenQueueReceipt != queueTicket)
    {
        seenLibraryNotice = libraryModel.notice;
        seenQueueReceipt = queueTicket;
        libraryNoticeUntil = now + kNoticeMs;
    }
    return seenLibraryNotice.isNotEmpty() && now < libraryNoticeUntil;
}

auto TrackBrowser::folderTrack(const juce::File &file) const -> const library::Track *
{
    if (source.kind != Origin::temporary)
        return nullptr;
    const auto *preview = folderAnalysis.find(file);
    if (preview && preview->status == library::Status::protectedContent)
        return preview;
    if (libraryModel.searching)
        return preview;
    const auto &rows = libraryModel.page.rows;
    const auto path = file.getFullPathName().toStdString();
    const auto found = std::ranges::lower_bound(rows, path, {}, &library::Track::path);
    if (found == rows.end() || found->path != path)
        return preview;
    if (!preview || preview->status == library::Status::pending ||
        (found->status == library::Status::protectedContent &&
         library::sameSource(*found, *preview)) ||
        (found->status == library::Status::available && found->analysis &&
         library::currentAnalysis(*found) && library::sameSource(*found, *preview)))
        return &*found;
    return preview;
}

auto TrackBrowser::selectedDirectory() const -> juce::File
{
    const auto row = table.selected() - static_cast<int>(visible.size());
    if (sourceCursor || source.kind != Origin::temporary || scanning ||
        query.text != search.getText().trim().toRawUTF8() ||
        !juce::isPositiveAndBelow(row, static_cast<int>(visibleFolders.size())))
        return {};
    return visibleFolders[static_cast<std::size_t>(row)];
}

auto TrackBrowser::enterDirectory() -> bool
{
    const auto path = selectedDirectory();
    if (path == juce::File{})
        return false;
    const auto goingUp = table.selectionKey() == -1;
    const auto previous = activeFolder;
    if (batchRoot())
        rootFolder = path;
    const auto backToBatch = multiple && goingUp && previous == rootFolder;
    if (!backToBatch && path != rootFolder && !path.isAChildOf(rootFolder))
        return false;
    const auto fromLooseFile =
        !multiple && !batch.files.empty() && (previous == rootFolder || path == rootFolder);
    const auto destination = backToBatch ? juce::File{} : path;
    if (goingUp)
    {
        returningFolder = FolderReturn{destination, previous, {}, query.sort, query.descending, 0};
        if (!folderReturns.empty() && folderReturns.back().parent == destination &&
            folderReturns.back().child == previous)
        {
            returningFolder = std::move(folderReturns.back());
            folderReturns.pop_back();
        }
    }
    else
        folderReturns.push_back({previous, path, search.getText().toStdString(), query.sort,
                                 query.descending, table.scrollY()});
    openLocation(destination, goingUp ? previous : juce::File{});
    if (fromLooseFile)
    {
        // Opening a folder after dropping just one song explicitly selects that folder.
        batch.folders.clear();
        if (path != rootFolder)
            batch.folders.push_back(path.getFullPathName().toStdString());
        beginPreview();
    }
    return true;
}

auto TrackBrowser::deckMarkers(const juce::File &path) const -> juce::String
{
    return juce::String{history[0].loaded == path ? "A" : ""} +
           (history[1].loaded == path ? "B" : "");
}

void TrackBrowser::rebuildFolder(bool preserve)
{
    if (returningFolder && returningFolder->child != preferred)
        returningFolder.reset();
    std::vector<BrowserRow> rows;
    const auto text = juce::String::fromUTF8(query.text.c_str());
    const auto fragments = searchFragments(text);
    visible.clear();
    visibleFolders.clear();
    folderTones = {};
    const bool canAscend = canGoUp() && !scanning;
    int target = -1;
    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        const auto &file = tracks[i];
        const auto *record = folderTrack(file);
        if (matchesFragments(file, record, fragments, text.isEmpty()))
        {
            const auto tone = trackTone(record);
            folderTones.add(tone);
            if (query.tone && *query.tone != tone)
                continue;
            rows.push_back(makeRow(file, record, static_cast<std::int64_t>(i + 1)));
            rows.back().markPath = file.getFullPathName();
        }
    }
    sortFolderRows(rows);
    for (const auto &row : rows)
    {
        const auto &file = tracks[static_cast<std::size_t>(row.key - 1)];
        if (!returningFolder && preferred == file)
            target = static_cast<int>(visible.size());
        visible.push_back(file);
    }
    const auto addDirectory = [&](const juce::File &path, std::int64_t key, juce::String label)
    {
        if (returningFolder ? preferred.getFullPathName() == path.getFullPathName()
                            : preferred == path)
            target = static_cast<int>(rows.size());
        visibleFolders.push_back(path);
        rows.push_back({key,
                        {},
                        key == -1 && multiple && activeFolder == rootFolder
                            ? tr("Subir · Lote temporal")
                            : label + path.getFileName(),
                        {},
                        {},
                        {},
                        {},
                        tr("Carpeta"),
                        {},
                        tr("Temporal"),
                        false,
                        false});
        if (key != -1)
        {
            rows.back().markPath = path.getFullPathName();
            rows.back().markFolder = true;
            rows.back().folder = path.getParentDirectory().getFileName();
        }
    };
    if (canAscend)
        addDirectory(activeFolder.getParentDirectory(), -1, tr("Subir · "));
    for (std::size_t i = 0; i < folders.size(); ++i)
    {
        const auto index =
            query.sort == library::Sort::title && query.descending ? folders.size() - i - 1 : i;
        if (matchesFragments(folders[index], nullptr, fragments, text.isEmpty()))
            addDirectory(folders[index], -static_cast<std::int64_t>(index + 2), tr("Carpeta · "));
    }
    if (searchScroll >= 0 && !scanning)
    {
        const auto found =
            std::ranges::find(rows, std::exchange(restoreToneRow, 0), &BrowserRow::key);
        const auto index = found == rows.end() ? -1 : static_cast<int>(found - rows.begin());
        table.show(std::move(rows), false, false, true);
        table.restorePosition(index, std::exchange(searchScroll, -1));
        return;
    }
    const bool requested = preferred != juce::File{};
    table.show(std::move(rows), preserve && !requested, !requested, true);
    if (returningFolder && !scanning)
    {
        const auto saved = std::exchange(returningFolder->scrollY, -1);
        if (saved >= 0 || target >= 0)
            table.restorePosition(target, saved >= 0 ? saved : table.scrollY());
    }
    if (target >= 0 && !scanning)
    {
        preferred = juce::File{};
        if (returningFolder)
            returningFolder.reset();
        else
            table.select(target);
    }

    updateFooter();
}
} // namespace dj::ui
