#pragma once

#include "audio/engine/PluginExchange.h"

#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace dj::plugins
{
constexpr int kSharedDescriptor = 3;
inline auto mapExchange(int descriptor) noexcept -> audio::PluginExchange *
{
    constexpr auto bytes = sizeof(audio::PluginExchange);
    struct stat info{};
    if (descriptor < 0 || fstat(descriptor, &info) || info.st_size < static_cast<off_t>(bytes))
        return nullptr;
    auto *data = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, descriptor, 0);
    return data == MAP_FAILED ? nullptr : static_cast<audio::PluginExchange *>(data);
}
} // namespace dj::plugins
