#pragma once

#include "ui/CabinetStyle.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <vector>

namespace dj::app
{
class MasterStudio;
struct RecoveryChoice;
} // namespace dj::app

namespace dj::recording
{
struct Result;
}

namespace dj::ui
{
class MasterPanel final : public juce::Component, private juce::TableListBoxModel
{
  public:
    explicit MasterPanel(app::MasterStudio &);
    ~MasterPanel() override;
    void update();
    void selectFolder(const juce::File &);
    static auto clockText(std::uint64_t seconds) -> juce::String;
    std::function<void()> onCollapse;

  private:
    enum class Tone
    {
        neutral,
        active,
        saved,
        warning
    };

    struct PartRow
    {
        juce::String name, start, duration, size, status;
        Tone tone{};
        std::uint64_t frames{};
        std::filesystem::path journal;
        auto operator==(const PartRow &) const -> bool = default;
    };

    class PartsTable final : public juce::TableListBox
    {
      public:
        explicit PartsTable(MasterPanel &panel)
            : juce::TableListBox("recording-parts", nullptr), owner(panel)
        {
        }
        auto getNameForRow(int row) -> juce::String override { return owner.partName(row); }

      private:
        MasterPanel &owner;
    };

    void resized() override;
    void paint(juce::Graphics &) override;
    auto getNumRows() -> int override;
    void paintRowBackground(juce::Graphics &, int, int, int, bool) override;
    void paintCell(juce::Graphics &, int, int, int, int, bool) override;
    auto getCellTooltip(int row, int column) -> juce::String override;
    void selectedRowsChanged(int) override;
    void returnKeyPressed(int) override;
    auto partName(int) const -> juce::String;
    auto selectedPart() const -> const PartRow *;
    static auto ink(Tone) -> juce::Colour;
    static auto storageText(std::uint64_t bytes) -> juce::String;
    void configureControls();
    void configureParts();
    void layoutHead(juce::Rectangle<int> &);
    void layoutDestination(juce::Rectangle<int>);
    void layoutParts(juce::Rectangle<int>);
    void paintTimeline(juce::Graphics &);
    void showRows(std::vector<PartRow>);
    void refreshControls(const recording::Result &);
    void refreshDestination();
    void refreshParts(const recording::Result &);
    auto makePart(const juce::String &, const recording::Result &, std::uint64_t beginFrame,
                  std::uint64_t count, Tone) const -> PartRow;
    auto makeRecovery(const app::RecoveryChoice &) const -> PartRow;
    void refreshRecovery();
    void chooseFolder();
    void requestRecovery();

    app::MasterStudio &studio;
    CabinLookAndFeel look;
    juce::Label title, subtitle, elapsed, state, notice, destinationTitle, folderName, sessionName,
        formatLabel, rateLabel, spaceLabel, timeLabel, format, rate, space, remaining, storageHint,
        partsTitle, partCount, emptyTimeline, emptyParts, partsHint;
    CabinButton collapse, choose, begin, stop, recover, reset;
    PartsTable parts{*this};
    std::vector<PartRow> rows;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> destinationArea, transportArea, timelineArea;
    bool recoveryAllowed{};
};
} // namespace dj::ui
