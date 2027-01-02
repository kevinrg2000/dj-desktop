#pragma once

#include "app/DeckLayout.h"
#include "ui/CabinetStyle.h"

#include <array>
#include <optional>

namespace dj::app
{
class LiveControls;
struct DeckControls;
} // namespace dj::app

namespace dj::library
{
struct FileCue;
}

namespace dj::ui
{
[[nodiscard]] auto formatDeckTime(double seconds) -> juce::String;
class DeckSurfaceLookAndFeel final : public juce::LookAndFeel_V4
{
  public:
    explicit DeckSurfaceLookAndFeel(juce::Colour deckAccent);
    void setAccent(juce::Colour);
    void drawButtonBackground(juce::Graphics &, juce::Button &, const juce::Colour &, bool hovered,
                              bool pressed) override;
    void drawButtonText(juce::Graphics &, juce::TextButton &, bool hovered, bool pressed) override;
    auto getComboBoxFont(juce::ComboBox &) -> juce::Font override;
    auto getSliderThumbRadius(juce::Slider &) -> int override { return 10; }
    void drawLinearSlider(juce::Graphics &, int x, int y, int width, int height, float position,
                          float minimumPosition, float maximumPosition, juce::Slider::SliderStyle,
                          juce::Slider &) override;

  private:
    juce::Colour accent;
};

class DeckPads final : public juce::Component, private juce::KeyListener
{
  public:
    DeckPads(app::LiveControls &, audio::Deck, juce::TextButton &start, juce::TextButton &play,
             DeckSurfaceLookAndFeel &);
    void setAccent(juce::Colour, juce::Colour text);
    void setLayout(app::DeckLayout);
    void show(bool hasTrack, const audio::DeckSnapshot &, const juce::String &caption);
    void resized() override;
    void paint(juce::Graphics &) override;
    using juce::Component::keyPressed;
    auto keyPressed(const juce::KeyPress &, juce::Component *) -> bool override;

  private:
    class PitchReadout final : public juce::TextButton
    {
        void paintButton(juce::Graphics &, bool hovered, bool down) override;
        void focusGained(FocusChangeType) override { repaint(); }
        void focusLost(FocusChangeType) override { repaint(); }
    };
    class FinePitchPanel final : public juce::Component
    {
        void paint(juce::Graphics &) override;
    };
    class ActionButton : public juce::TextButton
    {
      public:
        enum class SampleMarker
        {
            none,
            temporary,
            saved,
            unavailable
        };
        void bind(std::function<void(bool)> callback, bool hold);
        void updateHighlight(const DeckPads &);
        void showSelected(bool active, const DeckPads &, bool solid = false);
        void showSampleMarker(SampleMarker);
        void showCueDetails(const juce::String &title, const library::FileCue *);
        void showCueColour(std::optional<juce::Colour> colour);
        std::function<bool()> onAccessibleClick;
        std::function<bool()> onContextMenu;
        void triggerClick() override;
        auto keyPressed(const juce::KeyPress &) -> bool override;
        auto keyStateChanged(bool down) -> bool override;
        void mouseDown(const juce::MouseEvent &) override;
        void mouseDrag(const juce::MouseEvent &) override;
        void mouseUp(const juce::MouseEvent &) override;
        void focusLost(FocusChangeType cause) override;
        void enablementChanged() override;
        void visibilityChanged() override;

      private:
        void paintButton(juce::Graphics &, bool hovered, bool down) override;
        void paintOverChildren(juce::Graphics &) override;
        void setHeld(bool down);
        std::function<void(bool)> send;
        SampleMarker sampleMarker{};
        std::optional<juce::Colour> cueColour;
        bool momentary{}, held{}, solidHighlight{}, popupGesture{};
    };
    class SyncButton final : public ActionButton
    {
      public:
        explicit SyncButton(DeckPads &owner) : pads(owner) {}
        void setOneShotAvailable(bool available) { oneShotAvailable = available; }
        void triggerClick() override;
        auto keyPressed(const juce::KeyPress &) -> bool override;
        void mouseDown(const juce::MouseEvent &) override;
        void mouseDrag(const juce::MouseEvent &) override;
        void mouseUp(const juce::MouseEvent &) override;

      private:
        DeckPads &pads;
        bool menuGesture{}, oneShotAvailable{};
    };
    class Jog final : public juce::Component
    {
      public:
        explicit Jog(DeckPads &parent) : controls(parent) {}
        void place(juce::Rectangle<int> bounds)
        {
            if (mouseHeld)
                previous += (getPosition() - bounds.getPosition()).toFloat();
            setBounds(bounds);
        }
        void show(const audio::DeckSnapshot &, const app::DeckControls &, const juce::String &);
        void paint(juce::Graphics &) override;
        void mouseDown(const juce::MouseEvent &) override;
        void mouseDrag(const juce::MouseEvent &) override;
        void mouseUp(const juce::MouseEvent &) override;
        auto keyPressed(const juce::KeyPress &) -> bool override;
        void focusGained(FocusChangeType) override { repaint(); }
        void focusLost(FocusChangeType) override;
        void enablementChanged() override;
        auto createAccessibilityHandler() -> std::unique_ptr<juce::AccessibilityHandler> override;

      private:
        void endGesture(bool cancelled);
        void updateFace(int pixels);
        void drawReadout(juce::Graphics &, float radius) const;
        DeckPads &controls;
        juce::Point<float> previous;
        juce::Image face;
        juce::String elapsed, remaining, caption;
        double angle{}, progress{};
        bool touched{}, mouseHeld{};
    };
    struct SampleTarget
    {
        unsigned slot{}, bank{};
        std::uint64_t revision{};
        auto operator==(const SampleTarget &) const -> bool = default;
    };
    class SampleLevelPanel final : public juce::Component
    {
      public:
        explicit SampleLevelPanel(DeckPads &);
        ~SampleLevelPanel() override;
        void open(SampleTarget);
        void refresh();
        void close(bool returnFocus = false);
        void setAccent(juce::Colour);

      private:
        class LevelSlider final : public CabinSlider
        {
          public:
            explicit LevelSlider(SampleLevelPanel &);
            auto keyPressed(const juce::KeyPress &) -> bool override;
            void focusLost(FocusChangeType) override;

          private:
            SampleLevelPanel &editor;
        };
        void resized() override;
        void paint(juce::Graphics &) override;
        auto keyPressed(const juce::KeyPress &) -> bool override;
        void focusOfChildComponentChanged(FocusChangeType) override;
        void place();
        void change();
        void save();
        void resetToFull();
        void renameSample();
        void setPercent(unsigned);
        [[nodiscard]] auto value() const -> unsigned;
        [[nodiscard]] auto valid() const -> bool;

        DeckPads &owner;
        LevelSlider level{*this};
        CabinButton reset, rename;
        juce::Label heading, name, percent;
        std::optional<SampleTarget> target;
        unsigned confirmed{100}, previewed{100};
        bool dragging{}, saving{}, resetPending{}, renameOpen{};
    };

    void send(const juce::String &id, float value);
    void configurePadModes();
    void refreshPadModes(const app::DeckControls &);
    void rebuildPadMenu(unsigned bank);
    auto showSampleContext(unsigned slot) -> bool;
    void showSamplerPads(bool hasTrack, const audio::DeckSnapshot &);
    void showActionMenu(bool shortcutsMenu);
    void addFollowItem(juce::PopupMenu &) const;
    void refreshSync(bool hasTrack, const app::DeckControls &);
    void showNamedLoops();
    void showBank(const app::DeckControls &, bool hasTrack, const audio::DeckSnapshot &);
    void showJumpPads(const app::DeckControls &, bool hasTrack);
    void showRollPads(const app::DeckControls &, bool hasTrack, const audio::DeckSnapshot &);
    void showPadHeading(const juce::String &);
    void layoutWheel(juce::Rectangle<int> area);
    void layoutPitch(juce::Rectangle<int> area);
    void layoutBasicLoop(juce::Rectangle<int> area);
    void layoutPads(juce::Rectangle<int> area);
    void configureFinePitch();
    void refreshFinePitch();
    void layoutFinePitch();
    void showFinePitch(bool);

    app::LiveControls &controls;
    const audio::Deck deck;
    juce::Colour accent{style::deckColour(deck)}, accentText{style::kText};
    const juce::String prefix{deck == audio::Deck::a ? "a." : "b."};
    app::DeckLayout layout{app::DeckLayout::full};
    juce::TextButton &start, &play;
    Jog jog{*this};
    ActionButton shift, scratch, tap, cue, loop, half, twice, bendDown, bendUp, range, keyLock;
    SyncButton sync{*this};
    FocusedComboBox mode;
    CabinButton shortcuts;
    std::array<ActionButton, 8> pads;
    SampleLevelPanel sampleLevel{*this};
    class PitchSlider final : public CabinSlider
    {
      public:
        explicit PitchSlider(DeckPads &);
        void mouseDown(const juce::MouseEvent &) override;
        void mouseDrag(const juce::MouseEvent &) override;
        void mouseUp(const juce::MouseEvent &) override;
        void focusLost(FocusChangeType) override;

      private:
        DeckPads &owner;
        double origin{}, distancePerPoint{}, lastPitch{};
        std::uint64_t generation{};
        int range{};
        bool precise{}, dragging{};
    };
    PitchSlider pitch{*this};
    PitchReadout pitchValue;
    FinePitchPanel finePitch;
    CabinButton fineDown, fineUp, fineCenter;
    juce::Label fineValue;
    juce::String padsTitle, samplerNotice;
    std::optional<unsigned> menuBank;
    juce::Rectangle<int> tempoHeading, loopHeading, padsHeading, bankDivider;
    bool announcedFollowing{};
};
} // namespace dj::ui
