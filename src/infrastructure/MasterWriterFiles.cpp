#include "MasterWriterFiles.h"

#include <algorithm>
#include <cerrno>
#include <iomanip>
#include <random>
#include <sstream>
#include <stdexcept>
#include <system_error>

#ifdef _WIN32
#define NOMINMAX
#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace dj::io::masterFile
{
[[noreturn]] void fileError(const char *operation)
{
    throw std::system_error(errno ? errno : EIO, std::generic_category(), operation);
}

void require(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}

auto linked(const fs::path &path) -> bool
{
#ifdef _WIN32
    const auto attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
#else
    return fs::is_symlink(fs::symlink_status(path));
#endif
}

auto directory(fs::path path) -> fs::path
{
    path = fs::absolute(path).lexically_normal();
    for (auto parent = path; !parent.empty(); parent = parent.parent_path())
    {
        require(fs::is_directory(fs::symlink_status(parent)) && !linked(parent),
                "Recording directory must exist without symbolic links");
        if (parent == parent.root_path())
            break;
    }
    return path;
}

auto openFile(const fs::path &path, bool create, std::uintmax_t links) -> File
{
    if (!create)
        require(!linked(path) && fs::is_regular_file(fs::symlink_status(path)) &&
                    fs::hard_link_count(path) == links,
                "Recovery source is missing or aliased");
#ifdef _WIN32
    const auto fd =
        _wopen(path.c_str(),
               _O_BINARY | _O_NOINHERIT | (create ? _O_WRONLY | _O_CREAT | _O_EXCL : _O_RDONLY),
               _S_IREAD | _S_IWRITE);
    if (fd < 0)
        fileError("Open recording file");
    auto *stream = _fdopen(fd, create ? "wb" : "rb");
    if (!stream)
    {
        const auto reason = errno;
        _close(fd);
        throw std::system_error(reason, std::generic_category(), "Prepare recording stream");
    }
#else
    const auto fd = ::open(
        path.c_str(), O_NOFOLLOW | O_CLOEXEC | (create ? O_WRONLY | O_CREAT | O_EXCL : O_RDONLY),
        S_IRUSR | S_IWUSR);
    if (fd < 0)
        fileError("Open recording file");
    auto *stream = fdopen(fd, create ? "wb" : "rb");
    if (!stream)
    {
        const auto reason = errno;
        ::close(fd);
        throw std::system_error(reason, std::generic_category(), "Prepare recording stream");
    }
#endif
    File result(stream, std::fclose);
    if (std::setvbuf(stream, nullptr, _IONBF, 0) != 0)
        throw std::runtime_error("Set recording stream buffering");
    return result;
}

void writeExact(std::FILE *file, const void *data, std::size_t size)
{
    errno = 0;
    if (std::fwrite(data, 1, size, file) != size)
        fileError("Write recording");
}

void syncFile(std::FILE *file)
{
    if (std::fflush(file) != 0)
        fileError("Flush recording");
#ifdef _WIN32
    const auto ok = _commit(_fileno(file)) == 0;
#else
    const auto ok = fsync(fileno(file)) == 0;
#endif
    if (!ok)
        fileError("Sync recording");
}

void syncFolder([[maybe_unused]] const fs::path &folder)
{
#ifndef _WIN32
    const auto fd = ::open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0)
        fileError("Open recording directory");
    if (fsync(fd) != 0)
    {
        const auto saved = errno;
        ::close(fd);
        throw std::system_error(saved, std::generic_category(), "Sync recording directory");
    }
    if (::close(fd) != 0)
        fileError("Close recording directory");
#endif
}

void closeFile(File &file)
{
    if (std::fclose(file.release()) != 0)
        fileError("Close recording file");
}

auto fileSize(std::FILE *file) -> std::uint64_t
{
#ifdef _WIN32
    struct _stat64 info{};
    if (_fstat64(_fileno(file), &info) != 0)
#else
    struct stat info{};
    if (fstat(fileno(file), &info) != 0)
#endif
        fileError("Inspect recording file");
    require(info.st_nlink == 1 && info.st_size >= 0, "Recovery source is aliased");
    return static_cast<std::uint64_t>(info.st_size);
}

auto identity(std::FILE *file, std::uintmax_t links) -> Identity
{
#ifdef _WIN32
    BY_HANDLE_FILE_INFORMATION info{};
    const auto handle = reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(file)));
    if (!GetFileInformationByHandle(handle, &info))
        throw std::system_error(static_cast<int>(GetLastError()), std::system_category(),
                                "Inspect recording identity");
    require(info.nNumberOfLinks == links, "Unexpected recording file link count");
    return {info.dwVolumeSerialNumber,
            (static_cast<std::uint64_t>(info.nFileIndexHigh) << 32U) | info.nFileIndexLow};
#else
    struct stat info{};
    if (fstat(fileno(file), &info) != 0)
        fileError("Inspect recording identity");
    require(info.st_nlink == links && S_ISREG(info.st_mode), "Unexpected recording file links");
    return {static_cast<std::uint64_t>(info.st_dev), static_cast<std::uint64_t>(info.st_ino)};
#endif
}

auto identity(const fs::path &path, std::uintmax_t links) -> Identity
{
    auto file = openFile(path, false, links);
    const auto owner = identity(file.get(), links);
    closeFile(file);
    return owner;
}

void put32(char *bytes, std::uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        bytes[i] = static_cast<char>((value >> (8U * i)) & 0xffU);
}

auto header(std::uint32_t frames, unsigned rate) -> std::array<char, kHeaderSize>
{
    std::array<char, kHeaderSize> result{};
    std::copy_n("RIFF", 4, result.data());
    put32(result.data() + 4, 48 + frames * 8);
    std::copy_n("WAVEfmt ", 8, result.data() + 8);
    put32(result.data() + 16, 16);
    result[20] = 3;
    result[22] = 2;
    put32(result.data() + 24, rate);
    put32(result.data() + 28, rate * 8);
    result[32] = 8;
    result[34] = 32;
    std::copy_n("fact", 4, result.data() + 36);
    put32(result.data() + 40, 4);
    put32(result.data() + 44, frames);
    std::copy_n("data", 4, result.data() + 48);
    put32(result.data() + 52, frames * 8);
    return result;
}

auto identifier() -> std::string
{
    std::random_device random;
    std::ostringstream stream;
    stream << std::hex << std::setfill('0');
    for (int i = 0; i < 4; ++i)
        stream << std::setw(8) << static_cast<std::uint32_t>(random());
    return stream.str();
}

auto validIdentifier(std::string_view id) -> bool
{
    return id.size() == 32 && id.find_first_not_of("0123456789abcdef") == std::string_view::npos;
}

auto checksum(std::span<const char> bytes, std::uint64_t value) -> std::uint64_t
{
    for (const char byte : bytes)
        value = (value ^ static_cast<unsigned char>(byte)) * 1099511628211ULL;
    return value;
}

auto names(const fs::path &folder, const std::string &id, std::uint64_t part) -> Names
{
    std::ostringstream label;
    label << id << '-' << std::setfill('0') << std::setw(4) << part;
    const auto stem = label.str();
    return {folder / (".master-" + stem + ".partial"), folder / (".master-" + stem + ".journal"),
            folder / ("Master-" + stem + ".wav")};
}

void linkExclusive(const fs::path &temp, Identity owner, const fs::path &target)
{
    // Exclusive namespace operation. A symlink, hard link or regular target all conflict.
    require(identity(temp) == owner, "Recording staging file was replaced");
    fs::create_hard_link(temp, target);
}

void removeOwned(const fs::path &path, Identity owner, std::uintmax_t links)
{
    require(identity(path, links) == owner, "Recording staging file was replaced");
    require(fs::remove(path), "Recording staging file was not removed");
}

void discardOwned(const fs::path &path, Identity owner, std::uintmax_t links) noexcept
{
    try
    {
        removeOwned(path, owner, links);
    }
    catch (...)
    {
        // Cleanup during unwinding must preserve the original failure.
    }
}

auto writeRecord(const fs::path &path, const Record &record, std::optional<Identity> prior)
    -> Identity
{
    std::ostringstream content;
    content << "DJMASTER1 " << record.id << ' ' << record.part << ' ' << record.rate << " 2 "
            << record.frames << ' ' << record.hash << '\n';
    const auto text = content.str();
    const auto pending = path.parent_path() / (".checkpoint-" + identifier());
    auto stream = openFile(pending, true);
    const auto owner = identity(stream.get());
    std::uintmax_t links = 1;
    try
    {
        writeExact(stream.get(), text.data(), text.size());
        syncFile(stream.get());
        closeFile(stream);
        if (prior)
        {
            require(identity(path) == *prior, "Recording journal was replaced");
            require(identity(pending) == owner, "Recording journal staging file was replaced");
            fs::rename(pending, path);
        }
        else
        {
            linkExclusive(pending, owner, path);
            links = 2;
            removeOwned(pending, owner, links);
        }
        syncFolder(path.parent_path());
        return identity(path);
    }
    catch (...)
    {
        stream.reset();
        discardOwned(pending, owner, links);
        throw;
    }
}

} // namespace dj::io::masterFile
