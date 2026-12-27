#include "features/waveform/TrackPreparation.h"
#include "infrastructure/DeckLoader.h"
#include "infrastructure/MediaInfo.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <numbers>
#include <random>
#include <stdexcept>

namespace
{
using dj::audio::Track;
using dj::wave::adaptiveBalance;
namespace fs = std::filesystem;

constexpr auto kNeverCancel = [] { return false; };

enum class Shape
{
    white,
    lowEmphasis,
    narrow
};

auto observations(int rate, Shape shape) -> Track
{
    std::mt19937 noise{891243};
    Track data;
    data.sampleRateHz = rate;
    data.left.resize(static_cast<std::size_t>(rate) * 4);
    data.right.resize(data.left.size());
    const auto coefficient = [rate](double hz)
    { return 1 - std::exp(-2 * std::numbers::pi * hz / rate); };
    const auto lowAlpha = coefficient(170);
    const auto dcAlpha = coefficient(45);
    const auto narrowAlpha = coefficient(95);
    double lowOne{}, lowTwo{}, lowThree{}, dc{}, narrowOne{}, narrowTwo{}, narrowThree{};
    for (std::size_t i = 0; i < data.left.size(); ++i)
    {
        const auto sample = static_cast<double>(noise()) / 2147483648. - 1;
        lowOne += lowAlpha * (sample - lowOne);
        lowTwo += lowAlpha * (lowOne - lowTwo);
        lowThree += lowAlpha * (lowTwo - lowThree);
        dc += dcAlpha * (lowThree - dc);
        narrowOne += narrowAlpha * (sample - narrowOne);
        narrowTwo += narrowAlpha * (narrowOne - narrowTwo);
        narrowThree += narrowAlpha * (narrowTwo - narrowThree);
        const auto value = shape == Shape::lowEmphasis ? .012 * sample + 1.5 * (lowThree - dc)
                           : shape == Shape::narrow    ? 1.5 * narrowThree
                                                       : .12 * sample;
        data.left[i] = static_cast<float>(value);
        data.right[i] = static_cast<float>(value);
    }
    return data;
}

void checkCuts(const std::array<double, 3> &values)
{
    for (double cut : values)
    {
        CHECK(std::isfinite(cut));
        CHECK(cut >= -2.);
        CHECK(cut <= 0.);
    }
}

struct SilentWav
{
    const fs::path directory =
        fs::current_path() /
        ("adaptive-eq-test-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const fs::path file = directory / "silence.wav";

    SilentWav()
    {
        if (!fs::create_directory(directory))
            throw std::runtime_error("Could not create isolated EQ fixture");
    }

    ~SilentWav()
    {
        std::error_code ignored;
        fs::remove_all(directory, ignored);
    }

    void write() const
    {
        constexpr char bytes[] = "RIFF\x2c\0\0\0WAVEfmt \x10\0\0\0\x01\0\x01\0"
                                 "\x80\xbb\0\0\0\x77\x01\0\x02\0\x10\0"
                                 "data\x08\0\0\0\0\0\0\0\0\0\0\0";
        static_assert(sizeof(bytes) - 1 == 52);
        std::ofstream output(file, std::ios::binary);
        output.write(bytes, sizeof(bytes) - 1);
        output.close();
        REQUIRE(output.good());
    }

    auto stamp() const -> dj::library::Track
    {
        const auto path = file.u8string();
        return dj::library::inspect(std::string(path.begin(), path.end()), true);
    }
};
} // namespace

TEST_CASE("Adaptive EQ cuts consistent low excess in broadband observations", "[adaptive-eq]")
{
    for (const int rate : {44100, 48000})
    {
        CAPTURE(rate);
        const auto flat = adaptiveBalance(observations(rate, Shape::white), kNeverCancel);
        REQUIRE(flat);
        checkCuts(*flat);
        CHECK((*flat)[0] == 0.);
        CHECK((*flat)[2] == -2.);

        const auto biased = observations(rate, Shape::lowEmphasis);
        const auto cuts = adaptiveBalance(biased, kNeverCancel);
        REQUIRE(cuts);
        checkCuts(*cuts);
        CHECK((*cuts)[0] < -.15);
        CHECK((*cuts)[0] < (*cuts)[1]);
        CHECK((*cuts)[0] < (*cuts)[2]);
    }
}

TEST_CASE("Adaptive EQ uses channel power and is stable under scaling and swapping",
          "[adaptive-eq]")
{
    auto data = observations(48000, Shape::lowEmphasis);
    const auto baseline = adaptiveBalance(data, kNeverCancel);
    REQUIRE(baseline);
    for (auto &value : data.right)
        value = -value;
    const auto inverted = adaptiveBalance(data, kNeverCancel);
    REQUIRE(inverted);
    for (std::size_t i = 0; i < baseline->size(); ++i)
        CHECK(std::abs((*baseline)[i] - (*inverted)[i]) <= .01);

    data.right = observations(48000, Shape::white).right;
    const auto stereo = adaptiveBalance(data, kNeverCancel);
    REQUIRE(stereo);
    std::swap(data.left, data.right);
    for (auto *channel : {&data.left, &data.right})
        for (auto &value : *channel)
            value *= .25F;
    const auto transformed = adaptiveBalance(data, kNeverCancel);
    REQUIRE(transformed);
    for (std::size_t i = 0; i < stereo->size(); ++i)
        CHECK(std::abs((*stereo)[i] - (*transformed)[i]) <= .05);
}

TEST_CASE("Adaptive EQ accepts only sufficient valid observations and honours cancellation",
          "[adaptive-eq]")
{
    auto data = observations(48000, Shape::lowEmphasis);
    unsigned checks{};
    CHECK_FALSE(adaptiveBalance(data, [&] { return ++checks == 4; }));
    CHECK(checks == 4);

    SECTION("shorter than three seconds")
    {
        data.left.resize(48000 * 3 - 1);
        data.right.resize(data.left.size());
    }
    SECTION("silence")
    {
        std::ranges::fill(data.left, 0.F);
        std::ranges::fill(data.right, 0.F);
    }
    SECTION("insufficient mid and high energy") { data = observations(48000, Shape::narrow); }
    SECTION("unsupported sample rate") { data.sampleRateHz = 96000; }
    SECTION("non-finite sample") { data.left[0] = std::numeric_limits<float>::quiet_NaN(); }
    SECTION("mismatched stereo planes") { data.right.pop_back(); }
    CHECK_FALSE(adaptiveBalance(data, kNeverCancel));
}

TEST_CASE("Deck preparation restores v4 EQ coefficients independently of automatic gain",
          "[adaptive-eq][deck-loading]")
{
    const SilentWav silence;
    silence.write();
    auto expected = silence.stamp();
    REQUIRE(expected.status == dj::library::Status::available);
    REQUIRE_FALSE(expected.identity.empty());
    constexpr dj::library::Analysis kCached{4,  48000, 0,  {}, {},
                                            -1, -3.,   0., 0., std::array{-2., -.75, 0.}};
    expected.analysis = kCached;
    expected.analysisVersion = 4;
    REQUIRE(expected.analysis->eqDb);
    for (const bool automaticGain : {false, true})
    {
        CAPTURE(automaticGain);
        const auto result =
            dj::io::prepareFile(silence.file, expected, kNeverCancel, automaticGain);
        REQUIRE(result.track);
        REQUIRE(result.source);
        CHECK(result.source->analysis == kCached);
        CHECK(result.source->analysisVersion == dj::library::kAnalysisVersion);
        for (std::size_t i = 0; i < result.track->eqRoots.size(); ++i)
        {
            const auto root = static_cast<double>(result.track->eqRoots[i]);
            CHECK(std::abs(root - std::pow(10., (*kCached.eqDb)[i] / 80.)) < 1.e-6);
        }
    }
    expected.analysisVersion = 3;
    const auto stale = dj::io::prepareFile(silence.file, expected, kNeverCancel, false);
    REQUIRE(stale.track);
    REQUIRE(stale.source);
    REQUIRE(stale.source->analysis);
    CHECK_FALSE(stale.source->analysis->eqDb);
    CHECK(stale.track->eqRoots == std::array{1.F, 1.F, 1.F});
}
