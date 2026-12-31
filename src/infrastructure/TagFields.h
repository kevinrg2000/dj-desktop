#pragma once

#include "domain/FileAnalysis.h"

#include <cstdint>
#include <span>
#include <string_view>

namespace dj::io
{
struct TagFields
{
    library::FileAnalysis data;
    void text(std::string_view key, std::string_view value);
    void object(std::string_view description, std::span<const std::uint8_t> bytes);
};
} // namespace dj::io
