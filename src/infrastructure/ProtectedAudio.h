#pragma once

#if defined(__APPLE__)
#include <AudioToolbox/AudioToolbox.h>
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <mfidl.h>
#include <mfreadwrite.h>
#endif

namespace dj::io
{
// A generic open/codec failure is insufficient evidence of protection.
#if defined(__APPLE__)
inline auto protectedAudio(AudioFormatID format) noexcept -> bool
{
    UInt32 encrypted{};
    UInt32 size = sizeof(encrypted);
    return AudioFormatGetProperty(kAudioFormatProperty_FormatIsEncrypted, sizeof(format), &format,
                                  &size, &encrypted) == noErr &&
           size == sizeof(encrypted) && encrypted != 0;
}
#elif defined(_WIN32)
inline auto protectedAudio(IMFSourceReader &reader) noexcept -> bool
{
    PROPVARIANT attribute{};
    constexpr auto stream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
    const auto status = reader.GetPresentationAttribute(stream, MF_SD_PROTECTED, &attribute);
    const auto protectedStream =
        SUCCEEDED(status) && attribute.vt == VT_UI4 && attribute.ulVal != 0;
    PropVariantClear(&attribute);
    return protectedStream;
}
#endif
} // namespace dj::io
