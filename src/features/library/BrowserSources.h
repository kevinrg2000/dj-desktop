#pragma once

#include "ui/CabinetStyle.h"

#include <functional>
#include <vector>

namespace dj::ui
{
struct SourceRow
{
    juce::String label, count;
    bool heading{}, activeFolder{}, favorites{};
};

class BrowserSources final : public juce::Component, private juce::ListBoxModel
{
  public:
    BrowserSources();
    ~BrowserSources() override;
    void show(std::vector<SourceRow> sources, int current);
    void preview(int row, bool focus = true);
    void setDocked(bool);
    void resized() override;
    void paint(juce::Graphics &) override;

    std::function<void(int)> onChoose;
    std::function<void()> onActivate;
    std::function<void()> onCreate;
    std::function<void()> onFolder;

  private:
    auto getNumRows() -> int override;
    auto getNameForRow(int row) -> juce::String override;
    void selectedRowsChanged(int row) override;
    void returnKeyPressed(int row) override;
    void listBoxItemClicked(int row, const juce::MouseEvent &) override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent &) override;
    void paintListBoxItem(int row, juce::Graphics &, int width, int height, bool selected) override;

    juce::Label title;
    juce::ListBox list;
    CabinButton create, folders;
    std::vector<SourceRow> rows;
    bool updating{}, docked{}, previewing{};
};
} // namespace dj::ui
