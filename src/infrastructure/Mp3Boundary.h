#pragma once

#include "WavReader.h"

namespace dj::io
{
// Detect a short final frame in an identifiable MPEG-1 Layer III chain.
// Unknown layouts are left to the native decoder, not classified as damaged.
auto checkMp3Boundary(std::istream &input, const Cancelled &cancelled) -> ReadError;
} // namespace dj::io
