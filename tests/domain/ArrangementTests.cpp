#include "audio/engine/ArrangementRender.h"
#include "domain/Arrangement.h"
#include "domain/Sequence.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace dj::clips
{
namespace
{
auto example(int rate = 48000, int bpm100 = 12000, int bars = 1) -> Project
{
    Clip clip{"take_A", "Toma ①", 0, bars, rate, framesAt(bars * kBar, rate, bpm100)};
    return {"draft-1", "Edición", bpm100, {clip}, {}};
}

auto silence(const Clip &clip) -> std::unique_ptr<audio::Track>
{
    auto track = std::make_unique<audio::Track>();
    track->sampleRateHz = clip.rate;
    track->left.resize(clip.frames);
    track->right.resize(clip.frames);
    return track;
}

// A nonperiodic index ramp flags any lost or duplicated frame without audio I/O.
auto indices(const Clip &clip) -> std::unique_ptr<audio::Track>
{
    auto track = silence(clip);
    for (std::size_t i = 0; i < clip.frames; ++i)
    {
        track->left[i] = static_cast<float>(i + 1) / static_cast<float>(clip.frames);
        track->right[i] = -track->left[i];
    }
    return track;
}
} // namespace

TEST_CASE("Piano pitch and lane labels survive group edits, slices and sequence assembly",
          "[clips][piano]")
{
    auto project = example();
    project.laneNames = {"Platillos", "Voz", "Bajo", "Percusión"};
    project.clips[0].rootNote = 48;
    REQUIRE(place(project, {0, 2, 14, 0, 8, 83, -7}));
    REQUIRE(place(project, {0, 0, 14, 0, 8, 92, 12}));
    CHECK_FALSE(place(project, {0, 2, 15, 0, 1, 100, 4}));
    REQUIRE(duplicateParts(project, std::array{0, 1}, 24, 1));
    REQUIRE(moveParts(project, std::array{2, 3}, 1, 0));
    CHECK(project.parts[2].semitones == -7);
    CHECK(project.parts[3].semitones == 12);
    REQUIRE(cut(project, 0, 16, 17));
    CHECK(project.parts[0].semitones == -7);
    CHECK(project.parts[1] == Part{0, 2, 17, 3, 5, 83, -7});
    REQUIRE(addPattern(project, "Corte", BarRange{2, 2}, 0));
    REQUIRE(switchPattern(project, 1));
    REQUIRE(project.parts.size() == 2);
    CHECK(project.parts.front() == Part{0, 2, 1, 3, 5, 83, -7});
    CHECK(project.parts.back().semitones == 12);
    CHECK(project.laneNames[2] == "Bajo");
    const auto sequence = arrange(project, true);
    REQUIRE(sequence.regions.size() == 7);
    CHECK(sequence.regions.back().part.semitones == 12);
    CHECK(sequence.regions.back().part.start == kEnd);
}

TEST_CASE("Piano rejects out-of-range notes and invalid lane names in every pattern",
          "[clips][piano]")
{
    auto project = example();
    CHECK(project.clips.front().rootNote == 60);
    for (const int delta :
         {std::numeric_limits<int>::min(), -13, 13, std::numeric_limits<int>::max()})
        CHECK_FALSE(fits(project, {0, 0, 0, 0, 1, 100, delta}));
    for (const int root :
         {std::numeric_limits<int>::min(), -1, 128, std::numeric_limits<int>::max()})
    {
        project.clips.front().rootNote = root;
        CHECK_FALSE(valid(project));
    }
    project.clips.front().rootNote = 0;
    CHECK_FALSE(fits(project, {0, 0, 0, 0, 1, 100, -1}));
    REQUIRE(place(project, {0, 0, 0, 0, 1, 100, 12}));
    REQUIRE(addPattern(project, "Otra", std::nullopt, 0));
    REQUIRE(switchPattern(project, 1));
    project.clips.front().rootNote = 116;
    CHECK_FALSE(valid(project));
    project.clips.front().rootNote = 115;
    REQUIRE(valid(project));
    project.laneNames[3] = "  ";
    CHECK_FALSE(valid(project));
    project.laneNames[3] = "Voz\nprincipal";
    CHECK_FALSE(valid(project));
}

TEST_CASE("Grid rounds once from the capture anchor, including half-frame ties")
{
    CHECK(framesAt(0, 44100, 12000) == 0);
    CHECK(framesAt(1, 44100, 12000) == 5513);
    CHECK(framesAt(2, 44100, 12000) == 11025);
    CHECK(framesAt(128, 44100, 12345) == 685881);
    CHECK(framesAt(128, 48000, 12345) == 746537);
    CHECK(framesAt(128, 48000, 6000) == 1536000);
    CHECK(framesAt(128, 48000, 20000) == 460800);
    CHECK(framesAt(std::numeric_limits<int>::max(), 48000, 6000) == 25769803764000ULL);
    CHECK(framesAt(-1, 44100, 12000) == 0);
    CHECK(framesAt(1, 96000, 12000) == 0);
    CHECK(framesAt(1, 48000, 5999) == 0);
    CHECK(framesAt(1, 48000, 20001) == 0);
}

TEST_CASE("Projects admit bounded UTF-8 labels and safe unique bank IDs")
{
    Project project{"project", "😀", 12000, {}, {}};
    CHECK(valid(project));
    for (const auto *name :
         {"", "\x7f", "\xc0\x80", "\xe0\x90\x80", "\xed\xa0\x80", "\xf0\x8f\xbf\xbf",
          "\xf4\x90\x80\x80", "\xf5", "\xf0\x90", "\xef", "\xc2x", "a\n"})
    {
        project.name = name;
        CHECK_FALSE(valid(project));
    }
    project.name = std::string(120, 'a');
    CHECK(valid(project));
    project.name += 'a';
    CHECK_FALSE(valid(project));
    CHECK(validId(std::string(64, 'A')));
    CHECK_FALSE(validId(std::string(65, 'A')));
    CHECK_FALSE(validId(""));
    CHECK_FALSE(validId("../bad"));
    CHECK_FALSE(validId("é"));
    project = example();
    auto clip = project.clips.front();
    clip.id = "TAKE_a";
    project.clips.push_back(clip);
    CHECK_FALSE(valid(project));
    project.clips.clear();
    for (int i = 0; i < 256; ++i)
    {
        clip.id = std::to_string(i);
        project.clips.push_back(clip);
    }
    CHECK(valid(project));
    project.clips.push_back(clip);
    CHECK_FALSE(valid(project));
}

TEST_CASE("Bank entries tolerate exactly one frame of anchor-dependent rounding")
{
    auto project = example();
    auto &clip = project.clips[0];
    for (const auto count : {95999ULL, 96000ULL, 96001ULL})
    {
        clip.frames = count;
        CHECK(valid(project));
    }
    for (const auto count : {0ULL, 95998ULL, 96002ULL, ~0ULL})
    {
        clip.frames = count;
        CHECK_FALSE(valid(project));
    }
    clip.frames = 96000;
    clip.source = 2;
    CHECK(valid(project));
    clip.source = -1;
    CHECK_FALSE(valid(project));
    clip.source = 3;
    CHECK_FALSE(valid(project));
    clip.source = 1;
    clip.bars = 3;
    CHECK_FALSE(valid(project));
    clip.bars = 1;
    clip.rate = 96000;
    CHECK_FALSE(valid(project));
    clip.rate = 48000;
    clip.id = "a/b";
    CHECK_FALSE(valid(project));
}

TEST_CASE("Synced takes retain deck frames at a different project tempo", "[clips]")
{
    for (const auto rate : {44100, 48000})
    {
        auto project = example(rate);
        auto &clip = project.clips.front();
        clip.frames = 92805;
        CHECK_FALSE(valid(project));
        clip.synced = true;
        CHECK(valid(project));
        CHECK(clipFrame(clip, 0, project.bpm100) == 0);
        CHECK(clipFrame(clip, 1, project.bpm100) == 5800);
        CHECK(clipFrame(clip, 8, project.bpm100) == 46403);
        CHECK(clipFrame(clip, kBar, project.bpm100) == clip.frames);
        CHECK(clipFrame(clip, -1, project.bpm100) == 0);
        CHECK(clipFrame(clip, kBar + 1, project.bpm100) == 0);
        CHECK(clipFrame(clip, 8, 13456) == 46403);
        clip.synced = false;
        CHECK(clipFrame(clip, 8, project.bpm100) == framesAt(8, rate, project.bpm100));
    }
}

TEST_CASE("Synced takes require a deck, a whole supported bar count and bounded PCM", "[clips]")
{
    auto project = example(44100, 12000, 8);
    auto &clip = project.clips.front();
    clip.synced = true;
    clip.frames = 32 * 44100;
    CHECK(valid(project));
    SECTION("deck B")
    {
        clip.source = 1;
        CHECK(valid(project));
    }
    SECTION("master")
    {
        clip.source = 2;
        CHECK_FALSE(valid(project));
    }
    SECTION("over the frame limit")
    {
        ++clip.frames;
        CHECK_FALSE(valid(project));
    }
    SECTION("fewer source frames than ticks")
    {
        clip.frames = 127;
        CHECK_FALSE(valid(project));
        CHECK(clipFrame(clip, 1, project.bpm100) == 0);
    }
    SECTION("partial bar")
    {
        clip.bars = 1;
        clip.steps = 4;
        CHECK_FALSE(valid(project));
    }
    SECTION("unsupported number of bars")
    {
        clip.bars = std::numeric_limits<int>::max();
        CHECK_FALSE(valid(project));
        CHECK(clipFrame(clip, 1, project.bpm100) == 0);
    }
    SECTION("unsupported rate")
    {
        clip.rate = 96000;
        CHECK_FALSE(valid(project));
    }
}

TEST_CASE("Conserving pitch requires a synced take within the inclusive speed bounds", "[clips]")
{
    for (const auto rate : {44100, 48000})
    {
        auto project = example(rate);
        auto &clip = project.clips.front();
        CHECK_FALSE(clip.preservePitch);
        CHECK_FALSE(canPreservePitch(clip, project.bpm100));
        clip.preservePitch = true;
        CHECK_FALSE(valid(project));

        clip.synced = true;
        CHECK(canPreservePitch(clip, project.bpm100));
        CHECK(valid(project));
        CHECK_FALSE(canPreservePitch(clip, 5999));
        CHECK_FALSE(canPreservePitch(clip, 20001));
        const auto nominal = framesAt(clip.ticks(), rate, project.bpm100);
        for (const auto frames : {nominal / 4, nominal * 4})
        {
            clip.frames = frames;
            CHECK(canPreservePitch(clip, project.bpm100));
            CHECK(valid(project));
        }
        for (const auto frames : {nominal / 4 - 1, nominal * 4 + 1})
        {
            clip.frames = frames;
            CHECK_FALSE(canPreservePitch(clip, project.bpm100));
            CHECK_FALSE(valid(project));
        }
        clip.preservePitch = false;
        CHECK(valid(project));
        clip.source = 2;
        CHECK_FALSE(canPreservePitch(clip, project.bpm100));
    }
}

TEST_CASE("Short samples use their exact step count and frame count")
{
    for (const auto rate : {44100, 48000})
    {
        auto project = example(rate, 12345);
        auto &clip = project.clips.front();
        CHECK(clip.ticks() == kBar);
        for (const int steps : {1, 2, 4, 8, kBar})
        {
            clip.steps = steps;
            clip.frames = framesAt(steps, rate, project.bpm100);
            for (const int origin : {0, 1, 3})
            {
                clip.source = origin;
                REQUIRE(valid(project));
                CHECK(clip.ticks() == steps);
                CHECK(fits(project, {0, 0, kEnd - steps, 0, steps}));
                CHECK_FALSE(fits(project, {0, 0, 0, 0, steps + 1}));
                CHECK_FALSE(fits(project, {0, 0, 0, 1, steps}));
            }
            ++clip.frames;
            CHECK_FALSE(valid(project));
            clip.frames -= 2;
            CHECK_FALSE(valid(project));
        }
    }
}

TEST_CASE("Deck takes preserve arbitrary step counts through eight bars", "[clips][slice]")
{
    for (const auto rate : {44100, 48000})
        for (const auto bpm : {6000, 12345, 20000})
        {
            auto project = example(rate, bpm);
            auto &clip = project.clips.front();
            for (const auto source : {0, 1})
            {
                clip.source = source;
                for (int steps = 1; steps <= kEnd; ++steps)
                {
                    clip.steps = steps;
                    clip.frames = framesAt(steps, rate, bpm);
                    REQUIRE(valid(project));
                    CHECK(fits(project, {0, 0, kEnd - steps, 0, steps}));
                    CHECK_FALSE(fits(project, {0, 0, kEnd - steps + 1, 0, steps}));
                }
                clip.steps = kEnd + 1;
                clip.frames = framesAt(clip.steps, rate, bpm);
                CHECK_FALSE(valid(project));
            }
        }
}

TEST_CASE("Origins and lengths distinguish short sounds from recorded takes")
{
    auto project = example();
    auto &clip = project.clips.front();
    clip.source = 3;
    CHECK_FALSE(valid(project));
    clip.steps = kBar;
    REQUIRE(valid(project));
    for (const int steps : {-1, 3, 5, 17, 32})
    {
        clip.steps = steps;
        clip.frames = framesAt(steps, clip.rate, project.bpm100);
        CHECK_FALSE(valid(project));
    }
    clip.steps = kBar;
    clip.frames = framesAt(kBar, clip.rate, project.bpm100);
    clip.source = 2;
    CHECK_FALSE(valid(project));
    clip.source = 3;
    clip.bars = 2;
    CHECK_FALSE(valid(project));
}

TEST_CASE("Moving and repeating parts is bounded, collision-free and atomic")
{
    auto project = example();
    REQUIRE(place(project, {0, 0, 0, 0, 16}));
    REQUIRE(place(project, {0, 0, 16, 0, 16}));
    REQUIRE(place(project, {0, 1, 0, 0, 16}));
    const auto saved = project.parts;
    CHECK_FALSE(place(project, {0, 0, 1, 0, 16}, 0));
    CHECK_FALSE(place(project, {0, 1, 1, 0, 16}, 0));
    CHECK_FALSE(place(project, {0, 0, 32, 0, 16}, -2));
    CHECK_FALSE(place(project, {0, 0, 32, 0, 16}, 3));
    constexpr auto kMax = std::numeric_limits<int>::max();
    for (const auto part : std::vector<Part>{{0, 0, 113, 0, 16},
                                             {0, 0, -1, 0, 1},
                                             {0, 0, 64, 1, 16},
                                             {0, 0, 64, -1, 1},
                                             {0, 0, 64, 0, 0},
                                             {0, 0, 64, 0, kMax},
                                             {0, 0, kMax, 0, 1},
                                             {0, 0, 64, kMax, 1},
                                             {-1, 0, 64, 0, 1},
                                             {1, 0, 64, 0, 1},
                                             {0, -1, 64, 0, 1},
                                             {0, 4, 64, 0, 1}})
        CHECK_FALSE(place(project, part));
    CHECK(project.parts == saved);
    CHECK(fits(project, {0, 1, 112, 0, 16}, 0));
    CHECK(project.parts == saved);
    REQUIRE(place(project, {0, 1, 112, 0, 16}, 0));
    CHECK(project.parts[0] == Part{0, 1, 112, 0, 16});
    project.parts.push_back(project.parts.front());
    CHECK_FALSE(valid(project));
    CHECK_FALSE(place(project, {0, 0, 32, 0, 16}));
}

TEST_CASE("Cuts use absolute ticks and preserve the right fragment's source offset")
{
    auto project = example();
    REQUIRE(place(project, {0, 1, 48, 2, 12}));
    const auto saved = project.parts;
    CHECK_FALSE(cut(project, -1, 49, 50));
    CHECK_FALSE(cut(project, 1, 49, 50));
    CHECK_FALSE(cut(project, 0, 47, 49));
    CHECK_FALSE(cut(project, 0, 59, 61));
    CHECK_FALSE(cut(project, 0, 50, 49));
    CHECK_FALSE(cut(project, 0, 48, 48));
    CHECK_FALSE(cut(project, 0, 60, 60));
    CHECK(project.parts == saved);
    REQUIRE(cut(project, 0, 52, 56));
    CHECK(project.parts == std::vector<Part>{{0, 1, 48, 2, 4}, {0, 1, 56, 10, 4}});
    REQUIRE(cut(project, 1, 56, 57));
    REQUIRE(cut(project, 0, 51, 52));
    CHECK(project.parts == std::vector<Part>{{0, 1, 48, 2, 3}, {0, 1, 57, 11, 3}});
    REQUIRE(cut(project, 0, 48, 51));
    REQUIRE(cut(project, 0, 57, 60));
    CHECK(project.parts.empty());
    CHECK(project.clips.size() == 1);
}

TEST_CASE("Four lanes preserve gain and obey the selected pattern's duration")
{
    auto project = example();
    project.bars = 1;
    for (int lane = 0; lane < kLanes; ++lane)
        REQUIRE(place(project, {0, lane, 0, 0, kBar, 42}));
    CHECK_FALSE(place(project, {0, 3, kBar, 0, 1}));
    CHECK_FALSE(place(project, {0, 0, 0, 0, kBar, -1}, 0));
    CHECK_FALSE(place(project, {0, 0, 0, 0, kBar, 101}, 0));
    REQUIRE(cut(project, 3, 8, 8));
    CHECK(project.parts[3] == Part{0, 3, 0, 0, 8, 42});
    CHECK(project.parts[4] == Part{0, 3, 8, 8, 8, 42});
    project.levels[3] = 101;
    CHECK_FALSE(valid(project));
}

TEST_CASE("Pattern switches preserve edits and sequence repeats refer to stable identities")
{
    auto project = example();
    REQUIRE(place(project, {0, 1, 12, 0, 8}));
    project.others.push_back({.id = 3, .title = "Corte", .bars = 2});
    project.sequence = {0, 0, 3, 0};
    const auto base = pattern(project, 0);

    REQUIRE(switchPattern(project, 3));
    REQUIRE(valid(project));
    CHECK(project.bars == 2);
    project.levels[1] = 71;
    project.muted[3] = true;
    REQUIRE(place(project, {0, 3, 16, 2, 4, 67}));
    const auto edited = pattern(project, 3);
    CHECK(edited != base);
    CHECK_FALSE(switchPattern(project, 99));
    CHECK(pattern(project, 99).id == -1);
    REQUIRE(switchPattern(project, 0));
    CHECK(pattern(project, 0) == base);
    CHECK(pattern(project, 3) == edited);
    CHECK(project.sequence == std::vector<int>{0, 0, 3, 0});
}

TEST_CASE("Arrangement rejects dangling sequence links and malformed dormant patterns")
{
    auto project = example();
    for (auto id = 1; id < kMaxPatterns; ++id)
        project.others.push_back({.id = id});
    project.sequence.assign(kMaxBlocks, 0);
    REQUIRE(valid(project));
    SECTION("too many patterns") { project.others.push_back({.id = kMaxPatterns}); }
    SECTION("duplicate pattern ID") { project.others.front().id = project.patternId; }
    SECTION("dangling reference") { project.sequence.front() = -1; }
    SECTION("too many blocks") { project.sequence.push_back(1); }
    SECTION("dormant overlap")
    {
        project.others.front().parts = {{0, 2, 4, 0, 8}, {0, 2, 5, 0, 8}};
    }
    CHECK_FALSE(valid(project));
}

TEST_CASE("Used bars cover active lanes, retain gaps and exclude unoccupied outer bars")
{
    auto project = example();
    CHECK_FALSE(usedBars(project));
    REQUIRE(place(project, {0, 0, 112, 0, 16}));
    REQUIRE(place(project, {0, 1, 15, 0, 16}));
    auto range = usedBars(project);
    REQUIRE(range);
    CHECK(range->first == 1);
    CHECK(range->last == 8);

    REQUIRE(cut(project, 1, 15, 16));
    range = usedBars(project);
    REQUIRE(range);
    CHECK(range->first == 2);
    CHECK(range->last == 8);

    REQUIRE(cut(project, 0, 112, 128));
    REQUIRE(place(project, {0, 1, 31, 15, 1}));
    range = usedBars(project);
    REQUIRE(range);
    CHECK(range->first == 2);
    CHECK(range->last == 2);

    project.parts.front().start = std::numeric_limits<int>::max();
    CHECK_FALSE(usedBars(project));
}

TEST_CASE("Repeating a trimmed fragment preserves its source samples at both rates")
{
    constexpr auto kTempo = 12345;
    for (const auto rate : {44100, 48000})
    {
        auto project = example(rate, kTempo);
        REQUIRE(place(project, {0, 1, 25, 0, 12}));
        REQUIRE(cut(project, 0, 25, 28));
        REQUIRE(project.parts.front() == Part{0, 1, 28, 3, 9});
        auto repeat = project.parts.front();
        repeat.start += repeat.length;
        REQUIRE(place(project, repeat));

        const auto bars = usedBars(project);
        REQUIRE(bars);
        REQUIRE(bars->first == 2);
        REQUIRE(bars->last == 3);
        const auto mix = render(project, bars->first, bars->last, indices);
        const auto source = indices(project.clips.front());
        const auto frame = [=](int tick) { return framesAt(tick, rate, kTempo); };
        const auto count = frame(48) - frame(16);
        CHECK(mix->sampleRateHz == rate);
        REQUIRE(mix->left.size() == count);
        REQUIRE(mix->right.size() == count);
        std::vector<float> expected(count);
        for (const int start : {28, 37})
            for (auto at = frame(start); at < frame(start + 9); ++at)
                expected[at - frame(16)] =
                    source->left[std::min(frame(3) + at - frame(start), frame(12) - 1)];
        CHECK(mix->left == expected);
        std::ranges::transform(expected, expected.begin(), [](float sample) { return -sample; });
        CHECK(mix->right == expected);
    }
}

TEST_CASE("Arbitrary splits of a displaced take preserve both channels sample-for-sample")
{
    auto project = example(44100, 12345, 4);
    REQUIRE(place(project, {0, 0, 7, 1, 63}));
    const auto whole = render(project, 1, 5, indices);
    REQUIRE(cut(project, 0, 19, 19));
    REQUIRE(cut(project, 1, 34, 34));
    std::reverse(project.parts.begin(), project.parts.end());
    const auto split = render(project, 1, 5, indices);
    CHECK(split->sampleRateHz == 44100);
    CHECK(split->left == whole->left);
    CHECK(split->right == whole->right);
    const auto range = render(project, 3, 4, indices);
    const auto start = framesAt(32, 44100, 12345);
    CHECK(range->left.size() == framesAt(64, 44100, 12345) - start);
    CHECK(std::equal(range->left.begin(), range->left.end(), whole->left.begin() + 171470));
}

TEST_CASE("The render keeps outer silence, the removed beat and repeated occurrences")
{
    auto project = example();
    REQUIRE(place(project, {0, 0, 4, 0, 16}));
    REQUIRE(cut(project, 0, 8, 12));
    REQUIRE(place(project, {0, 0, 20, 0, 4}));
    int reads = 0;
    const auto output = render(project, 1, 2,
                               [&](const Clip &clip)
                               {
                                   ++reads;
                                   return indices(clip);
                               });
    CHECK(reads == 1);
    REQUIRE(output->left.size() == 192000);
    const auto original = indices(project.clips[0]);
    std::vector<float> expected(192000);
    std::copy_n(original->left.begin(), 24000, expected.begin() + 24000);
    std::copy_n(original->left.begin() + 48000, 48000, expected.begin() + 72000);
    std::copy_n(original->left.begin(), 24000, expected.begin() + 120000);
    CHECK(output->left == expected);
}

TEST_CASE("A single stereo gain protects peaks and leaves quiet passages unchanged when possible")
{
    auto project = example();
    REQUIRE(place(project, {0, 0, 0, 0, 16}));
    const auto load = [](const Clip &clip)
    {
        auto track = silence(clip);
        track->left[0] = 0.25F;
        track->right[0] = -0.75F;
        track->left.back() = 0.75F;
        return track;
    };
    const auto one = render(project, 1, 1, load);
    CHECK(one->right[0] == -0.75F);
    REQUIRE(place(project, {0, 1, 0, 0, 1}));
    const auto both = render(project, 1, 1, load);
    CHECK(both->right[0] == -1.0F);
    CHECK(both->left[0] == 1.0F / 3.0F);
    CHECK(both->left.back() == 0.5F);
}

TEST_CASE("Mixed rates interpolate in source time and preserve exact split boundaries")
{
    auto project = example(44100);
    project.clips.push_back({"other", "B", 1, 1, 48000, 96000});
    REQUIRE(place(project, {0, 0, 0, 0, 16}));
    REQUIRE(place(project, {1, 1, 16, 0, 16}));
    const auto load = [](const Clip &clip)
    {
        auto track = silence(clip);
        track->left[1] = 1.0F;
        track->right.back() = -1.0F;
        return track;
    };
    const auto selected = render(project, 1, 1, load);
    CHECK(selected->sampleRateHz == 44100);
    const auto all = render(project, 1, 2, load);
    CHECK(all->sampleRateHz == 48000);
    REQUIRE(all->left.size() == 192000);
    CHECK(all->left[1] == 44100.0F / 48000.0F);
    CHECK(all->right[95999] == -1.0F);
    CHECK(all->left[96001] == 1.0F);
    REQUIRE(cut(project, 0, 7, 7));
    const auto split = render(project, 1, 2, load);
    CHECK(split->left == all->left);
    CHECK(split->right == all->right);
}

TEST_CASE("Rendering accounts for a capture anchor one frame away from the grid")
{
    auto project = example(48000, 12345);
    REQUIRE(place(project, {0, 0, 0, 0, 16}));
    auto &clip = project.clips.front();
    --clip.frames;
    const auto shorter = render(project, 1, 1, indices);
    REQUIRE(shorter->left.size() == 93317);
    CHECK(shorter->left.back() == 1.0F);
    clip.frames += 2;
    const auto longer = render(project, 1, 1, indices);
    REQUIRE(longer->left.size() == 93317);
    CHECK(longer->left.back() == 93317.0F / 93318.0F);
    REQUIRE(cut(project, 0, 11, 11));
    CHECK(render(project, 1, 1, indices)->left == longer->left);
}

TEST_CASE("Rounding cannot pull the next removed source sample into a moved part")
{
    auto project = example(44100);
    // Tick 1 is 5512 frames long, tick 0 is 5513.
    REQUIRE(place(project, {0, 0, 0, 1, 1}));
    const auto output = render(project, 1, 1,
                               [](const Clip &clip)
                               {
                                   auto track = silence(clip);
                                   track->left[11025] = 1.0F;
                                   return track;
                               });
    CHECK(std::all_of(output->left.begin(), output->left.end(), [](float x) { return x == 0; }));
}

TEST_CASE("Eight bars of silence at minimum tempo retain their full duration")
{
    auto project = example(48000, 6000, 8);
    REQUIRE(place(project, {0, 0, 0, 0, 128}));
    const auto output = render(project, 1, 8, silence);
    CHECK(output->left.size() == 1536000);
    CHECK(output->right == output->left);
    CHECK(std::all_of(output->left.begin(), output->left.end(), [](float x) { return x == 0; }));
}

TEST_CASE("A failed load or overflow cannot publish a partial mix")
{
    auto project = example();
    REQUIRE(place(project, {0, 0, 0, 0, 16}));
    REQUIRE(place(project, {0, 1, 0, 0, 16}));
    const auto large = [](const Clip &clip)
    {
        auto track = silence(clip);
        track->left.back() = std::numeric_limits<float>::max();
        return track;
    };
    CHECK_THROWS_AS(render(project, 1, 1, large), std::runtime_error);
    const auto fail = [](const Clip &) -> std::unique_ptr<audio::Track> { throw std::bad_alloc{}; };
    CHECK_THROWS_AS(render(project, 1, 1, fail), std::runtime_error);
}

TEST_CASE("Render rejects invalid or empty ranges and inconsistent decoded takes")
{
    auto project = example();
    REQUIRE(place(project, {0, 0, 0, 0, 16}));
    CHECK_THROWS_AS(render(project, 0, 1, silence), std::runtime_error);
    CHECK_THROWS_AS(render(project, 2, 1, silence), std::runtime_error);
    CHECK_THROWS_AS(render(project, 1, 9, silence), std::runtime_error);
    CHECK_THROWS_AS(render(project, 2, 8, silence), std::runtime_error);
    CHECK_THROWS_AS(render(project, 1, 1, {}), std::runtime_error);
    const auto invalid = [](const Clip &) { return std::unique_ptr<audio::Track>{}; };
    CHECK_THROWS_AS(render(project, 1, 1, invalid), std::runtime_error);
    for (int variant = 0; variant < 5; ++variant)
    {
        const auto damaged = [variant](const Clip &clip)
        {
            auto track = silence(clip);
            if (variant == 0)
                track->left.pop_back();
            else if (variant == 1)
                track->right.clear();
            else if (variant == 2)
                track->sampleRateHz = 44100;
            else if (variant == 3)
                track->left.back() = std::numeric_limits<float>::quiet_NaN();
            else
                track->right[0] = std::numeric_limits<float>::infinity();
            return track;
        };
        CHECK_THROWS_AS(render(project, 1, 1, damaged), std::runtime_error);
    }
    project.parts[0].clip = 9;
    CHECK_THROWS_AS(render(project, 1, 1, silence), std::runtime_error);
}
} // namespace dj::clips
