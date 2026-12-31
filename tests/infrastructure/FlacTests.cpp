#include "infrastructure/MediaInfo.h"
#include "infrastructure/NativeReader.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <charconv>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string_view>

namespace
{
namespace fs = std::filesystem;
using dj::io::ReadError;

constexpr std::size_t kFrames = 12000;
// Encoded with afconvert -f flac -d flac from generated PCM zeroes. Each fixture
// contains three compressed frames and a STREAMINFO block with the full length.
constexpr std::string_view kStereo48 =
    "664c6143000000221200120000000e0000100bb802f000002ee0783ee3e1b8916c827344c477b1410387840000"
    "36050000004170706c65010000002500000057415645464f524d4154455854454e5349424c455f4348414e4e45"
    "4c5f4d41534b3d307833fff85a1800d60000000000000666fff85a1801d10000000000009113fff87a18020adf"
    "e7000000000000a59f";
constexpr std::string_view kMono44 =
    "664c6143000000221200120000000c00000e0ac4417000002ee031d2bdb5d8690db51ad11822f4c61654840000"
    "36050000004170706c65010000002500000057415645464f524d4154455854454e5349424c455f4348414e4e45"
    "4c5f4d41534b3d307834fff8590c0068000000009208fff8590c016f00000000eb60fff8790c020adf7e000000"
    "00963f";
constexpr std::string_view kMono96 =
    "664c6143000000221200120000000b00000d177000f000002ee0c30c3f99eebe77a50cbd1ef6ef15a34b840000"
    "36050000004170706c65010000002500000057415645464f524d4154455854454e5349424c455f4348414e4e45"
    "4c5f4d41534b3d307834fff85b0800ea000000b689fff85b0801ed000000daf1fff87b08020adfe200000076f7";
#ifdef __APPLE__
constexpr std::string_view kID3WithPadding = "4944330400000000001000000000000000000000000000000000";
#endif

auto utf8(const fs::path &path) -> std::string
{
    const auto name = path.u8string();
    return {name.begin(), name.end()};
}

auto bytes(std::string_view hex) -> std::string
{
    std::string result;
    REQUIRE(hex.size() % 2 == 0);
    for (std::size_t index = 0; index < hex.size(); index += 2)
    {
        unsigned value{};
        const auto *const end = hex.data() + index + 2;
        const auto parsed = std::from_chars(end - 2, end, value, 16);
        REQUIRE((parsed.ec == std::errc{} && parsed.ptr == end));
        result += static_cast<char>(value);
    }
    return result;
}

class FlacFixture
{
  public:
    FlacFixture()
    {
        const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
        for (int attempt = 0; attempt < 32; ++attempt)
        {
            auto path = fs::canonical(fs::temp_directory_path()) /
                        ("dj-flac-" + std::to_string(unique) + "-" + std::to_string(attempt));
            if (fs::create_directory(path))
            {
                directory = std::move(path);
                file = directory / u8"Silencio Ñ.FLaC";
                return;
            }
        }
        throw std::runtime_error("Cannot create FLAC fixture directory");
    }
    ~FlacFixture()
    {
        std::error_code ignored;
        fs::remove_all(directory, ignored);
    }
    FlacFixture(const FlacFixture &) = delete;
    auto operator=(const FlacFixture &) -> FlacFixture & = delete;

    void write(std::string_view data) const
    {
        std::ofstream output(file, std::ios::binary);
        REQUIRE(output.write(data.data(), static_cast<std::streamsize>(data.size())).good());
    }

    [[nodiscard]] auto read() const -> std::string
    {
        std::ifstream input(file, std::ios::binary);
        REQUIRE(input.good());
        return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    }

    fs::path directory;
    fs::path file;
};

auto neverCancel() -> bool { return false; }

void checkFlac(const FlacFixture &fixture, const std::string &original, double rate,
               unsigned channels)
{
    fixture.write(original);
    const auto before = fs::last_write_time(fixture.file);
    const auto name = utf8(fixture.file);

    const auto inspected = dj::library::inspect(name, true);
    REQUIRE(inspected.status == dj::library::Status::available);
    CHECK(inspected.rate == rate);
    // Media Foundation reports duration in 100 ns ticks.
    CHECK(std::abs(inspected.seconds - kFrames / rate) <= 1e-7);
    CHECK(inspected.title == "Silencio Ñ");

    const auto result = dj::io::readTrack(fixture.file, neverCancel);
    REQUIRE(result.error == ReadError::none);
    REQUIRE(result.track);
    CHECK(result.format == dj::io::TrackFormat::flac);
    CHECK(result.channels == channels);
    CHECK(result.track->sampleRateHz == rate);
    CHECK(result.track->left.size() == kFrames);
    CHECK(result.track->right.size() == kFrames);
    CHECK(std::ranges::all_of(result.track->left, [](float value) { return value == 0.0F; }));
    CHECK(std::ranges::all_of(result.track->right, [](float value) { return value == 0.0F; }));

    CHECK(fixture.read() == original);
    CHECK((fs::last_write_time(fixture.file) == before));
    CHECK(std::distance(fs::directory_iterator(fixture.directory), fs::directory_iterator{}) == 1);
}
} // namespace

TEST_CASE("FLAC probing and native decoding preserve the source and the full PCM length", "[flac]")
{
    const FlacFixture fixture;
    SECTION("48 kHz stereo FLAC") { checkFlac(fixture, bytes(kStereo48), 48000, 2); }
    SECTION("44.1 kHz mono 24-bit FLAC") { checkFlac(fixture, bytes(kMono44), 44100, 1); }
#ifdef __APPLE__
    SECTION("FLAC with a leading ID3v2 tag")
    {
        checkFlac(fixture, bytes(kID3WithPadding) + bytes(kStereo48), 48000, 2);
    }
#endif
}

TEST_CASE("FLAC loading rejects invalid or incompatible files and discards cancelled PCM", "[flac]")
{
    const FlacFixture fixture;
    SECTION("unrecognized audio")
    {
        const std::string original = "This has a FLAC extension but is not a FLAC.";
        fixture.write(original);
        CHECK(dj::library::inspect(utf8(fixture.file), true).status ==
              dj::library::Status::incompatible);
        const auto decoded = dj::io::readTrack(fixture.file, neverCancel);
        CHECK(decoded.error != ReadError::none);
        CHECK_FALSE(decoded.track);
        CHECK(fixture.read() == original);
    }
    SECTION("unsupported sample rate")
    {
        fixture.write(bytes(kMono96));
        CHECK(dj::library::inspect(utf8(fixture.file), true).status ==
              dj::library::Status::incompatible);
        CHECK(dj::io::readTrack(fixture.file, neverCancel).error == ReadError::unsupported);
    }
#ifdef __APPLE__
    SECTION("direct FLAC loads do not follow a final symbolic link")
    {
        fixture.write(bytes(kStereo48));
        const auto link = fixture.directory / "alias.flac";
        fs::create_symlink(fixture.file, link);
        CHECK_FALSE(dj::io::readTrack(link, neverCancel).track);
        CHECK(fixture.read() == bytes(kStereo48));
    }
    SECTION("partial audio cannot masquerade as a complete decode")
    {
        auto original = bytes(kStereo48);
        original.resize(original.size() - 16);
        fixture.write(original);
        const auto decoded = dj::io::readTrack(fixture.file, neverCancel);
        CHECK(decoded.error == ReadError::damaged);
        CHECK_FALSE(decoded.track);
        CHECK(fixture.read() == original);
    }
#endif
    SECTION("cancellation after opening")
    {
        const auto original = bytes(kStereo48);
        fixture.write(original);
        int checks{};
        const auto decoded = dj::io::readTrack(fixture.file, [&checks] { return ++checks == 5; });
        CHECK(decoded.error == ReadError::cancelled);
        CHECK_FALSE(decoded.track);
        CHECK(fixture.read() == original);
    }
}

#ifdef __APPLE__
TEST_CASE("FLAC needs a declared length even when CoreAudio can decode a prefix", "[flac]")
{
    const FlacFixture fixture;
    auto original = bytes(kStereo48);
    constexpr std::size_t kSampleCount = 21;
    original[kSampleCount] =
        static_cast<char>(static_cast<unsigned char>(original[kSampleCount]) & 0xf0);
    original.replace(kSampleCount + 1, 4, 4, '\0');

    SECTION("intact audio with an unknown duration") {}
    SECTION("truncated audio with an unknown duration") { original.resize(original.size() - 16); }
    SECTION("truncated audio preceded by a valid ID3v2 tag")
    {
        original.resize(original.size() - 16);
        original.insert(0, bytes(kID3WithPadding));
    }

    fixture.write(original);
    CHECK(dj::library::inspect(utf8(fixture.file), true).status ==
          dj::library::Status::incompatible);
    const auto decoded = dj::io::readTrack(fixture.file, neverCancel);
    CHECK(decoded.error == ReadError::damaged);
    CHECK_FALSE(decoded.track);
    CHECK(fixture.read() == original);
}
#endif
