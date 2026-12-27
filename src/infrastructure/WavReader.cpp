#include "WavReader.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <fstream>
#include <limits>

namespace dj::io
{
namespace
{
struct Format
{
    unsigned channels{}, rate{}, bits{}, bytesPerFrame{};
    std::streamoff data{}, size{};
    TrackFormat encoding{TrackFormat::wav};
};

constexpr unsigned kPcmTag = 1;
constexpr unsigned kFloatTag = 3;
constexpr unsigned kExtensibleTag = 0xfffe;
constexpr std::streamoff kBaseFormatSize = 16;
constexpr std::streamoff kExtensibleFormatSize = 40;

auto le(const char *data, unsigned count) -> std::uint32_t
{
    std::uint32_t value = 0;
    for (unsigned i = 0; i < count; ++i)
        value |= static_cast<unsigned>(static_cast<unsigned char>(data[i])) << (i * 8U);
    return value;
}

auto parseExtensible(std::istream &stream, std::streamoff size, unsigned bits, unsigned &tag)
    -> ReadError
{
    // Subtype GUIDs share their last 12 bytes with the PCM and IEEE float registrations.
    constexpr std::array<unsigned char, 12> kGuidTail{0x00, 0x00, 0x10, 0x00, 0x80, 0x00,
                                                      0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71};
    std::array<char, 24> extension{};
    if (size < kExtensibleFormatSize ||
        !stream.read(extension.data(), static_cast<std::streamsize>(extension.size())))
        return ReadError::damaged;
    const auto extraBytes = le(extension.data(), 2);
    if (extraBytes < 22 || static_cast<std::streamoff>(extraBytes) > size - 18)
        return ReadError::damaged;
    if (!std::equal(kGuidTail.begin(), kGuidTail.end(), extension.begin() + 12,
                    [](unsigned char a, char b) { return a == static_cast<unsigned char>(b); }))
        return ReadError::unsupported;
    tag = le(extension.data() + 8, 4);
    const auto validBits = le(extension.data() + 2, 2);
    if (validBits == 0 || validBits > bits || (tag == kFloatTag && validBits != 32))
        return ReadError::unsupported;
    return ReadError::none;
}

auto parseFormat(std::istream &stream, std::streamoff size, Format &fmt) -> ReadError
{
    char bytes[kBaseFormatSize]{};
    if (!stream.read(bytes, kBaseFormatSize))
        return ReadError::damaged;
    auto tag = le(bytes, 2);
    fmt.channels = le(bytes + 2, 2);
    fmt.rate = le(bytes + 4, 4);
    fmt.bits = le(bytes + 14, 2);
    if (tag == kExtensibleTag)
    {
        if (const auto error = parseExtensible(stream, size, fmt.bits, tag);
            error != ReadError::none)
            return error;
    }
    const auto pcm = tag == kPcmTag && (fmt.bits == 16 || fmt.bits == 24 || fmt.bits == 32);
    const auto floating = tag == kFloatTag && fmt.bits == 32;
    if ((!pcm && !floating) || (fmt.channels != 1 && fmt.channels != 2) ||
        (fmt.rate != 44100 && fmt.rate != 48000))
        return ReadError::unsupported;
    fmt.encoding = floating ? TrackFormat::wavFloat : TrackFormat::wav;
    fmt.bytesPerFrame = fmt.channels * (fmt.bits / 8);
    if (le(bytes + 12, 2) != fmt.bytesPerFrame || le(bytes + 8, 4) != fmt.rate * fmt.bytesPerFrame)
        return ReadError::damaged;
    return ReadError::none;
}

auto header(std::istream &stream, Format &fmt, const Cancelled &cancelled) -> ReadError
{
    stream.seekg(0, std::ios::end);
    const std::streamoff length = stream.tellg();
    stream.seekg(0);
    char riff[12]{};
    if (!stream.read(riff, 12) || std::string_view(riff, 4) != "RIFF" ||
        std::string_view(riff + 8, 4) != "WAVE")
        return ReadError::damaged;
    const auto end = static_cast<std::streamoff>(le(riff + 4, 4)) + 8;
    if (end > length)
        return ReadError::damaged;
    std::streamoff pos = 12;
    for (int chunks = 0; chunks < 4096 && pos + 8 <= end; ++chunks)
    {
        if (cancelled())
            return ReadError::cancelled;
        char chunk[8]{};
        if (!stream.seekg(pos).read(chunk, 8))
            return ReadError::damaged;
        pos += 8;
        const auto size = static_cast<std::streamoff>(le(chunk + 4, 4));
        if (size + size % 2 > end - pos)
            return ReadError::damaged;
        const std::string_view name(chunk, 4);
        if (name == "fmt ")
        {
            if (size < 16 || fmt.rate != 0)
                return ReadError::damaged;
            if (const auto error = parseFormat(stream, size, fmt); error != ReadError::none)
                return error;
        }
        if (name == "data")
        {
            if (fmt.rate == 0 || size == 0 || size % fmt.bytesPerFrame != 0)
                return ReadError::damaged;
            fmt.data = pos;
            fmt.size = size;
            return ReadError::none;
        }
        pos += size + (size % 2);
    }
    return ReadError::damaged;
}

auto sample(const char *bytes, unsigned width, TrackFormat encoding) -> float
{
    static_assert(sizeof(float) == sizeof(std::uint32_t) && std::numeric_limits<float>::is_iec559);
    if (encoding == TrackFormat::wavFloat)
        return std::bit_cast<float>(le(bytes, 4));
    const auto aligned = le(bytes, width) << (32U - 8U * width);
    return static_cast<float>(std::bit_cast<std::int32_t>(aligned)) / 2147483648.0F;
}

auto decode(std::istream &stream, const Format &fmt, const Cancelled &cancelled) -> DecodeResult
{
    const auto frames = static_cast<std::size_t>(fmt.size / fmt.bytesPerFrame);
    if (frames > audio::kMaxTrackFrames)
        return {ReadError::tooLong};
    if (cancelled())
        return {ReadError::cancelled};
    auto track = std::make_unique<audio::Track>();
    track->sampleRateHz = fmt.rate;
    track->left.resize(frames);
    track->right.resize(frames);
    constexpr std::size_t kBlock = 8192;
    constexpr std::size_t kMaxBytesPerFrame = 2 * sizeof(std::uint32_t);
    std::array<char, kBlock * kMaxBytesPerFrame> buffer{};
    stream.seekg(fmt.data);
    for (std::size_t base = 0; base < frames; base += kBlock)
    {
        if (cancelled())
            return {ReadError::cancelled};
        const auto count = std::min(kBlock, frames - base);
        if (!stream.read(buffer.data(), static_cast<std::streamsize>(count * fmt.bytesPerFrame)))
            return {ReadError::damaged};
        const auto width = fmt.bits / 8;
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto *frame = buffer.data() + i * fmt.bytesPerFrame;
            const auto left = sample(frame, width, fmt.encoding);
            const auto right =
                fmt.channels == 1 ? left : sample(frame + width, width, fmt.encoding);
            if (!std::isfinite(left) || !std::isfinite(right))
                return {ReadError::damaged};
            track->left[base + i] = left;
            track->right[base + i] = right;
        }
    }
    return {ReadError::none, std::move(track), fmt.bits, fmt.channels, fmt.encoding};
}
} // namespace
auto probeWav(std::istream &stream) -> WavInfo
{
    Format fmt;
    if (const auto error = header(stream, fmt, [] { return false; }); error != ReadError::none)
        return {error};
    const auto frames = static_cast<std::size_t>(fmt.size / fmt.bytesPerFrame);
    if (frames > audio::kMaxTrackFrames)
        return {ReadError::tooLong};
    return {ReadError::none, static_cast<double>(fmt.rate), frames};
}

auto decodeWav(std::istream &stream, const Cancelled &cancelled) -> DecodeResult
{
    Format fmt;
    if (const auto error = header(stream, fmt, cancelled); error != ReadError::none)
        return {error};
    return decode(stream, fmt, cancelled);
}

auto readWav(const std::filesystem::path &path, const Cancelled &cancelled) -> DecodeResult
{
    try
    {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(path, ec))
            return {ReadError::unavailable};
        std::ifstream stream(path, std::ios::binary);
        if (!stream)
            return {ReadError::unavailable};
        return decodeWav(stream, cancelled);
    }
    catch (const std::bad_alloc &)
    {
        return {ReadError::outOfMemory};
    }
}
} // namespace dj::io
