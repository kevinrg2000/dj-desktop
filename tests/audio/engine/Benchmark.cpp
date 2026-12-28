#include "audio/engine/Engine.h"
#include "audio/engine/MasterQueue.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <string_view>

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
static_assert((kBlocks + kWarmup) * kMaxBlock * 116 < kTrackSeconds * 44100 * 100);

auto diagnosticTrack(std::size_t sourceRate, bool impulses) -> std::unique_ptr<Track>
{
    auto track = std::make_unique<Track>();
    track->sampleRateHz = static_cast<double>(sourceRate);
    track->left.resize(kTrackSeconds * sourceRate);
    track->right.resize(kTrackSeconds * sourceRate);
    if (impulses)
    {
        // Exercise both sustained and sparse paths, including their transitions.
        for (std::size_t i = 0; i < track->left.size(); ++i)
        {
            if ((i / sourceRate) % 2 == 0)
                continue;
            const auto code = static_cast<float>((i * 71) % 127) / 512.F - .125F;
            track->left[i] = code;
            track->right[i] = -code;
        }
        for (std::size_t i = 0; i < track->left.size(); i += 3001 + i % 997)
        {
            track->left[i] = .5F;
            track->right[i] = -.25F;
        }
    }
    return track;
}

enum class Mode
{
    silence,
    keyLock,
    roll,
    loop
};

auto prepare(Engine &engine, double rate, Mode mode) -> bool
{
    const bool keyLock = mode != Mode::silence;
    dj::audio::LoadOptions options;
    if (mode == Mode::roll)
        options.generation = 1;
    if (!engine.load(Deck::a, diagnosticTrack(44100, keyLock), options) ||
        !engine.load(Deck::b, diagnosticTrack(48000, keyLock), options) || !engine.prepare(rate))
        return false;
    if (keyLock)
    {
        dj::audio::Performance settings;
        settings.keyLock = true;
        settings.loop = mode == Mode::loop;
        settings.loopEnd = settings.loop ? .0125 : 0.;
        settings.speed = .84F;
        if (!engine.setPerformance(Deck::a, settings))
            return false;
        settings.loopEnd = settings.loop ? .1 : 0.;
        settings.speed = 1.16F;
        if (!engine.setPerformance(Deck::b, settings))
            return false;
    }
    return engine.play(Deck::a) && engine.play(Deck::b);
}

auto validPosition(const dj::audio::Snapshot &snapshot, double rate, Mode mode) -> bool
{
    const auto a = snapshot.decks[0].positionSeconds;
    const auto b = snapshot.decks[1].positionSeconds;
    if (mode == Mode::loop)
        return a >= 0 && a < .0126 && b >= 0 && b < .1001;
    if (mode == Mode::silence)
        return true;
    const auto seconds = static_cast<double>(snapshot.clockFrames) / rate;
    return std::abs(a - seconds * .84) <= .005 && std::abs(b - seconds * 1.16) <= .005;
}

auto measure(double rate, int frames, bool recording, Mode mode) -> bool
{
    using Clock = std::chrono::steady_clock;
    using Micros = std::chrono::duration<double, std::micro>;

    Engine engine;
    if (!prepare(engine, rate, mode))
        return false;

    std::array<float, kMaxBlock> left{}, right{};
    std::array<double, kBlocks> times{};
    for (std::size_t block = 0; block < kWarmup; ++block)
        engine.render(left.data(), right.data(), frames);
    if (mode == Mode::roll && (!engine.startRoll(Deck::a, 1, 0, dj::grid::BeatGrid{12000}) ||
                               !engine.startRoll(Deck::b, 1, 7, dj::grid::BeatGrid{12000})))
        return false;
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

    if (mode == Mode::roll &&
        (snapshot.decks[0].rollSlot != 0U || snapshot.decks[1].rollSlot != 7U))
        return false;
    if (!validPosition(snapshot, rate, mode))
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
              << kBlocks << ',' << p95 << ',' << p99 << ',' << budget << ','
              << p99 * 100.0 / budget;
    if (mode != Mode::silence)
        std::cout << ',' << times.back();
    std::cout << '\n';
    return true;
}
} // namespace

auto main(int argc, char **argv) -> int
{
    auto mode = Mode::silence;
    if (argc == 2 && std::string_view(argv[1]) == "--key-lock")
        mode = Mode::keyLock;
    else if (argc == 2 && std::string_view(argv[1]) == "--key-loop")
        mode = Mode::loop;
    else if (argc == 2 && std::string_view(argv[1]) == "--roll")
        mode = Mode::roll;
    else if (argc != 1)
        return EXIT_FAILURE;
    std::cout << "ring_bytes=" << sizeof(dj::audio::detail::MasterQueue)
              << " block_bytes=" << sizeof(dj::audio::MasterBlock)
              << " control_bytes=" << sizeof(dj::audio::MasterRecorder) << '\n';
    const bool keyLock = mode != Mode::silence;
    if (mode == Mode::roll)
        std::cout << "Roll 1/32 and 4 beats at 120 BPM. ";
    if (mode == Mode::loop)
        std::cout << "Loops 12.5 ms / 100 ms. ";
    std::cout << (keyLock ? "Offline Key Lock render, two decks, diagnostic data, 0.84x / 1.16x.\n"
                          : "Offline render only, two silent decks. No device or physical latency "
                            "measurement.\n")
              << "mode,rate_hz,frames,blocks,p95_us,p99_us,budget_us,p99_percent_of_budget"
              << (keyLock ? ",max_us\n" : "\n") << std::fixed << std::setprecision(3);
    for (int pass = 0; pass < 3; ++pass)
        for (const auto rate : {44100.0, 48000.0})
            for (const auto frames : {128, 256, kMaxBlock})
                for (const bool active : {false, true})
                    if (!measure(rate, frames, active, mode))
                        return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
