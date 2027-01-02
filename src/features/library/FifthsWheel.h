#pragma once

#include "domain/Suggestion.h"
#include "ui/CabinetStyle.h"

namespace dj::ui
{
class FifthsWheel final : public juce::Component
{
  public:
    FifthsWheel();
    void show(const library::ToneCounts &, std::optional<int> filter, std::optional<int> selected,
              bool pending);
    void showDecks(const std::array<juce::String, 2> &names, const std::array<int, 2> &keys,
                   const std::array<bool, 2> &between);
    void setDeckColours(app::DeckColours);
    void focusWheel();
    [[nodiscard]] static auto preferredWidth(int height) -> int;
    std::function<void(std::optional<int>)> onFilter;

    void paint(juce::Graphics &) override;
    void resized() override;

  private:
    class Sector final : public juce::Button
    {
      public:
        Sector() : juce::Button(juce::String{}) {}
        void layout(juce::Point<float> centre, float scale, int index);
        void show(int amount, bool chosen, bool filtered, bool deckA, bool deckB, bool pending);
        void paintButton(juce::Graphics &, bool hovered, bool pressed) override;
        auto hitTest(int x, int y) -> bool override;
        auto keyPressed(const juce::KeyPress &) -> bool override;
        FifthsWheel *wheel{};
        int index{}, key{};
        juce::Path path;

      private:
        juce::Point<float> label, badge;
        float unit{};
        int count{};
        bool selected{}, a{}, b{}, busy{};
    };

    void focusSector(int index, bool grab);
    void updateSectors();
    void layoutStacked(juce::Rectangle<int> &);
    void layoutSideBySide(juce::Rectangle<int> &);

    std::array<Sector, 24> sectors;
    juce::Label title, legend, centreText, relativeText;
    std::array<juce::Label, 2> decks;
    CabinButton all, unknown;
    library::ToneCounts counts;
    std::optional<int> filter, selected;
    std::array<int, 2> deckKeys{-1, -1};
    bool pending{};
    int active{};
    app::DeckColours colours{};
};

[[nodiscard]] auto toneName(int key) -> juce::String;
} // namespace dj::ui
