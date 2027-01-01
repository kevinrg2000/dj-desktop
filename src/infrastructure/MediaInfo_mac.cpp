#include "MacAudioInput.h"
#include "MediaInfo.h"
#include "ProtectedAudio.h"

#include "audio/engine/Engine.h"

#include <AudioToolbox/AudioToolbox.h>
#include <CoreFoundation/CoreFoundation.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <fcntl.h>
#include <memory>
#include <sys/attr.h>
#include <sys/stat.h>
#include <unistd.h>
#include <uuid/uuid.h>

namespace dj::library::media
{
namespace
{
constexpr std::int64_t kNanosecondsPerSecond = 1'000'000'000;
constexpr std::int64_t kReadBudgetBytes = 8 * 1024 * 1024;

auto fileError(int error) -> Status
{
    return error == ENOENT || error == ENOTDIR ? Status::missing : Status::denied;
}

auto modifiedNs(const timespec &value) -> std::int64_t
{
    // Keep full precision for supported filesystem dates and avoid signed overflow.
    constexpr std::int64_t kMaximumSeconds = 9'223'372'035;
    const auto seconds = std::clamp<std::int64_t>(value.tv_sec, -kMaximumSeconds, kMaximumSeconds);
    return seconds * kNanosecondsPerSecond + value.tv_nsec;
}

auto volumeUuid(const std::filesystem::path &path, dev_t device) -> std::string
{
    struct attrlist request{};
    request.bitmapcount = ATTR_BIT_MAP_COUNT;
    request.commonattr = ATTR_CMN_DEVID;
    request.volattr = ATTR_VOL_INFO | ATTR_VOL_UUID;
    struct
    {
        std::uint32_t length;
        dev_t device;
        uuid_t uuid;
    } attributes{};
    // Match the device from lstat in case the path moved to another volume.
    if (getattrlist(path.c_str(), &request, &attributes, sizeof(attributes),
                    FSOPT_NOFOLLOW | FSOPT_REPORT_FULLSIZE) != 0 ||
        attributes.length != sizeof(attributes) || attributes.device != device ||
        uuid_is_null(attributes.uuid) != 0)
        return {};
    constexpr std::size_t kUuidTextSize = 37;
    std::array<char, kUuidTextSize> uuid{};
    uuid_unparse_lower(attributes.uuid, uuid.data());
    return uuid.data();
}

template <typename T> auto property(AudioFileID file, AudioFilePropertyID key, T &value) -> bool
{
    UInt32 size = sizeof(T);
    return AudioFileGetProperty(file, key, &size, &value) == noErr && size == sizeof(T);
}

auto typeHint(Format format) -> AudioFileTypeID
{
    switch (format)
    {
    case Format::wav:
        return kAudioFileWAVEType;
    case Format::mp3:
        return kAudioFileMP3Type;
    case Format::m4a:
        return kAudioFileM4AType;
    case Format::flac:
        return kAudioFileFLACType;
    case Format::unknown:
        return 0;
    }
    return 0;
}

auto supportedFormat(Format format, AudioFileTypeID container,
                     const AudioStreamBasicDescription &description) -> bool
{
    const bool mp3At32kHz = format == Format::mp3 && description.mSampleRate == 32000.0;
    if ((!mp3At32kHz && description.mSampleRate != 44100.0 && description.mSampleRate != 48000.0) ||
        (description.mChannelsPerFrame != 1 && description.mChannelsPerFrame != 2))
        return false;
    if (format == Format::mp3)
        return container == kAudioFileMP3Type && description.mFormatID == kAudioFormatMPEGLayer3;
    if (format == Format::flac)
        return container == kAudioFileFLACType && description.mFormatID == kAudioFormatFLAC;
    if (format != Format::m4a ||
        (container != kAudioFileM4AType && container != kAudioFileMPEG4Type))
        return false;
    constexpr std::array codecs{kAudioFormatAppleLossless,    kAudioFormatMPEG4AAC,
                                kAudioFormatMPEG4AAC_HE,      kAudioFormatMPEG4AAC_HE_V2,
                                kAudioFormatMPEG4AAC_LD,      kAudioFormatMPEG4AAC_ELD,
                                kAudioFormatMPEG4AAC_ELD_SBR, kAudioFormatMPEG4AAC_ELD_V2};
    return std::ranges::find(codecs, description.mFormatID) != codecs.end();
}

auto duration(AudioFileID file, Format format, double rate) -> double
{
    AudioFilePacketTableInfo table{};
    if (format == Format::m4a && property(file, kAudioFilePropertyPacketTableInfo, table) &&
        table.mNumberValidFrames > 0)
        return static_cast<double>(table.mNumberValidFrames) / rate;
    Float64 estimate{};
    return property(file, kAudioFilePropertyEstimatedDuration, estimate) ? estimate : 0;
}

auto field(CFDictionaryRef dictionary, CFStringRef key) -> std::string
{
    const auto value = CFDictionaryGetValue(dictionary, key);
    if (!value || CFGetTypeID(value) != CFStringGetTypeID())
        return {};
    const auto string = static_cast<CFStringRef>(value);
    constexpr CFIndex kMaxTagUnits = 256;
    const auto length = CFStringGetLength(string);
    if (length == 0 || length > kMaxTagUnits)
        return {};
    std::array<UInt8, kMaxTagUnits * 4> bytes{};
    CFIndex size{};
    if (CFStringGetBytes(string, CFRangeMake(0, length), kCFStringEncodingUTF8, 0, false,
                         bytes.data(), static_cast<CFIndex>(bytes.size()), &size) != length)
        return {};
    return text(std::u8string(bytes.begin(), bytes.begin() + size));
}

void tags(AudioFileID file, Track &track)
{
    CFDictionaryRef values{};
    const auto hasTags = property(file, kAudioFilePropertyInfoDictionary, values);
    const std::unique_ptr<std::remove_pointer_t<CFDictionaryRef>, decltype(&CFRelease)> dictionary(
        values, CFRelease);
    if (!hasTags || !dictionary)
        return;
    if (auto title = field(dictionary.get(), CFSTR(kAFInfoDictionary_Title)); !title.empty())
        track.title = std::move(title);
    track.artist = field(dictionary.get(), CFSTR(kAFInfoDictionary_Artist));
    track.album = field(dictionary.get(), CFSTR(kAFInfoDictionary_Album));
    track.genre = field(dictionary.get(), CFSTR(kAFInfoDictionary_Genre));
}

auto readStamp(const std::filesystem::path &path, Track &track, std::string *legacy) -> Status
{
    struct stat info{};
    if (lstat(path.c_str(), &info) != 0)
        return fileError(errno);
    if (!S_ISREG(info.st_mode))
        return Status::incompatible;
    if (access(path.c_str(), R_OK) != 0)
        return fileError(errno);
    const auto uuid = volumeUuid(path, info.st_dev);
    const auto volume = uuid.empty() ? std::to_string(info.st_dev) : "mac1:" + uuid;
    const auto suffix =
        ":" + std::to_string(info.st_ino) + ":" + std::to_string(modifiedNs(info.st_birthtimespec));
    track.identity = volume + suffix;
    if (legacy && info.st_dev > 0)
        *legacy = std::to_string(info.st_dev) + suffix;
    track.size = info.st_size;
    track.modified = modifiedNs(info.st_mtimespec);
    return Status::available;
}

} // namespace

auto stamp(const std::filesystem::path &path, Track &track) -> Status
{
    return readStamp(path, track, nullptr);
}

auto previousMountKey(const Track &source) -> std::optional<Track>
{
    // Uncatalogued marks have no path history. Require the entire old mount key.
    if (!source.identity.starts_with("mac1:") || source.path.empty() ||
        source.path.find('\0') != std::string::npos)
        return {};
    const std::filesystem::path path(std::u8string(source.path.begin(), source.path.end()));
    Track previous;
    std::string legacy;
    if (!path.is_absolute() || readStamp(path, previous, &legacy) != Status::available ||
        !sameSource(source, previous) || legacy.empty())
        return {};
    previous.path = source.path;
    previous.identity = std::move(legacy);
    return previous;
}

auto probe(const std::filesystem::path &path, Format format, Track &track) -> Status
{
    io::MacAudioInput input(path, O_NOFOLLOW, kReadBudgetBytes);
    if (input.fd < 0)
        return fileError(errno);
    struct stat info{};
    if (fstat(input.fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size != track.size)
        return Status::changed;
    input.size = info.st_size;
    const auto flacFrames = format == Format::flac ? io::declaredFlacFrames(input) : 0;
    if (format == Format::flac && flacFrames == 0)
        return Status::incompatible;
    AudioFileID opened{};
    const auto status = input.openAudioFile(typeHint(format), opened);
    const std::unique_ptr<std::remove_pointer_t<AudioFileID>, decltype(&AudioFileClose)> file(
        opened, AudioFileClose);
    if (format == Format::wav)
    {
        // The shared WAV parser has already validated the audio layout and length.
        if (status == noErr && file)
            tags(file.get(), track);
        return Status::available;
    }
    AudioFileTypeID container{};
    AudioStreamBasicDescription description{};
    if (status != noErr || !file ||
        !property(file.get(), kAudioFilePropertyFileFormat, container) ||
        !property(file.get(), kAudioFilePropertyDataFormat, description))
        return Status::incompatible;
    if (io::protectedAudio(description.mFormatID))
        return Status::protectedContent;
    if (!supportedFormat(format, container, description))
        return Status::incompatible;

    const auto seconds = format == Format::flac
                             ? static_cast<double>(flacFrames) / description.mSampleRate
                             : duration(file.get(), format, description.mSampleRate);
    // Match the PCM rate returned by the Mac decoder without changing duration.
    const auto decodedRate = description.mSampleRate == 32000.0 ? 48000.0 : description.mSampleRate;
    if (!std::isfinite(seconds) || seconds <= 0 ||
        seconds * decodedRate > static_cast<double>(audio::kMaxTrackFrames))
        return Status::incompatible;
    track.rate = decodedRate;
    track.seconds = seconds;
    tags(file.get(), track);
    return Status::available;
}
} // namespace dj::library::media
