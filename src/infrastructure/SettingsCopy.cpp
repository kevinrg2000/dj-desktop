#include "infrastructure/SettingsCopy.h"

#include "domain/DeckColours.h"
#include "infrastructure/CopyMarks.h"
#include "infrastructure/PrivateDirectory.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <stdexcept>
#include <string_view>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <stdio.h>
#endif

namespace dj::io
{
namespace
{
namespace fs = std::filesystem;
struct Preference
{
    const char *filename;
    std::array<std::string_view, 4> values{};

    auto accepts(std::string_view text) const -> bool
    {
        if (filename == std::string_view{appearance::kDeckColoursFilename})
            return appearance::decodeDeckColours(text).has_value();
        return !text.empty() && std::ranges::find(values, text) != values.end();
    }
};
constexpr std::array kPreferences{Preference{"deck-layout-v1.txt", {"basic", "pads", "full"}},
                                  Preference{appearance::kDeckColoursFilename},
                                  Preference{"analysis-source-v1.txt", {"desktop", "file"}},
                                  Preference{"wave-v1.txt", {"00", "01", "10", "11"}},
                                  Preference{"eq-v1.txt", {"classic", "adaptive", {}}},
                                  Preference{"crossfader-v1.txt", {"linear", "power", "cut"}}};

auto present(const fs::path &file) -> bool
{
    const auto status = fs::symlink_status(file);
    if (status.type() == fs::file_type::not_found)
        return false;
    if (!fs::is_regular_file(status) || fs::hard_link_count(file) != 1)
        throw std::runtime_error("Las preferencias deben ser archivos normales sin enlaces.");
    return true;
}

void copyPreference(const Preference &preference, const fs::path &source, const fs::path &target)
{
    std::ifstream input(source, std::ios::binary);
    std::array<char, 9> buffer{};
    input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    const std::string_view text(buffer.data(), static_cast<std::size_t>(input.gcount()));
    if (!input.eof() || input.bad() || !preference.accepts(text))
        throw std::runtime_error("Una preferencia está dañada o tiene un formato desconocido.");
    std::ofstream output(target, std::ios::binary);
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
    output.close();
    if (!output)
        throw std::runtime_error("No se pudieron guardar las preferencias. Comprueba el espacio.");
}

void checkFolder(const fs::path &directory)
{
    const auto absolute = fs::absolute(directory);
    auto current = absolute.root_path();
    for (const auto &name : absolute.relative_path())
    {
        current /= name;
        if (!fs::is_directory(fs::symlink_status(current)))
            throw std::runtime_error("Elige carpetas locales sin enlaces en la ruta.");
    }
}

void checkPaths(const fs::path &source, const fs::path &target)
{
    checkFolder(source);
    checkFolder(target.parent_path());
    if (target.filename().empty() || fs::symlink_status(target).type() != fs::file_type::not_found)
        throw std::runtime_error("Elige una carpeta nueva para la copia.");
    auto parent = fs::canonical(target.parent_path());
    for (;;)
    {
        if (fs::equivalent(source, parent))
            throw std::runtime_error("Crea el respaldo fuera de la carpeta original.");
        if (parent == parent.root_path())
            return;
        parent = parent.parent_path();
    }
}

auto reserve(const fs::path &parent) -> fs::path
{
    const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
    for (int i = 0; i < 16; ++i)
    {
        const auto path =
            parent / (".dj-settings-" + std::to_string(unique) + "-" + std::to_string(i));
        if (privateDirectory(path))
            return path;
    }
    throw std::runtime_error("No se pudo reservar un espacio temporal para el respaldo.");
}

void checkContents(const fs::path &staging)
{
    for (const auto &entry : fs::directory_iterator(staging))
    {
        const auto name = entry.path().filename();
        const bool allowed =
            name == "marks.sqlite3" || std::ranges::any_of(kPreferences, [&](const auto &item)
                                                           { return name == item.filename; });
        if (!allowed || !present(entry.path()))
            throw std::runtime_error("No se pudo verificar la carpeta de ajustes.");
    }
}

void publish(const fs::path &staging, const fs::path &target)
{
    checkContents(staging);
#if defined(_WIN32)
    const auto success = MoveFileW(staging.c_str(), target.c_str()) != 0;
#elif defined(__APPLE__)
    const auto success = ::renamex_np(staging.c_str(), target.c_str(), RENAME_EXCL) == 0;
#else
    const auto success =
        ::renameat2(AT_FDCWD, staging.c_str(), AT_FDCWD, target.c_str(), RENAME_NOREPLACE) == 0;
#endif
    if (!success)
        throw std::runtime_error("No se pudo publicar la copia. Elige una carpeta nueva y local.");
}

void discard(const fs::path &directory)
{
    std::error_code ignored;
    for (const auto &preference : kPreferences)
        fs::remove(directory / preference.filename, ignored);
    for (const auto *name :
         {"marks.sqlite3", "marks.sqlite3-wal", "marks.sqlite3-shm", "marks.sqlite3-journal"})
        fs::remove(directory / name, ignored);
    fs::remove(directory, ignored);
}
} // namespace

void copySettings(const fs::path &sourceDirectory, const fs::path &newDirectory)
{
    const auto target = fs::absolute(newDirectory);
    checkPaths(sourceDirectory, target);
    const auto staging = reserve(target.parent_path());
    try
    {
        bool copied = false;
        for (const auto &preference : kPreferences)
        {
            const auto file = sourceDirectory / preference.filename;
            if (!present(file))
                continue;
            copyPreference(preference, file, staging / preference.filename);
            copied = true;
        }
        const auto marks = sourceDirectory / "marks.sqlite3";
        if (present(marks))
            copyMarks(marks, staging / "marks.sqlite3");
        else if (present(sourceDirectory / "marks.sqlite3-wal") ||
                 present(sourceDirectory / "marks.sqlite3-shm") ||
                 present(sourceDirectory / "marks.sqlite3-journal"))
            throw std::runtime_error("Falta el archivo principal de las marcas.");
        else if (!copied)
            throw std::runtime_error("La carpeta no tiene ajustes portátiles ni marcas.");
        publish(staging, target);
    }
    catch (...)
    {
        discard(staging);
        throw;
    }
}
} // namespace dj::io
