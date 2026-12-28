#include "features/waveform/TrackPreparation.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <limits>
#include <random>

namespace dj::wave
{
namespace
{
constexpr auto kContinue = [] { return false; };
constexpr std::int64_t kPhase = 3127;
constexpr int kBpm100 = 13753;
constexpr std::size_t kSectionBeats = 32;

struct Fixture
{
    library::Analysis clock;
    std::vector<float> left, right;

    explicit Fixture(int rate = 48000, std::size_t beats = 3 * kSectionBeats)
        : clock{0, rate, kBpm100, kPhase}, left(frame(beats) + 1), right(left.size())
    {
        clock.frames = static_cast<std::int64_t>(left.size());
    }

    auto frame(std::size_t beat) const -> std::size_t
    {
        return static_cast<std::size_t>(
            std::round(kPhase + static_cast<double>(beat) * clock.rate * 6000. / kBpm100));
    }

    auto wave() const -> std::shared_ptr<const Waveform>
    {
        return analyze(left, right, clock.rate, kContinue, 0., &clock);
    }

    // Equal energy throughout. Only the correlation length of the signed
    // test data changes, and the two channels cancel in a mono sum.
    void texture(std::array<unsigned, 3> offsets, bool alternating = false)
    {
        std::minstd_rand random(129);
        for (std::size_t beat = 0; beat < 3 * kSectionBeats; ++beat)
        {
            const auto end = frame(beat + 1);
            if (end > left.size())
                break;
            const auto first = offsets[beat / kSectionBeats];
            const bool accent = beat % 4 == first;
            const auto width = accent ? 32U : alternating && beat % 4 == 3 ? 12U : 1U;
            for (auto i = frame(beat); i < end;)
            {
                const auto value = random() % 2 ? .25F : -.25F;
                const auto stop = std::min(i + width, end);
                for (; i < stop; ++i)
                {
                    left[i] = value;
                    right[i] = -value;
                }
            }
        }
    }

    auto detect() const -> std::optional<std::int64_t>
    {
        const auto result = wave();
        REQUIRE(result);
        return phraseBar(left, right, *result, kContinue);
    }
};
} // namespace

TEST_CASE("Sustained texture changes recover bar position on the exact fractional clock",
          "[meter][phrase]")
{
    for (const int rate : {44100, 48000})
        for (unsigned first = 0; first < 4; ++first)
        {
            CAPTURE(rate, first);
            Fixture input(rate);
            input.texture({first, first, first});
            CHECK(input.detect() == static_cast<std::int64_t>(input.frame(first)));
        }
}

TEST_CASE("A conflicting third vetoes the other two and a lone section is insufficient",
          "[meter][phrase]")
{
    Fixture input;
    input.texture({0, 2, 0});
    CHECK_FALSE(input.detect());
    input.texture({2, 4, 4});
    CHECK_FALSE(input.detect());
    input.texture({2, 4, 2});
    CHECK(input.detect() == static_cast<std::int64_t>(input.frame(2)));
}

TEST_CASE("Noise, silence, unequal backbeats and isolated attacks leave metre open",
          "[meter][phrase]")
{
    Fixture input;
    CHECK_FALSE(input.detect());
    input.texture({4, 4, 4});
    CHECK_FALSE(input.detect());
    input.texture({1, 1, 1}, true);
    CHECK_FALSE(input.detect());
    std::ranges::fill(input.left, 0.F);
    std::ranges::fill(input.right, 0.F);
    for (std::size_t i = 0; i < 3 * kSectionBeats; ++i)
        input.left[input.frame(i)] = .5F;
    CHECK_FALSE(input.detect());
    for (std::size_t i = 0; i < 3 * kSectionBeats; i += 4)
        input.left[input.frame(i)] = 1.F;
    CHECK_FALSE(input.detect());
}

TEST_CASE("Phrase analysis rejects bad clocks, incomplete observations and cancellation",
          "[meter][phrase]")
{
    Fixture shortInput(44100, 3 * kSectionBeats - 1);
    shortInput.texture({3, 3, 3});
    CHECK_FALSE(shortInput.detect());
    Fixture input;
    input.texture({3, 3, 3});
    const auto wave = input.wave();
    REQUIRE(wave);
    auto changed = *wave;
    changed.pulseFrame.reset();
    CHECK_FALSE(phraseBar(input.left, input.right, changed, kContinue));
    changed.pulseFrame = -1;
    CHECK_FALSE(phraseBar(input.left, input.right, changed, kContinue));
    changed.pulseFrame = input.clock.frames;
    CHECK_FALSE(phraseBar(input.left, input.right, changed, kContinue));
    changed.pulseFrame = kPhase;
    changed.firstBeatFrame = 0;
    CHECK_FALSE(phraseBar(input.left, input.right, changed, kContinue));
    changed.firstBeatFrame.reset();
    for (double bpm : {59., 201., std::numeric_limits<double>::quiet_NaN()})
    {
        changed.bpm = bpm;
        CHECK_FALSE(phraseBar(input.left, input.right, changed, kContinue));
    }
    CHECK_FALSE(phraseBar(input.left, {}, *wave, kContinue));
    CHECK_FALSE(phraseBar(shortInput.left, shortInput.right, *wave, kContinue));
    CHECK_FALSE(phraseBar(input.left, input.right, *wave, [] { return true; }));
    int polls{};
    CHECK_FALSE(phraseBar(input.left, input.right, *wave, [&] { return ++polls >= 40; }));
    CHECK(polls == 40);
    input.right[input.frame(42)] = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(phraseBar(input.left, input.right, *wave, kContinue));
}
} // namespace dj::wave
