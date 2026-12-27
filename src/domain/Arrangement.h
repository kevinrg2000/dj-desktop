#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dj::clips
{
inline constexpr int kBar = 16, kMaxBars = 8, kEnd = kBar * kMaxBars;
inline constexpr int kLanes = 4, kMaxPatterns = 16, kMaxBlocks = 4;
struct Clip
{
    std::string id, name;
    int source{}, bars{}, rate{};
    std::uint64_t frames{};
    int steps{};

    [[nodiscard]] auto ticks() const -> int { return steps ? steps : bars * kBar; }
};
struct Part
{
    int clip{}, lane{}, start{}, offset{}, length{}, gain{100};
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
};
struct BarRange
{
    int first{}, last{};
};
auto validId(std::string_view) -> bool;
auto valid(const Project &) -> bool;
auto switchPattern(Project &, int id) -> bool;
// A missing pattern has id == -1.
auto pattern(const Project &, int id) -> Pattern;
// Inclusive, one-based bars enclosing all parts of the active pattern.
auto usedBars(const Project &) -> std::optional<BarRange>;
// Round from the origin, including capture anchors beyond the editable grid.
// A negative tick or unsupported sample rate or tempo yields zero.
auto framesAt(int tick, int rate, int bpm100) -> std::uint64_t;
auto fits(const Project &, Part, int replace = -1) -> bool;
auto place(Project &, Part, int replace = -1) -> bool;
// Remove absolute ticks [from, to). Equal interior endpoints split the occurrence.
auto cut(Project &, int index, int from, int to) -> bool;
} // namespace dj::clips
