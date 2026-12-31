#pragma once

#include "domain/Arrangement.h"
#include "ui/CabinetStyle.h"

#include <optional>

namespace dj::app
{
class ClipStudio;
}

namespace dj::ui
{
auto clipPosition(int tick) -> juce::String;
auto clipInk(int source, app::DeckColours colours) -> juce::Colour;
auto clipColour(int source, app::DeckColours colours) -> juce::Colour;
auto clipFill(int source, bool available, app::DeckColours colours) -> juce::Colour;
auto clipBankDrag(std::uint64_t version, int clip) -> juce::String;
auto clipBankDrag(std::uint64_t version, std::span<const int> clips) -> juce::String;
auto clipSource(int source) -> juce::String;
auto clipText(const std::string &) -> juce::String;

class ClipTimeline final : public juce::Component, public juce::DragAndDropTarget
{
  public:
    void setDeckColours(app::DeckColours pair)
    {
        deckColours = pair;
        repaint();
    }
    explicit ClipTimeline(app::ClipStudio &);
    void updateProject(bool changedProject);
    void setSnap(int tickStep);
    void setBankClips(std::span<const int>);
    void setBankClip(int clip);
    void addClips(std::span<const int>);
    void deleteSelected();
    [[nodiscard]] auto selectionCount() const -> int;
    [[nodiscard]] auto hiddenSelectionCount() const -> int;
    [[nodiscard]] auto gestureHint() const -> juce::String;
    void setBar(int oneBased);
    void returnFromPiano(int lane, std::optional<int> changedBar, std::optional<clips::Part>);
    [[nodiscard]] auto visibleBar() const -> int { return bar; }
    void refreshPlayhead();
    void moveCursor(int steps);
    void addClip(int clip);
    void duplicateSelected();
    void cutSelected(int from, int to);
    void undo();
    void redo();
    [[nodiscard]] auto selected() const -> int;
    [[nodiscard]] auto tick() const -> int { return cursor; }
    [[nodiscard]] auto lane() const -> int { return currentLane; }
    [[nodiscard]] auto snap() const -> int { return step; }

    std::function<void()> onSelection;
    std::function<void(int)> onBarChanged;
    std::function<void(juce::String, bool error)> onNotice, onPreview;

  private:
    enum class Placement
    {
        available,
        outside,
        occupied,
        unavailable,
        changed,
        busy
    };
    struct Drag
    {
        std::vector<int> indices, bank;
        std::vector<clips::Part> targets;
        std::uint64_t version{};
        int reference{-1}, grab{}, tickDelta{}, laneDelta{}, start{}, lane{};
        bool copy{};
        Placement result{Placement::available};
        juce::String message;
    };
    struct Press
    {
        juce::Point<int> origin;
        juce::ModifierKeys modifiers;
        std::uint64_t version{};
        int part{-1};
        bool started{};
    };
    enum class TrimEdge
    {
        left,
        right
    };
    struct Trim
    {
        clips::Part original, target;
        TrimEdge edge;
        int index{}, minimum{}, maximum{};
    };
    [[nodiscard]] auto trimZone(const clips::Part &, TrimEdge) const -> juce::Rectangle<float>;
    [[nodiscard]] auto trimEdgeAt(int index, juce::Point<int>, juce::ModifierKeys) const
        -> std::optional<TrimEdge>;
    void beginTrim(TrimEdge);
    void previewTrim(int x);
    void finishTrim();
    void setTrimHover(int index, std::optional<TrimEdge>);
    void paintTrimHandles(juce::Graphics &, const clips::Part &, bool active);

    struct BrushCell
    {
        int tick{}, lane{};
    };
    struct Stroke
    {
        clips::Project draft;
        std::uint64_t version{};
        std::optional<BrushCell> last;
        bool edited{}, erase{};
        int clip{-1};
    };
    void paint(juce::Graphics &) override;
    void paintGrid(juce::Graphics &);
    void paintClip(juce::Graphics &, const clips::Part &, bool selected);
    void paintDestination(juce::Graphics &, const Drag &);
    void paintCursor(juce::Graphics &, int tick, juce::Colour);
    [[nodiscard]] auto partBounds(clips::Part) const -> juce::Rectangle<float>;
    void resized() override;
    void focusGained(FocusChangeType) override;
    void focusLost(FocusChangeType) override;
    void visibilityChanged() override;
    auto keyPressed(const juce::KeyPress &) -> bool override;
    void mouseMove(const juce::MouseEvent &) override;
    void mouseExit(const juce::MouseEvent &) override;
    void mouseDown(const juce::MouseEvent &) override;
    void mouseDrag(const juce::MouseEvent &) override;
    void mouseUp(const juce::MouseEvent &) override;
    auto isInterestedInDragSource(const SourceDetails &) -> bool override;
    void itemDragMove(const SourceDetails &) override;
    void itemDragExit(const SourceDetails &) override;
    void itemDropped(const SourceDetails &) override;

    void setCursor(int value, int lane);
    void moveSelected(int direction, int laneDelta);
    void selectAt(juce::Point<int>, juce::ModifierKeys);
    void selectRange(int index);
    void selectArea(juce::Point<int> pointer);
    void beginGesture();
    void editGroup(std::span<const int>, int tickDelta, int laneDelta, bool copy);
    void commitDraft(clips::Project draft, std::vector<clips::Part> selected);
    [[nodiscard]] auto selectedIndices() const -> std::vector<int>;
    [[nodiscard]] auto partAt(juce::Point<int>) const -> int;
    [[nodiscard]] auto selectionStatus() const -> juce::String;
    void refreshSelection();
    void updateLaneNames();
    void preview(juce::Point<int> pointer);
    void cancelDrag(const juce::String &message = {}, bool error = false);
    void finishDrag();
    void beginStroke(bool erase);
    void extendStroke(juce::Point<int>);
    void applyBrush(BrushCell);
    void finishStroke();
    void cancelStroke();
    void refreshMixControls();
    void setMuted(int lane);
    void editLevel(int lane, int part = -1);
    [[nodiscard]] auto bankClips(const SourceDetails &) const -> std::vector<int>;
    [[nodiscard]] auto placement(const Drag &) const -> Placement;
    [[nodiscard]] auto collision(const Drag &) const -> std::optional<clips::Part>;
    void bankTargets(Drag &) const;
    void groupTargets(Drag &, juce::Point<int>) const;
    [[nodiscard]] static auto dragStatus(const Drag &) -> juce::String;
    void cancelGesture();
    void setHint(bool overPart);
    [[nodiscard]] static auto issue(Placement) -> juce::String;
    [[nodiscard]] auto laneRect(int lane) const -> juce::Rectangle<int>;
    [[nodiscard]] auto laneAt(int y) const -> int;
    [[nodiscard]] auto xAt(int tick) const -> float;
    [[nodiscard]] auto tickAt(int x) const -> int;
    [[nodiscard]] auto quantize(int tick) const -> int;
    [[nodiscard]] auto trackEnd() const -> int;
    [[nodiscard]] auto viewStart() const -> int;
    [[nodiscard]] auto viewEnd() const -> int;
    [[nodiscard]] auto brushCell(juce::Point<int>) const -> std::optional<BrushCell>;
    void updateVisibleBar(int oneBased);

    static constexpr int kLaneButtonWidth{24}, kRuler{25}, kLanes{clips::kLanes};
    [[nodiscard]] auto gutter() const -> int { return 87 + laneButtonWidth; }

    app::DeckColours deckColours;
    app::ClipStudio &studio;
    std::array<CabinButton, kLanes> lanes{CabinButton{"1"}, CabinButton{"2"}, CabinButton{"3"},
                                          CabinButton{"4"}};
    std::array<CabinButton, kLanes> levels, mutes;
    CabinButton hitLevel;
    int cursor{}, currentLane{}, step{2}, laneButtonWidth{kLaneButtonWidth};
    int bar{}, pattern{-1}, playhead{-1};
    // The pair (lane, start) is unique within a pattern even if bank indices change.
    std::optional<clips::Part> selectionAnchor;
    std::vector<int> bankSelection;
    std::vector<clips::Part> chosen;
    std::vector<std::string> bankIds;
    void remapSelection();
    std::optional<std::vector<clips::Part>> pendingSelection;
    std::optional<Press> press;
    juce::Rectangle<int> selectionFrame;
    bool framing{}, overPart{};
    std::optional<Drag> drag;
    std::optional<Stroke> stroke;
    std::optional<Trim> trim;
    int trimHover{-1};
};
} // namespace dj::ui
