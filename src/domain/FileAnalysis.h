#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dj::library
{
struct FileCue
{
    double seconds{};
    std::string name;
    std::optional<std::uint32_t> colour{}; // 0xRRGGBB
    auto operator==(const FileCue &) const -> bool = default;
};

struct FileAnalysis
{
    int bpm100{}, key{-1}, energy{}; // 1..10, zero when absent
    int gridBpm100{};
    std::optional<double> pulseSeconds{};
    std::vector<double> beats{}; // seconds for an explicit beat list
    std::array<std::optional<FileCue>, 8> cues{};
    bool extendTail{}, rejectedGrid{};
    auto operator==(const FileAnalysis &) const -> bool = default;
};
} // namespace dj::library
