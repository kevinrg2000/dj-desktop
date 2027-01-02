#include "features/library/TrackBrowser.h"

#include "app/Text.h"

#include <algorithm>
#include <unordered_set>
#include <utility>

namespace dj::ui
{
namespace
{
auto sameTargets(const std::vector<library::Track> &a, const std::vector<library::Track> &b) -> bool
{
    return std::ranges::equal(a, b,
                              [](const auto &x, const auto &y)
                              {
                                  return x.id == y.id && x.revision == y.revision &&
                                         x.path == y.path && x.identity == y.identity &&
                                         x.size == y.size && x.modified == y.modified &&
                                         x.status == y.status;
                              });
}
} // namespace

auto TrackBrowser::analysisTargets() const -> AnalysisTargets
{
    AnalysisTargets result{source, selectionEpoch, {}, {}};
    if (selectionPending() || sourceCursor)
        return result;
    const auto &marks = table.marks();
    std::unordered_set<library::Id> ids;
    const auto add = [&](const library::Track &track)
    {
        if (track.id && !ids.insert(track.id).second)
            return;
        // Snapshot revision metadata only. Decoding and validation stay on the workers.
        auto &row = (track.id ? result.saved : result.temporary).emplace_back();
        row.id = track.id;
        row.revision = track.revision;
        row.path = track.path;
        row.identity = track.identity;
        row.size = track.size;
        row.modified = track.modified;
        row.status = track.status;
    };
    if (source.kind == Origin::temporary)
    {
        const auto focused = selectedFile();
        for (const auto &file : visible)
        {
            if (marks.empty() ? file != focused : !marks.contains(file.getFullPathName()))
                continue;
            const auto *record = trackMenuRecord(file);
            if (const auto *track = record ? record : folderTrack(file))
                add(*track);
        }
    }
    else if (marks.empty())
    {
        if (const auto *track = selectedTrack())
            add(*track);
    }
    else
        for (const auto &track : libraryModel.page.rows)
            if (marks.contains(juce::String::fromUTF8(track.path.c_str())))
                add(track);
    return result;
}

auto TrackBrowser::selectionTitle(const AnalysisTargets &group) -> juce::String
{
    return tr("Reanalizar selección (") + juce::String(static_cast<int>(group.size())) + ")";
}

auto TrackBrowser::canAnalyzeSelection(const AnalysisTargets &group) const -> bool
{
    const auto available = [](const library::Track &track)
    { return track.status == library::Status::available && !track.identity.empty(); };
    return libraryModel.ready && !libraryModel.searching && !libraryModel.importing &&
           !analysisBusy() && !folderAnalysis.singleRunning() && !selectionPending() &&
           (source.kind != Origin::temporary ||
            (!discovering && folderAnalysis.finished() == folderAnalysis.total())) &&
           (std::ranges::any_of(group.saved, available) ||
            std::ranges::any_of(group.temporary, available));
}

void TrackBrowser::runSelection(AnalysisTargets group)
{
    const auto current = analysisTargets();
    if (!canAnalyzeSelection(group) || group.origin != source || group.epoch != selectionEpoch ||
        !sameTargets(group.saved, current.saved) ||
        !sameTargets(group.temporary, current.temporary))
    {
        libraryModel.notice = tr("La selección cambió. Vuelve a abrir el menú.");
        return updateFooter();
    }
    const auto stored = static_cast<int>(group.saved.size());
    const bool local = !group.temporary.empty();
    if (local && !folderAnalysis.reanalyzeSelection(std::move(group.temporary)))
    {
        libraryModel.notice = tr("No se pudo iniciar el reanálisis de la carpeta.");
        return updateFooter();
    }
    const auto ticket = stored ? libraryModel.reanalyzeSelection(std::move(group.saved)) : 0;
    if (stored && !ticket)
    {
        if (local)
            folderAnalysis.cancelSelection();
        libraryModel.notice = tr("Espera a que termine la preparación y vuelve a intentarlo.");
        return updateFooter();
    }
    clearSuggestion();
    libraryModel.notice.clear();
    showingTemporaryResult = false;
    selectionTicket = ticket;
    selectionSavedCount = stored;
    includeTemporary = local;
    if (source.kind == Origin::temporary)
        return rebuildFolder(true);
    updateFooter();
}
} // namespace dj::ui
