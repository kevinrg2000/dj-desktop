#pragma once

#include "domain/Catalog.h"
#include "domain/Suggestion.h"
#include "infrastructure/catalog/Sqlite.h"

#include <functional>
#include <span>
#include <stdexcept>

namespace dj::library
{
class AnalysisConflict final : public std::runtime_error
{
  public:
    using std::runtime_error::runtime_error;
};

// One connection, owned and used exclusively by the library worker.
class Catalog
{
  public:
    explicit Catalog(const std::filesystem::path &path);

    auto page(const Query &) -> Page;
    auto suggest(const Query &, const SuggestionReference &,
                 const std::function<bool()> &cancelled = {},
                 const std::function<bool(const Track &)> &available = {})
        -> std::optional<Suggestion>;
    auto suggestions(const Query &, const SuggestionReference &,
                     const std::function<bool()> &cancelled = {},
                     const std::function<bool(const Track &)> &available = {})
        -> std::optional<std::vector<Suggestion>>;
    auto sources() -> Sources;
    auto missingTracks() -> std::vector<Track>;
    auto removeMissing(const std::vector<Track> &confirmed) -> int;
    auto find(const std::string &path) -> std::optional<Track>;
    auto analysisCount() -> int;
    auto batch(Id after, int limit, bool forAnalysis = false) -> std::vector<Track>;
    // Returns -1 on cancellation. The whole uncommitted batch is rolled back.
    auto add(const std::vector<Track> &, const std::function<bool()> &cancelled = {}) -> int;
    auto legacyBatch(Id after, int limit) -> std::vector<Track>;
    auto upgradeIdentity(const Track &old, const Track &current,
                         const std::function<bool()> &moveMarks) -> bool;
    void status(Id id, Id revision, Status);
    void relink(Id id, Id revision, const Track &replacement);
    void saveGrid(const Track &expected, std::optional<grid::BeatGrid> value);
    void saveAnalysis(const Track &expected, const Analysis &value);
    void favorite(Id id, bool);
    void remove(Id id);
    void clear();

    auto create(const std::string &name) -> Id;
    void rename(Id list, const std::string &name);
    void erase(Id list);
    void append(Id list, Id track);
    void enqueue(std::span<const TrackRef>);
    void move(Id item, int delta);
    void drop(Id item);
    void save(const Memory &);
    auto saveSmart(Id list, const std::string &name, const SmartRule &) -> Id;
    auto countSmart(const SmartRule &) -> int;
    void eraseSmart(Id list);
    auto startHistory(Id startedAt) -> Id;
    void appendHistory(Id session, TrackRef track, int deck, Id playedAt);
    void eraseHistory(Id session);

  private:
    auto previewPage(const Query &) -> Page;
    auto rankSuggestions(const Query &, const SuggestionReference &,
                         const std::function<bool()> &cancelled,
                         const std::function<bool(const Track &)> &available, std::size_t limit)
        -> std::optional<std::vector<Suggestion>>;
    auto smartLists() -> std::vector<SmartList>;
    auto historySessions() -> std::vector<HistorySession>;
    static constexpr const char *kGridJoin =
        " LEFT JOIN beat_grid g ON g.track=t.id AND g.revision=t.revision AND g.rate=t.rate";
    static constexpr const char *kTrackColumns =
        "t.id,t.revision,t.path,t.identity,t.title,t.artist,t.album,t.genre,t.size,t.modified,"
        "t.seconds,t.rate,CASE WHEN t.protected_content=1 THEN 6 ELSE t.status END,t.favorite,"
        "a.frames,a.rate,a.bpm100,a.pulse,a.first_frame,a.key_index,a.gain_db,a.peak,a.rms,a."
        "version,a.eq_low,a.eq_mid,a.eq_high,a.beat_frames,a.energy,a.source_info";
    static constexpr int kAnalysisColumn = 14;
    static constexpr int kAnalysisVersionColumn = kAnalysisColumn + 9;
    static constexpr int kEqColumn = kAnalysisVersionColumn + 1;
    static constexpr int kBeatFramesColumn = kEqColumn + 3;
    static constexpr int kEnergyColumn = kBeatFramesColumn + 1;
    static constexpr int kSourceColumn = kEnergyColumn + 1;
    static constexpr int kTrackColumnCount = kSourceColumn + 1;
    auto upNext() -> Playlist;
    static auto analysisJoin() -> const std::string &;
    static auto readAnalysis(sql::Statement &) -> std::optional<Analysis>;
    static auto readTrack(sql::Statement &) -> Track;
    static void readGrid(sql::Statement &, Track &, int offset);
    auto playlists() -> std::vector<Playlist>;
    auto memory() -> Memory;
    void index(Id id, const Track &track);
    void discardObsoleteGrid(Id id);
    void discardObsoleteAnalysis(Id id);
    sql::Connection db;
};
} // namespace dj::library
