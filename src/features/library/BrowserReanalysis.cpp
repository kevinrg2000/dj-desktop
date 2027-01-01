#include "features/library/TrackBrowser.h"

#include "app/Text.h"

#include <algorithm>
#include <unordered_set>
#include <utility>

namespace dj::ui
{
namespace
{
auto singleMessage(const library::ReanalysisProgress &job) -> juce::String
{
    using library::ReanalysisState;
    if (job.state == ReanalysisState::completed && job.total == 0)
        return protectedFileText() + tr(" · ") + juce::String::fromUTF8(job.singleTitle.c_str());
    const auto state = job.state == ReanalysisState::cancelled ? tr("Reanálisis cancelado")
                       : job.state == ReanalysisState::failed || job.errors
                           ? tr("No se pudo reanalizar. Revisa el archivo")
                       : job.state == ReanalysisState::running ? tr("Reanalizando")
                       : job.incomplete                        ? tr("Reanalizada sin BPM o tono")
                                                               : tr("Pista reanalizada");
    return state + tr(" · ") + juce::String::fromUTF8(job.singleTitle.c_str());
}

auto temporaryProgress(const library::FolderAnalysis &folder) -> library::ReanalysisProgress
{
    using library::ReanalysisState;
    const auto path = folder.singlePath();
    library::ReanalysisProgress progress;
    progress.singleId = -1;
    progress.singleTitle = path.getFileName().toStdString();
    progress.total = 1;
    if (folder.singleRunning())
    {
        progress.state = ReanalysisState::running;
        progress.current = progress.singleId;
    }
    else if (folder.singleFailed())
        progress.state = ReanalysisState::failed;
    else
    {
        progress.state = ReanalysisState::completed;
        const auto *track = folder.find(path);
        if (track && track->status == library::Status::protectedContent)
        {
            progress.total = 0;
            return progress;
        }
        progress.processed = 1;
        progress.rows.push_back({progress.singleId, library::ReanalysisRowState::verified});
        if (track && track->analysis)
            progress.incomplete = track->analysis->key < 0 || !track->analysis->bpm100;
    }
    return progress;
}

auto batchMessage(const library::ReanalysisProgress &job, int width)
    -> std::pair<juce::String, juce::String>
{
    using library::ReanalysisState;
    const auto total = std::max(0, job.total);
    if (total == 0 && job.state == ReanalysisState::completed)
    {
        const auto empty = tr("Sin pistas para reanalizar");
        return {empty, empty};
    }
    const auto done = std::clamp(job.processed, 0, total);
    const auto percent = total > 0 ? static_cast<int>(100LL * done / total) : 0;
    const auto numbers =
        juce::String(percent) + tr(" % · ") + juce::String(done) + "/" + juce::String(total);
    const auto prefix = job.state == ReanalysisState::cancelled ? tr("Reanálisis cancelado")
                        : job.state == ReanalysisState::failed  ? tr("Reanálisis interrumpido")
                                                                : tr("Reanálisis");
    juce::String suffix;
    if (job.errors)
        suffix += tr(" · Errores ") + juce::String(job.errors);
    if (job.incomplete)
        suffix += tr(" · Incompletas ") + juce::String(job.incomplete);
    const auto full = prefix + " " + numbers + suffix;
    const auto compact = width <= 960 && job.state != ReanalysisState::cancelled &&
                         job.state != ReanalysisState::failed;
    const auto shown = compact ? numbers + suffix : full;
    return {shown, full};
}
} // namespace

void BrowserTable::setReanalysis(const library::ReanalysisProgress *progress)
{
    std::optional<HighlightPass> pass;
    if (progress)
        pass = HighlightPass{progress->id,
                             progress->current,
                             progress->currentRevision,
                             progress->processed,
                             progress->state == library::ReanalysisState::running,
                             progress->rows.size()};
    if (pass == highlights)
        return;
    highlights = pass;
    std::unordered_set<library::Id> verified;
    if (progress)
    {
        verified.reserve(progress->rows.size());
        for (const auto &result : progress->rows)
            if (result.state == library::ReanalysisRowState::verified)
                verified.insert(result.id);
    }
    bool changed = false;
    for (auto &row : rows)
    {
        auto next = RowAnalysis::none;
        if (progress && row.trackId != 0 && !row.protectedContent)
        {
            const auto active = progress->state == library::ReanalysisState::running &&
                                progress->current == row.trackId &&
                                progress->currentRevision == row.trackRevision;
            if (active)
                next = RowAnalysis::active;
            else if (verified.contains(row.trackId))
                next = RowAnalysis::verified;
        }
        changed |= next != row.analysisState;
        row.analysisState = next;
    }
    if (changed)
        table.repaint();
}

auto TrackBrowser::analysisBusy() const -> bool
{
    using library::ReanalysisState;
    const auto stage = libraryModel.reanalysis.state;
    return libraryModel.analyzing || stage == ReanalysisState::scanning ||
           stage == ReanalysisState::running;
}

void TrackBrowser::updateReanalysis()
{
    using library::ReanalysisState;
    const bool folder = source.kind == Origin::temporary;
    const bool local =
        folder && showingTemporaryResult && folderAnalysis.singlePath() != juce::File{};
    const auto temporary =
        local ? temporaryProgress(folderAnalysis) : library::ReanalysisProgress{};
    const auto &job = local ? temporary : libraryModel.reanalysis;
    const bool relevant =
        !folder || local ||
        (job.singleId && std::ranges::any_of(libraryModel.page.rows, [&](const auto &track)
                                             { return track.id == job.singleId; }));
    const bool showProgress = relevant && (docked || expanded()) && (local || job.id != 0) &&
                              job.state != ReanalysisState::idle;
    table.setReanalysis(showProgress && !libraryModel.searching ? &job : nullptr);
    if (reanalysisLabel.isVisible() != showProgress)
    {
        reanalysisLabel.setVisible(showProgress);
        resized();
    }
    if (!showProgress)
        return;
    const auto [shown, full] = job.singleId ? std::pair{singleMessage(job), singleMessage(job)}
                                            : batchMessage(job, getWidth());
    if (reanalysisLabel.getText() != shown)
    {
        reanalysisLabel.setText(shown, juce::dontSendNotification);
        reanalysisLabel.setDescription(full);
        reanalysisLabel.setTooltip(full);
        repaint(reanalysisBar);
    }
}

void TrackBrowser::layoutReanalysis(juce::Rectangle<int> &area)
{
    reanalysisBar = {};
    if (!reanalysisLabel.isVisible())
        return;
    auto footer = area.removeFromBottom(24).reduced(8, 0);
    reanalysisBar = footer.removeFromTop(2);
    reanalysisLabel.setBounds(footer);
}

void TrackBrowser::paintReanalysis(juce::Graphics &graphics)
{
    if (reanalysisLabel.isVisible())
    {
        const auto &job = libraryModel.reanalysis;
        const bool local = source.kind == Origin::temporary && showingTemporaryResult &&
                           folderAnalysis.singlePath() != juce::File{};
        const auto *row = local ? folderAnalysis.find(folderAnalysis.singlePath()) : nullptr;
        if (row && row->status == library::Status::protectedContent)
            return;
        const auto total = local ? 1 : std::max(0, job.total);
        if (!total && job.state == library::ReanalysisState::completed)
            return;
        const auto done = local ? static_cast<int>(!folderAnalysis.singleRunning() &&
                                                   !folderAnalysis.singleFailed())
                                : std::clamp(job.processed, 0, total);
        const auto filled =
            total > 0 ? static_cast<int>(static_cast<std::int64_t>(reanalysisBar.getWidth()) *
                                         done / total)
                      : 0;
        graphics.setColour(style::kRule);
        graphics.fillRect(reanalysisBar);
        graphics.setColour(style::kDeckA);
        graphics.fillRect(reanalysisBar.withWidth(filled));
    }
}
} // namespace dj::ui
