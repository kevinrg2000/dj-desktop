#include "audio/engine/Engine.h"
#include "audio/engine/MasterQueue.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <iomanip>
#include <iostream>

namespace
{
using dj::audio::Deck;
using dj::audio::Engine;
using dj::audio::State;
using dj::audio::Track;

constexpr std::size_t kBlocks = 4096;
constexpr std::size_t kWarmup = 64;
constexpr int kMaxBlock = 512;
constexpr std::size_t kTrackSeconds = 60;
static_assert((kBlocks + kWarmup) * kMaxBlock < kTrackSeconds * 44100);

auto silence(std::size_t sourceRate) -> std::unique_ptr<Track>
{
    auto track = std::make_unique<Track>();
    track->sampleRateHz = static_cast<double>(sourceRate);
    track->left.resize(kTrackSeconds * sourceRate);
    track->right.resize(kTrackSeconds * sourceRate);
    return track;
}

auto measure(double rate, int frames, bool recording) -> bool
{
    using Clock = std::chrono::steady_clock;
    using Micros = std::chrono::duration<double, std::micro>;

    Engine engine;
    if (!engine.load(Deck::a, silence(44100)) || !engine.load(Deck::b, silence(48000)) ||
        !engine.prepare(rate) || !engine.play(Deck::a) || !engine.play(Deck::b))
        return false;

    std::array<float, kMaxBlock> left{}, right{};
    std::array<double, kBlocks> times{};
    for (std::size_t block = 0; block < kWarmup; ++block)
        engine.render(left.data(), right.data(), frames);
    auto &tap = engine.recorder();
    if (recording && !tap.start(1, rate))
        return false;
    dj::audio::MasterBlock output;
    for (auto &elapsed : times)
    {
        const auto start = Clock::now();
        engine.render(left.data(), right.data(), frames);
        elapsed = Micros(Clock::now() - start).count();
        if (recording && (!tap.pop(output) || output.frames != static_cast<std::size_t>(frames)))
            return false;
    }
    const auto snapshot = engine.snapshot();
    if (snapshot.clockFrames != static_cast<std::uint64_t>(frames) * (kBlocks + kWarmup) ||
        snapshot.decks[0].state != State::playing || snapshot.decks[1].state != State::playing)
        return false;

    if (recording)
    {
        if (!tap.stop(1))
            return false;
        engine.disconnect();
        if (tap.status().frames != static_cast<std::uint64_t>(frames) * kBlocks || !tap.release(1))
            return false;
    }
    std::ranges::sort(times);
    const auto budget = 1'000'000.0 * frames / rate;
    const auto p95 = times[kBlocks * 95 / 100];
    const auto p99 = times[kBlocks * 99 / 100];
    std::cout << (recording ? "on," : "off,") << static_cast<int>(rate) << ',' << frames << ','
              << kBlocks << ',' << p95 << ',' << p99 << ',' << budget << ',' << p99 * 100.0 / budget
              << '\n';
    return true;
}
} // namespace

auto main() -> int
{
    std::cout << "ring_bytes=" << sizeof(dj::audio::detail::MasterQueue)
              << " block_bytes=" << sizeof(dj::audio::MasterBlock)
              << " control_bytes=" << sizeof(dj::audio::MasterRecorder) << '\n';
    std::cout
        << "Offline render only, two silent decks. No device or physical latency measurement.\n"
           "mode,rate_hz,frames,blocks,p95_us,p99_us,budget_us,p99_percent_of_budget\n"
        << std::fixed << std::setprecision(3);
    for (int pass = 0; pass < 3; ++pass)
        for (const auto rate : {44100.0, 48000.0})
            for (const auto frames : {128, 256, kMaxBlock})
                for (const bool active : {false, true})
                    if (!measure(rate, frames, active))
                        return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
