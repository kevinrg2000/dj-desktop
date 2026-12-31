#include "infrastructure/FolderImport.h"

#include <algorithm>
#include <limits>
#include <optional>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/stat.h>
#endif

namespace dj::library
{
namespace
{
namespace fs = std::filesystem;

constexpr std::size_t kBatchSize = 64;
constexpr int kEntryBudget = 256;

enum class Entry
{
    omitted,
    unavailable,
    directory,
    file,
};

auto kind(const fs::path &path) -> Entry
{
    const auto filename = path.filename().native();
    if (!filename.empty() && filename.front() == '.')
        return Entry::omitted;

    // Check each entry without following links. The native attributes also catch
    // hidden files and Windows reparse points that have ordinary-looking names.
#ifdef _WIN32
    const auto attributes = ::GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES)
        return Entry::unavailable;
    if ((attributes &
         (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE)) != 0)
        return Entry::omitted;
    return (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ? Entry::directory : Entry::file;
#else
    struct stat information{};
    if (::lstat(path.c_str(), &information) != 0)
        return Entry::unavailable;
#ifdef __APPLE__
    if ((information.st_flags & UF_HIDDEN) != 0)
        return Entry::omitted;
#endif
    if (S_ISDIR(information.st_mode))
        return Entry::directory;
    return S_ISREG(information.st_mode) ? Entry::file : Entry::omitted;
#endif
}

auto supported(const fs::path &path) -> bool
{
    auto extension = path.extension().u8string();
    std::ranges::transform(extension, extension.begin(), [](char8_t c)
                           { return c >= u8'A' && c <= u8'Z' ? c + (u8'a' - u8'A') : c; });
    return extension == u8".wav" || extension == u8".mp3" || extension == u8".m4a" ||
           extension == u8".flac";
}

auto absolutePath(const std::string &utf8) -> std::optional<fs::path>
{
    if (utf8.empty() || utf8.find('\0') != std::string::npos)
        return {};
    fs::path path(std::u8string(utf8.begin(), utf8.end()));
    if (!path.is_absolute())
        return {};
    path = path.lexically_normal();
    path.make_preferred();
    while (path != path.root_path() && path.filename().empty())
        path = path.parent_path();
    return path;
}

auto selectedKind(const fs::path &path) -> Entry
{
    // An explicit selection may contain a link in an intermediate component.
    const auto relative = path.relative_path();
    auto prefix = path.root_path();
    if (relative.empty())
        return kind(prefix);
    auto part = relative.begin();
    while (part != relative.end())
    {
        prefix /= *part++;
#ifdef __APPLE__
        // Finder hides the system mount directory, not the chosen external volume.
        if (prefix == "/Volumes" && part != relative.end())
            continue;
#endif
        const auto type = kind(prefix);
        if (part == relative.end())
            return type;
        if (type != Entry::directory)
            break;
    }
    return Entry::unavailable;
}

void append(std::vector<std::string> &paths, const fs::path &entry)
{
    const auto bytes = entry.u8string();
    paths.emplace_back(bytes.begin(), bytes.end());
}
} // namespace

FolderImport::FolderImport(const std::string &absoluteUtf8Path)
{
    try
    {
        if (const auto path = absolutePath(absoluteUtf8Path))
            openRoot(*path);
        else
            skip();
    }
    catch (const fs::filesystem_error &)
    {
        skip();
    }
}

FolderImport::FolderImport(std::vector<std::string> folders, std::vector<std::string> files)
{
    queue(roots, folders);
    queue(standalone, files);
}

void FolderImport::queue(Paths &selected, const std::vector<std::string> &paths)
{
    for (const auto &utf8 : paths)
    {
        try
        {
            if (auto path = absolutePath(utf8))
                selected.insert(std::move(*path));
            else
                skip();
        }
        catch (const fs::filesystem_error &)
        {
            skip();
        }
    }
}

void FolderImport::skip() noexcept
{
    if (errors < std::numeric_limits<int>::max())
        ++errors;
}

void FolderImport::openRoot(const fs::path &path)
{
    if (selectedKind(path) == Entry::directory)
        open(path);
    else
        skip();
}

void FolderImport::open(const fs::path &path)
{
    std::error_code error;
    fs::directory_iterator iterator{path, error};
    if (error)
        skip();
    else if (iterator != fs::directory_iterator{})
        directories.push_back(std::move(iterator));
}

void FolderImport::advance()
{
    std::error_code error;
    auto &current = directories.back();
    current.increment(error);
    if (error)
        skip();
    if (error || current == fs::directory_iterator{})
        directories.pop_back();
}

void FolderImport::visit(std::vector<std::string> &paths)
{
    if (directories.empty())
    {
        // Path order visits a chosen parent before its descendants. Reached
        // selections are removed in place, without storing every visited entry.
        if (!roots.empty())
            return openRoot(roots.extract(roots.begin()).value());
        const auto file = standalone.extract(standalone.begin());
        if (selectedKind(file.value()) == Entry::file && supported(file.value()))
            append(paths, file.value());
        else
            skip();
        return;
    }

    const auto entry = directories.back()->path();
    advance();
    switch (kind(entry))
    {
    case Entry::directory:
        roots.erase(entry);
        open(entry);
        break;
    case Entry::file:
        if (supported(entry))
        {
            standalone.erase(entry);
            append(paths, entry);
        }
        break;
    case Entry::unavailable:
        skip();
        break;
    case Entry::omitted:
        break;
    }
}

void FolderImport::stop() noexcept
{
    directories.clear();
    roots.clear();
    standalone.clear();
}

auto FolderImport::next(const std::function<bool()> &cancelled) -> std::vector<std::string>
{
    std::vector<std::string> paths;
    paths.reserve(kBatchSize);
    for (int visited = 0; visited < kEntryBudget && !done() && paths.size() < kBatchSize; ++visited)
    {
        if (cancelled && cancelled())
        {
            stop();
            return {};
        }
        try
        {
            visit(paths);
        }
        catch (const fs::filesystem_error &)
        {
            skip();
        }
    }
    if (cancelled && cancelled())
    {
        stop();
        return {};
    }
    return paths;
}
} // namespace dj::library
