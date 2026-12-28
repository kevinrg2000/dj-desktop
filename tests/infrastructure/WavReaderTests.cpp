#include "infrastructure/DeckLoader.h"
#include "infrastructure/WavReader.h"
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdint>
#include <sstream>
#include <thread>

namespace dj::io
{
namespace
{
void putLe(std::string &bytes, std::size_t offset, std::uint32_t value, unsigned size)
{
    for (unsigned i = 0; i < size; ++i)
        bytes.at(offset + i) = static_cast<char>((value >> (8U * i)) & 255U);
}

auto silence(unsigned rate = 48000, unsigned bits = 16, unsigned channels = 2, unsigned frames = 16,
             unsigned tag = 1) -> std::string
{
    std::string bytes;
    const auto put = [&](unsigned value, unsigned size)
    {
        for (unsigned i = 0; i < size; ++i)
            bytes.push_back(static_cast<char>((value >> (8U * i)) & 255U));
    };
    const unsigned width = channels * bits / 8;
    const auto padding = frames * width % 2;
    bytes += "RIFF";
    put(36 + frames * width + padding, 4);
    bytes += "WAVEfmt ";
    put(16, 4);
    put(tag, 2);
    put(channels, 2);
    put(rate, 4);
    put(rate * width, 4);
    put(width, 2);
    put(bits, 2);
    bytes += "data";
    put(frames * width, 4);
    bytes.resize(bytes.size() + frames * width + padding);
    return bytes;
}

auto extensible(unsigned subtype, unsigned validBits = 32) -> std::string
{
    auto bytes = silence(48000, 32, 2, 16, 0xfffe);
    const auto originalSize = bytes.size();
    bytes.insert(36, 24, '\0');
    putLe(bytes, 4, static_cast<std::uint32_t>(originalSize + 16), 4);
    putLe(bytes, 16, 40, 4);
    putLe(bytes, 36, 22, 2);
    putLe(bytes, 38, validBits, 2);
    putLe(bytes, 40, 3, 4);
    putLe(bytes, 44, subtype, 4);
    putLe(bytes, 48, 0x00100000, 4);
    putLe(bytes, 52, 0xaa000080, 4);
    putLe(bytes, 56, 0x719b3800, 4);
    return bytes;
}

class LargeRiffBuffer final : public std::stringbuf
{
  public:
    LargeRiffBuffer(const std::string &bytes, std::streamoff physicalLength)
        : std::stringbuf(bytes), length(physicalLength)
    {
    }

  private:
    auto seekoff(off_type offset, std::ios_base::seekdir direction, std::ios_base::openmode mode)
        -> pos_type override
    {
        if (direction == std::ios_base::end || direction == std::ios_base::cur)
            return pos_type{length + offset};
        return std::stringbuf::seekoff(offset, direction, mode);
    }

    std::streamoff length;
};
auto decode(const std::string &bytes) -> DecodeResult
{
    std::istringstream stream(bytes);
    return decodeWav(stream, [] { return false; });
}
} // namespace

TEST_CASE("PCM WAV validates supported combinations and integrates with both decks")
{
    for (const auto rate : {44100U, 48000U})
        for (const auto bits : {16U, 24U, 32U})
            for (const auto channels : {1U, 2U})
            {
                auto result = decode(silence(rate, bits, channels, 8200));
                REQUIRE(result.error == ReadError::none);
                REQUIRE(result.format == TrackFormat::wav);
                REQUIRE(result.channels == channels);
                REQUIRE(result.bits == bits);
                REQUIRE(result.track->left.size() == 8200);
                REQUIRE(result.track->left == result.track->right);
                REQUIRE(result.track->sampleRateHz == rate);
                audio::Engine engine;
                REQUIRE(engine.prepare(48000));
                REQUIRE(engine.load(audio::Deck::a, std::move(result.track)));
                REQUIRE(engine.load(audio::Deck::b, decode(silence()).track));
                REQUIRE(engine.play(audio::Deck::a));
                REQUIRE(engine.play(audio::Deck::b));
                std::array<float, 64> left{}, right{};
                engine.render(left.data(), right.data(), 64);
                REQUIRE(engine.snapshot().decks[0].positionSeconds > 0.0);
                REQUIRE(engine.snapshot().decks[1].state == audio::State::ended);
                REQUIRE(left == right);
            }
}
TEST_CASE("WAV rejects corrupt sizes, incomplete input and unsupported formats")
{
    auto good = silence();
    for (std::size_t size = 0; size < good.size(); ++size)
        REQUIRE(decode(good.substr(0, size)).error == ReadError::damaged);
    for (const auto index : {0U, 8U, 12U, 16U, 28U, 32U, 36U, 40U})
    {
        auto bad = good;
        bad[index] = 'x';
        REQUIRE(decode(bad).error == ReadError::damaged);
    }
    REQUIRE(decode(silence(44100, 16, 1, 0)).error == ReadError::damaged);
    REQUIRE(decode(silence(22050)).error == ReadError::unsupported);
    REQUIRE(decode(silence(48000, 16, 3)).error == ReadError::unsupported);
    good[20] = 3;
    REQUIRE(decode(good).error == ReadError::unsupported);
}

TEST_CASE("IEEE Float32 WAV decodes silence across blocks and preserves each channel")
{
    for (const auto rate : {44100U, 48000U})
        for (const auto channels : {1U, 2U})
        {
            auto bytes = silence(rate, 32, channels, 8200, 3);
            putLe(bytes, 44, 0x3e800000, 4); // IEEE 0.25
            if (channels == 2)
                putLe(bytes, 48, 0xbe800000, 4); // IEEE -0.25
            auto result = decode(bytes);
            REQUIRE(result.error == ReadError::none);
            REQUIRE(result.format == TrackFormat::wavFloat);
            REQUIRE(result.bits == 32);
            REQUIRE(result.channels == channels);
            REQUIRE(result.track->sampleRateHz == rate);
            REQUIRE(result.track->left.size() == 8200);
            REQUIRE(result.track->left.front() == 0.25F);
            REQUIRE(result.track->right.front() == (channels == 1 ? 0.25F : -0.25F));
            REQUIRE(result.track->left.back() == 0.0F);
            REQUIRE(result.track->right.back() == 0.0F);
        }
}

TEST_CASE("WAV rejects non-finite floating-point samples and malformed Float32 input")
{
    for (const auto bits : {0x7f800000U, 0xff800000U, 0x7fc00000U})
        for (const auto offset : {44U, 48U})
        {
            auto bytes = silence(48000, 32, 2, 2, 3);
            putLe(bytes, offset, bits, 4);
            const auto result = decode(bytes);
            CHECK(result.error == ReadError::damaged);
            CHECK(result.track == nullptr);
        }
    auto truncated = silence(48000, 32, 2, 2, 3);
    truncated.pop_back();
    CHECK(decode(truncated).error == ReadError::damaged);
    auto partialFrame = silence(48000, 32, 2, 2, 3);
    putLe(partialFrame, 40, 15, 4);
    CHECK(decode(partialFrame).error == ReadError::damaged);
    auto badByteRate = silence(48000, 32, 2, 2, 3);
    putLe(badByteRate, 28, 48000, 4);
    CHECK(decode(badByteRate).error == ReadError::damaged);
}

TEST_CASE("Extensible WAV accepts PCM and Float32 subtypes with bounded extensions")
{
    const auto pcm = decode(extensible(1, 24));
    REQUIRE(pcm.error == ReadError::none);
    CHECK(pcm.format == TrackFormat::wav);
    CHECK(pcm.bits == 32);
    const auto floating = decode(extensible(3));
    REQUIRE(floating.error == ReadError::none);
    CHECK(floating.format == TrackFormat::wavFloat);
    CHECK(decode(extensible(6)).error == ReadError::unsupported);
    CHECK(decode(extensible(3, 24)).error == ReadError::unsupported);
    auto invalidGuid = extensible(3);
    invalidGuid[59] = '\0';
    CHECK(decode(invalidGuid).error == ReadError::unsupported);
    for (auto size : {21U, 23U})
    {
        auto invalidExtension = extensible(3);
        putLe(invalidExtension, 36, size, 2);
        CHECK(decode(invalidExtension).error == ReadError::damaged);
    }
}

TEST_CASE("WAV rejects frame counts over the memory bound before reading payload")
{
    constexpr auto dataSize = static_cast<std::uint32_t>(audio::kMaxTrackFrames + 1) * 8;
    for (const auto tag : {1U, 3U})
    {
        auto bytes = silence(48000, 32, 2, 2, tag);
        putLe(bytes, 4, 36 + dataSize, 4);
        putLe(bytes, 40, dataSize, 4);
        LargeRiffBuffer buffer(bytes, 44 + dataSize);
        std::istream stream(&buffer);
        const auto result = decodeWav(stream, [] { return false; });
        CHECK(result.error == ReadError::tooLong);
        CHECK(result.track == nullptr);
    }
}

TEST_CASE("Worker cancellation interrupts both header parsing and block reads")
{
    for (const int cancelAt : {1, 3, 4})
    {
        std::istringstream stream(silence(44100, 24, 1, 9000));
        int count = 0;
        REQUIRE(decodeWav(stream, [&] { return ++count == cancelAt; }).error ==
                ReadError::cancelled);
    }
}

TEST_CASE("Only the current request can deliver a result after cancellation")
{
    DeckLoader loader;
    loader.request({});
    loader.cancel();
    REQUIRE_FALSE(loader.take());
    loader.request({});
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    std::optional<DecodeResult> result;
    while (!result && std::chrono::steady_clock::now() < deadline)
    {
        result = loader.take();
        std::this_thread::yield();
    }
    REQUIRE(result);
    REQUIRE(result->error == ReadError::unavailable);
    REQUIRE_FALSE(loader.take());
}
} // namespace dj::io
