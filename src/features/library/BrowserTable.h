#pragma once

#include "domain/Catalog.h"
#include "ui/CabinetStyle.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <vector>

namespace dj::library
{
struct ReanalysisProgress;
}

namespace dj::ui
{
[[nodiscard]] auto protectedFileText() -> juce::String;

enum class RowAnalysis
{
    none,
    active,
    verified
};

struct BrowserRow
{
    std::int64_t key{};
    juce::String decks, title, artist, album, genre, duration, format, folder, status;
    bool warning{}, favorite{};
    juce::String bpm{}, keyName{}, gain{}, when{}, playedDeck{};
    std::optional<double> sortValue{};
    library::Id trackId{}, trackRevision{};
    RowAnalysis analysisState{};
    bool protectedContent{};
    juce::String markPath{};
    bool markFolder{}, measured{}, pendingFormat{};
};

class BrowserTable final : public juce::Component, private juce::TableListBoxModel
{
  public:
    enum Column
    {
        deck = 1,
        title,
        artist,
        album,
        genre,
        duration,
        format,
        folder,
        status,
        bpm,
        key,
        gain,
        historyTime,
        historyDeck,
        favoriteStar
    };
    BrowserTable();
    ~BrowserTable() override;
    void setDeckColours(app::DeckColours pair)
    {
        deckColours = pair;
        repaint();
    }
    void show(std::vector<BrowserRow> rows, bool preserve, bool autoSelect = true,
              bool keepHiddenMarks = false);
    void navigate(int delta);
    void select(int row);
    [[nodiscard]] auto scrollY() const -> int;
    void restorePosition(int row, int scrollY);
    void focusSelection();
    void setDocked(bool);
    void setHistory(bool);
    void setFifthsVisible(bool);
    void setReanalysis(const library::ReanalysisProgress *);
    void setSuggestion(library::Id, const juce::String &);
    void setSort(library::Sort sort, bool descending, bool manualPlaylist = false);
    [[nodiscard]] auto ownsDrag(const juce::Component *) const -> bool;
    void resized() override;
    auto selected() const -> int;
    auto selectionKey() const -> library::Id;
    [[nodiscard]] auto marks() const -> const std::map<juce::String, bool> & { return markedPaths; }
    void clearMarks();
    std::function<void(std::size_t, BrowserRow &)> onFormatRow;
    std::function<void(int)> onSelection;
    std::function<void()> onActivate, onPick;
    std::function<void(int)> onBrowse;
    std::function<void(juce::Component &, juce::Rectangle<int>)> onTrackMenu;
    std::function<void(library::Sort, bool)> onSort;
    std::function<void(library::Id, bool)> onFavorite;
    std::function<juce::var(int)> onDrag;

  private:
    class FavoriteButton;
    bool historyView{}, fifthsVisible{};
    app::DeckColours deckColours;
    class NamedTable final : public juce::TableListBox
    {
      public:
        explicit NamedTable(BrowserTable &browser)
            : juce::TableListBox("library-results", nullptr), owner(browser)
        {
        }
        auto getNameForRow(int row) -> juce::String override { return owner.getNameForRow(row); }
        auto keyPressed(const juce::KeyPress &) -> bool override;

      private:
        BrowserTable &owner;
    };

    auto displayRow(int row) -> const BrowserRow &;
    auto getNumRows() -> int override;
    auto getNameForRow(int) -> juce::String;
    auto displayedTitle(const BrowserRow &) const -> juce::String;
    [[nodiscard]] auto isMarked(const BrowserRow &) const -> bool;
    auto markRange(int first, int last) -> bool;
    void pickMarkedRow(int row, juce::ModifierKeys);
    void toggleMark(const BrowserRow &);
    void refreshMarks();
    auto getCellTooltip(int row, int column) -> juce::String override;
    void sortOrderChanged(int column, bool forwards) override;
    void paintRowBackground(juce::Graphics &, int, int, int, bool) override;
    void paintCell(juce::Graphics &, int, int, int, int, bool) override;
    auto refreshComponentForCell(int row, int column, bool selected, juce::Component *)
        -> juce::Component * override;
    void selectedRowsChanged(int) override;
    void cellClicked(int, int, const juce::MouseEvent &) override;
    void cellDoubleClicked(int, int, const juce::MouseEvent &) override;
    void returnKeyPressed(int) override;
    auto getDragSourceDescription(const juce::SparseSet<int> &) -> juce::var override;
    auto mayDragToExternalWindows() const -> bool override { return false; }
    struct HighlightPass
    {
        std::uint64_t job{};
        library::Id current{}, revision{};
        int processed{};
        bool running{};
        std::size_t count{};
        bool operator==(const HighlightPass &) const = default;
    };
    std::optional<HighlightPass> highlights;
    NamedTable table;
    std::vector<BrowserRow> rows;
    std::map<juce::String, bool> markedPaths;
    juce::String markAnchor;
    bool plainFolderAnchor{};
    library::Id suggestedKey{};
    juce::String suggestionPrefix;
    int sortColumn{};
    bool sortForwards{true};
    bool docked{};
};
} // namespace dj::ui
