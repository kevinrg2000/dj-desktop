#pragma once
#include "domain/Catalog.h"
#include "domain/Suggestion.h"
#include "infrastructure/DeckLoader.h"
#include "infrastructure/FolderImport.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace dj::library
{
class Catalog;
using ActivePaths = std::array<std::string, 2>;

struct ImportSelection
{
    std::vector<std::string> folders, files;
    std::unordered_map<std::string, Track> measured{};
};

struct PreviewBatch
{
    std::vector<Track> tracks;
    int skipped{};
    bool done{};
};

struct GridReceipt
{
    std::uint64_t request{};
    bool saved{};
};
enum class ReanalysisState
{
    idle,
    scanning,
    running,
    completed,
    cancelled,
    failed
};
enum class ReanalysisRowState
{
    verified,
    failed,
    skipped
};
struct ReanalysisRow
{
    Id id{};
    ReanalysisRowState state{};
};
struct ReanalysisProgress
{
    std::uint64_t id{};
    ReanalysisState state{};
    Id current{}, currentRevision{};
    int processed{}, total{}, errors{}, incomplete{};
    Id singleId{};
    std::string singleTitle{};
    int skipped{};
    bool selection{};
    std::vector<ReanalysisRow> rows; // Outcomes for the published page only.
};
struct SuggestionResult
{
    std::uint64_t ticket{};
    audio::Deck deck{};
    double referenceBpm{};
    std::optional<double> referenceEnergy{};
    std::optional<Suggestion> match{};
    std::array<Id, 3> choices{};
    std::size_t count{}, index{};
    bool failed{}, invalidated{};
};
struct QueueReceipt
{
    std::uint64_t ticket{};
    int position{};
    bool saved{};
};
enum class CatalogAction : std::size_t
{
    smartCount,
    smartEdit,
    smartErase,
    historyStart,
    historyWrite,
    historyErase,
    missingReview,
    missingRemoval,
    count
};
struct ActionReceipt
{
    std::uint64_t ticket{}, failure{};
    Id value{};
    bool saved{};
};
using ActionReceipts = std::array<ActionReceipt, static_cast<std::size_t>(CatalogAction::count)>;

struct CatalogResult
{
    QueueReceipt queue;
    ActionReceipts actions{};
    std::array<GridReceipt, 2> receipts{};
    Page page;
    SuggestionResult suggestion;
    Sources sources;
    std::array<std::optional<Track>, 2> matches;
    std::string message;
    bool ready{}, importing{}, analyzing{};
    int analyzed{}, analysisTotal{}, analysisErrors{}, reused{}, incomplete{};
    std::uint64_t retryCompleted{};
    ReanalysisProgress reanalysis;
};

// All catalog access, including construction and destruction, belongs to one worker.
// Only value objects cross this boundary. No audio thread participates.
class CatalogWorker final
{
  public:
    using Change = std::function<std::string(Catalog &)>;
    explicit CatalogWorker(std::filesystem::path, bool useFile = true,
                           std::filesystem::path marks = {});
    void setAnalysisSource(bool useFile) { preferFile.store(useFile); }
    ~CatalogWorker();
    CatalogWorker(const CatalogWorker &) = delete;
    auto operator=(const CatalogWorker &) -> CatalogWorker & = delete;

    void query(Query);
    auto suggest(audio::Deck, SuggestionReference, bool advance = false) -> std::uint64_t;
    void cancelSuggestion(int offset);
    auto identify(ActivePaths) -> bool;
    auto saveGrid(std::size_t, const Track &, std::optional<grid::BeatGrid>) -> std::uint64_t;
    auto submit(Change) -> bool;
    auto submitAction(CatalogAction kind, std::uint64_t ticket, std::function<Id(Catalog &)>)
        -> bool;
    auto submitQueue(std::uint64_t ticket, std::function<int(Catalog &)>) -> bool;
    auto add(std::vector<std::string>) -> bool;
    auto addFolder(std::string path) -> bool;
    auto addSelection(ImportSelection) -> bool;
    void preview(ImportSelection);
    auto takePreview() -> std::optional<PreviewBatch>;
    void resumeAnalysis();
    void retryIncomplete();
    void reanalyzeAll();
    auto reanalyzeOne(const Track &) -> bool;
    auto reanalyzeSelection(std::vector<Track>) -> std::uint64_t;
    void cancel();
    void refresh();
    auto take() -> std::optional<CatalogResult>;

  private:
    enum class AnalysisMode
    {
        automatic,
        incomplete,
        all,
        single,
        selection
    };

    struct AnalysisPass
    {
        std::uint64_t token{};
        AnalysisMode mode{AnalysisMode::automatic};
        std::uint64_t id{};
        bool useFile{true};
        [[nodiscard]] auto targeted() const -> bool
        {
            return mode == AnalysisMode::single || mode == AnalysisMode::selection;
        }
    };

    struct Job
    {
        std::vector<std::string> paths;
        std::size_t index{};
        int added{}, failed{};
        std::uint64_t token{};
        std::optional<ImportSelection> selection{};
        std::optional<FolderImport> scan{};
        int visited{};
        bool useFile{true};
    };

    void run(const std::filesystem::path &);
    void serve(Catalog &);
    void servePreviewOnly();
    void importBatch(Catalog &);
    void previewBatch(Catalog *, std::uint64_t, std::optional<ImportSelection>);
    void checkBatch(Catalog &);
    void restoreLegacy(Catalog &);
    void publish(Catalog &, bool changed);
    void notifyChange();
    void requestAnalysis(AnalysisMode);
    auto requestTargets(std::vector<Track>, AnalysisMode) -> std::uint64_t;
    void beginTargets(Catalog &, std::vector<Track>, AnalysisPass);
    auto resolveTarget(Catalog &, const Track &) const -> std::optional<Track>;
    void beginAnalysis(Catalog &, AnalysisPass);
    void advanceAnalysis(Catalog &, bool ready);
    void stopAnalysis();
    auto finishAnalysis(Catalog &, const Track &, const io::DecodeResult &) -> ReanalysisRowState;
    void recordReanalysis(const Track &, ReanalysisRowState);
    void projectReanalysis();
    void endReanalysis(AnalysisPass, ReanalysisState);

    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Change> writes;
    Query request;
    struct Selection
    {
        std::uint64_t ticket;
        audio::Deck deck;
        SuggestionReference reference;
        bool advance{};
    };
    auto suggestPage(Catalog &, Query &, const Selection &) -> bool;
    std::optional<Selection> selection;
    std::atomic<std::uint64_t> selectionVersion{};

    ActivePaths paths;
    std::optional<CatalogResult> result;
    std::optional<Job> incoming;
    std::optional<ImportSelection> previewRequest;
    std::optional<PreviewBatch> previewResult;
    bool discovering{}, stopping{};
    std::atomic<std::uint64_t> previewVersion{};
    std::optional<FolderImport> previewScan; // Worker only.
    std::optional<AnalysisPass> pendingAnalysis;
    bool dirty{true}, checking{true}, closing{}, busy{};
    bool analysisActive{};         // Admission gate under mutex during scans and decoding.
    std::uint64_t nextGridWrite{}; // Single UI producer.
    std::uint64_t nextReanalysis{}, targetedTicket{};
    std::uint64_t requestId{}, publishedId{};
    std::atomic<std::uint64_t> cancellation{};

    // Worker-owned state. The stop flag also interrupts long batches.
    std::optional<Job> job;
    std::optional<Id> cursor;
    std::string message;
    CatalogResult cache;
    bool decoded{}, resume{};
    AnalysisPass scanPass, analysisPass;
    Id analysisCursor{};
    std::deque<Track> candidates;
    std::optional<Track> selected;
    struct Outcome
    {
        Id revision;
        ReanalysisRowState state;
    };
    std::unordered_map<Id, Outcome> reanalysisOutcomes;
    const std::filesystem::path marksPath;
    std::atomic<bool> preferFile;
    io::DeckLoader analyzer;
    std::jthread thread;
};
} // namespace dj::library
