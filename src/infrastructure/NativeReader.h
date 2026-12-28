#pragma once
#include "WavReader.h"

namespace dj::io
{
auto readNative(const std::filesystem::path &path, TrackFormat format, const Cancelled &cancelled)
    -> DecodeResult;
auto readTrack(const std::filesystem::path &path, const Cancelled &cancelled) -> DecodeResult;
} // namespace dj::io
