#pragma once

#include "domain/Catalog.h"

#include <filesystem>
#include <optional>

namespace dj::library
{
// Inspect only a local file. The basic form obtains a source stamp without reading audio.
[[nodiscard]] auto inspect(const std::string &path, bool metadata) -> Track;

namespace media
{
enum class Format
{
    wav,
    mp3,
    m4a,
    flac,
    unknown
};

auto stamp(const std::filesystem::path &, Track &) -> Status;
#if defined(__APPLE__)
[[nodiscard]] auto previousMountKey(const Track &) -> std::optional<Track>;
#endif
auto probe(const std::filesystem::path &, Format, Track &) -> Status;
auto text(const std::u8string &) -> std::string;
} // namespace media
} // namespace dj::library
