#pragma once

#include "audio/engine/PluginExchange.h"

#include <string>
#include <sys/types.h>

namespace dj::app
{
// Construct before Engine, destroy after the device and Engine have stopped.
class PluginProcess final
{
  public:
    PluginProcess();
    ~PluginProcess();
    PluginProcess(const PluginProcess &) = delete;
    auto operator=(const PluginProcess &) -> PluginProcess & = delete;
    auto exchange() const noexcept -> audio::PluginExchange * { return link; }
    auto open(const std::string &executable, const std::string &argument) -> bool;
    auto poll() -> bool;
    auto running() const noexcept -> bool { return child > 0; }

  private:
    int descriptor{-1};
    audio::PluginExchange *link{};
    pid_t child{};
};
} // namespace dj::app
