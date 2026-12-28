#include "MasterWriter.h"
#include "MasterWriterFiles.h"

#include <algorithm>
#include <sstream>

namespace dj::io
{
namespace
{
using namespace masterFile;

auto readRecord(const fs::path &path) -> Record
{
    auto stream = openFile(path, false);
    std::array<char, 256> bytes{};
    const auto count = std::fread(bytes.data(), 1, bytes.size(), stream.get());
    require(count > 0 && count < bytes.size() && std::feof(stream.get()) &&
                !std::ferror(stream.get()),
            "Invalid recording journal size");
    closeFile(stream);
    std::istringstream input(std::string(bytes.data(), count));
    std::string signature, extra;
    unsigned channels{};
    Record record;
    require(static_cast<bool>(input >> signature >> record.id >> record.part >> record.rate >>
                              channels >> record.frames >> record.hash) &&
                !(input >> extra) && signature == "DJMASTER1" && validIdentifier(record.id) &&
                record.part > 0 && channels == 2 &&
                (record.rate == 44100 || record.rate == 48000) && record.frames > 0 &&
                record.frames <= (MasterWriter::maxPartBytes - kHeaderSize) / kFrameBytes,
            "Invalid recording journal");
    return record;
}

void readPrefix(std::FILE *in, std::FILE *out, const Record &record)
{
    std::array<char, kHeaderSize> existing{};
    const auto emptyHeader = header(0, record.rate);
    const auto finalHeader = header(static_cast<std::uint32_t>(record.frames), record.rate);
    const auto initialBytes = std::fread(existing.data(), 1, existing.size(), in);
    require(!std::ferror(in) && !std::feof(in) && initialBytes == existing.size(),
            "Invalid WAV staging header");
    // An interrupted sequential write may leave a finalized prefix followed
    // by original bytes. Immutable fields agree in both versions.
    bool originalSuffix{};
    for (std::size_t i = 0; i < existing.size(); ++i)
    {
        if (existing[i] == emptyHeader[i])
            originalSuffix |= emptyHeader[i] != finalHeader[i];
        else
            require(!originalSuffix && existing[i] == finalHeader[i], "Invalid WAV staging header");
    }
    if (out)
        writeExact(out, finalHeader.data(), finalHeader.size());
    auto hash = kChecksumSeed;
    std::array<char, kBlockBytes> bytes{};
    for (auto left = record.frames * kFrameBytes; left != 0;)
    {
        const auto count = static_cast<std::size_t>(std::min(left, kBlockBytes));
        const auto received = std::fread(bytes.data(), 1, count, in);
        require(!std::ferror(in) && !std::feof(in) && received == count,
                "Unreadable recording prefix");
        hash = checksum(std::span(bytes).first(count), hash);
        if (out)
            writeExact(out, bytes.data(), count);
        left -= count;
    }
    require(hash == record.hash, "Recording checkpoint checksum changed");
}

struct RecoverySource
{
    Record record;
    File input;
};

auto openRecovery(const fs::path &journal) -> RecoverySource
{
    const auto parent =
        directory(journal.has_parent_path() ? journal.parent_path() : fs::path("."));
    const auto manifest = parent / journal.filename();
    const auto record = readRecord(manifest);
    const auto paths = names(parent, record.id, record.part);
    require(paths.journal == manifest, "Recording part name is invalid");
    auto input = openFile(paths.temp, false);
    const auto size = fileSize(input.get());
    require(size >= kHeaderSize + record.frames * kFrameBytes && size <= MasterWriter::maxPartBytes,
            "Recording staging size disagrees with journal");
    return {record, std::move(input)};
}
} // namespace

auto MasterWriter::inspect(const fs::path &journal) -> RecoveryInfo
{
    auto source = openRecovery(journal);
    readPrefix(source.input.get(), nullptr, source.record);
    closeFile(source.input);
    const auto &record = source.record;
    return {record.id, record.part, record.frames, record.rate};
}

auto MasterWriter::recover(const fs::path &journal, const fs::path &destination) -> std::uint64_t
{
    auto source = openRecovery(journal);
    const auto targetParent =
        directory(destination.has_parent_path() ? destination.parent_path() : fs::path("."));
    const auto target = targetParent / destination.filename();
    require(fs::symlink_status(target).type() == fs::file_type::not_found,
            "Recovery target already exists");
    const auto temp = targetParent / (".recovery-" + identifier());
    auto output = openFile(temp, true);
    const auto owner = identity(output.get());
    std::uintmax_t links = 1;
    try
    {
        readPrefix(source.input.get(), output.get(), source.record);
        closeFile(source.input);
        syncFile(output.get());
        closeFile(output);
        linkExclusive(temp, owner, target);
        links = 2;
        syncFolder(targetParent);
        removeOwned(temp, owner, links);
        syncFolder(targetParent);
    }
    catch (...)
    {
        output.reset();
        discardOwned(temp, owner, links);
        throw;
    }
    return source.record.frames;
}
} // namespace dj::io
