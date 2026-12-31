#include "Mp3Boundary.h"
#include "NativeReader.h"

#include <fstream>
#include <string>

namespace dj::io
{
namespace
{
auto extensionOf(const std::filesystem::path &path) -> std::string
{
    const auto extension = path.extension().u8string();
    std::string result;
    for (const auto c : extension)
    {
        if (c > 127)
            return {};
        result += static_cast<char>(c >= u8'A' && c <= u8'Z' ? c + (u8'a' - u8'A') : c);
    }
    return result;
}
} // namespace

auto readTrack(const std::filesystem::path &path, const Cancelled &cancelled) -> DecodeResult
{
    try
    {
        if (cancelled())
            return {ReadError::cancelled};
        if (path.empty())
            return {ReadError::unavailable};
        const auto extension = extensionOf(path);
        if (extension == ".wav")
            return readWav(path, cancelled);
        if (extension != ".mp3" && extension != ".m4a" && extension != ".flac")
            return {ReadError::unsupported};
        std::error_code error;
        if (!std::filesystem::is_regular_file(path, error))
            return {ReadError::unavailable};
        const auto bytes = std::filesystem::file_size(path, error);
        if (error)
            return {ReadError::unavailable};
        if (bytes < 8)
            return {ReadError::damaged};
        constexpr std::uintmax_t kMaxContainerBytes = 512ULL * 1024 * 1024;
        if (bytes > kMaxContainerBytes)
            return {ReadError::tooLong};
        if (extension == ".mp3")
        {
            std::ifstream input(path, std::ios::binary);
            if (!input)
                return {ReadError::unavailable};
            if (const auto check = checkMp3Boundary(input, cancelled); check != ReadError::none)
                return {check};
        }
        if (extension == ".flac")
            return readNative(path, TrackFormat::flac, cancelled);
        const auto format = extension == ".mp3" ? TrackFormat::mp3 : TrackFormat::m4a;
        return readNative(path, format, cancelled);
    }
    catch (const std::bad_alloc &)
    {
        return {ReadError::outOfMemory};
    }
    catch (const std::filesystem::filesystem_error &)
    {
        return {ReadError::unavailable};
    }
}
} // namespace dj::io
