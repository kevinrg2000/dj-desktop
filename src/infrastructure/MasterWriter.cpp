#include "MasterWriter.h"
#include "MasterWriterFiles.h"

#include <algorithm>
#include <bit>
#include <limits>
#include <utility>

namespace dj::io
{
using namespace masterFile;

namespace
{
auto sessionId(std::string id) -> std::string
{
    if (id.empty())
        return identifier();
    require(validIdentifier(id), "Invalid recording identifier");
    return id;
}
} // namespace

struct MasterWriter::Impl
{
    fs::path folder;
    const unsigned rate;
    const std::uint64_t maxFrames;
    const std::string id;
    std::vector<fs::path> published;
    Names active;
    File stream{nullptr, std::fclose};
    std::optional<Identity> tempIdentity, journalIdentity;
    std::uint64_t part{1}, frames{}, hash{kChecksumSeed}, sealedFrames{}, acknowledgedFrames{};
    bool stopped{}, cleanupError{};

    Impl(fs::path path, unsigned sampleRate, std::uint64_t limit, std::string requestedId)
        : folder(directory(std::move(path))), rate(sampleRate),
          maxFrames(limit >= kHeaderSize ? (limit - kHeaderSize) / kFrameBytes : 0),
          id(sessionId(std::move(requestedId)))
    {
        require(rate == 44100 || rate == 48000, "Unsupported recording rate");
        require(limit <= MasterWriter::maxPartBytes && maxFrames > 0, "Invalid WAV part limit");
        try
        {
            provePublication();
            start();
        }
        catch (...)
        {
            stop();
            throw;
        }
    }

    void provePublication()
    {
        const auto source = folder / (".link-check-" + id);
        const auto target = folder / (".link-check-" + id + ".alias");
        auto probe = openFile(source, true);
        const auto owner = identity(probe.get());
        bool linked{};
        try
        {
            closeFile(probe);
            linkExclusive(source, owner, target);
            linked = true;
            removeOwned(target, owner, 2);
            linked = false;
            removeOwned(source, owner);
            syncFolder(folder);
        }
        catch (...)
        {
            if (linked)
                discardOwned(target, owner, 2);
            discardOwned(source, owner);
            throw;
        }
    }

    void start()
    {
        active = names(folder, id, part);
        require(fs::symlink_status(active.journal).type() == fs::file_type::not_found &&
                    fs::symlink_status(active.final).type() == fs::file_type::not_found,
                "Recording part name is already in use");
        stream = openFile(active.temp, true);
        tempIdentity = identity(stream.get());
        const auto bytes = header(0, rate);
        writeExact(stream.get(), bytes.data(), bytes.size());
        syncFile(stream.get());
        syncFolder(folder);
    }

    void discardEmpty()
    {
        if (stream)
            closeFile(stream);
        if (!frames && tempIdentity)
        {
            removeOwned(active.temp, *tempIdentity);
            tempIdentity.reset();
            syncFolder(folder);
        }
    }

    void stop() noexcept
    {
        stopped = true;
        try
        {
            discardEmpty();
        }
        catch (...)
        {
            cleanupError = true;
        }
    }

    void sync()
    {
        if (!frames)
            return;
        require(frames <= std::numeric_limits<std::uint64_t>::max() - sealedFrames,
                "Recording frame count overflow");
        require(tempIdentity && identity(active.temp) == *tempIdentity,
                "Recording staging file was replaced");
        syncFile(stream.get());
        journalIdentity =
            writeRecord(active.journal, {id, part, frames, hash, rate}, journalIdentity);
        acknowledgedFrames = frames;
    }

    void finish()
    {
        sync();
        if (std::fseek(stream.get(), 0, SEEK_SET) != 0)
            fileError("Seek recording header");
        const auto bytes = header(static_cast<std::uint32_t>(frames), rate);
        writeExact(stream.get(), bytes.data(), bytes.size());
        syncFile(stream.get());
        closeFile(stream);
        published.push_back(active.final);
        try
        {
            linkExclusive(active.temp, *tempIdentity, active.final);
        }
        catch (...)
        {
            published.pop_back();
            throw;
        }
        sealedFrames += std::exchange(acknowledgedFrames, 0);
        syncFolder(folder);
        removeOwned(active.journal, *journalIdentity);
        removeOwned(active.temp, *tempIdentity, 2);
        syncFolder(folder);
        ++part;
        frames = 0;
        hash = kChecksumSeed;
        tempIdentity.reset();
        journalIdentity.reset();
    }

    void append(std::span<const float> left, std::span<const float> right)
    {
        static_assert(std::numeric_limits<float>::is_iec559 &&
                      sizeof(float) == sizeof(std::uint32_t));
        std::array<char, kBlockBytes> buffer{};
        while (!left.empty())
        {
            if (!stream)
                start();
            const auto count = static_cast<std::size_t>(
                std::min({maxFrames - frames, static_cast<std::uint64_t>(left.size()),
                          kBlockBytes / kFrameBytes}));
            for (std::size_t i = 0; i < count; ++i)
            {
                put32(buffer.data() + i * 8, std::bit_cast<std::uint32_t>(left[i]));
                put32(buffer.data() + i * 8 + 4, std::bit_cast<std::uint32_t>(right[i]));
            }
            const auto data = std::span(buffer).first(count * kFrameBytes);
            writeExact(stream.get(), data.data(), data.size());
            hash = checksum(data, hash);
            frames += count;
            if (frames == maxFrames)
                finish();
            left = left.subspan(count);
            right = right.subspan(count);
        }
    }
};

MasterWriter::MasterWriter(fs::path folder, unsigned rate, std::uint64_t maxBytes,
                           std::string requestedId)
    : impl(std::make_unique<Impl>(std::move(folder), rate, maxBytes, std::move(requestedId)))
{
}
MasterWriter::~MasterWriter() { abort(); }
auto MasterWriter::id() const noexcept -> const std::string & { return impl->id; }
auto MasterWriter::confirmedFrames() const noexcept -> std::uint64_t
{
    return impl->sealedFrames + impl->acknowledgedFrames;
}
auto MasterWriter::cleanupFailed() const noexcept -> bool { return impl->cleanupError; }
auto MasterWriter::published() const noexcept -> const std::vector<fs::path> &
{
    return impl->published;
}

void MasterWriter::append(std::span<const float> left, std::span<const float> right)
{
    require(!impl->stopped && left.size() == right.size(), "Invalid recording append");
    try
    {
        impl->append(left, right);
    }
    catch (...)
    {
        abort();
        throw;
    }
}

void MasterWriter::checkpoint()
{
    require(!impl->stopped, "Recording already stopped");
    try
    {
        impl->sync();
    }
    catch (...)
    {
        abort();
        throw;
    }
}

void MasterWriter::close()
{
    if (impl->stopped)
        return;
    try
    {
        if (impl->frames)
            impl->finish();
        else if (impl->stream)
            impl->discardEmpty();
        impl->stopped = true;
    }
    catch (...)
    {
        abort();
        throw;
    }
}

void MasterWriter::abort() noexcept { impl->stop(); }

} // namespace dj::io
