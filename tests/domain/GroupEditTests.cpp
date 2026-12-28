#include "domain/Arrangement.h"
#include "infrastructure/ClipStore.h"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <filesystem>
#include <limits>

namespace dj::clips
{
namespace
{
auto project() -> Project
{
    Project result{"sets", "Práctica", 12000, {}, {}};
    result.clips = {{"a", "A", 0, 1, 48000, framesAt(kBar, 48000, 12000)},
                    {"b", "B", 1, 1, 44100, framesAt(kBar, 44100, 12000)},
                    {"c", "C", 1, 1, 48000, framesAt(2, 48000, 12000), 2}};
    return result;
}

TEST_CASE("Moving a group checks the destination after all selected occurrences move",
          "[group-edit]")
{
    auto edit = project();
    edit.parts = {{0, 0, 0, 3, 4, 78}, {1, 0, 4, 5, 4, 47}, {0, 1, 10, 0, 4}};
    const auto before = edit.parts;
    constexpr std::array group{1, 0};
    CHECK(!moveParts(edit, group, 4, 1));
    CHECK(!moveParts(edit, group, -1, 0));
    CHECK(!moveParts(edit, group, 0, -1));
    CHECK(!moveParts(edit, group, 0, 0));
    CHECK(!moveParts(edit, group, std::numeric_limits<int>::max(), 0));
    CHECK(!moveParts(edit, group, 0, std::numeric_limits<int>::min()));
    CHECK(edit.parts == before);
    REQUIRE(moveParts(edit, group, 4, 0));
    const std::vector<Part> expected{{0, 0, 4, 3, 4, 78}, {1, 0, 8, 5, 4, 47}, {0, 1, 10, 0, 4}};
    CHECK(edit.parts == expected);
    REQUIRE(moveParts(edit, group, 116, 2)); // Ends precisely at tick 128.
    CHECK(edit.parts[1].start == 124);
    CHECK(!moveParts(edit, group, 1, 0));
    CHECK(valid(edit));
}

TEST_CASE("Bank insertion follows selection order and rejects partial placement", "[group-edit]")
{
    auto edit = project();
    edit.bars = 2;
    edit.parts = {{0, 1, 24, 0, 4}};
    const auto before = edit.parts;
    constexpr std::array bank{2, 0};
    CHECK(!insertClips(edit, bank, 8, 1));
    CHECK(!insertClips(edit, bank, 15, 2));
    CHECK(!insertClips(edit, bank, std::numeric_limits<int>::max(), 2));
    CHECK(!insertClips(edit, bank, 0, kLanes));
    CHECK(edit.parts == before);
    REQUIRE(insertClips(edit, bank, 14, 2));
    const std::vector<Part> expected{before.front(), {2, 2, 14, 0, 2}, {0, 2, 16, 0, 16}};
    CHECK(edit.parts == expected);
    REQUIRE(removeParts(edit, std::array{2, 0}));
    CHECK((edit.parts == std::vector<Part>{{2, 2, 14, 0, 2}}));
    CHECK(edit.clips.size() == 3);
}

TEST_CASE("Group edits reject invalid and repeated indices without touching the project",
          "[group-edit]")
{
    auto edit = project();
    edit.parts = {{0, 0, 0, 0, 2}, {1, 0, 3, 0, 2}};
    const auto before = edit.parts;
    for (const auto &bad : {std::vector<int>{}, {0, 0}, {-1, 0}, {0, 3}})
    {
        CHECK(!moveParts(edit, bad, 1, 0));
        CHECK(!duplicateParts(edit, bad, 1, 0));
        CHECK(!removeParts(edit, bad));
        CHECK(!insertClips(edit, bad, 0, 1));
        CHECK(!removeClips(edit, bad, true));
        CHECK(edit.parts == before);
        CHECK(edit.clips.size() == 3);
    }
}

TEST_CASE("Duplicating a group checks original occupancy and appends copies in selection order",
          "[group-edit]")
{
    auto edit = project();
    edit.parts = {{0, 0, 0, 3, 4, 78}, {1, 0, 4, 5, 4, 47}, {0, 1, 10, 0, 4}};
    constexpr std::array group{1, 0};
    const auto before = edit.parts;
    CHECK(!duplicateParts(edit, group, 4, 0)); // Would collide with a selected original.
    CHECK(!duplicateParts(edit, group, 4, 1)); // Would collide with a stationary part.
    CHECK(!duplicateParts(edit, group, std::numeric_limits<int>::max(), 0));
    CHECK(edit.parts == before);
    REQUIRE(duplicateParts(edit, group, 8, 2));
    auto expected = before;
    expected.push_back({1, 2, 12, 5, 4, 47});
    expected.push_back({0, 2, 8, 3, 4, 78});
    CHECK(edit.parts == expected);
}

TEST_CASE("Removing unused clips preserves all playback metadata", "[group-edit]")
{
    auto edit = project();
    edit.parts = {{1, 0, 1, 2, 4, 51}};
    edit.others = {{.id = 2, .title = "Otro", .bars = 2, .parts = {{1, 3, 20, 2, 4, 67}}}};
    REQUIRE(removeClips(edit, std::array{0, 2}));
    REQUIRE(edit.clips.size() == 1);
    CHECK(edit.clips.front().id == "b");
    CHECK((edit.parts == std::vector<Part>{{0, 0, 1, 2, 4, 51}}));
    CHECK((edit.others.front().parts == std::vector<Part>{{0, 3, 20, 2, 4, 67}}));
}

struct GroupStoreFolder
{
    std::filesystem::path path =
        std::filesystem::current_path() /
        ("group-edits-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    GroupStoreFolder() { REQUIRE(std::filesystem::create_directory(path)); }
    ~GroupStoreFolder()
    {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

TEST_CASE("Bank deletion protects hidden uses and saves a stable cross-pattern remap",
          "[group-edit]")
{
    auto edit = project();
    edit.parts = {{1, 0, 0, 4, 6}};
    edit.others = {{.id = 3,
                    .title = "Segundo",
                    .bars = 2,
                    .parts = {{2, 1, 4, 0, 2}, {0, 1, 6, 7, 4}, {1, 2, 20, 1, 8, 55}}}};
    edit.sequence = {3, 0, 3};
    REQUIRE(valid(edit));
    const auto hidden = edit.others;
    CHECK(!removeClips(edit, std::array{0, 2}));
    CHECK(!removeClips(edit, std::array{1}));
    CHECK(edit.others == hidden);
    CHECK(edit.clips.size() == 3);
    REQUIRE(removeClips(edit, std::array{2, 0}, true));
    REQUIRE(edit.clips.size() == 1);
    CHECK(edit.clips.front().id == "b");
    CHECK((edit.parts == std::vector<Part>{{0, 0, 0, 4, 6}}));
    CHECK((edit.others.front().parts == std::vector<Part>{{0, 2, 20, 1, 8, 55}}));

    const GroupStoreFolder folder;
    {
        ClipStore store(folder.path);
        store.save(edit);
    }
    ClipStore reopened(folder.path);
    const auto projects = reopened.projects();
    REQUIRE(projects.size() == 1);
    CHECK(projects.front().parts == edit.parts);
    CHECK(projects.front().others == edit.others);
    CHECK(projects.front().sequence == edit.sequence);
    REQUIRE(projects.front().clips.size() == 1);
    CHECK(projects.front().clips.front().id == "b");
}
} // namespace
} // namespace dj::clips
