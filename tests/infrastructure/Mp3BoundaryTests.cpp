#include "infrastructure/Mp3Boundary.h"

#include <catch2/catch_test_macros.hpp>

#include <sstream>
#include <string>

#if defined(__APPLE__)
#include "infrastructure/MediaInfo.h"
#include "infrastructure/NativeReader.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <unistd.h>
#endif

namespace dj::io
{
namespace
{
// Numeric headers and zero-filled payloads exercise byte boundaries only.
auto frame(unsigned flags = 0x94, std::size_t bytes = 384) -> std::string
{
    std::string data(bytes, '\0');
    data[0] = static_cast<char>(0xff);
    data[1] = static_cast<char>(0xfb);
    data[2] = static_cast<char>(flags);
    return data;
}

auto inspect(const std::string &bytes) -> ReadError
{
    std::istringstream stream(bytes);
    return checkMp3Boundary(stream, [] { return false; });
}

#if defined(__APPLE__)
struct TemporaryMp3
{
    std::filesystem::path folder;

    TemporaryMp3()
    {
        auto pattern = (std::filesystem::temp_directory_path() / "dj-mp3-XXXXXX").string();
        const auto *path = ::mkdtemp(pattern.data());
        REQUIRE(path != nullptr);
        folder = path;
    }
    ~TemporaryMp3()
    {
        std::error_code error;
        std::filesystem::remove_all(folder, error);
    }
    TemporaryMp3(const TemporaryMp3 &) = delete;
    auto operator=(const TemporaryMp3 &) -> TemporaryMp3 & = delete;
};
#endif
} // namespace

TEST_CASE("MP3 rejects a final frame ending early even if a decoder silently drops it")
{
    std::string complete;
    for (int i = 0; i < 48; ++i)
        complete += frame();
    CHECK(inspect(complete) == ReadError::none);
    CHECK(inspect(complete.substr(0, 40 * 384 + 37)) == ReadError::damaged);
    CHECK(inspect(complete.substr(0, 40 * 384)) == ReadError::none);
    CHECK(inspect(complete.substr(0, 40 * 384 + 4)) == ReadError::damaged);
    complete.pop_back();
    CHECK(inspect(complete) == ReadError::damaged);
}

TEST_CASE("Variable bitrates, CRC and padding change the expected MPEG frame boundary")
{
    auto padded = frame(0x92, 418);
    padded[1] = static_cast<char>(0xfa);
    const auto vbr = frame(0x90, 417) + padded + frame(0x50, 208) + frame(0xe2, 1045);
    CHECK(inspect(vbr) == ReadError::none);
    CHECK(inspect(vbr.substr(0, vbr.size() - 1)) == ReadError::damaged);
}

TEST_CASE("MP3 checks full and truncated 32 kHz frames including maximum bitrate")
{
    const auto complete = frame(0x98, 576) + frame(0xea, 1441);
    CHECK(inspect(complete) == ReadError::none);
    CHECK(inspect(complete.substr(0, complete.size() - 1)) == ReadError::damaged);
    CHECK(inspect(complete.substr(0, 580)) == ReadError::damaged);
}

TEST_CASE("Artwork, trailing metadata and unfamiliar layouts stay outside the MP3 frame check")
{
    const std::string id3{"ID3\x04\x00\x10\x00\x00\x03\x25", 10};
    const auto artwork = frame() + frame(0x94, 37);
    const auto tagged = id3 + artwork + std::string(10, '\0') + frame() + frame();
    CHECK(inspect(tagged) == ReadError::none);
    CHECK(inspect(tagged.substr(0, tagged.size() - 1)) == ReadError::damaged);
    CHECK(inspect(tagged + "TAG" + frame(0x94, 125)) == ReadError::none);
    CHECK(inspect(tagged + "APETAGEX" + artwork) == ReadError::none);
    CHECK(inspect(frame() + frame(0x04, 37)) == ReadError::none);
    CHECK(inspect(frame() + frame(0xf4, 37)) == ReadError::none);
    CHECK(inspect(frame() + frame(0x90, 37)) == ReadError::none);
    CHECK(inspect("junk" + artwork) == ReadError::none);
    CHECK(inspect("ID3") == ReadError::none);
    CHECK(inspect(frame(0x94, 37)) == ReadError::none);
}

TEST_CASE("MP3 boundary checking supports cancellation and I/O errors")
{
    std::istringstream stream(frame() + frame(0x94, 37));
    int attempts = 0;
    CHECK(checkMp3Boundary(stream, [&] { return ++attempts == 2; }) == ReadError::cancelled);
    stream.setstate(std::ios::badbit);
    CHECK(checkMp3Boundary(stream, [] { return false; }) == ReadError::unavailable);
}

#if defined(__APPLE__)
TEST_CASE("On Mac the catalog and decoder agree on normalized 32 kHz mono and stereo MP3")
{
    constexpr auto kInputRate = 32'000.;
    constexpr auto kDecodedRate = 48'000.;
    constexpr auto kFramesPerPacket = 1152U;
    constexpr auto kPackets = 75U;
    constexpr auto kSeconds = kPackets * kFramesPerPacket / kInputRate;
    const TemporaryMp3 temporary;
    const auto path = temporary.folder / "silence.mp3";
    const auto proceed = [] { return false; };
    for (const auto channels : {1U, 2U})
    {
        auto packet = frame(0x98, 576);
        packet[3] = channels == 1U ? static_cast<char>(0xc0) : '\0';
        std::ofstream stream(path, std::ios::binary);
        for (unsigned i = 0; i < kPackets; ++i)
            stream << packet;
        stream.close();
        REQUIRE(stream.good());

        const auto metadata = library::inspect(path.string(), true);
        REQUIRE(metadata.status == library::Status::available);
        CHECK(metadata.rate == kDecodedRate);
        CHECK(std::abs(metadata.seconds - kSeconds) < 1. / kInputRate);

        const auto result = readTrack(path, proceed);
        REQUIRE(result.error == ReadError::none);
        REQUIRE(result.track);
        CHECK(result.format == TrackFormat::mp3);
        CHECK(result.channels == channels);
        CHECK(result.track->sampleRateHz == metadata.rate);
        CHECK(result.track->left.size() == static_cast<std::size_t>(kSeconds * kDecodedRate));
        CHECK(result.track->left == result.track->right);
        CHECK(std::ranges::all_of(result.track->left, [](float x) { return x == 0.F; }));

        std::filesystem::resize_file(path, std::filesystem::file_size(path) - 1U);
        CHECK(readTrack(path, proceed).error == ReadError::damaged);
    }
}
#endif
} // namespace dj::io
