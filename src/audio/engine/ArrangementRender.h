#pragma once

#include "Engine.h"
#include "domain/Arrangement.h"

#include <functional>
#include <memory>

namespace dj::clips
{
// Worker only. One-based inclusive bars. The loader supplies one immutable take at a time.
auto render(const Project &, int firstBar, int lastBar,
            const std::function<std::unique_ptr<audio::Track>(const Clip &)> &load,
            bool sequence = false) -> std::unique_ptr<audio::Track>;
} // namespace dj::clips
