#include "audio/engine/ArrangementRender.h"
#include "domain/Sequence.h"
#include "infrastructure/MixExport.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <fstream>

namespace dj::clips
{
namespace
{
auto draft(int bpm = 12000, int hz = 48000) -> Project
{
    Project p{
        "id", "Prueba", bpm, {{"a", "A", 0, 1, hz, framesAt(16, hz, bpm)}}, {{0, 3, 0, 0, 16}}};
    p.bars = 2;
    return p;
}
auto impulse(const Clip &c) -> std::unique_ptr<audio::Track>
{
    auto t = std::make_unique<audio::Track>();
    t->sampleRateHz = c.rate;
    t->left.resize(c.frames);
    t->right.resize(c.frames);
    t->left.front() = .5F;
    t->right.front() = -.5F;
    return t;
}
} // namespace
TEST_CASE("A linked sequence with an independent variation retains its exact clock")
{
    auto p = draft();
    p.sequence = {0, 0, 0};
    REQUIRE(addPattern(p, "Corte", BarRange{1, 2}, 1));
    CHECK(p.sequence == std::vector<int>{0, 0, 1, 0});
    p.muted[3] = true;
    REQUIRE(switchPattern(p, 0));
    p.levels[3] = 50;
    p.parts[0].gain = 50;
    const auto s = arrange(p, true);
    REQUIRE(s.bars == 8);
    CHECK(occupied(s)->last == 7);
    CHECK_FALSE(occupied(s, 5, 6));
    const auto mix = render(p, 1, 8, impulse, true);
    REQUIRE(mix->left.size() == 768000);
    for (const auto i : {0U, 192000U, 576000U})
    {
        CHECK(mix->left[i] == .125F);
        CHECK(mix->right[i] == -.125F);
    }
    CHECK(mix->left[384000] == 0.F);
    CHECK_THROWS(render(p, 5, 6, impulse, true));
    CHECK_THROWS(render(p, 1, 9, impulse, true));
    CHECK_THROWS(render(p, 1, 3, impulse));
    REQUIRE(addPattern(p, "Nuevo", {}, 0));
    CHECK(p.sequence.size() == 4);
    CHECK(p.parts.empty());
}
TEST_CASE("Selection copied across a bar boundary retains the source offset")
{
    auto p = draft();
    p.parts[0].start = 8;
    CHECK_FALSE(addPattern(p, "Copia", BarRange{2, 1}, 0));
    CHECK_FALSE(addPattern(p, "Copia", BarRange{1, 3}, 0));
    CHECK_FALSE(addPattern(p, "", BarRange{1, 1}, 0));
    REQUIRE(addPattern(p, "Copia", BarRange{2, 2}, 0));
    REQUIRE(p.parts.front() == Part{0, 3, 0, 8, 8});
    CHECK(pattern(p, 0).parts.front().start == 8);
}
TEST_CASE("Sequence uses absolute fractional clock boundaries for every repetition")
{
    auto p = draft(12345, 44100);
    p.bars = 8;
    p.sequence = {0, 0, 0, 0};
    const auto mix = render(p, 2, 32, impulse, true);
    const auto first = framesAt(16, 44100, 12345);
    REQUIRE(mix->left.size() == framesAt(512, 44100, 12345) - first);
    for (int bar : {8, 16, 24})
        CHECK(mix->left[framesAt(bar * 16, 44100, 12345) - first] == .5F);
}
TEST_CASE("Full 128-second float WAV publishes exclusively and cancellation leaves no file")
{
    namespace fs = std::filesystem;
    auto p = draft(6000);
    p.bars = 8;
    p.sequence = {0, 0, 0, 0};
    const auto mix = render(p, 1, 32, impulse, true);
    REQUIRE(mix->left.size() == 6144000);
    auto file =
        fs::temp_directory_path() /
        ("dj-export-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".wav");
    std::stop_source stop;
    stop.request_stop();
    CHECK_THROWS(exportMix(file, *mix, stop.get_token()));
    CHECK_FALSE(fs::exists(file));
    exportMix(file, *mix);
    CHECK(fs::file_size(file) == 56 + 8 * 6144000);
    CHECK_THROWS(exportMix(file, *mix));
    std::ifstream data(file, std::ios::binary);
    data.seekg(20);
    CHECK(data.get() == 3);
    data.seekg(22);
    CHECK(data.get() == 2);
    data.seekg(34);
    CHECK(data.get() == 32);
    data.close();
    CHECK(fs::remove(file));
}
TEST_CASE("Synced takes fit project bars without shifting a split or borrowing trimmed frames")
{
    for (const int rate : {44100, 48000})
        for (const int tempo : {9600, 12500})
        {
            auto p = draft(12000, rate);
            auto &take = p.clips.front();
            take.synced = true;
            take.bars = 2;
            take.frames = framesAt(32, rate, tempo);
            p.parts.front().length = 32;
            const auto read = [](const Clip &c)
            {
                auto t = impulse(c);
                for (std::size_t i = 0; i < c.frames; ++i)
                {
                    t->left[i] = static_cast<float>(i) / static_cast<float>(c.frames);
                    t->right[i] = i < c.frames / 2 ? -.25F : .75F;
                }
                return t;
            };
            const auto bar = framesAt(16, rate, p.bpm100);
            const auto all = render(p, 1, 2, read);
            REQUIRE(all->left.size() == bar * 2);
            CHECK(all->left[bar] == .5F);
            CHECK(all->left.back() > .9999F);
            CHECK(all->left[bar / 2] == .25F);
            p.parts = {{0, 3, 0, 0, 9}, {0, 3, 9, 9, 23}};
            CHECK(render(p, 1, 2, read)->left == all->left);
            const auto second = render(p, 2, 2, read);
            CHECK(std::equal(second->left.begin(), second->left.end(),
                             all->left.begin() + static_cast<std::ptrdiff_t>(bar)));
            p.parts = {{0, 3, 0, 16, 16}};
            CHECK(render(p, 1, 1, read)->left == second->left);
            p.parts.front().offset = 0;
            CHECK(render(p, 1, 1, read)->right.back() == -.25F);
            take.synced = false;
            CHECK_FALSE(valid(p));
        }
}
} // namespace dj::clips
