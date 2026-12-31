#include "NativeReader.h"
#include "ProtectedAudio.h"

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
#include <cstdint>
#include <cstring>
#include <span>
#include <utility>

namespace dj::io
{
namespace
{
using Microsoft::WRL::ComPtr;

constexpr DWORD kAudioStream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
constexpr DWORD kAllStreams = static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS);
constexpr DWORD kDiscontinuityFlags = MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_NEWSTREAM |
                                      MF_SOURCE_READERF_NATIVEMEDIATYPECHANGED |
                                      MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED |
                                      MF_SOURCE_READERF_STREAMTICK;

class MediaFoundation
{
  public:
    MediaFoundation() = default;
    ~MediaFoundation()
    {
        if (started)
            MFShutdown();
        if (SUCCEEDED(com))
            CoUninitialize();
    }
    MediaFoundation(const MediaFoundation &) = delete;
    auto operator=(const MediaFoundation &) -> MediaFoundation & = delete;

    [[nodiscard]] auto ready() const noexcept -> bool { return started; }

  private:
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool started = SUCCEEDED(com) && SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET));
};

class LockedBuffer
{
  public:
    explicit LockedBuffer(IMFMediaBuffer &value)
        : buffer(value), locked(SUCCEEDED(buffer.Lock(&data, nullptr, &bytes)))
    {
    }
    ~LockedBuffer()
    {
        if (locked)
            buffer.Unlock();
    }
    LockedBuffer(const LockedBuffer &) = delete;
    auto operator=(const LockedBuffer &) -> LockedBuffer & = delete;

    [[nodiscard]] auto view() const noexcept -> std::span<const BYTE>
    {
        return locked && data ? std::span<const BYTE>{data, bytes} : std::span<const BYTE>{};
    }

  private:
    IMFMediaBuffer &buffer;
    BYTE *data{};
    DWORD bytes{};
    const bool locked;
};

struct Layout
{
    UINT32 rate{}, channels{}, bits{};
    bool floatingPoint{};

    [[nodiscard]] auto frameSize() const noexcept -> std::size_t { return channels * (bits / 8U); }
};

auto acceptsInput(IMFSourceReader &reader, TrackFormat format, UINT32 &sourceBits) -> bool
{
    ComPtr<IMFMediaType> type;
    GUID major{}, subtype{};
    if (FAILED(reader.GetNativeMediaType(kAudioStream, 0, type.GetAddressOf())) ||
        FAILED(type->GetGUID(MF_MT_MAJOR_TYPE, &major)) || major != MFMediaType_Audio ||
        FAILED(type->GetGUID(MF_MT_SUBTYPE, &subtype)))
        return false;
    if (format == TrackFormat::mp3)
        return subtype == MFAudioFormat_MP3;
    if (format == TrackFormat::flac)
    {
        if (subtype != MFAudioFormat_FLAC)
            return false;
        if (FAILED(type->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &sourceBits)))
            sourceBits = 0;
        return true;
    }
    return format == TrackFormat::m4a && subtype == MFAudioFormat_AAC;
}

auto negotiatedLayout(IMFSourceReader &reader, bool floatingPoint, UINT32 bits, Layout &output)
    -> bool
{
    const auto &subtype = floatingPoint ? MFAudioFormat_Float : MFAudioFormat_PCM;
    ComPtr<IMFMediaType> requested;
    if (FAILED(MFCreateMediaType(requested.GetAddressOf())) ||
        FAILED(requested->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio)) ||
        FAILED(requested->SetGUID(MF_MT_SUBTYPE, subtype)) ||
        FAILED(requested->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, bits)) ||
        FAILED(reader.SetCurrentMediaType(kAudioStream, nullptr, requested.Get())))
        return false;

    ComPtr<IMFMediaType> actual;
    GUID outputType{}, actualSubtype{};
    UINT32 actualBits{}, align{};
    Layout candidate;
    candidate.floatingPoint = floatingPoint;
    candidate.bits = bits;
    if (FAILED(reader.GetCurrentMediaType(kAudioStream, actual.GetAddressOf())) ||
        FAILED(actual->GetGUID(MF_MT_MAJOR_TYPE, &outputType)) || outputType != MFMediaType_Audio ||
        FAILED(actual->GetGUID(MF_MT_SUBTYPE, &actualSubtype)) || actualSubtype != subtype ||
        FAILED(actual->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &actualBits)) || actualBits != bits ||
        FAILED(actual->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &candidate.rate)) ||
        (candidate.rate != 44100 && candidate.rate != 48000) ||
        FAILED(actual->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &candidate.channels)) ||
        (candidate.channels != 1 && candidate.channels != 2) ||
        FAILED(actual->GetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, &align)) ||
        align != candidate.frameSize())
        return false;
    output = candidate;
    return true;
}

auto prepareLayout(IMFSourceReader &reader, TrackFormat format, UINT32 sourceBits, Layout &layout)
    -> bool
{
    if (negotiatedLayout(reader, true, 32, layout))
        return true;
    if (format != TrackFormat::flac)
        return negotiatedLayout(reader, false, 16, layout);
    // Keep the source precision when the native FLAC decoder only offers integer PCM.
    for (const auto bits : {16U, 24U, 32U})
    {
        if ((sourceBits != 0 ? bits >= sourceBits : bits == 32U) &&
            negotiatedLayout(reader, false, bits, layout))
            return true;
    }
    return false;
}

auto readValue(std::span<const BYTE> data, bool floatingPoint) noexcept -> float
{
    if (floatingPoint)
    {
        float value{};
        std::memcpy(&value, data.data(), sizeof value);
        return value;
    }
    if (data.size() == sizeof(std::int16_t))
    {
        std::int16_t value{};
        std::memcpy(&value, data.data(), sizeof value);
        return static_cast<float>(value) / 32768.0F;
    }
    if (data.size() == 3)
    {
        const auto value = static_cast<std::int32_t>(data[0]) |
                           (static_cast<std::int32_t>(data[1]) << 8U) |
                           (static_cast<std::int32_t>(data[2]) << 16U);
        const auto signedValue = value >= 0x800000 ? value - 0x1000000 : value;
        return static_cast<float>(signedValue) / 8388608.0F;
    }
    std::int32_t value{};
    std::memcpy(&value, data.data(), sizeof value);
    return static_cast<float>(value) / 2147483648.0F;
}

void reserveFrames(audio::Track &track, std::size_t frames)
{
    if (const auto capacity = track.left.capacity(); capacity < frames)
    {
        const auto next =
            std::min(audio::kMaxTrackFrames, std::max(frames, capacity + capacity / 2));
        track.left.reserve(next);
        track.right.reserve(next);
    }
}

auto appendSample(IMFSample &sample, const Layout &layout, audio::Track &track,
                  const Cancelled &cancelled) -> ReadError
{
    const auto frameSize = layout.frameSize();
    DWORD total{};
    if (FAILED(sample.GetTotalLength(&total)) || total == 0 || total % frameSize != 0)
        return ReadError::damaged;
    const auto frames = total / frameSize;
    if (frames > audio::kMaxTrackFrames - track.left.size())
        return ReadError::tooLong;

    ComPtr<IMFMediaBuffer> contiguous;
    if (FAILED(sample.ConvertToContiguousBuffer(contiguous.GetAddressOf())))
        return ReadError::damaged;
    const LockedBuffer locked(*contiguous.Get());
    const auto bytes = locked.view();
    if (bytes.size() != total)
        return ReadError::damaged;

    reserveFrames(track, track.left.size() + frames);
    const auto channelSize = frameSize / layout.channels;
    constexpr std::size_t kCancelInterval = 4096;
    for (std::size_t frame = 0; frame < frames; ++frame)
    {
        if (frame % kCancelInterval == 0 && cancelled())
            return ReadError::cancelled;
        const auto stereo = bytes.subspan(frame * frameSize, frameSize);
        const auto left = readValue(stereo.first(channelSize), layout.floatingPoint);
        const auto right =
            layout.channels == 2 ? readValue(stereo.last(channelSize), layout.floatingPoint) : left;
        if (!std::isfinite(left) || !std::isfinite(right))
            return ReadError::damaged;
        track.left.push_back(std::clamp(left, -1.0F, 1.0F));
        track.right.push_back(std::clamp(right, -1.0F, 1.0F));
    }
    return ReadError::none;
}

auto decode(IMFSourceReader &reader, TrackFormat format, const Cancelled &cancelled) -> DecodeResult
{
    if (protectedAudio(reader))
        return {ReadError::protectedContent};
    UINT32 sourceBits{};
    if (!acceptsInput(reader, format, sourceBits))
        return {ReadError::unsupported};

    Layout layout;
    if (!prepareLayout(reader, format, sourceBits, layout))
        return {ReadError::unsupported};

    auto track = std::make_unique<audio::Track>();
    track->sampleRateHz = layout.rate;
    unsigned emptyReads{};
    for (;;)
    {
        if (cancelled())
            return {ReadError::cancelled};
        DWORD flags{};
        ComPtr<IMFSample> sample;
        if (FAILED(reader.ReadSample(kAudioStream, 0, nullptr, &flags, nullptr,
                                     sample.GetAddressOf())) ||
            (flags & kDiscontinuityFlags) != 0)
            return {ReadError::damaged};
        if (sample)
        {
            if (const auto error = appendSample(*sample.Get(), layout, *track, cancelled);
                error != ReadError::none)
                return {error};
            emptyReads = 0;
        }
        if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0)
            break;
        if (!sample && ++emptyReads > 128)
            return {ReadError::damaged};
    }

    if (cancelled())
        return {ReadError::cancelled};
    if (track->left.empty())
        return {ReadError::damaged};
    return {ReadError::none, std::move(track), sourceBits, layout.channels, format};
}
} // namespace

auto readNative(const std::filesystem::path &path, TrackFormat format, const Cancelled &cancelled)
    -> DecodeResult
{
    if (cancelled())
        return {ReadError::cancelled};
    if (format != TrackFormat::mp3 && format != TrackFormat::m4a && format != TrackFormat::flac)
        return {ReadError::unsupported};
    const MediaFoundation platform;
    if (!platform.ready())
        return {ReadError::unsupported};

    // Supply the reader a local, read-only byte stream. No URL resolver or network source.
    ComPtr<IMFByteStream> stream;
    if (FAILED(MFCreateFile(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST, MF_FILEFLAGS_NONE,
                            path.c_str(), stream.GetAddressOf())))
        return {ReadError::unavailable};

    ComPtr<IMFAttributes> streamAttributes;
    if (SUCCEEDED(stream.As(&streamAttributes)))
    {
        const auto *mediaType = L"audio/mp4";
        if (format == TrackFormat::mp3)
            mediaType = L"audio/mpeg";
        if (format == TrackFormat::flac)
            mediaType = L"audio/flac";
        if (FAILED(streamAttributes->SetString(MF_BYTESTREAM_CONTENT_TYPE, mediaType)))
            return {ReadError::unsupported};
    }

    ComPtr<IMFSourceReader> reader;
    if (FAILED(MFCreateSourceReaderFromByteStream(stream.Get(), nullptr, reader.GetAddressOf())))
        return {ReadError::unsupported};
    if (FAILED(reader->SetStreamSelection(kAllStreams, FALSE)) ||
        FAILED(reader->SetStreamSelection(kAudioStream, TRUE)))
        return {ReadError::unsupported};
    return decode(*reader.Get(), format, cancelled);
}
} // namespace dj::io
