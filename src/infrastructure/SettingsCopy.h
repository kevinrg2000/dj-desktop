#pragma once
#include <filesystem>

namespace dj::io
{
// Copy only portable settings and track marks. Never merge with an existing profile.
void copySettings(const std::filesystem::path &sourceDirectory,
                  const std::filesystem::path &newDirectory);
} // namespace dj::io
