#include "app/PluginProcess.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>

using namespace dj::audio;
namespace
{
auto waitFor(auto test) -> bool
{
    const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    do
    {
        if (test())
            return true;
        std::this_thread::sleep_for(std::chrono::microseconds(500));
    } while (std::chrono::steady_clock::now() < limit);
    return false;
}

auto check(const char *host, const std::string &source, unsigned rate) -> bool
{
    dj::app::PluginProcess process;
    auto *link = process.exchange();
    if (!link)
    {
        std::perror("mapExchange");
        return false;
    }
    link->rate.store(rate);
    const bool apple = source == "dely" || source == "mrev";
    const auto probe =
        apple ? "--fx-a=AudioUnit:Effects/aufx," + source + ",appl" : "--fx-b=" + source;
    if (!process.open(host, probe))
        return false;
    if (!waitFor([&] { return !process.poll() || !process.running() || link->token.load(); }) ||
        !link->token.load())
    {
        std::puts("No plugin activation");
        return false;
    }

    const auto token = link->token.load();
    if ((token & 1U) != static_cast<unsigned>(!apple))
        return false;
    double peak{}, late{};
    for (unsigned pos = 0; pos < rate; pos += kPluginBlock)
    {
        PluginPacket input{}, output{};
        input.epoch = 1;
        input.frame = pos;
        input.activation = token;
        if (!pos)
        {
            input.left[64] = .5F;
            input.right[64] = -.25F;
        }
        if (!link->input.push(input) || !waitFor([&] { return link->output.pop(output); }) ||
            output.frame != pos || output.epoch != 1)
            return false;
        for (unsigned i = 0; i < kPluginBlock; ++i)
        {
            const double value = output.left[i];
            if (!std::isfinite(value) || !std::isfinite(output.right[i]))
                return false;
            if (!apple &&
                (value != .25F * input.left[i] || output.right[i] != .25F * input.right[i]))
                return false;
            if (apple && pos + i == 64 && std::abs(value) > .00001)
                return false;
            peak = std::max(peak, std::abs(value));
            if (pos + i > 128)
                late += value * value;
        }
    }
    link->quit.store(1);
    bool graceful = true;
    const bool done = waitFor(
        [&]
        {
            graceful = process.poll();
            return !process.running();
        });
    std::printf("%s rate=%u peak=%.6f late_energy=%.8f normal_exit=%d\n",
                apple ? source.c_str() : "VST3 Test Gain", rate, peak, late, done && graceful);
    return graceful && done && peak > 0 && (apple ? late > 1.e-8 : late == 0.);
}

auto rejectsInvalidRequests(const char *host) -> bool
{
    dj::app::PluginProcess process;
    auto *link = process.exchange();
    if (!link || process.open("/nonexistent/dj_fx_host", "--fx-a=test"))
        return false;
    link->rate.store(48000);
    for (const auto *bad :
         {"--fx-b=relative.vst3", "--fx-a=/nonexistent/dj_missing.vst3",
          "--fx-a=AudioUnit:Effects/aufx,zzzz,zzzz", "--fx-c=AudioUnit:Effects/aufx,dely,appl"})
    {
        if (!process.open(host, bad))
            return false;
        bool success = true;
        if (!waitFor(
                [&]
                {
                    success = process.poll();
                    return !process.running();
                }) ||
            success || link->token.load() || link->serial.load())
            return false;
    }
    std::puts("Invalid requests rejected without enabling the audio send");
    return true;
}
} // namespace

int main(int argc, char **argv)
{
    if (argc != 3 || !rejectsInvalidRequests(argv[1]))
        return 1;
    for (const auto rate : {44100U, 48000U})
        for (const auto *source : {"dely", "mrev", static_cast<const char *>(argv[2])})
            if (!check(argv[1], source, rate))
                return 1;
    return 0;
}
