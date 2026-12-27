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
auto clipColour(int source) -> juce::Colour;
auto clipFill(int source, bool available) -> juce::Colour;
auto clipBankDrag(std::uint64_t version, int clip) -> juce::String;
auto clipSource(int source) -> juce::String;
auto clipText(const std::string &) -> juce::String;

class ClipTimeline final : public juce::Component, public juce::DragAndDropTarget
{
  public:
    explicit ClipTimeline(app::ClipStudio &);
    void updateProject(bool changedProject);
    void setSnap(int tickStep);
    void setTool(int mode);
    void setBankClip(int clip) { bankSelection = clip; }
    void setBar(int oneBased);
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
    enum class Tool
    {
        select,
        paint,
        erase
    };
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
        clips::Part source, target;
        int replace{-1}, grab{};
        std::uint64_t version{};
        bool previewed{};
        Placement result{Placement::available};
    };
    struct BrushCell
    {
        int tick{}, lane{};
    };
    struct Stroke
    {
        clips::Project draft;
        std::uint64_t version{};
        std::optional<BrushCell> last;
        bool edited{};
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
    void mouseDown(const juce::MouseEvent &) override;
    void mouseDrag(const juce::MouseEvent &) override;
    void mouseUp(const juce::MouseEvent &) override;
    auto isInterestedInDragSource(const SourceDetails &) -> bool override;
    void itemDragMove(const SourceDetails &) override;
    void itemDragExit(const SourceDetails &) override;
    void itemDropped(const SourceDetails &) override;

    void setCursor(int value, int lane);
    void moveSelected(int direction, int laneDelta);
    void commit(const clips::Part &, int replace);
    void refreshSelection();
    void preview(juce::Point<int> pointer);
    void cancelDrag(const juce::String &message = {}, bool error = false);
    void finishDrag();
    void beginStroke();
    void extendStroke(juce::Point<int>);
    void applyBrush(BrushCell);
    void finishStroke();
    void cancelStroke();
    void refreshMixControls();
    void setMuted(int lane);
    void editLevel(int lane, int part = -1);
    [[nodiscard]] auto bankClip(const SourceDetails &) const -> int;
    [[nodiscard]] auto placement(clips::Part, int replace) const -> Placement;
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

    static constexpr int kGutter{111}, kRuler{25}, kLanes{clips::kLanes};

    app::ClipStudio &studio;
    std::array<CabinButton, kLanes> lanes{CabinButton{"1"}, CabinButton{"2"}, CabinButton{"3"},
                                          CabinButton{"4"}};
    std::array<CabinButton, kLanes> levels, mutes;
    CabinButton hitLevel;
    int cursor{}, currentLane{}, step{2};
    int bar{}, pattern{-1}, bankSelection{-1}, playhead{-1};
    Tool tool{Tool::select};
    std::optional<Drag> drag;
    std::optional<Stroke> stroke;
    std::optional<clips::Part> pendingSelection;
};
} // namespace dj::ui
