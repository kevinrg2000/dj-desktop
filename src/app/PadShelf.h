#pragma once
#include "audio/engine/Engine.h"
#include <juce_core/juce_core.h>

#include <array>
#include <filesystem>
#include <future>

namespace dj::app
{
struct PadInfo
{
    juce::String name;
    double seconds{};
    std::uint64_t revision{};
    bool temporary{};
    [[nodiscard]] auto used() const -> bool { return temporary || name.isNotEmpty(); }
};

// Control thread only. A single worker serialises restoration and durable edits.
// Installation is acknowledged before the corresponding state becomes visible.
class PadShelf final
{
  public:
    PadShelf(audio::Engine &, const juce::File &preferences);
    void poll();
    [[nodiscard]] auto state(audio::Deck, unsigned slot) const -> const PadInfo &;
    [[nodiscard]] auto active(audio::Deck, unsigned slot) const -> bool;
    [[nodiscard]] auto busy() const -> bool;
    [[nodiscard]] auto error() const -> juce::String { return problem; }
    auto save(audio::Deck, unsigned slot, std::uint64_t expectedRevision, juce::String name,
              std::unique_ptr<audio::Track>) -> bool;
    auto clear(audio::Deck, unsigned slot) -> bool;
    auto play(audio::Deck, unsigned slot, bool down) -> bool;
    void mark(audio::Deck, unsigned slot, bool occupied);

  private:
    struct Item
    {
        audio::Deck deck{};
        unsigned slot{};
        PadInfo info;
        std::unique_ptr<audio::Track> pcm;
        bool submitted{};
    };
    struct Batch
    {
        std::vector<Item> items;
        juce::String error;
    };
    static auto restore(const std::filesystem::path &) -> Batch;
    auto write(Item) -> bool;
    auto reserved(audio::Deck, unsigned) const -> bool;
    audio::Engine &engine;
    std::filesystem::path folder;
    std::array<std::array<PadInfo, audio::kSampleSlotCount>, audio::kDeckCount> bank{};
    std::optional<std::pair<audio::Deck, unsigned>> writing;
    std::future<Batch> worker;
    std::vector<Item> pending;
    juce::String problem;
    bool restoring{};
};
} // namespace dj::app
