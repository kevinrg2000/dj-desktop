#pragma once

#include "domain/Arrangement.h"
#include "ui/CabinetStyle.h"

namespace dj::app
{
class ClipStudio;
}

namespace dj::ui
{
auto pianoNoteName(int note) -> juce::String;

class PianoScore final : public juce::Component
{
  public:
    static constexpr int kRowHeight = 25;
    explicit PianoScore(app::ClipStudio &);
    void open(int lane, int bar, int tick, std::optional<clips::Part>);
    void refresh();
    void setTake(int index);
    void setBar(int oneBased);
    void centre();
    void remove();
    void changeDuration(int steps);
    void cancel();
    void refreshPlayhead();
    void paintRuler(juce::Graphics &, juce::Rectangle<int>) const;

    [[nodiscard]] auto lane() const -> int { return currentLane; }
    [[nodiscard]] auto bar() const -> int { return tick / clips::kBar + 1; }
    [[nodiscard]] auto selected() const -> std::optional<clips::Part>;
    [[nodiscard]] auto durationLimit() const -> int;
    [[nodiscard]] auto readout() const -> juce::String;
    [[nodiscard]] auto reference() const -> int;
    std::function<void()> onChange;
    std::function<void(int row, bool centre)> revealRow;
    std::function<void(const juce::String &, bool)> onNotice, onPreview;

  private:
    enum class GestureMode
    {
        insert,
        move,
        copy,
        right,
        left
    };
    struct Gesture
    {
        clips::Part original, draft;
        juce::Point<int> origin;
        std::uint64_t version{};
        int index{-1};
        GestureMode mode{};
        bool moved{};
    };

    static constexpr int kKeysWidth = 84;
    void paint(juce::Graphics &) override;
    void paintKey(juce::Graphics &, int note) const;
    void paintPart(juce::Graphics &, const clips::Part &, bool selected, bool invalid) const;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override;
    void mouseDown(const juce::MouseEvent &) override;
    void mouseDrag(const juce::MouseEvent &) override;
    void mouseUp(const juce::MouseEvent &) override;
    auto keyPressed(const juce::KeyPress &) -> bool override;

    void updateRows();
    void update(bool reveal = false, bool centre = false);
    void select(int index);
    void submit(clips::Part, int replace = -1);
    void placeAtCursor();
    void moveByKey(int dx, int dy, bool length);
    void duplicate();
    void movePlayhead(int next);
    [[nodiscard]] auto editable() const -> bool;
    [[nodiscard]] auto find(const std::optional<clips::Part> &) const -> int;
    [[nodiscard]] auto end() const -> int;
    [[nodiscard]] auto pitch(const clips::Part &) const -> int;
    [[nodiscard]] auto cursorPart(int position, int note) const -> int;
    [[nodiscard]] auto error(clips::Part, int replace) const -> juce::String;
    [[nodiscard]] auto partCaption(const clips::Part &) const -> juce::String;
    [[nodiscard]] auto xAt(int position, int width) const -> float;
    [[nodiscard]] auto stepWidth(int width) const -> float;
    [[nodiscard]] auto tickAt(int x) const -> int;
    [[nodiscard]] auto noteAt(int y) const -> int;
    [[nodiscard]] auto partBounds(const clips::Part &) const -> juce::Rectangle<float>;
    [[nodiscard]] auto pressedMode(const clips::Part &, const juce::MouseEvent &) const
        -> GestureMode;

    app::ClipStudio &studio;
    std::optional<clips::Part> selection, pending;
    std::optional<Gesture> gesture;
    int currentLane{}, take{-1}, tick{}, note{60}, high{72}, low{48}, lastReference{60};
    int playhead{-1};
};
} // namespace dj::ui
