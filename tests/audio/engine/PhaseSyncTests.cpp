#include "audio/engine/BeatPhase.h"
#include "audio/engine/Engine.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace dj::audio
{
namespace
{
constexpr double kDuration = 6.;
constexpr double kPositionTolerance = 1. / 48000.;
constexpr double kPhaseTolerance = 3. / 44100.;
constexpr PhaseGrid kPlain{{{11, 120., 0.}, {29, 120., 0.}}};
constexpr PhaseGrid kMixed{{{11, 120., .15}, {29, 108., .27}}};

auto silentTrack(int rate) -> std::unique_ptr<Track>
{
    auto track = std::make_unique<Track>();
    track->sampleRateHz = rate;
    track->left.resize(static_cast<std::size_t>(rate * kDuration));
    track->right.resize(track->left.size());
    return track;
}

struct Rig
{
    Engine engine;
    std::array<float, 512> left{}, right{};

    explicit Rig(int rate, int sourceA = 48000, int sourceB = 44100)
    {
        REQUIRE(engine.prepare(rate));
        REQUIRE(engine.load(Deck::a, silentTrack(sourceA), {kPlain[0].generation}));
        REQUIRE(engine.load(Deck::b, silentTrack(sourceB), {kPlain[1].generation}));
        render(16);
    }

    auto render(int frames) -> Snapshot
    {
        engine.render(left.data(), right.data(), frames);
        const auto silent = [frames](const auto &channel)
        {
            return std::all_of(channel.begin(), channel.begin() + frames,
                               [](float v) { return v == 0; });
        };
        CHECK(silent(left));
        CHECK(silent(right));
        return engine.snapshot();
    }

    void speed(float a, float b)
    {
        REQUIRE(engine.setPerformance(Deck::a, {.speed = a}));
        REQUIRE(engine.setPerformance(Deck::b, {.speed = b}));
    }

    void play(double a, double b)
    {
        REQUIRE(engine.seek(Deck::a, a));
        REQUIRE(engine.seek(Deck::b, b));
        REQUIRE(engine.play(Deck::a));
        REQUIRE(engine.play(Deck::b));
        const auto snapshot = render(16);
        REQUIRE(snapshot.decks[0].state == State::playing);
        REQUIRE(snapshot.decks[1].state == State::playing);
    }
};

auto fraction(const DeckSnapshot &deck, const BeatReference &reference) -> double
{
    const auto cycles = (deck.positionSeconds - reference.anchorSeconds) * reference.bpm / 60.;
    return cycles - std::floor(cycles);
}

void checkUnmoved(const Snapshot &result, const Snapshot &baseline)
{
    CHECK(result.clockFrames == baseline.clockFrames);
    for (std::size_t i = 0; i < result.decks.size(); ++i)
    {
        CHECK(result.decks[i].positionSeconds == baseline.decks[i].positionSeconds);
        CHECK(result.decks[i].state == baseline.decks[i].state);
        CHECK(result.decks[i].loadGeneration == baseline.decks[i].loadGeneration);
    }
}
} // namespace

TEST_CASE("Phase Sync seeks the follower to the nearest beat with mixed rates and anchors",
          "[phase-sync]")
{
    for (const int rate : {44100, 48000})
    {
        for (const auto follower : {Deck::a, Deck::b})
        {
            const auto slave = static_cast<std::size_t>(follower);
            const auto master = 1U - slave;
            CAPTURE(rate, slave);
            Rig sync(rate), baseline(rate);
            for (auto *rig : {&sync, &baseline})
            {
                rig->speed(1.125F, 1.25F); // Both decks play at 135 BPM.
                rig->play(1.35, .27 + 2.65 * 60. / 108.);
            }
            const auto before = sync.engine.snapshot();
            const auto ticket = sync.engine.syncPhase(follower, kMixed);
            REQUIRE(ticket != 0);
            CHECK(sync.engine.snapshot().phaseTicket == before.phaseTicket);

            const auto result = sync.render(128);
            const auto unchanged = baseline.render(128);
            CHECK(result.phaseTicket == ticket);
            CHECK(result.aligned);
            CHECK(result.clockFrames == before.clockFrames + 128);
            CHECK(result.clockFrames == unchanged.clockFrames);
            CHECK(result.decks[master].positionSeconds == unchanged.decks[master].positionSeconds);
            const auto actual =
                result.decks[slave].positionSeconds - unchanged.decks[slave].positionSeconds;
            const auto expectedBeatFraction = follower == Deck::a ? .25 : -.25;
            CHECK(std::abs(actual - expectedBeatFraction * 60. / kMixed[slave].bpm) <=
                  kPositionTolerance);
            CHECK(std::abs(fraction(result.decks[0], kMixed[0]) -
                           fraction(result.decks[1], kMixed[1])) <= kPhaseTolerance);
            CHECK(result.decks[slave].state == State::playing);
        }
    }
}

TEST_CASE("Phase Sync compensates for unsettled speed ramps on both decks", "[phase-sync]")
{
    for (const int rate : {44100, 48000})
    {
        CAPTURE(rate);
        Rig sync(rate), baseline(rate);
        for (auto *rig : {&sync, &baseline})
        {
            rig->speed(.75F, 1.5F);
            rig->play(.94, 1.32);
            rig->speed(1.125F, 1.25F);
        }
        const auto ticket = sync.engine.syncPhase(Deck::a, kMixed);
        REQUIRE(ticket != 0);
        const auto result = sync.render(512);
        const auto unchanged = baseline.render(512);
        CHECK(result.phaseTicket == ticket);
        CHECK(result.aligned);
        CHECK(result.clockFrames == unchanged.clockFrames);
        CHECK(result.decks[1].positionSeconds == unchanged.decks[1].positionSeconds);
        CHECK(std::abs(std::remainder(fraction(result.decks[0], kMixed[0]) -
                                          fraction(result.decks[1], kMixed[1]),
                                      1.)) <= kPhaseTolerance);
        const auto next = sync.render(128);
        CHECK(next.phaseTicket == ticket);
        CHECK(std::abs(std::remainder(
                  fraction(next.decks[0], kMixed[0]) - fraction(next.decks[1], kMixed[1]), 1.)) <=
              kPhaseTolerance);
    }
}

namespace
{
constexpr PhaseGrid kMatchedTempo{{{11, 96., .15}, {29, 87.99, .27}}};

auto renderTempoWindow(Rig &rig, int block, int blocks) -> Snapshot
{
    for (int i = 1; i < blocks; ++i)
        rig.engine.render(rig.left.data(), rig.right.data(), block);
    return rig.render(block);
}

void checkPulseRate(Rig &rig, int rate, int block, double expectedB)
{
    const auto start = renderTempoWindow(rig, block, rate / (10 * block));
    const auto end = renderTempoWindow(rig, block, rate / block);
    const auto elapsed = static_cast<double>(end.clockFrames - start.clockFrames) / rate;
    // File seconds differ between decks. Convert each playhead's advance to musical pulses.
    for (std::size_t i = 0; i < end.decks.size(); ++i)
    {
        REQUIRE(end.decks[i].state == State::playing);
        const auto advance = end.decks[i].positionSeconds - start.decks[i].positionSeconds;
        const auto bpm = advance * kMatchedTempo[i].bpm / elapsed;
        CHECK(std::abs(bpm - (i == 0 ? 96. : expectedB)) < .001);
    }
}

void checkMatchedTempo(int output, const std::array<int, 2> &source, int block, bool alignPhase)
{
    CAPTURE(output, source[0], source[1], block, alignPhase);
    Rig rig(output, source[0], source[1]);
    rig.speed(1.F, 1.092F);
    rig.play(.50, .63);
    checkPulseRate(rig, output, block, 96.08508);

    rig.speed(1.F, static_cast<float>(96. / 87.99));
    if (alignPhase)
    {
        const auto ticket = rig.engine.syncPhase(Deck::b, kMatchedTempo);
        REQUIRE(ticket != 0);
        const auto result = rig.render(block);
        REQUIRE(result.phaseTicket == ticket);
        REQUIRE(result.aligned);
    }
    checkPulseRate(rig, output, block, 96.);
    if (alignPhase)
    {
        const auto end = rig.engine.snapshot();
        CHECK(std::abs(std::remainder(fraction(end.decks[0], kMatchedTempo[0]) -
                                          fraction(end.decks[1], kMatchedTempo[1]),
                                      1.)) <= kPhaseTolerance);
    }
}

void checkRelativeSync(int outputRate, const std::array<int, 2> &source, int block, Deck follower)
{
    const auto slave = static_cast<std::size_t>(follower);
    const auto master = 1U - slave;
    CAPTURE(outputRate, source[0], source[1], block, slave);
    const std::array speeds =
        follower == Deck::a ? std::array{79.F / 80.F, 1.F} : std::array{1.F, 160.F / 158.F};
    constexpr PhaseGrid kCommon{{{11, 80., .19}, {29, 79., .41}}};
    Rig sync(outputRate, source[0], source[1]);
    sync.speed(speeds[0], speeds[1]);
    // On the fast deck this is 3.4 beats from its original anchor, on an odd beat.
    sync.play(.19 + 1.4 * 60. / 80., .41 + 3.4 * 60. / 158.);
    const auto before = sync.engine.snapshot();
    const auto fastPhase = fraction(before.decks[1], {29, 158., .41});
    CHECK(std::abs(fastPhase - .4) < .01);
    const auto ticket = sync.engine.syncPhase(follower, kCommon);
    REQUIRE(ticket != 0);
    const auto aligned = sync.render(block);
    REQUIRE(aligned.phaseTicket == ticket);
    REQUIRE(aligned.aligned);
    const auto time = static_cast<double>(block) / outputRate;
    CHECK(std::abs(aligned.decks[master].positionSeconds - before.decks[master].positionSeconds -
                   time * speeds[master]) <= kPositionTolerance);
    const auto correction = aligned.decks[slave].positionSeconds -
                            before.decks[slave].positionSeconds - time * speeds[slave];
    const auto expected = (follower == Deck::a ? .3 : -.3) * 60. / kCommon[slave].bpm;
    CHECK(std::abs(correction - expected) <= kPositionTolerance);

    const auto checkPhase = [&](const Snapshot &snapshot)
    {
        const auto slow = fraction(snapshot.decks[0], kCommon[0]);
        const auto fast = fraction(snapshot.decks[1], {29, 158., .41});
        CHECK(std::abs(std::remainder(slow - fraction(snapshot.decks[1], kCommon[1]), 1.)) <=
              kPhaseTolerance);
        CHECK(std::abs(std::remainder(2. * slow - fast, 1.)) <= 2. * kPhaseTolerance);
    };
    checkPhase(aligned);
    const auto blocks = outputRate / block;
    for (int second = 1; second <= 3; ++second)
    {
        for (int remaining = blocks; remaining > 1; --remaining)
            sync.engine.render(sync.left.data(), sync.right.data(), block);
        const auto next = sync.render(block);
        const auto frames = static_cast<std::uint64_t>(second * blocks * block);
        CHECK(next.clockFrames - aligned.clockFrames == frames);
        CHECK(next.phaseTicket == ticket);
        checkPhase(next);
        for (std::size_t i = 0; i < next.decks.size(); ++i)
        {
            CHECK(next.decks[i].state == State::playing);
            const auto advance = static_cast<double>(frames) / outputRate * speeds[i];
            CHECK(std::abs(next.decks[i].positionSeconds - aligned.decks[i].positionSeconds -
                           advance) <= kPositionTolerance);
        }
    }
}
} // namespace

TEST_CASE("96 and 87.99 BPM decks match pulse rates after exact manual or phase sync adjustment",
          "[phase-sync][tempo]")
{
    for (const auto output : {44100, 48000})
        for (const auto block : {128, 256, 512})
            for (const std::array source : {std::array{44100, 48000}, std::array{48000, 44100}})
                for (const bool alignPhase : {false, true})
                    checkMatchedTempo(output, source, block, alignPhase);
}

TEST_CASE("Phase Sync preserves half and double tempo across source rates and odd fast beats",
          "[phase-sync][relative-sync]")
{
    for (const auto follower : {Deck::a, Deck::b})
        for (const auto output : {44100, 48000})
            for (const auto block : {128, 256, 512})
                for (const std::array source : {std::array{44100, 48000}, std::array{48000, 44100}})
                    checkRelativeSync(output, source, block, follower);
}

TEST_CASE("Phase Sync refuses jumps outside the track and mismatched tempo at render",
          "[phase-sync]")
{
    double a = .01;
    double b = .41;
    bool mismatch = false;
    SECTION("nearest beat precedes the first frame") {}
    SECTION("nearest beat exceeds the exclusive end")
    {
        a = 5.98;
        b = .14;
    }
    SECTION("different tempos after a pending speed change")
    {
        a = 1.15;
        b = 1.35;
        mismatch = true;
    }
    Rig sync(48000), baseline(48000);
    for (auto *rig : {&sync, &baseline})
    {
        rig->play(a, b);
        if (mismatch)
            rig->speed(1.125F, 1.F);
    }
    const auto ticket = sync.engine.syncPhase(Deck::a, kPlain);
    REQUIRE(ticket != 0);
    const auto result = sync.render(128);
    CHECK(result.phaseTicket == ticket);
    CHECK(!result.aligned);
    checkUnmoved(result, baseline.render(128));
}

TEST_CASE("Phase Sync rejects invalid references and unavailable transports", "[phase-sync]")
{
    Rig rig(48000);
    rig.play(1.1, 1.2);
    auto grid = kPlain;
    constexpr auto kNaN = std::numeric_limits<double>::quiet_NaN();
    SECTION("unknown follower deck") { CHECK(rig.engine.syncPhase(Deck::count, grid) == 0); }
    SECTION("stale generation on the reference")
    {
        ++grid[1].generation;
        CHECK(rig.engine.syncPhase(Deck::a, grid) == 0);
    }
    SECTION("generation zero cannot identify a track")
    {
        grid[0].generation = 0;
        CHECK(rig.engine.syncPhase(Deck::a, grid) == 0);
    }
    SECTION("invalid BPM or anchor")
    {
        for (const auto bpm : {0., 29.99, 300.01, kNaN})
        {
            grid[0].bpm = bpm;
            CHECK(rig.engine.syncPhase(Deck::a, grid) == 0);
        }
        grid[0].bpm = kPlain[0].bpm;
        for (const auto anchor : {-1., kDuration, kNaN})
        {
            grid[1].anchorSeconds = anchor;
            CHECK(rig.engine.syncPhase(Deck::a, grid) == 0);
        }
    }
    SECTION("pending command or a paused deck")
    {
        REQUIRE(rig.engine.pause(Deck::b));
        CHECK(rig.engine.syncPhase(Deck::a, grid) == 0);
        REQUIRE(rig.render(128).decks[1].state == State::paused);
        CHECK(rig.engine.syncPhase(Deck::a, grid) == 0);
    }
    SECTION("active platter spin")
    {
        REQUIRE(rig.engine.updateSpin(Deck::b, -2.F));
        REQUIRE(rig.render(128).decks[1].spinning);
        CHECK(rig.engine.syncPhase(Deck::a, grid) == 0);
    }
    SECTION("disconnected render path")
    {
        rig.engine.disconnect();
        CHECK(rig.engine.syncPhase(Deck::a, grid) == 0);
    }
    CHECK(rig.engine.snapshot().phaseTicket == 0);
}

TEST_CASE("Phase Sync cannot win against newer commands or an active loop", "[phase-sync]")
{
    Rig sync(48000), baseline(48000);
    for (auto *rig : {&sync, &baseline})
        rig->play(1.15, 1.36);
    const auto ticket = sync.engine.syncPhase(Deck::a, kPlain);
    REQUIRE(ticket != 0);
    SECTION("a newer seek takes precedence")
    {
        for (auto *rig : {&sync, &baseline})
            REQUIRE(rig->engine.seek(Deck::a, 2.));
    }
    SECTION("a newer pause prevents phase movement")
    {
        for (auto *rig : {&sync, &baseline})
            REQUIRE(rig->engine.pause(Deck::a));
    }
    SECTION("a newer playing replacement cancels the request")
    {
        for (auto *rig : {&sync, &baseline})
            REQUIRE(rig->engine.load(Deck::a, silentTrack(48000), {57, {}, true}));
    }
    SECTION("an applied follower loop prevents alignment")
    {
        for (auto *rig : {&sync, &baseline})
            REQUIRE(rig->engine.setPerformance(Deck::a,
                                               {.loopStart = 1., .loopEnd = 1.5, .loop = true}));
    }
    SECTION("an applied reference loop prevents alignment")
    {
        for (auto *rig : {&sync, &baseline})
            REQUIRE(rig->engine.setPerformance(Deck::b,
                                               {.loopStart = 1., .loopEnd = 1.5, .loop = true}));
    }
    const auto result = sync.render(128);
    CHECK(result.phaseTicket == ticket);
    CHECK(!result.aligned);
    checkUnmoved(result, baseline.render(128));
}

TEST_CASE("Measured Sync crosses a changing interval and follows only the requested deck",
          "[phase-sync][measured]")
{
    for (const int rate : {44100, 48000})
        for (const bool measuredMaster : {false, true})
        {
            CAPTURE(rate, measuredMaster);
            auto grid = kPlain;
            grid[0].window = PhaseWindow{{.03, .52, 1.1, 1.6, 2., 2.62}, 6};
            if (measuredMaster)
                grid[1].window = PhaseWindow{{.12, .48, 1.2, 1.7, 2.32}, 5};
            Rig sync(rate);
            sync.play(1.04, measuredMaster ? 1.31 : 1.11);
            const auto before = sync.engine.snapshot();
            const auto error = phaseErrorSeconds(grid, Deck::a, before, 1.);
            REQUIRE(error);
            CHECK(std::abs(*error - .17) < kPositionTolerance);
            const auto ticket = sync.engine.syncPhase(Deck::a, grid);
            REQUIRE(ticket != 0);
            const auto after = sync.render(128);
            REQUIRE(after.phaseTicket == ticket);
            REQUIRE(after.aligned);
            const auto t = 128. / rate;
            CHECK(std::abs(after.decks[0].positionSeconds - before.decks[0].positionSeconds - t -
                           .17) < kPositionTolerance);
            CHECK(std::abs(after.decks[1].positionSeconds - before.decks[1].positionSeconds - t) <
                  kPositionTolerance);
            const auto residual = phaseErrorSeconds(grid, Deck::a, after, 1.);
            REQUIRE(residual);
            CHECK(std::abs(*residual) < kPositionTolerance);
        }
}

TEST_CASE("Measured Sync counts odd fast pulses from a signed downbeat index on either side",
          "[phase-sync][measured]")
{
    PhaseGrid grid{{{11, 80., 0.}, {29, 80., 0.}}};
    grid[1].window = PhaseWindow{{.1, .53, .89, 1.28, 1.68, 2.055, 2.43}, 7, -1, 2};
    for (const auto follower : {Deck::a, Deck::b})
    {
        Rig sync(48000);
        sync.play(2.1, 1.83);
        const auto before = sync.engine.snapshot();
        REQUIRE(sync.engine.syncPhase(follower, grid) != 0);
        const auto after = sync.render(256);
        REQUIRE(after.aligned);
        for (std::size_t i = 0; i < 2; ++i)
        {
            const double jump = static_cast<std::size_t>(follower) == i ? (i ? .075 : -.075) : 0.;
            const auto observed = after.decks[i].positionSeconds - before.decks[i].positionSeconds;
            CHECK(std::abs(observed - 256. / 48000. - jump) < kPositionTolerance);
        }
    }
}

TEST_CASE("Measured Sync predicts both speed ramps before inverting source positions",
          "[phase-sync][measured]")
{
    PhaseGrid grid{{{11, 120., 0.}, {29, 150., 0.}}};
    grid[0].window = PhaseWindow{{.15, .62, 1.1, 1.6, 2.19}, 5};
    grid[1].window = PhaseWindow{{.43, .85, 1.35, 1.75, 2.24}, 5};
    for (const int rate : {44100, 48000})
    {
        Rig sync(rate), baseline(rate);
        for (auto *rig : {&sync, &baseline})
        {
            rig->speed(.75F, 1.25F);
            rig->play(1.22, 1.52);
            rig->speed(1.F, .8F);
        }
        REQUIRE(sync.engine.syncPhase(Deck::a, grid) != 0);
        const auto result = sync.render(512);
        REQUIRE(result.aligned);
        const auto residual = phaseErrorSeconds(grid, Deck::a, result, 1.);
        REQUIRE(residual);
        CHECK(std::abs(*residual) < kPositionTolerance);
        CHECK(result.decks[1].positionSeconds == baseline.render(512).decks[1].positionSeconds);
    }
}

TEST_CASE("Measured Sync checks the next common pulse and refuses extrapolation",
          "[phase-sync][measured]")
{
    auto grid = kPlain;
    grid[0].window = PhaseWindow{{.48, 1., 1.52, 2.05}, 4};
    auto &window = *grid[0].window;
    bool accept = false;
    SECTION("exactly ten milliseconds of drift is allowed") { accept = true; }
    SECTION("more than ten milliseconds of drift is refused") { window.seconds[2] = 1.521; }
    SECTION("follower has no future pulse") { window.count = 2; }
    SECTION("reference cannot extrapolate a future common beat")
    {
        grid[1].window = PhaseWindow{{.5, 1., 1.3}, 3, 1, 2};
    }
    SECTION("closest correction precedes the first measured pulse")
    {
        window = PhaseWindow{{1.15, 1.65, 2.15}, 3};
        grid[1].anchorSeconds = .3;
    }
    Rig sync(48000), baseline(48000);
    for (auto *rig : {&sync, &baseline})
        rig->play(1.2 - 16. / 48000., 1.25 - 16. / 48000.);
    const auto ticket = sync.engine.syncPhase(Deck::a, grid);
    REQUIRE(ticket != 0);
    const auto result = sync.render(128);
    CHECK(result.phaseTicket == ticket);
    CHECK(result.aligned == accept);
    if (!accept)
        checkUnmoved(result, baseline.render(128));
}

TEST_CASE("Measured Sync checks the following interval when the cursor rounds just below a pulse",
          "[phase-sync][measured]")
{
    auto grid = kPlain;
    grid[0].window = PhaseWindow{{.5, 1., 1.53, 2.05}, 4};
    Rig sync(48000);
    sync.play(1.2, std::nextafter(1.5, 0.) - 16. / 48000.);
    const auto before = sync.engine.snapshot();
    REQUIRE(before.decks[1].positionSeconds < 1.5);
    REQUIRE(sync.engine.syncPhase(Deck::a, grid) != 0);
    CHECK_FALSE(sync.render(128).aligned);
}

TEST_CASE("Measured Sync clamps roundoff at either map edge but refuses a full frame beyond",
          "[phase-sync][measured]")
{
    auto grid = kPlain;
    grid[0].window = PhaseWindow{{3.9, 4.4, 4.9}, 3};
    for (const int rate : {44100, 48000})
    {
        Rig sync(rate);
        sync.play(4., std::nextafter(1.5, 0.) - 16. / rate);
        auto view = sync.engine.snapshot();
        REQUIRE(sync.engine.syncPhase(Deck::a, grid) != 0);
        const auto result = sync.render(128);
        REQUIRE(result.aligned);
        CHECK(std::abs(result.decks[0].positionSeconds - 3.9 - 128. / rate) < kPositionTolerance);
        for (const double edge : {3.9, 4.9})
        {
            const auto direction = edge == 3.9 ? -1. : 1.;
            view.decks[0].positionSeconds = std::nextafter(edge, edge + direction);
            view.decks[1].positionSeconds = 1.5;
            CHECK(phaseErrorSeconds(grid, Deck::b, view, 1.));
            view.decks[0].positionSeconds = edge + direction / rate;
            CHECK_FALSE(phaseErrorSeconds(grid, Deck::b, view, 1.));
            view.decks[0].positionSeconds = edge - direction * .1;
            view.decks[1].positionSeconds = std::nextafter(1.5, 1.5 + direction);
            CHECK(phaseErrorSeconds(grid, Deck::a, view, 1.));
            view.decks[1].positionSeconds = 1.5 + direction / rate;
            CHECK_FALSE(phaseErrorSeconds(grid, Deck::a, view, 1.));
        }
    }
}

TEST_CASE("Invalid measured windows cannot schedule Sync or produce a display error",
          "[phase-sync][measured]")
{
    Rig rig(44100);
    rig.play(1.2, 1.3);
    auto grid = kPlain;
    grid[0].window = PhaseWindow{{0., .5, 1., 1.5, 2.}, 5};
    auto &window = *grid[0].window;
    SECTION("too few pulses") { window.count = 1; }
    SECTION("too many pulses") { window.count = 10; }
    SECTION("unsupported ratio") { window.divisor = 3; }
    SECTION("invalid origin") { window.firstIndex = -4; }
    SECTION("nonfinite pulse") { window.seconds[0] = std::numeric_limits<double>::quiet_NaN(); }
    SECTION("nonincreasing pulse") { window.seconds[2] = .5; }
    SECTION("past track") { window.seconds[4] = kDuration; }
    CHECK(rig.engine.syncPhase(Deck::a, grid) == 0);
    CHECK_FALSE(phaseErrorSeconds(grid, Deck::a, rig.engine.snapshot(), 1.));
}
} // namespace dj::audio
