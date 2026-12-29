#pragma once

#include "audio/engine/Engine.h"
#include <juce_core/juce_core.h>

#include <array>
#include <filesystem>
#include <future>
#include <optional>

namespace dj::app
{
struct PadInfo
{
    juce::String name;
    double seconds{};
    std::uint64_t revision{};
    std::optional<double> position{};
    unsigned level{100};
    bool unavailable{};
    [[nodiscard]] auto used() const -> bool { return unavailable || position || name.isNotEmpty(); }
};

// Only the control thread sees shelf state. Workers prepare immutable results;
// switching decks never publishes a partially installed bank.
class PadShelf final
{
  public:
    using Deck = audio::Deck;
    static constexpr unsigned kBanks = 4;
    PadShelf(audio::Engine &, const juce::File &preferences);
    ~PadShelf();
    void poll();
    [[nodiscard]] auto selected(Deck) const -> unsigned;
    [[nodiscard]] auto state(Deck, unsigned slot) const -> const PadInfo &;
    [[nodiscard]] auto state(Deck, unsigned slot, unsigned bank) const -> const PadInfo &;
    [[nodiscard]] auto active(Deck, unsigned slot) const -> bool;
    [[nodiscard]] auto active(Deck, unsigned slot, unsigned bank) const -> bool;
    [[nodiscard]] auto busy() const -> bool;
    [[nodiscard]] auto blocked(Deck) const -> bool;
    [[nodiscard]] auto recovering() const -> bool { return restoring; }
    [[nodiscard]] auto loadingBank(Deck) const -> std::optional<unsigned>;
    [[nodiscard]] auto error() const -> juce::String { return problem; }
    auto select(Deck, unsigned bank) -> bool;
    auto retry(Deck, unsigned slot) -> bool;
    auto save(Deck, unsigned slot, std::uint64_t expectedRevision, juce::String name,
              std::unique_ptr<audio::Track>) -> bool;
    auto save(Deck, unsigned slot, std::uint64_t expectedRevision, juce::String name,
              std::unique_ptr<audio::Track>, unsigned bank) -> bool;
    auto clear(Deck, unsigned slot) -> bool;
    auto rename(Deck, unsigned slot, unsigned bank, std::uint64_t revision, juce::String name)
        -> bool;
    auto play(Deck, unsigned slot, bool down) -> bool;
    auto mark(Deck, unsigned slot, std::optional<double> position) -> bool;
    void forgetTrack(Deck);
    auto preview(Deck, unsigned slot, unsigned bank, std::uint64_t revision, unsigned percent)
        -> bool;
    auto commit(Deck, unsigned slot, unsigned bank, std::uint64_t revision, unsigned percent)
        -> bool;

  private:
    struct Key
    {
        Deck deck{};
        unsigned slot{}, bank{};
        auto operator==(const Key &) const -> bool = default;
    };
    using Row = std::array<PadInfo, audio::kSampleSlotCount>;
    using Index = std::array<std::array<Row, kBanks>, audio::kDeckCount>;
    struct Prepared
    {
        Deck deck{};
        unsigned bank{};
        std::array<std::unique_ptr<audio::Track>, audio::kSampleSlotCount> pcm{};
        std::array<unsigned, audio::kSampleSlotCount> levels{};
        bool submitted{};
    };
    struct Item
    {
        Key key;
        PadInfo info;
        std::unique_ptr<audio::Track> pcm;
        bool submitted{};
    };
    struct Batch
    {
        Index index{};
        std::vector<Prepared> banks;
        std::optional<Item> item;
        juce::String error;
    };
    using Path = std::filesystem::path;
    static auto restore(const Path &) -> Batch;
    static auto prepare(const Path &, Deck, unsigned) -> Batch;
    auto beginRestore() -> bool;
    auto write(Item) -> bool;
    auto install(Item &) -> bool;
    auto publish() -> bool;
    void fail();
    audio::Engine &engine;
    Path folder;
    Index catalog{};
    std::array<unsigned, audio::kDeckCount> current{};
    std::optional<Key> writing, editing;
    std::optional<std::pair<Deck, unsigned>> switching;
    std::future<Batch> worker;
    Batch pending;
    juce::String problem;
    bool restoring{}, offline{}, renaming{};
};
} // namespace dj::app
