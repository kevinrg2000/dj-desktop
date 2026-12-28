#pragma once

#include <array>
#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

namespace dj::midi
{
enum class Control
{
    button,
    absolute,
    relative
};
enum class Encoding
{
    standard,
    centred,
    pulse
};

struct Address
{
    int channel{};
    int number{};
    bool note{};
    auto operator==(const Address &) const -> bool = default;
    [[nodiscard]] auto text() const -> juce::String;
};

struct Packet
{
    Address address;
    int value{};
    bool noteOff{};
    int statusByte{};
    [[nodiscard]] auto text() const -> juce::String;
};

struct Mapping
{
    Address address;
    Encoding encoding{};
    bool invert{};
};

struct Action
{
    juce::String id, label;
    Control type{};
    std::optional<Mapping> mapping;
    bool held{};
    [[nodiscard]] auto paddle() const -> bool;
    [[nodiscard]] auto accepts(const Mapping &) const -> bool;
    [[nodiscard]] auto apply(const Packet &) -> std::optional<float>;
};

class MidiBindings
{
  public:
    MidiBindings();
    [[nodiscard]] auto actions() const -> const std::vector<Action> & { return entries; }
    [[nodiscard]] auto find(Address) -> Action *;
    [[nodiscard]] auto byId(const juce::String &) -> Action *;
    auto assign(const juce::String &, Mapping) -> bool;
    void release();
    [[nodiscard]] auto save(const juce::File &) const -> bool;
    [[nodiscard]] auto load(const juce::File &) -> bool;

  private:
    std::vector<Action> entries;
};

// A single transaction. No binding changes until all five gestures have been reviewed.
class BrowseSetup
{
  public:
    void receive(const Packet &);
    [[nodiscard]] auto ready() const -> bool { return count == pending.size(); }
    [[nodiscard]] auto instruction() const -> juce::String;
    [[nodiscard]] auto review(const MidiBindings &) const -> juce::String;
    [[nodiscard]] auto commit(MidiBindings &) const -> bool;

  private:
    void turn(const Packet &);
    std::array<Mapping, 4> pending{};
    size_t count{};
    int right{};
    juce::String warning;
};
} // namespace dj::midi
