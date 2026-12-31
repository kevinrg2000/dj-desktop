#pragma once

#include "domain/FileAnalysis.h"

#include <filesystem>

namespace dj::io
{
[[nodiscard]] auto readFileTags(const std::filesystem::path &) -> library::FileAnalysis;
}
