#include "infrastructure/FolderImport.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace dj::library
{
namespace
{
namespace fs = std::filesystem;

struct FolderFixture
{
    const fs::path root =
        fs::current_path() /
        ("folder-import-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

    FolderFixture() { REQUIRE(fs::create_directory(root)); }

    ~FolderFixture()
    {
        std::error_code error;
        fs::remove_all(root, error);
    }

    void touch(const fs::path &relative) const
    {
        std::ofstream file(root / relative, std::ios::binary);
        REQUIRE(file.good());
    }
};

auto utf8(const fs::path &path) -> std::string
{
    const auto bytes = path.u8string();
    return {bytes.begin(), bytes.end()};
}

auto collect(FolderImport &walk) -> std::vector<std::string>
{
    std::vector<std::string> found;
    constexpr auto maxIterations = 1024;
    for (int i = 0; !walk.done() && i < maxIterations; ++i)
    {
        auto batch = walk.next({});
        REQUIRE(batch.size() <= 64);
        found.insert(found.end(), batch.begin(), batch.end());
    }
    REQUIRE(walk.done());
    std::ranges::sort(found);
    return found;
}

TEST_CASE("Folder import returns supported tracks across subfolders and keeps UTF-8 paths")
{
    const FolderFixture files;
    REQUIRE(fs::create_directories(files.root / u8"Sub Álbum/Vol 2"));
    REQUIRE(fs::create_directories(files.root / ".private/sub"));
    REQUIRE(fs::create_directory(files.root / "not-a-track.wav"));
    files.touch("A.WAV");
    files.touch(u8"Sub Álbum/B.Mp3");
    files.touch(u8"Sub Álbum/Vol 2/C.m4A");
    files.touch(u8"Sub Álbum/Vol 2/D.FLaC");
    files.touch("A.ogg");
    files.touch("D.wav.tmp");
    files.touch(".private/song.wav");
    files.touch(".hidden.mp3");
    files.touch("Hidden by attribute.mp3");
#if defined(_WIN32)
    REQUIRE(::SetFileAttributesW((files.root / "Hidden by attribute.mp3").c_str(),
                                 FILE_ATTRIBUTE_HIDDEN) != 0);
#elif defined(__APPLE__)
    REQUIRE(::chflags((files.root / "Hidden by attribute.mp3").c_str(), UF_HIDDEN) == 0);
#else
    REQUIRE(fs::remove(files.root / "Hidden by attribute.mp3"));
#endif
#ifndef _WIN32
    fs::create_symlink(files.root / "A.WAV", files.root / "symlink.mp3");
    fs::create_symlink(files.root / "missing", files.root / "broken.wav");
    fs::create_directory_symlink(files.root, files.root / u8"Sub Álbum/cycle");
#endif

    FolderImport walk(utf8(files.root) + "/");
    CHECK(collect(walk) == std::vector<std::string>{utf8(files.root / "A.WAV"),
                                                    utf8(files.root / u8"Sub Álbum/B.Mp3"),
                                                    utf8(files.root / u8"Sub Álbum/Vol 2/C.m4A"),
                                                    utf8(files.root / u8"Sub Álbum/Vol 2/D.FLaC")});
    CHECK(walk.skipped() == 0);
#ifndef _WIN32
    FolderImport linked(utf8(files.root / u8"Sub Álbum/cycle") + "/");
    CHECK(linked.done());
    CHECK(linked.skipped() == 1);
#endif
}

TEST_CASE("Folder import makes bounded progress through irrelevant entries")
{
    const FolderFixture files;
    constexpr auto count = 600;
    for (int i = 0; i < count; ++i)
        files.touch(std::to_string(i) + ".txt");
    FolderImport walk(utf8(files.root));
    int checks{};
    const auto active = [&checks]
    {
        ++checks;
        return false;
    };
    CHECK(walk.next(active).empty());
    CHECK(checks == 257);
    CHECK_FALSE(walk.done());
    CHECK(collect(walk).empty());
    CHECK(walk.skipped() == 0);
}

TEST_CASE("Folder import continues past 4096 tracks and preserves batch boundaries")
{
    const FolderFixture files;
    constexpr std::size_t count = 4097;
    for (std::size_t i = 0; i < count; ++i)
        files.touch(std::to_string(i) + ".wav");
    FolderImport walk(utf8(files.root));
    const auto first = walk.next({});
    REQUIRE(first.size() == 64);
    CHECK_FALSE(walk.done());
    auto rest = collect(walk);
    rest.insert(rest.end(), first.begin(), first.end());
    std::ranges::sort(rest);
    CHECK(rest.size() == count);
    CHECK(std::ranges::adjacent_find(rest) == rest.end());
    CHECK(walk.skipped() == 0);
}

TEST_CASE("Folder import cancellation discards the current batch")
{
    const FolderFixture files;
    files.touch("one.wav");
    files.touch("two.mp3");
    FolderImport walk(utf8(files.root));
    int checks{};
    CHECK(walk.next([&checks] { return ++checks == 2; }).empty());
    CHECK(walk.done());
    CHECK(walk.next({}).empty());
    CHECK(walk.skipped() == 0);
}

TEST_CASE("Folder import reports an invalid or unavailable root")
{
    const FolderFixture files;
    files.touch("track.wav");
    for (const auto &path :
         {std::string{}, std::string{"relative"}, std::string{"invalid\0name", 12},
          utf8(files.root / "absent"), utf8(files.root / "track.wav")})
    {
        FolderImport walk(path);
        CHECK(walk.done());
        CHECK(walk.next({}).empty());
        CHECK(walk.skipped() == 1);
    }
}

TEST_CASE("Mixed import visits overlapping folders and explicit files only once")
{
    const FolderFixture files;
    const auto first = files.root / "First";
    const auto child = first / u8"Sub Álbum";
    const auto second = files.root / "Second";
    const auto loose = files.root / "Loose";
    REQUIRE(fs::create_directories(child));
    REQUIRE(fs::create_directory(second));
    REQUIRE(fs::create_directory(loose));
    files.touch("First/same.wav");
    files.touch(u8"First/Sub Álbum/inside.m4a");
    files.touch("Second/same.wav");
    files.touch("Loose/picked.MP3");
    files.touch("Loose/unselected.wav");
    FolderImport walk({utf8(child), utf8(second), utf8(first) + "/", utf8(first / ".")},
                      {utf8(first / "same.wav"), utf8(child / "inside.m4a"),
                       utf8(loose / "picked.MP3"), utf8(loose / "./picked.MP3")});
    CHECK(collect(walk) ==
          std::vector<std::string>{utf8(child / "inside.m4a"), utf8(first / "same.wav"),
                                   utf8(loose / "picked.MP3"), utf8(second / "same.wav")});
    CHECK(walk.skipped() == 0);
}

TEST_CASE("Mixed import skips unavailable and excluded selections without aborting")
{
    const FolderFixture files;
    const auto denied = files.root / ".hidden";
    const auto visible = files.root / "visible";
    REQUIRE(fs::create_directory(denied));
    REQUIRE(fs::create_directory(visible));
    files.touch(".hidden/private.wav");
    files.touch("visible/song.wav");
    files.touch("ignored.txt");
    files.touch(".direct.mp3");
    const auto missing = utf8(files.root / "missing");
    std::vector<std::string> folders{missing, utf8(denied), utf8(visible)};
    std::vector<std::string> standalone{
        utf8(files.root / "missing.wav"), utf8(files.root / ".direct.mp3"),
        utf8(denied / "private.wav"), utf8(files.root / "ignored.txt")};
    int skipped = 6;
#ifndef _WIN32
    const auto link = files.root / "link";
    fs::create_directory_symlink(visible, link);
    folders.push_back(utf8(link));
    standalone.push_back(utf8(link / "song.wav"));
    skipped += 2;
#endif
    FolderImport walk(std::move(folders), std::move(standalone));
    CHECK(collect(walk) == std::vector<std::string>{utf8(visible / "song.wav")});
    CHECK(walk.skipped() == skipped);
}

TEST_CASE("Mixed import budgets standalone checks and cancels with selections pending")
{
    const FolderFixture files;
    files.touch("track.wav");
    std::vector<std::string> standalone;
    for (int i = 0; i < 300; ++i)
        standalone.push_back(utf8(files.root / ("missing-" + std::to_string(i) + ".mp3")));
    standalone.push_back(utf8(files.root / "track.wav"));
    FolderImport walk({}, standalone);
    CHECK(walk.next({}).empty());
    CHECK(walk.skipped() == 256);
    CHECK_FALSE(walk.done());
    CHECK(collect(walk) == std::vector<std::string>{utf8(files.root / "track.wav")});
    CHECK(walk.skipped() == 300);

    FolderImport cancelled({utf8(files.root)}, std::move(standalone));
    int checks{};
    CHECK(cancelled.next([&checks] { return ++checks == 3; }).empty());
    CHECK(cancelled.done());
    CHECK(cancelled.next({}).empty());
    CHECK(cancelled.skipped() == 0);
}

#if defined(__APPLE__)
TEST_CASE("Folder import reads accessible siblings after a directory permission error")
{
    if (::geteuid() == 0)
        SKIP("Root can open an owner-only directory without permissions");

    const FolderFixture files;
    const auto unrelated = files.root / "denied";
    REQUIRE(fs::create_directory(unrelated));
    files.touch("denied/private.wav");
    files.touch("visible.wav");
    fs::permissions(unrelated, fs::perms::none);
    FolderImport walk(utf8(files.root));
    const auto tracks = walk.next({});
    fs::permissions(unrelated, fs::perms::owner_all);
    CHECK(walk.done());
    CHECK(tracks == std::vector<std::string>{utf8(files.root / "visible.wav")});
    CHECK(walk.skipped() == 1);
}

TEST_CASE("Mixed import attempts an explicit child after a parent directory cannot be read")
{
    if (::geteuid() == 0)
        SKIP("Root can read an owner-only directory without permissions");

    const FolderFixture files;
    const auto parent = files.root / "parent";
    const auto child = parent / "child";
    REQUIRE(fs::create_directories(child));
    files.touch("parent/child/song.mp3");
    fs::permissions(parent, fs::perms::owner_exec);
    FolderImport walk({utf8(child), utf8(parent)}, {});
    const auto tracks = walk.next({});
    fs::permissions(parent, fs::perms::owner_all);
    CHECK(walk.done());
    CHECK(tracks == std::vector<std::string>{utf8(child / "song.mp3")});
    CHECK(walk.skipped() == 1);
}
#endif
} // namespace
} // namespace dj::library
