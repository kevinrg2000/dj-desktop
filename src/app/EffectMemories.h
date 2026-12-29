#pragma once

#include "audio/engine/Performance.h"

#include <juce_core/juce_core.h>

#include <array>
#include <future>
#include <optional>

namespace dj::app
{
struct EffectMemory
{
    audio::Effect effect{};
    float beats{}, wet{};
    auto operator==(const EffectMemory &) const -> bool = default;
};

// Message-thread view of four slots. A single worker owns file operations,
// and publishes one result per operation without touching the audio engine.
class EffectMemories final
{
  public:
    static constexpr unsigned kSlotCount = 4;
    explicit EffectMemories(const juce::File &preferences);
    void poll();
    [[nodiscard]] auto busy() const -> bool { return worker.valid(); }
    [[nodiscard]] auto unavailable(unsigned slot) const -> bool;
    [[nodiscard]] auto get(unsigned slot) const -> std::optional<EffectMemory>;
    [[nodiscard]] auto status() const -> juce::String { return message; }
    auto save(unsigned slot, EffectMemory) -> bool;
    auto erase(unsigned slot) -> bool;
    auto retry(unsigned slot) -> bool;

  private:
    enum class Operation
    {
        recover,
        retry,
        save,
        erase
    };
    struct Slot
    {
        std::optional<EffectMemory> memory;
        bool unavailable{};
    };
    using Slots = std::array<Slot, kSlotCount>;

    auto launch(Operation, unsigned slot = 0, std::optional<EffectMemory> = {}) -> bool;
    static auto execute(const juce::File &, Operation, unsigned, std::optional<EffectMemory>, Slots)
        -> Slots;
    void failure();

    juce::File directory;
    Slots slots{};
    std::future<Slots> worker;
    juce::String message;
    Operation operation{Operation::recover};
    unsigned pendingSlot{};
};
} // namespace dj::app
