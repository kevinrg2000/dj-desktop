#include "MediaInfo.h"
#include "ProtectedAudio.h"

#include "audio/engine/Engine.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace dj::library::media
{
namespace
{
using Microsoft::WRL::ComPtr;
constexpr auto kAudioStream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
constexpr auto kMediaSource = static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE);
constexpr auto kTicksPerSecond = 10'000'000LL;

auto fileError(DWORD code) -> Status
{
    return code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND || code == ERROR_NOT_READY
               ? Status::missing
               : Status::denied;
}

auto value(DWORD high, DWORD low) -> std::uint64_t
{
    return (static_cast<std::uint64_t>(high) << 32U) | low;
}

auto modifiedNs(const FILETIME &time) -> std::int64_t
{
    constexpr auto kUnixEpochTicks = 116'444'736'000'000'000ULL;
    constexpr auto kMaximumOffset =
        static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max() / 100);
    const auto windowsTime = value(time.dwHighDateTime, time.dwLowDateTime);
    const auto positive = windowsTime >= kUnixEpochTicks;
    const auto absolute = positive ? windowsTime - kUnixEpochTicks : kUnixEpochTicks - windowsTime;
    const auto truncated = static_cast<std::int64_t>(std::min(kMaximumOffset, absolute)) * 100;
    return positive ? truncated : -truncated;
}

class LocalFile
{
  public:
    explicit LocalFile(const std::filesystem::path &path)
        : file(CreateFileW(path.c_str(), FILE_READ_DATA | FILE_READ_ATTRIBUTES,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS,
                           nullptr))
    {
    }
    ~LocalFile()
    {
        if (file != INVALID_HANDLE_VALUE)
            CloseHandle(file);
    }
    LocalFile(const LocalFile &) = delete;
    auto operator=(const LocalFile &) -> LocalFile & = delete;
    HANDLE file;
};

class MediaPlatform
{
  public:
    MediaPlatform() = default;
    ~MediaPlatform()
    {
        if (ready)
            MFShutdown();
        if (SUCCEEDED(com))
            CoUninitialize();
    }
    MediaPlatform(const MediaPlatform &) = delete;
    auto operator=(const MediaPlatform &) -> MediaPlatform & = delete;
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool ready = SUCCEEDED(com) && SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET));
};

auto nativeReader(const std::filesystem::path &path, Format format) -> ComPtr<IMFSourceReader>
{
    ComPtr<IMFByteStream> stream;
    if (FAILED(MFCreateFile(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST, MF_FILEFLAGS_NONE,
                            path.c_str(), stream.GetAddressOf())))
        return {};
    ComPtr<IMFAttributes> attributes;
    if (SUCCEEDED(stream.As(&attributes)))
    {
        const auto *type = L"audio/mp4";
        if (format == Format::mp3)
            type = L"audio/mpeg";
        if (format == Format::flac)
            type = L"audio/flac";
        if (FAILED(attributes->SetString(MF_BYTESTREAM_CONTENT_TYPE, type)))
            return {};
    }
    ComPtr<IMFSourceReader> reader;
    if (FAILED(MFCreateSourceReaderFromByteStream(stream.Get(), nullptr, reader.GetAddressOf())))
        return {};
    return reader;
}

auto rateOf(IMFSourceReader &reader, Format format) -> UINT32
{
    ComPtr<IMFMediaType> type;
    if (FAILED(reader.GetNativeMediaType(kAudioStream, 0, type.GetAddressOf())))
        return 0;
    GUID major{}, subtype{};
    UINT32 channels{}, rate{};
    if (FAILED(type->GetGUID(MF_MT_MAJOR_TYPE, &major)) || major != MFMediaType_Audio ||
        FAILED(type->GetGUID(MF_MT_SUBTYPE, &subtype)) ||
        FAILED(type->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels)) ||
        FAILED(type->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate)))
        return 0;
    auto expected = MFAudioFormat_AAC;
    if (format == Format::mp3)
        expected = MFAudioFormat_MP3;
    if (format == Format::flac)
        expected = MFAudioFormat_FLAC;
    return subtype == expected && (channels == 1 || channels == 2) &&
                   (rate == 44100 || rate == 48000)
               ? rate
               : 0;
}

auto duration(IMFSourceReader &reader) -> double
{
    PROPVARIANT time{};
    const auto result = reader.GetPresentationAttribute(kMediaSource, MF_PD_DURATION, &time);
    double seconds{};
    if (SUCCEEDED(result))
    {
        if (time.vt == VT_UI8)
            seconds = static_cast<double>(time.uhVal.QuadPart) / kTicksPerSecond;
        if (time.vt == VT_I8)
            seconds = static_cast<double>(time.hVal.QuadPart) / kTicksPerSecond;
    }
    PropVariantClear(&time);
    return seconds;
}
} // namespace

auto stamp(const std::filesystem::path &path, Track &track) -> Status
{
    const auto drive = path.root_name().native();
    if (drive.size() != 2 || drive[1] != L':' ||
        GetDriveTypeW(path.root_path().c_str()) == DRIVE_REMOTE)
        return Status::denied;
    const LocalFile local(path);
    if (local.file == INVALID_HANDLE_VALUE)
        return fileError(GetLastError());
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(local.file, &info))
        return fileError(GetLastError());
    constexpr DWORD kUnsupported = FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT;
    if ((info.dwFileAttributes & kUnsupported) != 0 || GetFileType(local.file) != FILE_TYPE_DISK)
        return Status::incompatible;
    const auto size = value(info.nFileSizeHigh, info.nFileSizeLow);
    if (size > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
        return Status::incompatible;
    track.identity = std::to_string(info.dwVolumeSerialNumber) + ":" +
                     std::to_string(value(info.nFileIndexHigh, info.nFileIndexLow)) + ":" +
                     std::to_string(value(info.ftCreationTime.dwHighDateTime,
                                          info.ftCreationTime.dwLowDateTime));
    track.size = static_cast<std::int64_t>(size);
    track.modified = modifiedNs(info.ftLastWriteTime);
    return Status::available;
}

auto probe(const std::filesystem::path &path, Format format, Track &track) -> Status
{
    if (format == Format::wav)
        return Status::available; // The common WAV probe populated exact duration and rate.
    const MediaPlatform platform;
    if (!platform.ready)
        return Status::incompatible;
    auto reader = nativeReader(path, format);
    if (!reader)
        return Status::incompatible;
    if (io::protectedAudio(*reader.Get()))
        return Status::protectedContent;
    const auto rate = rateOf(*reader.Get(), format);
    if (rate == 0)
        return Status::incompatible;
    const auto seconds = duration(*reader.Get());
    if (!std::isfinite(seconds) || seconds < 0 || (format == Format::flac && seconds == 0) ||
        seconds * rate > static_cast<double>(audio::kMaxTrackFrames))
        return Status::incompatible;
    track.rate = rate;
    track.seconds = seconds;
    return Status::available;
}
} // namespace dj::library::media
