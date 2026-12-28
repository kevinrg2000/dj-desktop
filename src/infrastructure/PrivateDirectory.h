#pragma once
#include <filesystem>
#include <stdexcept>

#ifndef _WIN32
#include <cerrno>
#include <sys/stat.h>
#endif

namespace dj::io
{
inline auto privateDirectory(const std::filesystem::path &path) -> bool
{
#ifdef _WIN32
    std::error_code error;
    const auto created = std::filesystem::create_directory(path, error);
    if (!error || error == std::errc::file_exists)
        return created;
#else
    if (::mkdir(path.c_str(), S_IRWXU) == 0)
        return true;
    if (errno == EEXIST)
        return false;
#endif
    throw std::runtime_error("No se pudo crear una carpeta privada para el respaldo.");
}
} // namespace dj::io
