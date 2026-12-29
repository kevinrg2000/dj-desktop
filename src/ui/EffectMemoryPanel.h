#pragma once

#include "app/EffectMemories.h"
#include "ui/CabinetStyle.h"

#include <array>
#include <functional>
#include <optional>

namespace dj::app
{
class LiveControls;
}

namespace dj::ui
{
class EffectMemoryPanel final : public juce::Component
{
  public:
    explicit EffectMemoryPanel(app::LiveControls &);
    void showFrom(juce::Component &anchor, juce::Component &source);
    void close(bool restoreFocus = false);
    void refresh();
    void place();
    void resized() override;
    void paint(juce::Graphics &) override;
    auto keyPressed(const juce::KeyPress &) -> bool override;

    std::function<bool()> pendingChoice;
    std::function<void()> onPrepared;

  private:
    struct Row
    {
        juce::Label number, summary;
        CabinButton prepare, save, erase, retry;
    };

    struct Confirmation
    {
        unsigned slot{};
        app::EffectMemory previous;
        std::optional<app::EffectMemory> replacement;
    };

    void configureRow(unsigned);
    void refreshRow(unsigned, bool blocked);
    void refreshConfirmation();
    void refreshStatus(const juce::String &blocker, bool hasMemory);
    void prepare(unsigned);
    void requestSave(unsigned);
    void requestErase(unsigned);
    void accept();
    void cancel();
    static void focus(juce::Component *);
    void focusFirst();
    [[nodiscard]] auto choicePending() const -> bool;
    [[nodiscard]] auto blocker() const -> juce::String;

    app::LiveControls &live;
    std::array<Row, 4> rows;
    juce::Label heading, current, status, question, before, after;
    CabinButton dismiss, cancelButton, confirm;
    SafePointer<juce::Component> anchor, source;
    SafePointer<juce::Component> priorAction;
    std::optional<Confirmation> confirmation;
    juce::String notice;
    juce::String lastAnnouncement;
};
} // namespace dj::ui
