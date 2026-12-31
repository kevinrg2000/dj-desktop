#include "MediaInfo.h"

#include "WavReader.h"

#include <algorithm>
#include <fstream>

namespace dj::library
{
namespace
{
constexpr auto kMaxContainerBytes = 512LL * 1024 * 1024;

auto formatOf(const std::filesystem::path &path) -> media::Format
{
    auto extension = path.extension().u8string();
    std::ranges::transform(extension, extension.begin(), [](char8_t c) -> char8_t
                           { return c >= u8'A' && c <= u8'Z' ? c + (u8'a' - u8'A') : c; });
    if (extension == u8".wav")
        return media::Format::wav;
    if (extension == u8".mp3")
        return media::Format::mp3;
    if (extension == u8".m4a")
        return media::Format::m4a;
    if (extension == u8".flac")
        return media::Format::flac;
    return media::Format::unknown;
}

auto waveFormat(const std::filesystem::path &path, Track &track) -> Status
{
    std::ifstream input(path, std::ios::binary);
    if (!input)
        return Status::denied;
    const auto info = io::probeWav(input);
    if (info.error != io::ReadError::none)
        return Status::incompatible;
    track.rate = info.rate;
    track.seconds = static_cast<double>(info.frames) / info.rate;
    return Status::available;
}
} // namespace

auto media::text(const std::u8string &input) -> std::string
{
    // Preserve UTF-8 and omit control bytes that could split a row or spoof labels.
    constexpr std::size_t kMaxTextBytes = 1024;
    auto end = std::min(input.size(), kMaxTextBytes);
    while (end < input.size() && (static_cast<unsigned>(input[end]) & 0xc0U) == 0x80U)
        --end;
    std::string result;
    result.reserve(end);
    for (std::size_t i = 0; i < end; ++i)
    {
        const auto byte = input[i];
        result += byte < 32 || byte == 127 ? ' ' : static_cast<char>(byte);
    }
    const auto first = result.find_first_not_of(' ');
    return first == std::string::npos
               ? std::string{}
               : result.substr(first, result.find_last_not_of(' ') - first + 1);
}

auto inspect(const std::string &name, bool metadata) -> Track
{
    Track inspected;
    if (name.empty() || name.find('\0') != std::string::npos)
    {
        inspected.status = Status::denied;
        return inspected;
    }
    inspected.path = name;
    std::filesystem::path path;
    try
    {
        path = std::filesystem::path(std::u8string(name.begin(), name.end()));
    }
    catch (const std::filesystem::filesystem_error &)
    {
        inspected.status = Status::denied;
        return inspected;
    }
    inspected.status = path.is_absolute() ? media::stamp(path, inspected) : Status::denied;
    if (!metadata)
        return inspected;
    inspected.title = media::text(path.stem().u8string());
    if (inspected.status != Status::available)
        return inspected;
    const auto format = formatOf(path);
    if (format == media::Format::unknown || inspected.size < 8 ||
        inspected.size > kMaxContainerBytes)
    {
        inspected.status = Status::incompatible;
        return inspected;
    }

    Track result = inspected;
    if (format == media::Format::wav)
    {
        result.status = waveFormat(path, result);
        if (result.status == Status::available)
            result.status = media::probe(path, format, result);
    }
    else
        result.status = media::probe(path, format, result);
    Track current;
    current.status = media::stamp(path, current);
    if (current.status == Status::available && sameSource(inspected, current))
        return result;

    inspected.status = current.status == Status::available ? Status::changed : current.status;
    return inspected;
}
} // namespace dj::library
