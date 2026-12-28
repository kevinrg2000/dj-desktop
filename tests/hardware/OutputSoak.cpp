#include "audio/devices/StereoOutput.h"

#include <charconv>
#include <chrono>
#include <ctime>
#include <iostream>
#include <thread>

#if JUCE_WINDOWS
#include <windows.h>
#endif

namespace
{
using namespace dj::audio;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
auto silent(unsigned rate) -> std::unique_ptr<Track>
{
    auto track = std::make_unique<Track>();
    track->sampleRateHz = rate;
    track->left.resize(60U * rate);
    track->right.resize(60U * rate);
    return track;
}

auto listDevices(StereoOutput &output) -> int
{
    const auto names = output.devices();
    std::cout << names.size() << " audio output device(s)" << std::endl;
    for (const auto &name : names)
    {
        const auto options = output.capabilities(name);
        std::cout << name << " | channels: " << options.channels.joinIntoString(" / ") << " | Hz:";
        for (const auto rate : options.rates)
            std::cout << ' ' << rate;
        std::cout << " | frames:";
        for (const auto size : options.buffers)
            std::cout << ' ' << size;
        std::cout << std::endl;
    }
    return 0;
}

auto processSeconds() -> double
{
#if JUCE_WINDOWS
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user))
        return -1.0;
    const auto ticks = [](FILETIME time)
    { return (static_cast<std::uint64_t>(time.dwHighDateTime) << 32U) | time.dwLowDateTime; };
    return static_cast<double>(ticks(kernel) + ticks(user)) / 10000000.0;
#else
    const auto cpu = std::clock();
    return cpu == static_cast<std::clock_t>(-1) ? -1.0 : static_cast<double>(cpu) / CLOCKS_PER_SEC;
#endif
}

auto measure(Engine &engine, StereoOutput &output, std::chrono::seconds duration) -> int
{
    const auto setup = output.settings();
    if (!engine.snapshot().connected)
    {
        std::cerr << output.error() << std::endl;
        return 2;
    }
    std::cout << "Stereo silent soak, " << setup.name << ", " << setup.rate << " Hz, "
              << setup.frames << " frames, pair " << setup.firstChannel + 1 << "-"
              << setup.firstChannel + 2 << std::endl;
    if (!engine.load(Deck::a, silent(44100)) || !engine.load(Deck::b, silent(48000)) ||
        !engine.play(Deck::a) || !engine.play(Deck::b))
        return 3;
    const auto started = Clock::now();
    const auto cpu = processSeconds();
    auto nextLog = started + 2s;
    std::uint64_t previous = 0;
    while (Clock::now() - started < duration)
    {
        std::this_thread::sleep_until(Clock::now() + 200ms);
        output.poll();
        const auto snapshot = engine.snapshot();
        if (!snapshot.connected || snapshot.clockFrames <= previous ||
            snapshot.decks[0].state != State::playing || snapshot.decks[1].state != State::playing)
        {
            std::cerr << "Unexpected output or transport stop" << std::endl;
            return 4;
        }
        previous = snapshot.clockFrames;
        if (snapshot.decks[0].positionSeconds > 50.0 &&
            (!engine.seek(Deck::a, 0.0) || !engine.seek(Deck::b, 0.0)))
            return 5;
        if (Clock::now() >= nextLog)
        {
            std::cout << std::chrono::duration<double>(Clock::now() - started).count() << " s, "
                      << previous << " frames, " << output.diagnostics() << std::endl;
            nextLog = Clock::now() + 30s;
        }
    }
    const auto elapsed = std::chrono::duration<double>(Clock::now() - started).count();
    const auto finalCpu = processSeconds();
    std::cout << "End: " << elapsed << " seconds, process CPU ";
    if (cpu >= 0.0 && finalCpu >= cpu)
        std::cout << (finalCpu - cpu) * 100 / elapsed << " %";
    else
        std::cout << "unavailable";
    std::cout << ", " << previous << " frames, " << output.diagnostics() << std::endl;
    const auto stats = output.callbackTiming();
    const auto xruns = output.xruns();
    const auto halfBudgetUs = 500000.0 * setup.frames / setup.rate;
    std::cout << "Route total: " << stats.count << " callbacks, p95 " << stats.p95Us << " us, p99 "
              << stats.p99Us << " us (8192 = overflow), 50% budget " << halfBudgetUs
              << " us, XRuns " << xruns << std::endl;
    if (!stats.count || stats.p99Us >= CallbackTiming::kOverflowUs || stats.p99Us >= halfBudgetUs)
        return 6;
    return xruns < 0 ? 7 : xruns > 0 ? 8 : 0;
}
auto positiveInt(std::string_view text) -> int
{
    int number{};
    const auto result = std::from_chars(text.begin(), text.end(), number);
    return result.ec == std::errc{} && result.ptr == text.end() && number > 0 ? number : -1;
}
} // namespace

#if JUCE_WINDOWS
auto wmain(int argc, wchar_t **argv) -> int
#else
auto main(int argc, char **argv) -> int
#endif
{
    juce::ScopedJuceInitialiser_GUI runtime;
    Engine engine;
    StereoOutput output(engine, StereoOutput::nativeBackend());
    const auto argument = [argv](int index)
    {
#if JUCE_WINDOWS
        return juce::String(argv[index]);
#else
        return juce::String::fromUTF8(argv[index]);
#endif
    };
    const auto action = argc > 1 ? argument(1) : juce::String{};
    if (argc == 2 && action == "--list")
        return listDevices(output);
    if ((argc != 2 && argc != 4 && argc != 6) || (action != "--30min" && action != "--smoke"))
    {
        std::cerr << "Use --list or (--smoke | --30min) [device firstChannel [Hz frames]].\n"
                     "Channels start at 1. No arguments after duration uses the default output.\n";
        return 1;
    }
    OutputSettings request;
    if (argc >= 4)
    {
        request.name = argument(2);
        request.firstChannel = positiveInt(argument(3).toStdString()) - 1;
        if (request.name.isEmpty() || request.firstChannel < 0 || request.firstChannel % 2 != 0)
            return 1;
    }
    if (argc == 6)
    {
        request.rate = positiveInt(argument(4).toStdString());
        request.frames = positiveInt(argument(5).toStdString());
        if (request.rate <= 0 || request.frames <= 0)
            return 1;
    }
    if (const auto error = output.open(request); error.isNotEmpty())
    {
        std::cerr << error << std::endl;
        return 2;
    }
    return measure(engine, output, action == "--30min" ? 1800s : 5s);
}
