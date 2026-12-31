#include "MacAudioInput.h"
#include "NativeReader.h"
#include "ProtectedAudio.h"

#include <AudioToolbox/AudioToolbox.h>
#include <CoreFoundation/CoreFoundation.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <sys/stat.h>
#include <type_traits>
#include <utility>

namespace dj::io
{
namespace
{
using File =
    std::unique_ptr<std::remove_pointer_t<ExtAudioFileRef>, decltype(&ExtAudioFileDispose)>;
template <typename T>
using CFHandle = std::unique_ptr<std::remove_pointer_t<T>, decltype(&CFRelease)>;

auto fileUrl(const std::filesystem::path &path) -> CFHandle<CFURLRef>
{
    const CFHandle<CFStringRef> name{
        CFStringCreateWithFileSystemRepresentation(nullptr, path.c_str()), CFRelease};
    return {name ? CFURLCreateWithFileSystemPath(nullptr, name.get(), kCFURLPOSIXPathStyle, false)
                 : nullptr,
            CFRelease};
}

auto openError(OSStatus status) -> ReadError
{
    switch (status)
    {
    case kAudioFileFileNotFoundError:
    case kAudioFilePermissionsError:
        return ReadError::unavailable;
    case kAudioFileUnsupportedFileTypeError:
    case kAudioFileUnsupportedDataFormatError:
    case kAudioFileOperationNotSupportedError:
        return ReadError::unsupported;
    default:
        return ReadError::damaged;
    }
}

template <typename T>
auto property(ExtAudioFileRef file, ExtAudioFilePropertyID key, T &value) -> bool
{
    UInt32 size = sizeof(T);
    return ExtAudioFileGetProperty(file, key, &size, &value) == noErr && size == sizeof(T);
}

auto supportsCodec(TrackFormat format, AudioFileTypeID container, AudioFormatID codec) -> bool
{
    if (format == TrackFormat::mp3)
        return container == kAudioFileMP3Type && codec == kAudioFormatMPEGLayer3;
    if (format == TrackFormat::flac)
        return container == kAudioFileFLACType && codec == kAudioFormatFLAC;
    if (format != TrackFormat::m4a ||
        (container != kAudioFileM4AType && container != kAudioFileMPEG4Type))
        return false;

    constexpr std::array codecs{kAudioFormatAppleLossless,    kAudioFormatMPEG4AAC,
                                kAudioFormatMPEG4AAC_HE,      kAudioFormatMPEG4AAC_HE_V2,
                                kAudioFormatMPEG4AAC_LD,      kAudioFormatMPEG4AAC_ELD,
                                kAudioFormatMPEG4AAC_ELD_SBR, kAudioFormatMPEG4AAC_ELD_V2};
    return std::ranges::find(codecs, codec) != codecs.end();
}

auto configure(ExtAudioFileRef file, TrackFormat format, AudioStreamBasicDescription &source,
               AudioStreamBasicDescription &client) -> ReadError
{
    AudioFileID underlying{};
    AudioFileTypeID container{};
    UInt32 size = sizeof(container);
    if (!property(file, kExtAudioFileProperty_AudioFile, underlying) || !underlying ||
        AudioFileGetProperty(underlying, kAudioFilePropertyFileFormat, &size, &container) !=
            noErr ||
        size != sizeof(container) || !property(file, kExtAudioFileProperty_FileDataFormat, source))
        return ReadError::damaged;
    if (protectedAudio(source.mFormatID))
        return ReadError::protectedContent;
    const bool mp3At32kHz = format == TrackFormat::mp3 && source.mSampleRate == 32000.0;
    if (!supportsCodec(format, container, source.mFormatID) ||
        (!mp3At32kHz && source.mSampleRate != 44100.0 && source.mSampleRate != 48000.0) ||
        (source.mChannelsPerFrame != 1 && source.mChannelsPerFrame != 2))
        return ReadError::unsupported;

    client.mFormatID = kAudioFormatLinearPCM;
    client.mFormatFlags = kAudioFormatFlagsNativeFloatPacked;
    client.mSampleRate = mp3At32kHz ? 48000.0 : source.mSampleRate;
    client.mChannelsPerFrame = source.mChannelsPerFrame;
    client.mBitsPerChannel = 32;
    client.mFramesPerPacket = 1;
    client.mBytesPerPacket = client.mBytesPerFrame = sizeof(float) * client.mChannelsPerFrame;
    if (ExtAudioFileSetProperty(file, kExtAudioFileProperty_ClientDataFormat, sizeof(client),
                                &client) != noErr)
        return ReadError::unsupported;
    return ReadError::none;
}

// ExtAudioFile removes codec delay and end padding. The packet table, when
// present, reports valid frames after these trims. A VBR length estimate alone
// is not a reliable EOF marker.
auto validFrames(ExtAudioFileRef file) -> SInt64
{
    AudioFilePacketTableInfo table{};
    if (property(file, kExtAudioFileProperty_PacketTable, table) && table.mNumberValidFrames > 0)
        return table.mNumberValidFrames;
    return 0;
}

constexpr UInt32 kBlockFrames = 8192;
using Block = std::array<float, 2 * kBlockFrames>;

auto append(audio::Track &track, const Block &samples, UInt32 count, UInt32 channels) -> ReadError
{
    const auto previous = track.left.size();
    if (count > audio::kMaxTrackFrames - previous)
        return ReadError::tooLong;
    if (previous + count > track.left.capacity())
    {
        const auto capacity =
            std::min(audio::kMaxTrackFrames, std::max(previous * 2, previous + count));
        track.left.reserve(capacity);
        track.right.reserve(capacity);
    }
    for (std::size_t i = 0; i < count; ++i)
    {
        const auto left = samples[i * channels];
        const auto right = samples[i * channels + channels - 1];
        if (!std::isfinite(left) || !std::isfinite(right))
            return ReadError::damaged;
        track.left.push_back(std::clamp(left, -1.0F, 1.0F));
        track.right.push_back(std::clamp(right, -1.0F, 1.0F));
    }
    return ReadError::none;
}

auto readPcm(ExtAudioFileRef file, audio::Track &track, UInt32 channels, const Cancelled &cancelled)
    -> ReadError
{
    Block samples{};
    for (;;)
    {
        if (cancelled())
            return ReadError::cancelled;
        UInt32 count = kBlockFrames;
        AudioBufferList data{};
        data.mNumberBuffers = 1;
        data.mBuffers[0] = {channels, static_cast<UInt32>(sizeof(float) * count * channels),
                            samples.data()};
        const auto status = ExtAudioFileRead(file, &count, &data);
        if (cancelled())
            return ReadError::cancelled;
        if (status != noErr || count > kBlockFrames)
            return ReadError::damaged;
        if (count == 0)
            break;
        const auto &buffer = data.mBuffers[0];
        if (data.mNumberBuffers != 1 || buffer.mData != samples.data() ||
            buffer.mNumberChannels != channels ||
            buffer.mDataByteSize < sizeof(float) * count * channels)
            return ReadError::damaged;
        if (const auto error = append(track, samples, count, channels); error != ReadError::none)
            return error;
    }
    return ReadError::none;
}

auto decode(ExtAudioFileRef file, audio::Track &track, const AudioStreamBasicDescription &source,
            SInt64 flacFrames, const Cancelled &cancelled) -> ReadError
{
    auto expected = flacFrames > 0 ? flacFrames : validFrames(file);
    constexpr auto kMaxFrames = static_cast<SInt64>(audio::kMaxTrackFrames);
    if (flacFrames > kMaxFrames)
        return ReadError::tooLong;
    if (source.mSampleRate != track.sampleRateHz)
    {
        // The packet table is in source frames. The one supported conversion
        // is 32 to 48 kHz, with a lower bound rounded down for odd lengths.
        constexpr auto kMaxSourceFrames = (2 * kMaxFrames + 1) / 3;
        if (expected > kMaxSourceFrames)
            return ReadError::tooLong;
        expected += expected / 2;
    }
    const auto error = readPcm(file, track, source.mChannelsPerFrame, cancelled);
    if (error != ReadError::none)
        return error;
    const auto frames = static_cast<SInt64>(track.left.size());
    if (frames == 0 || frames < expected || (flacFrames > 0 && frames != flacFrames))
        return ReadError::damaged;
    return ReadError::none;
}

auto decodeTrack(ExtAudioFileRef file, TrackFormat format, SInt64 flacFrames,
                 const Cancelled &cancelled) -> DecodeResult
{
    AudioStreamBasicDescription source{}, client{};
    const auto result = configure(file, format, source, client);
    if (cancelled())
        return {ReadError::cancelled};
    if (result != ReadError::none)
        return {result};

    auto track = std::make_unique<audio::Track>();
    track->sampleRateHz = client.mSampleRate;
    const auto error = decode(file, *track, source, flacFrames, cancelled);
    if (error != ReadError::none)
        return {error};
    return {ReadError::none, std::move(track), 0, source.mChannelsPerFrame, format};
}

auto readFlac(const std::filesystem::path &path, const Cancelled &cancelled) -> DecodeResult
{
    MacAudioInput input(path, O_NOFOLLOW);
    struct stat info{};
    if (input.fd < 0 || fstat(input.fd, &info) != 0 || !S_ISREG(info.st_mode))
        return {ReadError::unavailable};
    input.size = info.st_size;
    const auto frames = declaredFlacFrames(input);
    if (frames == 0)
        return {ReadError::damaged};

    AudioFileID opened{};
    const auto status = input.openAudioFile(kAudioFileFLACType, opened);
    const std::unique_ptr<std::remove_pointer_t<AudioFileID>, decltype(&AudioFileClose)> underlying{
        opened, AudioFileClose};
    if (status != noErr || !underlying)
        return {openError(status)};
    ExtAudioFileRef wrapped{};
    const auto wrappedStatus = ExtAudioFileWrapAudioFileID(underlying.get(), false, &wrapped);
    const File file{wrapped, ExtAudioFileDispose};
    if (cancelled())
        return {ReadError::cancelled};
    if (wrappedStatus != noErr || !file)
        return {openError(wrappedStatus)};
    return decodeTrack(file.get(), TrackFormat::flac, frames, cancelled);
}
} // namespace

auto readNative(const std::filesystem::path &path, TrackFormat format, const Cancelled &cancelled)
    -> DecodeResult
{
    if (cancelled())
        return {ReadError::cancelled};
    if (format == TrackFormat::flac)
        return readFlac(path, cancelled);
    const auto url = fileUrl(path);
    if (!url)
        return {ReadError::unavailable};

    ExtAudioFileRef opened{};
    const auto status = ExtAudioFileOpenURL(url.get(), &opened);
    const File file{opened, ExtAudioFileDispose};
    if (cancelled())
        return {ReadError::cancelled};
    if (status != noErr || !file)
        return {openError(status)};
    return decodeTrack(file.get(), format, 0, cancelled);
}
} // namespace dj::io
