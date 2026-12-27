#include "Mp3Boundary.h"

#include <array>
#include <string_view>

namespace dj::io
{
namespace
{
using Header = std::array<char, 4>;
constexpr auto kMinSupportedRate = 32000U;
constexpr std::array kRates{44100U, 48000U, kMinSupportedRate};
constexpr std::array kBitratesKbps{0U,   32U,  40U,  48U,  56U,  64U,  80U,  96U,
                                   112U, 128U, 160U, 192U, 224U, 256U, 320U, 0U};
constexpr auto kMaxBytes = 144000U * kBitratesKbps[14] / kMinSupportedRate + 1U;

auto skipId3(std::istream &input, unsigned version) -> bool
{
    std::array<char, 6> rest{};
    if (version < 2 || version > 4 || !input.read(rest.data(), rest.size()))
        return false;

    // ID3v2 uses four seven-bit size fields, excluding header and optional footer.
    std::streamoff bytes = 0;
    for (std::size_t i = 2; i < rest.size(); ++i)
    {
        const auto field = static_cast<unsigned char>(rest[i]);
        if (field > 127)
            return false;
        bytes = bytes * 128 + field;
    }
    if (version == 4 && (rest[1] & 0x10) != 0)
        bytes += 10;
    return static_cast<bool>(input.seekg(bytes, std::ios::cur));
}

auto frameBytes(const Header &header, unsigned &rate) -> unsigned
{
    if (static_cast<unsigned char>(header[0]) != 0xff ||
        (static_cast<unsigned char>(header[1]) & 0xfe) != 0xfa)
        return 0;
    const auto flags = static_cast<unsigned char>(header[2]);
    const auto bitrate = kBitratesKbps[flags >> 4U];
    const auto rateIndex = (flags >> 2U) & 3U;
    if (!bitrate || rateIndex >= kRates.size() || (rate && kRates[rateIndex] != rate))
        return 0;
    rate = kRates[rateIndex];
    const auto padding = (flags >> 1U) & 1U;
    return 144000U * bitrate / rate + padding;
}
} // namespace

auto checkMp3Boundary(std::istream &input, const Cancelled &cancelled) -> ReadError
{
    // Only walk aligned frames from the start, never search artwork or trailing
    // tags for sync bytes. The decoder enforces the actual decoded-frame limit.
    constexpr auto kMaxHeaders = audio::kMaxTrackFrames / 1152 + 16;
    Header header{};
    std::array<char, kMaxBytes> payload{};
    unsigned rate = 0;
    for (std::size_t i = 0; i < kMaxHeaders; ++i)
    {
        if (cancelled())
            return ReadError::cancelled;
        if (!input.read(header.data(), header.size()))
            return input.bad() ? ReadError::unavailable : ReadError::none;
        if (!rate && std::string_view(header.data(), 3) == "ID3")
        {
            if (!skipId3(input, static_cast<unsigned char>(header[3])))
                return ReadError::none;
            continue;
        }
        const bool aligned = rate != 0;
        const auto bytes = frameBytes(header, rate);
        if (!bytes)
            return ReadError::none;
        if (!input.read(payload.data(), static_cast<std::streamsize>(bytes - header.size())))
        {
            if (input.bad())
                return ReadError::unavailable;
            return aligned && input.eof() ? ReadError::damaged : ReadError::none;
        }
    }
    return ReadError::none;
}
} // namespace dj::io
