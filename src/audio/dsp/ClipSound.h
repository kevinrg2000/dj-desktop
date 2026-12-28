#pragma once

#include "audio/engine/Engine.h"

namespace dj::clips
{
enum class Drum
{
    kick,
    snare,
    hat,
    count
};
struct Hit
{
    Drum drum{};
    int tone{50}, decay{40};
};

// Offline only. Render a single user-triggered sound, never a pattern.
auto percussion(Hit, std::size_t frames) -> std::unique_ptr<audio::Track>;
void softenEdges(audio::Track &);
} // namespace dj::clips
