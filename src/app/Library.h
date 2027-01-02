#pragma once
#include "app/CatalogWorker.h"
#include "app/Session.h"
#include "domain/Catalog.h"
#include <filesystem>
#include <memory>

namespace dj::app
{
class LiveControls;
}

namespace dj::library
{
class Library final
{
  public:
    explicit Library(app::Session &, std::filesystem::path database = {});
    ~Library();
    Library(const Library &) = delete;
    auto operator=(const Library &) -> Library & = delete;
    auto update(const app::ViewState &) -> bool;
    auto match(std::size_t i) const -> const std::optional<Track> &;
    auto saveGrid(std::size_t, const Track &, std::optional<grid::BeatGrid>) -> std::uint64_t;
    std::array<GridReceipt, 2> receipts{};
    bool identifying{};
    struct DeckTone
    {
        int key{-1};
        bool between{};
    };
    [[nodiscard]] auto deckTone(const app::ViewState &, std::size_t) const -> DeckTone;
    struct LoadedCues
    {
        std::array<std::optional<double>, 8> positions;
        unsigned imported{};
    };
    [[nodiscard]] auto loadedCues(const Track &) const -> std::optional<LoadedCues>;
    void search(Query);
    void setLiveControls(const app::LiveControls &controls) { live = &controls; }
    [[nodiscard]] auto canSuggest(audio::Deck) const -> bool;
    auto suggest(audio::Deck) -> bool;
    void clearSuggestion();
    bool suggesting{};
    SuggestionResult suggestion;
    void add(std::vector<juce::File>);
    void addSelection(ImportSelection);
    void setAnalysisSource(bool useFile) { worker().setAnalysisSource(useFile); }
    void preview(ImportSelection selection) { worker().preview(std::move(selection)); }
    auto takePreview() -> std::optional<PreviewBatch> { return worker().takePreview(); }
    void cancel();
    void refresh();
    void retryIncomplete();
    void reanalyzeAll();
    auto reanalyzeOne(const Track &track) -> bool { return worker().reanalyzeOne(track); }
    auto reanalyzeSelection(std::vector<Track> tracks) -> std::uint64_t;
    void favorite(Id track, bool enabled);
    void remove(Id track);
    [[nodiscard]] auto reviewMissing() -> std::uint64_t;
    [[nodiscard]] auto removeMissing(std::uint64_t reviewTicket) -> std::uint64_t;
    void clear();
    void relink(const Track &, const juce::File &);
    void create(juce::String);
    void rename(Id list, juce::String);
    void erase(Id list);
    void append(Id list, Id track);
    auto enqueue(const Track &) -> std::uint64_t;
    auto dropFromQueue(Id item) -> std::uint64_t;
    [[nodiscard]] auto queueEditing() const -> bool { return queueTicket != 0; }
    QueueReceipt queueReceipt;
    juce::String queueMessage;
    void startHistory();
    void stopHistory();
    auto eraseHistory(Id session) -> std::uint64_t;
    [[nodiscard]] auto activeHistory() const -> Id { return historyId; }
    [[nodiscard]] auto startingHistory() const -> bool { return historyOpening != 0; }
    auto countSmart(SmartRule) -> std::uint64_t;
    auto saveSmart(Id id, juce::String name, SmartRule) -> std::uint64_t;
    auto eraseSmart(Id id) -> std::uint64_t;
    [[nodiscard]] auto receipt(CatalogAction) const -> ActionReceipt;
    void move(Id item, int delta);
    void drop(Id item);
    void beginSessionReview();
    void save(bool a, bool b);
    void restore(bool a, bool b);
    void forget();
    Page page;
    Sources sources;
    juce::String notice;
    bool ready{}, importing{}, searching{}, analyzing{};
    int analyzed{}, analysisTotal{}, analysisErrors{}, reused{};
    ReanalysisProgress reanalysis;
    std::array<bool, 2> canSave{}, canRestore{};
    std::array<juce::String, 2> names{}, paths{};
    std::array<double, 2> positions{};

  private:
    const app::LiveControls *live{};
    std::array<std::shared_ptr<const Track>, 2> loaded{};
    std::uint64_t suggestionTicket{}, nextQueueTicket{}, queueTicket{};
    audio::Deck suggestionDeck{};
    double suggestionBpm{};
    int suggestionKey{-1};
    std::optional<double> suggestionEnergy{};
    auto referenceKey(std::size_t deck) const -> int;
    void validateSuggestion();
    auto commitQueue(std::function<int(Catalog &)>) -> std::uint64_t;
    void receiveQueue(const QueueReceipt &);
    struct HistoryLoad
    {
        std::uint64_t generation{};
        std::shared_ptr<const Track> track;
    };
    struct HistoryCandidate
    {
        Id playedAt{};
        int deck{};
        std::shared_ptr<const Track> track;
    };
    Id historyId{}, historyOrigin{};
    std::uint64_t historyOpening{}, historyWriting{}, historyFailure{};
    std::array<HistoryLoad, 2> historyLoads;
    std::array<std::uint64_t, 2> historyLast{};
    std::vector<HistoryCandidate> historyPending;
    auto sessionForHistory() -> app::Session &;
    void updateHistory(const app::ViewState &);
    void historyError();
    void clearHistoryState();
    void drainHistory(const app::ViewState *);
    void writeHistory(bool flush = false);
    ActionReceipts actions{};
    std::uint64_t nextAction{};
    std::uint64_t missingReviewTicket{};
    std::shared_ptr<std::vector<Track>> missingReview;
    auto submitAction(CatalogAction, std::function<Id(Catalog &)>) -> std::uint64_t;
    auto worker() -> CatalogWorker &;
    void onImport(bool accepted);
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace dj::library
