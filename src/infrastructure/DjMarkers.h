#pragma once

#include "domain/FileAnalysis.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace dj::io::tags
{
using Bytes = std::span<const std::uint8_t>;

inline constexpr std::size_t kMaxPayload = 256 * 1024;
inline constexpr std::size_t kMaxBeats = 4096;

[[nodiscard]] auto bytes(std::string_view text) -> Bytes;
[[nodiscard]] auto view(Bytes payload) -> std::string_view;
[[nodiscard]] auto decodeBase64(std::string_view text, bool serato = false)
    -> std::optional<std::string>;
[[nodiscard]] auto parseKey(std::string_view text) -> int;
[[nodiscard]] auto tempo100(double bpm) -> int;
[[nodiscard]] auto validSeconds(double seconds) -> bool;
[[nodiscard]] auto cueName(std::string_view name) -> std::string;

void seratoMarkers(Bytes, library::FileAnalysis &);
void seratoBeatGrid(Bytes, library::FileAnalysis &);
void mixedKeyObject(std::string_view description, std::string_view payload,
                    library::FileAnalysis &);
} // namespace dj::io::tags
