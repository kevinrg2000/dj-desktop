#include "features/waveform/TrackPreparation.h"
#include "features/waveform/Waveform.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>

namespace dj::wave
{
namespace
{
auto cachedView(const std::vector<float> &a, const std::vector<float> &b, int rate = 48000)
{
    library::Analysis previous;
    previous.rate = rate;
    previous.frames = static_cast<std::int64_t>(a.size());
    previous.bpm100 = 12425;
    return analyze(a, b, rate, [] { return false; }, 0., &previous);
}
} // namespace

TEST_CASE("Local band power follows source frames, separate channels and cached tempo",
          "[wave-bands]")
{
    for (const int rate : {44100, 48000})
    {
        const auto n = static_cast<std::size_t>(rate);
        std::vector<float> a(n), b(n);
        for (std::size_t i = 0; i < n; ++i)
        {
            const double phase = 2. * std::numbers::pi * static_cast<double>(i) / rate;
            a[i] = static_cast<float>(.5 * std::sin(phase * (i < n / 2 ? 70. : 900.)));
            b[i] = i < n / 2 ? static_cast<float>(.5 * std::sin(phase * 9200.)) : -a[i];
        }
        const auto wave = cachedView(a, b, rate);
        REQUIRE(wave);
        CHECK(wave->bpm == 124.25);
        CHECK(wave->bands(n / 8, n / 4, 0)[0] > .9F);
        CHECK(wave->bands(n / 8, n / 4, 1)[2] > .78F);
        const auto mixed = wave->bands(n / 8, n / 4);
        CHECK(mixed[0] > .4F);
        CHECK(mixed[2] > .35F);
        CHECK(wave->bands(n * 3 / 4, n + 100)[1] > .6F);
        CHECK(wave->bands(n, n + 1) == std::array<float, 3>{});
        CHECK(wave->bands(3, 1) == std::array<float, 3>{});
        CHECK(wave->bands(0, n, 2) == std::array<float, 3>{});
    }
}

TEST_CASE("Rhythmic activity ignores silence and track gain, and needs evidence", "[wave-bands]")
{
    constexpr std::size_t n = 48000 * 6;
    std::vector<float> signal(n);
    const auto quiet = cachedView(signal, signal);
    REQUIRE(quiet);
    CHECK_FALSE(quiet->rhythmicEnergy());
    CHECK(quiet->bands(0, n) == std::array<float, 3>{});
    // Irregular broadband transients. No audio device or file.
    for (const auto index : {1109, 38418, 91235, 104038, 169722, 210141, 280551})
        signal[static_cast<std::size_t>(index)] = .7F;
    const auto sparse = cachedView(signal, signal);
    REQUIRE(sparse);
    REQUIRE(sparse->rhythmicEnergy());
    std::vector<float> padded(47371);
    for (const auto x : signal)
        padded.push_back(x * .03F);
    padded.resize(padded.size() + 49123);
    const auto reduced = cachedView(padded, padded);
    REQUIRE(reduced);
    REQUIRE(reduced->rhythmicEnergy());
    CHECK(std::abs(*reduced->rhythmicEnergy() - *sparse->rhythmicEnergy()) < .01);
    for (const auto index : {15712, 27234, 76125, 126092, 141000, 188107, 224900, 245117, 269118})
        signal[static_cast<std::size_t>(index)] = .7F;
    const auto busy = cachedView(signal, signal);
    REQUIRE(busy);
    REQUIRE(busy->rhythmicEnergy());
    CHECK(*busy->rhythmicEnergy() > *sparse->rhythmicEnergy());
    std::fill(signal.begin(), signal.end(), .1F);
    CHECK_FALSE(cachedView(signal, signal)->rhythmicEnergy());
    int calls{};
    CHECK_FALSE(analyze(signal, signal, 48000., [&] { return ++calls > 4; }));
}
TEST_CASE("Padding cannot move sustained transients across the energy tie threshold",
          "[wave-bands]")
{
    for (const int rate : {44100, 48000})
    {
        std::optional<double> first;
        for (const std::size_t pad : {0U, 88U, 164U, 255U})
        {
            std::vector<float> data(static_cast<std::size_t>(rate) * 4 + pad);
            for (const auto start : {210, 6820, 15828, 20632, 31897, 41382, 58987, 62472, 73621,
                                     90420, 132218, 142830, 151943, 160312})
                std::fill_n(data.begin() + start + static_cast<std::ptrdiff_t>(pad), 1024,
                            pad ? .125F : .5F);
            const auto result = cachedView(data, data, rate);
            REQUIRE(result);
            REQUIRE(result->rhythmicEnergy());
            if (!first)
                first = result->rhythmicEnergy();
            CHECK(*result->rhythmicEnergy() == *first);
        }
    }
}
} // namespace dj::wave
