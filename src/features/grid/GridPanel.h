#pragma once

#include "ui/CabinetStyle.h"

#include <functional>

namespace dj::app
{
class GridStudio;
struct GridEdit;
} // namespace dj::app

namespace dj::ui
{
class GridPanel final : public juce::Component
{
  public:
    explicit GridPanel(app::GridStudio &model);
    ~GridPanel() override;

    void setDeckColours(app::DeckColours pair)
    {
        colours = pair;
        detail.setDeckColours(pair);
        update();
        repaint();
    }
    void update();
    void paint(juce::Graphics &) override;
    void resized() override;
    auto keyPressed(const juce::KeyPress &) -> bool override;

    std::function<void()> onCollapse;

  private:
    class Detail final : public juce::Slider
    {
      public:
        void setDeckColours(app::DeckColours pair)
        {
            colours = pair;
            repaint();
        }
        explicit Detail(app::GridStudio &model);

        void update();
        void step(int milliseconds);
        void paint(juce::Graphics &) override;
        void mouseDown(const juce::MouseEvent &) override;
        void mouseDrag(const juce::MouseEvent &) override;
        void mouseUp(const juce::MouseEvent &) override;
        auto keyPressed(const juce::KeyPress &) -> bool override;
        void focusGained(FocusChangeType) override { repaint(); }
        void focusLost(FocusChangeType) override { repaint(); }

      private:
        auto seekableGesture() const -> bool;
        auto plot() const -> juce::Rectangle<float>;
        void seekOffset(double pixels);
        void paintWave(juce::Graphics &, const app::GridEdit &) const;
        void paintScale(juce::Graphics &, juce::Rectangle<float>, double start, double limit) const;

        app::DeckColours colours;
        app::GridStudio &studio;
        std::uint64_t generation{};
        std::int64_t dragPosition{};
        audio::Deck dragDeck{audio::Deck::a};
        bool dragging{};
    };

    void configureControls();
    void configureButtons();
    void bindTempo();
    void bindActions();
    void refreshHeading(const app::GridEdit &);
    void refreshTempo(const app::GridEdit &);
    void refreshAnchor(const app::GridEdit &);
    void refreshActions(const app::GridEdit &);
    void acceptBpm();
    void syncBpm();
    void layoutHeading(juce::Rectangle<int>);
    void layoutTempo(juce::Rectangle<int>);
    void layoutAnchor(juce::Rectangle<int>);
    void layoutDetail(juce::Rectangle<int>);
    void layoutActions(juce::Rectangle<int>);
    static void show(juce::Label &, const juce::String &);
    static auto clock(double seconds) -> juce::String;

    app::DeckColours colours;
    app::GridStudio &studio;
    CabinLookAndFeel look;
    Detail detail;
    juce::TextEditor bpm;
    CabinButton collapse, minusBpm, plusBpm, half, twice, tap, mark, earlier, later, clear;
    CabinButton back, forward, go, reset, discard, apply;
    juce::Label heading, track, scope, state, tempoTitle, estimate, tempoHint, anchorTitle;
    juce::Label anchorValue, anchorHint, detailTitle, detailHint, position, scopeHint, sync, notice;
    audio::Deck inputDeck{audio::Deck::count};
    std::uint64_t inputGeneration{};
    int displayedBpm{};
    bool invalidBpm{};
};
} // namespace dj::ui
