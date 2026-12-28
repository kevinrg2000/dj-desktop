#pragma once

#include <filesystem>

namespace dj::io
{
// newFile must be absent in a private staging directory owned by the caller.
void copyMarks(const std::filesystem::path &source, const std::filesystem::path &newFile);
} // namespace dj::io
