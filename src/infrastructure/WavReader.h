#pragma once
#include "audio/engine/Engine.h"
#include <filesystem>
#include <functional>
#include <istream>
#include <memory>

namespace dj::wave
{
class Waveform;
}

namespace dj::library
{
struct Track;
}

namespace dj::io
{
enum class ReadError
{
    none,
    unavailable,
    damaged,
    unsupported,
    tooLong,
    cancelled,
    outOfMemory,
    changed,
    protectedContent
};
enum class TrackFormat
{
    wav,
    wavFloat,
    mp3,
    m4a,
    flac
};
struct DecodeResult
{
    ReadError error{};
    std::unique_ptr<audio::Track> track{};
    unsigned bits{};
    unsigned channels{};
    TrackFormat format{TrackFormat::wav};
    std::shared_ptr<const wave::Waveform> waveform{};
    std::shared_ptr<const library::Track> source{};
};
struct WavInfo
{
    ReadError error{};
    double rate{};
    std::size_t frames{};
};
auto probeWav(std::istream &stream) -> WavInfo;
using Cancelled = std::function<bool()>;
auto decodeWav(std::istream &stream, const Cancelled &cancelled) -> DecodeResult;
auto readWav(const std::filesystem::path &path, const Cancelled &cancelled) -> DecodeResult;
} // namespace dj::io
