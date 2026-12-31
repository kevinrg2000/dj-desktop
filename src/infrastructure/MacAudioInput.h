#pragma once

#include <AudioToolbox/AudioToolbox.h>

#include <algorithm>
#include <array>
#include <fcntl.h>
#include <filesystem>
#include <iterator>
#include <limits>
#include <string_view>
#include <unistd.h>

namespace dj::io
{
struct MacAudioInput
{
    explicit MacAudioInput(const std::filesystem::path &path, int options,
                           SInt64 readBudget = std::numeric_limits<SInt64>::max())
        : fd(open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK | options)), remaining(readBudget)
    {
    }
    ~MacAudioInput()
    {
        if (fd >= 0)
            close(fd);
    }
    MacAudioInput(const MacAudioInput &) = delete;
    auto operator=(const MacAudioInput &) -> MacAudioInput & = delete;
    int fd;
    SInt64 size{};
    SInt64 remaining;

    static auto read(void *context, SInt64 offset, UInt32 requested, void *buffer, UInt32 *actual)
        -> OSStatus
    {
        auto &input = *static_cast<MacAudioInput *>(context);
        *actual = 0;
        if (offset < 0 || input.remaining <= 0)
            return kAudioFileUnspecifiedError;
        if (offset >= input.size)
            return noErr;
        const auto count =
            std::min<SInt64>(requested, std::min(input.remaining, input.size - offset));
        const auto bytes = pread(input.fd, buffer, static_cast<std::size_t>(count), offset);
        if (bytes < 0)
            return kAudioFileUnspecifiedError;
        input.remaining -= bytes;
        *actual = static_cast<UInt32>(bytes);
        return noErr;
    }

    static auto sizeBytes(void *context) -> SInt64
    {
        return static_cast<MacAudioInput *>(context)->size;
    }

    auto openAudioFile(AudioFileTypeID type, AudioFileID &file) -> OSStatus
    {
        return AudioFileOpenWithCallbacks(this, read, nullptr, sizeBytes, nullptr, type, &file);
    }
};

inline auto leadingId3Bytes(std::string_view header) -> SInt64
{
    if (!header.starts_with("ID3"))
        return 0;
    const auto version = static_cast<unsigned char>(header[3]);
    const auto flags = static_cast<unsigned char>(header[5]);
    constexpr std::array kReservedFlags{0x3f, 0x1f, 0x0f};
    if (version < 2 || version > 4 || static_cast<unsigned char>(header[4]) == 0xff ||
        (flags & kReservedFlags[static_cast<std::size_t>(version - 2)]) != 0)
        return -1;
    SInt64 size = 0;
    for (const auto byte : header.substr(6, 4))
    {
        const auto unit = static_cast<unsigned char>(byte);
        if (unit > 127)
            return -1;
        size = (size << 7) | unit;
    }
    constexpr SInt64 kHeaderBytes = 10;
    const auto footer = version == 4 && (flags & 0x10) != 0 ? kHeaderBytes : 0;
    return kHeaderBytes + size + footer;
}

inline auto declaredFlacFrames(const MacAudioInput &input) -> SInt64
{
    std::array<char, 10> prefix{};
    if (pread(input.fd, prefix.data(), prefix.size(), 0) != std::ssize(prefix))
        return 0;
    const auto start = leadingId3Bytes(std::string_view(prefix.data(), prefix.size()));
    constexpr std::size_t kStreamInfoBytes = 34;
    constexpr std::size_t kStreamInfoOffset = 8;
    std::array<unsigned char, kStreamInfoOffset + kStreamInfoBytes> header{};
    if (start < 0 || input.size - start <= std::ssize(header) ||
        pread(input.fd, header.data(), header.size(), start) != std::ssize(header))
        return 0;
    constexpr std::array<unsigned char, 4> kSignature{'f', 'L', 'a', 'C'};
    if (!std::equal(kSignature.begin(), kSignature.end(), header.begin()) ||
        (header[4] & 0x7f) != 0 || header[5] != 0 || header[6] != 0 ||
        header[7] != kStreamInfoBytes)
        return 0;
    // STREAMINFO stores the exact sample count in 36 bits after the format fields.
    constexpr std::size_t kSampleCountOffset = kStreamInfoOffset + 13;
    SInt64 frames = header[kSampleCountOffset] & 0x0f;
    for (std::size_t index = kSampleCountOffset + 1; index < kSampleCountOffset + 5; ++index)
        frames = (frames << 8) | header[index];
    return frames;
}
} // namespace dj::io
