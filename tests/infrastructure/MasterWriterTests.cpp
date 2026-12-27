#include "infrastructure/MasterWriter.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <bit>
#include <fstream>
#include <iterator>
#include <random>
#include <string_view>

#ifndef _WIN32
#include <csignal>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace
{
using dj::io::MasterWriter;
namespace fs = std::filesystem;

struct Workspace
{
    fs::path path;

    Workspace()
    {
        std::random_device random;
        const auto base = fs::current_path();
        for (int attempt = 0; attempt < 12; ++attempt)
        {
            path = base / ("master-writer-test-" + std::to_string(random()));
            if (fs::create_directory(path))
                return;
        }
        throw std::runtime_error("Could not create isolated recording fixture");
    }

    ~Workspace()
    {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }

    auto pending(const MasterWriter &writer, std::string_view ending) const -> fs::path
    {
        return path / (".master-" + writer.id() + "-0001" + std::string(ending));
    }
};

auto read(const fs::path &path) -> std::string
{
    std::ifstream file(path, std::ios::binary);
    REQUIRE(file.good());
    return {std::istreambuf_iterator<char>(file), {}};
}

void change(const fs::path &path, std::streamoff offset, char value)
{
    std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
    file.seekp(offset);
    file.put(value);
    file.close();
    REQUIRE(file.good());
}

auto field(std::string_view bytes, std::size_t offset) -> std::uint32_t
{
    std::uint32_t result{};
    for (unsigned i = 0; i < 4; ++i)
        result |= static_cast<std::uint32_t>(static_cast<unsigned char>(bytes.at(offset + i)))
                  << (8 * i);
    return result;
}

void wave(const std::string &bytes, unsigned rate, unsigned frames)
{
    REQUIRE(bytes.size() == 56 + frames * 8);
    CHECK(bytes.substr(0, 4) == "RIFF");
    CHECK(field(bytes, 4) == bytes.size() - 8);
    CHECK(bytes.substr(8, 8) == "WAVEfmt ");
    CHECK(field(bytes, 16) == 16);
    CHECK(field(bytes, 20) == 0x00020003);
    CHECK(field(bytes, 24) == rate);
    CHECK(field(bytes, 28) == rate * 8);
    CHECK(field(bytes, 32) == 0x00200008);
    CHECK(bytes.substr(36, 4) == "fact");
    CHECK(field(bytes, 40) == 4);
    CHECK(field(bytes, 44) == frames);
    CHECK(bytes.substr(48, 4) == "data");
    CHECK(field(bytes, 52) == frames * 8);
}
} // namespace

TEST_CASE("MasterWriter commits complete frames across WAV boundaries", "[master-writer]")
{
    const Workspace workspace;
    unsigned rate = 48000;
    SECTION("44.1 kHz") { rate = 44100; }
    SECTION("48 kHz") { rate = 48000; }
    MasterWriter writer(workspace.path, rate, 80);
    std::array<float, 7> left{}, right{};
    left[3] = -0.F;
    right[6] = -0.F;
    writer.append(std::span(left).first(2), std::span(right).first(2));
    CHECK(writer.confirmedFrames() == 0);
    writer.checkpoint();
    CHECK(writer.confirmedFrames() == 2);
    writer.append(std::span(left).subspan(2), std::span(right).subspan(2));
    CHECK(writer.confirmedFrames() == 6);
    writer.close();
    writer.close();
    CHECK(writer.confirmedFrames() == 7);
    REQUIRE(writer.published().size() == 3);

    std::size_t index{};
    for (const auto &file : writer.published())
    {
        const auto bytes = read(file);
        const auto frames = index == 6 ? 1U : 3U;
        wave(bytes, rate, frames);
        for (unsigned i = 0; i < frames; ++i, ++index)
        {
            CHECK(field(bytes, 56 + 8 * i) == std::bit_cast<std::uint32_t>(left[index]));
            CHECK(field(bytes, 60 + 8 * i) == std::bit_cast<std::uint32_t>(right[index]));
        }
    }
    CHECK(index == 7);
}

TEST_CASE("MasterWriter closes empty or exact parts and rejects invalid input", "[master-writer]")
{
    const Workspace workspace;
    MasterWriter empty(workspace.path, 48000);
    const auto prepared = workspace.pending(empty, ".partial");
    CHECK(fs::file_size(prepared) == 56);
    CHECK(fs::hard_link_count(prepared) == 1);
    CHECK(std::distance(fs::directory_iterator(workspace.path), fs::directory_iterator{}) == 1);
    empty.close();
    CHECK(empty.published().empty());
    CHECK(fs::is_empty(workspace.path));
    CHECK_THROWS(MasterWriter(workspace.path, 96000));
    CHECK_THROWS(MasterWriter(workspace.path, 48000, 55));
    CHECK_THROWS(MasterWriter(workspace.path, 48000, MasterWriter::maxPartBytes + 1));
    CHECK_THROWS(MasterWriter(workspace.path / "missing", 48000));
    MasterWriter exact(workspace.path, 48000, 72);
    const std::array<float, 2> zero{};
    CHECK_THROWS(exact.append(zero, std::span(zero).first(1)));
    exact.append(zero, zero);
    exact.close();
    REQUIRE(exact.published().size() == 1);
    CHECK(exact.confirmedFrames() == 2);
    CHECK(std::distance(fs::directory_iterator(workspace.path), fs::directory_iterator{}) == 1);
}

TEST_CASE("Inspect and recover share the durable prefix without editing it", "[master-writer]")
{
    const Workspace workspace;
    const std::array<float, 3> zero{};
    MasterWriter writer(workspace.path, 44100);
    writer.append(zero, zero);
    writer.checkpoint();
    writer.append(zero, zero);
    writer.abort();
    CHECK(writer.confirmedFrames() == 3);
    const auto journal = workspace.pending(writer, ".journal");
    const auto pending = workspace.pending(writer, ".partial");
    const auto initial = read(pending);
    const auto record = read(journal);
    const auto info = MasterWriter::inspect(journal);
    CHECK(info.id == writer.id());
    CHECK(info.part == 1);
    CHECK(info.frames == 3);
    CHECK(info.rate == 44100);
    CHECK(std::distance(fs::directory_iterator(workspace.path), fs::directory_iterator{}) == 2);
    const auto recovered = workspace.path / "recovered.wav";
    CHECK(MasterWriter::recover(journal, recovered) == 3);
    wave(read(recovered), 44100, 3);
    CHECK(read(pending) == initial);
    CHECK(read(journal) == record);
    CHECK_THROWS(MasterWriter::recover(journal, recovered));
    CHECK_THROWS(MasterWriter::recover(journal, pending));
}

TEST_CASE("MasterWriter validates and exclusively claims requested names", "[master-writer]")
{
    const Workspace workspace;
    const std::string id = "0123456789abcdef0123456789abcdef";
    const auto limit = MasterWriter::maxPartBytes;
    CHECK_THROWS(MasterWriter(workspace.path, 48000, limit, "../foreign"));
    CHECK_THROWS(MasterWriter(workspace.path, 48000, limit, std::string(32, 'F')));
    CHECK(fs::is_empty(workspace.path));

    MasterWriter writer(workspace.path, 48000, limit, id);
    CHECK(writer.id() == id);
    const auto temp = workspace.pending(writer, ".partial");
    const auto initial = read(temp);
    CHECK_THROWS(MasterWriter(workspace.path, 48000, limit, id));
    CHECK(read(temp) == initial);
    writer.close();

    const auto foreign = workspace.path / ("Master-" + id + "-0001.wav");
    std::ofstream(foreign) << "other";
    CHECK_THROWS(MasterWriter(workspace.path, 48000, limit, id));
    CHECK(read(foreign) == "other");
    CHECK_FALSE(fs::exists(temp));
}

TEST_CASE("Recovery distinguishes an interrupted header from inconsistent bytes", "[master-writer]")
{
    const Workspace workspace;
    const std::array<float, 3> zero{};
    MasterWriter writer(workspace.path, 48000);
    writer.append(zero, zero);
    writer.checkpoint();
    writer.abort();
    const auto journal = workspace.pending(writer, ".journal");
    const auto pending = workspace.pending(writer, ".partial");
    bool allowed = false;
    SECTION("first changed RIFF size byte is a valid finalized prefix")
    {
        change(pending, 4, 72);
        allowed = true;
    }
    SECTION("later size byte without earlier change is invalid") { change(pending, 44, 3); }
    SECTION("immutable header is damaged") { change(pending, 9, 'X'); }
    SECTION("sample bytes disagree with checksum") { change(pending, 56, 'X'); }
    SECTION("data is truncated") { fs::resize_file(pending, 57); }
    SECTION("published alias still holds the staging inode")
    {
        fs::create_hard_link(pending, workspace.path / ("Master-" + writer.id() + "-0001.wav"));
    }
    const auto target = workspace.path / "copy.wav";
    if (allowed)
    {
        CHECK(MasterWriter::inspect(journal).frames == 3);
        CHECK(MasterWriter::recover(journal, target) == 3);
        wave(read(target), 48000, 3);
    }
    else
    {
        CHECK_THROWS(MasterWriter::inspect(journal));
        CHECK_THROWS(MasterWriter::recover(journal, target));
        CHECK_FALSE(fs::exists(target));
    }
}

TEST_CASE("MasterWriter never replaces existing output or a foreign journal", "[master-writer]")
{
    const Workspace workspace;
    const std::array<float, 3> zero{};
    MasterWriter writer(workspace.path, 48000);
    writer.append(zero, zero);
    const auto journal = workspace.pending(writer, ".journal");
    SECTION("foreign first checkpoint")
    {
        std::ofstream(journal) << "other";
        CHECK_THROWS(writer.checkpoint());
        CHECK(read(journal) == "other");
        CHECK(writer.confirmedFrames() == 0);
    }
    SECTION("journal replaced after a checkpoint")
    {
        writer.checkpoint();
        fs::rename(journal, workspace.path / "original");
        std::ofstream(journal) << "other";
        CHECK_THROWS(writer.checkpoint());
        CHECK(read(journal) == "other");
        CHECK(writer.confirmedFrames() == 3);
    }
    SECTION("foreign output")
    {
        const auto final = workspace.path / ("Master-" + writer.id() + "-0001.wav");
        std::ofstream(final) << "other";
        CHECK_THROWS(writer.close());
        CHECK(read(final) == "other");
        CHECK(writer.confirmedFrames() == 3);
        CHECK(MasterWriter::inspect(journal).frames == 3);
    }
    SECTION("staging replaced")
    {
        const auto pending = workspace.pending(writer, ".partial");
        fs::rename(pending, workspace.path / "original");
        std::ofstream(pending) << "other";
        CHECK_THROWS(writer.close());
        CHECK(read(pending) == "other");
        CHECK_FALSE(fs::exists(journal));
    }
    CHECK(writer.published().empty());
}

#ifndef _WIN32
TEST_CASE("MasterWriter preserves journal after an operating system write limit", "[master-writer]")
{
    const Workspace workspace;
    const auto child = fork();
    REQUIRE(child >= 0);
    if (child == 0)
    {
        try
        {
            const std::array<float, 3> zero{};
            MasterWriter writer(workspace.path, 48000);
            writer.append(zero, zero);
            writer.checkpoint();
            rlimit limits{};
            if (getrlimit(RLIMIT_FSIZE, &limits) != 0 || limits.rlim_max < 88)
                std::_Exit(2);
            limits.rlim_cur = 88;
            if (setrlimit(RLIMIT_FSIZE, &limits) != 0 || std::signal(SIGXFSZ, SIG_IGN) == SIG_ERR)
                std::_Exit(3);
            try
            {
                writer.append(zero, zero);
            }
            catch (const std::system_error &)
            {
                writer.close();
                std::_Exit(writer.published().empty() && writer.confirmedFrames() == 3 ? 0 : 4);
            }
        }
        catch (...)
        {
            std::_Exit(5);
        }
        std::_Exit(6);
    }
    int status{};
    REQUIRE(waitpid(child, &status, 0) == child);
    REQUIRE(WIFEXITED(status));
    REQUIRE(WEXITSTATUS(status) == 0);
    fs::path journal;
    for (const auto &entry : fs::directory_iterator(workspace.path))
        if (entry.path().extension() == ".journal")
            journal = entry.path();
    REQUIRE_FALSE(journal.empty());
    CHECK(MasterWriter::inspect(journal).frames == 3);
    const auto target = workspace.path / "limited.wav";
    CHECK(MasterWriter::recover(journal, target) == 3);
    wave(read(target), 48000, 3);
}
#endif
