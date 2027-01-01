#pragma once

#include "domain/BeatGrid.h"
#include "domain/FileAnalysis.h"
#include "domain/TrackAnalysis.h"
#include <map>
#include <memory>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dj::library
{
using Id = std::int64_t;
enum class Status
{
    pending,
    available,
    missing,
    denied,
    changed,
    incompatible,
    protectedContent
};
enum class Sort
{
    title,
    artist,
    duration,
    added,
    bpm,
    key,
    gain,
    album,
    genre,
    format,
    folder,
    status
};
struct Track
{
    Id id{}, revision{}, item{};
    std::string path, identity, title, artist, album, genre;
    std::int64_t size{}, modified{};
    double seconds{}, rate{};
    Status status{Status::pending};
    bool favorite{};
    std::optional<grid::BeatGrid> grid{};
    std::optional<Analysis> analysis{};
    int analysisVersion{};
    Id playedAt{}; // Unix milliseconds, only populated in history.
    int playedDeck{-1};
    std::shared_ptr<const FileAnalysis> fileTags{}; // Only attached to a decoded deck.
    bool damagedGrid{}; // Transient read failure, distinct from an honest partial analysis.
};
struct TrackRef
{
    Id id{}, revision{};
};
[[nodiscard]] inline auto sameSource(const Track &a, const Track &b) -> bool
{
    return !a.identity.empty() && a.identity == b.identity && a.size == b.size &&
           a.modified == b.modified;
}
// A manual grid supplies its own tempo and phase. A partial result from the
// current pass is reusable so ambiguous files are not retried at every start.
[[nodiscard]] inline auto currentAnalysis(const Track &track) -> bool
{
    if (!track.analysis || track.damagedGrid)
        return false;
    return track.analysisVersion == kAnalysisVersion ||
           (track.analysisVersion >= kFirstGapOnlyAnalysisVersion &&
            track.analysisVersion < kAnalysisVersion && track.analysis->key >= 0 &&
            (track.grid || (track.analysis->bpm100 > 0 && track.analysis->pulseFrame &&
                            track.analysis->firstBeatFrame)));
}
struct Playlist
{
    Id id{};
    std::string name;
    int count{};
};
struct SmartRule
{
    std::optional<int> minBpm100, maxBpm100, key;
    std::string genre;
    bool favorites{}, available{};
    auto operator==(const SmartRule &) const -> bool = default;
};
struct SmartList
{
    Id id{};
    std::string name;
    SmartRule rule;
    int count{};
};
struct HistorySession
{
    Id id{}, startedAt{}; // Unix milliseconds.
    int count{};
};
struct Query
{
    std::string text, folder, genre;
    Id playlist{};
    Sort sort{Sort::bpm};
    bool favorites{}, issues{}, available{};
    int offset{};
    bool descending{};
    bool playlistSort{};
    bool folderPreview{};
    Id anchor{};
    std::vector<std::string> previewPaths{};
    Id smartList{}, history{};
    std::optional<int> tone{}; // No filter, -1 for unknown, or Analysis::key.
    bool countTones{};         // Collect before filtering by tone or applying the page limit.
    bool continuous{};         // All persisted matches in order, with no offset or anchor.
};
struct ToneCounts
{
    std::array<int, 24> keys{};
    int unknown{};
    void add(int key, int count = 1)
    {
        if (key >= 0 && key < static_cast<int>(keys.size()))
            keys[static_cast<std::size_t>(key)] += count;
        else
            unknown += count;
    }
};
struct Page
{
    std::vector<Track> rows;
    int total{};
    int offset{};
    ToneCounts tones{};
    std::map<Id, Analysis> offlineDetails{}; // Display only. Never a loadable analysis.
};
struct Saved
{
    Track track;
    std::int64_t frame{};
    double rate{};
    Id revision{};
};
using Memory = std::array<std::optional<Saved>, 2>;
struct Sources
{
    std::vector<Playlist> lists;
    std::vector<std::string> folders, genres;
    Memory saved;
    int total{}, issues{}, favorites{};
    Playlist upNext;
    std::vector<SmartList> smartLists;
    std::vector<HistorySession> history;
    int missing{};
};
} // namespace dj::library
