#include "audio/engine/ArrangementRender.h"
#include "domain/Sequence.h"
#include "infrastructure/MixExport.h"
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
} // namespace dj::clips
