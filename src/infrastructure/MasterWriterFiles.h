#pragma once

#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace dj::io::masterFile
{
namespace fs = std::filesystem;
inline constexpr std::uint64_t kHeaderSize{56}, kFrameBytes{8};
inline constexpr std::uint64_t kChecksumSeed{14695981039346656037ULL};
inline constexpr auto kBlockBytes = 4096U * kFrameBytes;
using File = std::unique_ptr<std::FILE, decltype(&std::fclose)>;

struct Identity
{
    std::uint64_t volume{}, id{};
    bool operator==(const Identity &) const = default;
};

struct Names
{
    fs::path temp, journal, final;
};

struct Record
{
    std::string id;
    std::uint64_t part{}, frames{}, hash{};
    unsigned rate{};
};

[[noreturn]] void fileError(const char *operation);
void require(bool condition, const char *message);
auto directory(fs::path path) -> fs::path;
auto openFile(const fs::path &path, bool create, std::uintmax_t links = 1) -> File;
void writeExact(std::FILE *file, const void *data, std::size_t size);
void syncFile(std::FILE *file);
void syncFolder(const fs::path &folder);
void closeFile(File &file);
auto fileSize(std::FILE *file) -> std::uint64_t;
auto identity(std::FILE *file, std::uintmax_t links = 1) -> Identity;
auto identity(const fs::path &path, std::uintmax_t links = 1) -> Identity;
void put32(char *bytes, std::uint32_t value);
auto header(std::uint32_t frames, unsigned rate) -> std::array<char, kHeaderSize>;
auto identifier() -> std::string;
auto validIdentifier(std::string_view id) -> bool;
auto checksum(std::span<const char> bytes, std::uint64_t value) -> std::uint64_t;
auto names(const fs::path &folder, const std::string &id, std::uint64_t part) -> Names;
void linkExclusive(const fs::path &temp, Identity owner, const fs::path &target);
void removeOwned(const fs::path &path, Identity owner, std::uintmax_t links = 1);
void discardOwned(const fs::path &path, Identity owner, std::uintmax_t links = 1) noexcept;
auto writeRecord(const fs::path &path, const Record &record, std::optional<Identity> prior)
    -> Identity;
} // namespace dj::io::masterFile
