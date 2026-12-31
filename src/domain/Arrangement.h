#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace dj::clips
{
inline constexpr int kBar = 16, kMaxBars = 8, kEnd = kBar * kMaxBars;
inline constexpr int kLanes = 4, kMaxPatterns = 16, kMaxBlocks = 4, kMaxBankSize = 256;
inline constexpr int kMaxCaptureSeconds = 32;
inline constexpr int kMaxNote = 127, kOctave = 12;
constexpr auto validNote(int note) noexcept -> bool { return note >= 0 && note <= kMaxNote; }
constexpr auto validSteps(int steps, bool fromDeck) noexcept -> bool
{
    return steps > 0 && (fromDeck ? steps <= kEnd : steps <= kBar && (steps & (steps - 1)) == 0);
}
struct Clip
{
    std::string id, name;
    int source{}, bars{}, rate{};
    std::uint64_t frames{};
    int steps{};
    bool synced{}; // Source frames follow the deck's grid.
    bool preservePitch{};
    int rootNote{60}; // MIDI note at the take's original pitch.

    [[nodiscard]] auto ticks() const -> int { return steps ? steps : bars * kBar; }
};
struct Part
{
    int clip{}, lane{}, start{}, offset{}, length{}, gain{100};
    int semitones{}; // Relative to the take, unchanged by recalibrating its reference.
    bool operator==(const Part &) const = default;
};
struct Pattern
{
    int id{};
    std::string title{"Base"};
    int bars{kMaxBars};
    std::array<int, kLanes> levels{100, 100, 100, 100};
    std::array<bool, kLanes> muted{};
    std::vector<Part> parts{};
    bool operator==(const Pattern &) const = default;
};
struct Project
{
    std::string id, name;
    int bpm100{12000};
    std::vector<Clip> clips;
    std::vector<Part> parts;
    int bars{kMaxBars};
    std::array<int, kLanes> levels{100, 100, 100, 100};
    std::array<bool, kLanes> muted{};
    std::string title{"Base"};
    int patternId{};
    std::vector<Pattern> others{};
    std::vector<int> sequence{0};
    std::array<std::string, kLanes> laneNames{"Carril 1", "Carril 2", "Carril 3", "Carril 4"};
};
struct BarRange
{
    int first{}, last{};
};
auto validId(std::string_view) -> bool;
auto validName(std::string_view) -> bool;
auto validSoundName(std::string_view) -> bool;
auto valid(const Project &) -> bool;
auto switchPattern(Project &, int id) -> bool;
// A missing pattern has id == -1.
auto pattern(const Project &, int id) -> Pattern;
// Inclusive, one-based bars enclosing all parts of the active pattern.
auto usedBars(const Project &) -> std::optional<BarRange>;
// Round from the origin, including capture anchors beyond the editable grid.
// A negative tick or unsupported sample rate or tempo yields zero.
auto framesAt(int tick, int rate, int bpm100) -> std::uint64_t;
// For a synced take, distribute its recorded frames over its logical ticks.
// An invalid synced take or tick outside that interval yields zero.
auto clipFrame(const Clip &, int tick, int bpm100) -> std::uint64_t;
[[nodiscard]] auto canPreservePitch(const Clip &, int bpm100) -> bool;
auto fits(const Project &, Part, int replace = -1) -> bool;
auto place(Project &, Part, int replace = -1) -> bool;
// Remove absolute ticks [from, to). Equal interior endpoints split the occurrence.
auto cut(Project &, int index, int from, int to) -> bool;
// Group edits are atomic. Empty, repeated and out-of-range selections are rejected.
auto moveParts(Project &, std::span<const int> indices, int tickDelta, int laneDelta) -> bool;
// Copy selected occurrences to the end in selection order. Original parts remain in place.
auto duplicateParts(Project &, std::span<const int> indices, int tickDelta, int laneDelta) -> bool;
auto removeParts(Project &, std::span<const int> indices) -> bool;
auto insertClips(Project &, std::span<const int> bank, int start, int lane) -> bool;
// Includes every pattern. Explicit removal also deletes all occurrences of the selected clips.
auto removeClips(Project &, std::span<const int> bank, bool includeUsed = false) -> bool;
} // namespace dj::clips
