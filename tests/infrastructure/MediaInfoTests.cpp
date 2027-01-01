#include "infrastructure/MediaInfo.h"

#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <fstream>
#include <string_view>

#if defined(__APPLE__)
#include <array>
#include <sys/attr.h>
#include <sys/stat.h>
#include <unistd.h>
#include <uuid/uuid.h>
#endif

namespace dj::library
{
namespace
{
class TempFolder
{
  public:
    TempFolder()
    {
        const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto root = std::filesystem::temp_directory_path();
        for (int attempt = 0; attempt < 32; ++attempt)
        {
            auto candidate =
                root / ("dj-media-test-" + std::to_string(unique) + "-" + std::to_string(attempt));
            if (std::filesystem::create_directory(candidate))
            {
                path = std::move(candidate);
                return;
            }
        }
        throw std::runtime_error("Cannot create MediaInfo fixture directory");
    }
    ~TempFolder()
    {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
    TempFolder(const TempFolder &) = delete;
    auto operator=(const TempFolder &) -> TempFolder & = delete;
    std::filesystem::path path;
};

auto utf8(const std::filesystem::path &path) -> std::string
{
    const auto value = path.u8string();
    return {value.begin(), value.end()};
}

void littleEndian(std::string &bytes, unsigned value, unsigned width)
{
    for (unsigned i = 0; i < width; ++i)
        bytes += static_cast<char>((value >> (8U * i)) & 0xffU);
}

auto silentWave(unsigned bits, unsigned tag = 1, unsigned rate = 48000) -> std::string
{
    constexpr unsigned kFrames = 480;
    constexpr unsigned kChannels = 2;
    const auto frameBytes = kChannels * bits / 8;
    const auto dataSize = kFrames * frameBytes;
    std::string bytes = "RIFF";
    littleEndian(bytes, 36 + dataSize, 4);
    bytes += "WAVEfmt ";
    littleEndian(bytes, 16, 4);
    littleEndian(bytes, tag, 2);
    littleEndian(bytes, kChannels, 2);
    littleEndian(bytes, rate, 4);
    littleEndian(bytes, rate * frameBytes, 4);
    littleEndian(bytes, frameBytes, 2);
    littleEndian(bytes, bits, 2);
    bytes += "data";
    littleEndian(bytes, dataSize, 4);
    bytes.resize(bytes.size() + dataSize);
    return bytes;
}

void write(const std::filesystem::path &file, std::string_view bytes)
{
    std::ofstream output(file, std::ios::binary);
    REQUIRE(output.write(bytes.data(), static_cast<std::streamsize>(bytes.size())).good());
}
} // namespace

TEST_CASE("Catalog stamps detect local changes and keep Unicode paths intact")
{
    const TempFolder fixture;
    const auto file = fixture.path / u8"Silencio Ñ.WAV";
    const auto name = utf8(file);
    CHECK(inspect(name, false).status == Status::missing);
    write(file, silentWave(16));
    const auto original = inspect(name, false);
    REQUIRE(original.status == Status::available);
    CHECK(original.path == name);
    CHECK_FALSE(original.identity.empty());
    CHECK(original.rate == 0);
    CHECK(original.seconds == 0);
    CHECK(original.title.empty());
    const auto duration = inspect(name, true);
    CHECK(duration.identity == original.identity);
    CHECK(duration.modified == original.modified);
    const auto moved = fixture.path / "Renamed.wav";
    std::filesystem::rename(file, moved);
    CHECK(inspect(name, false).status == Status::missing);
    CHECK(inspect(utf8(moved), false).identity == original.identity);
    std::filesystem::last_write_time(moved, std::filesystem::last_write_time(moved) +
                                                std::chrono::seconds(2));
    const auto newer = inspect(utf8(moved), false);
    CHECK(newer.identity == original.identity);
    CHECK(newer.modified != original.modified);
    CHECK(newer.size == original.size);
}

TEST_CASE("Catalog stamps distinguish a replacement with the same size and modification time")
{
    const TempFolder fixture;
    const auto file = fixture.path / "Silence.wav";
    const auto replacement = fixture.path / "Replacement.wav";
    const auto bytes = silentWave(16);
    write(file, bytes);
    write(replacement, bytes);
    std::filesystem::last_write_time(replacement, std::filesystem::last_write_time(file));
    const auto original = inspect(utf8(file), false);
    REQUIRE(original.status == Status::available);
    std::filesystem::rename(file, fixture.path / "Original.wav");
    std::filesystem::rename(replacement, file);
    const auto current = inspect(utf8(file), false);
    REQUIRE(current.status == Status::available);
    CHECK(current.identity != original.identity);
    CHECK(current.size == original.size);
    CHECK(current.modified == original.modified);
}

#if defined(__APPLE__)
TEST_CASE("Mac catalog stamps use the volume UUID and preserve nanosecond timestamps")
{
    const TempFolder fixture;
    const auto file = fixture.path / "Silence.wav";
    write(file, silentWave(16));
    struct stat info{};
    REQUIRE(lstat(file.c_str(), &info) == 0);

    struct attrlist request{};
    request.bitmapcount = ATTR_BIT_MAP_COUNT;
    request.volattr = ATTR_VOL_INFO | ATTR_VOL_UUID;
    struct
    {
        std::uint32_t length;
        uuid_t uuid;
    } attributes{};
    auto volume = std::to_string(info.st_dev);
    if (getattrlist(file.c_str(), &request, &attributes, sizeof(attributes), FSOPT_NOFOLLOW) == 0 &&
        attributes.length == sizeof(attributes) && uuid_is_null(attributes.uuid) == 0)
    {
        constexpr std::size_t kUuidTextSize = 37;
        std::array<char, kUuidTextSize> uuid{};
        uuid_unparse_lower(attributes.uuid, uuid.data());
        volume = std::string("mac1:") + uuid.data();
    }

    const auto original = inspect(utf8(file), false);
    REQUIRE(original.status == Status::available);
    constexpr std::int64_t kNanosecondsPerSecond = 1'000'000'000;
    const auto birth =
        info.st_birthtimespec.tv_sec * kNanosecondsPerSecond + info.st_birthtimespec.tv_nsec;
    CHECK(original.identity ==
          volume + ":" + std::to_string(info.st_ino) + ":" + std::to_string(birth));
    CHECK(original.modified ==
          info.st_mtimespec.tv_sec * kNanosecondsPerSecond + info.st_mtimespec.tv_nsec);
}
#endif

TEST_CASE("Catalog reads WAV duration from headers for supported PCM widths and float")
{
    const TempFolder fixture;
    const auto file = fixture.path / u8"Silencio Ñ.WAV";
    for (const auto bits : {16U, 24U, 32U})
    {
        INFO(bits);
        write(file, silentWave(bits));
        const auto result = inspect(utf8(file), true);
        CHECK(result.status == Status::available);
        CHECK(result.title == "Silencio Ñ");
        CHECK(result.rate == 48000);
        CHECK(result.seconds == 0.01);
    }
    write(file, silentWave(32, 3, 44100));
    const auto floating = inspect(utf8(file), true);
    CHECK(floating.status == Status::available);
    CHECK(floating.rate == 44100);
    CHECK(floating.seconds == 480.0 / 44100.0);
}

TEST_CASE("Catalog rejects invalid headers without overwriting source files")
{
    const TempFolder fixture;
    const auto file = fixture.path / "Broken.wav";
    for (const auto &invalid : {std::string("not a wave"), silentWave(8), silentWave(16, 1, 32000),
                                silentWave(16).substr(0, 52)})
    {
        write(file, invalid);
        const auto timestamp = std::filesystem::last_write_time(file);
        CHECK(inspect(utf8(file), false).status == Status::available);
        CHECK(inspect(utf8(file), true).status == Status::incompatible);
        CHECK(std::filesystem::file_size(file) == invalid.size());
        CHECK((std::filesystem::last_write_time(file) == timestamp));
    }
    CHECK(inspect("relative.wav", false).status == Status::denied);
    CHECK(inspect(utf8(fixture.path), false).status == Status::incompatible);
}

TEST_CASE("Catalog rejects links instead of following them")
{
    const TempFolder fixture;
    const auto file = fixture.path / "Silence.wav";
    const auto link = fixture.path / "Link.wav";
    write(file, silentWave(16));
    std::error_code error;
    std::filesystem::create_symlink(file, link, error);
#if defined(_WIN32)
    if (error == std::errc::permission_denied)
        SKIP("Creating a symlink requires Windows Developer Mode or elevated privileges");
#endif
    REQUIRE_FALSE(error);
    CHECK(inspect(utf8(link), false).status == Status::incompatible);
    CHECK(inspect(utf8(link), true).status == Status::incompatible);
}
} // namespace dj::library
