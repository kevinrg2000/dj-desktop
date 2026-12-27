#include "CueBridge.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace dj::audio
{
namespace
{
constexpr unsigned kCapacity = 65536;
constexpr unsigned kMask = kCapacity - 1;
constexpr unsigned kTaps = 48;
constexpr unsigned kPhases = 512;
static_assert(std::atomic<unsigned>::is_always_lock_free);

struct Frame
{
    float left{}, right{};
    unsigned ticket{};
};

auto supported(double rate, int frames) -> bool
{
    return rate >= 32000. && rate <= 96000. && frames > 0 && frames <= CueBridge::kMaxBlock;
}
} // namespace

struct CueBridge::Storage
{
    std::array<Frame, kCapacity> ring{};
    std::array<std::array<float, kTaps>, kPhases> kernels{};
};

CueBridge::CueBridge() : data(std::make_unique<Storage>()) {}
CueBridge::~CueBridge() = default;

void CueBridge::prepareFilter()
{
    constexpr auto kPi = std::numbers::pi;
    const double cutoff = .92 / std::max(1., ratio);
    for (unsigned p = 0; p < kPhases; ++p)
    {
        auto &kernel = data->kernels[p];
        double sum = 0.;
        for (unsigned i = 0; i < kTaps; ++i)
        {
            const double x =
                static_cast<double>(i) - (kTaps / 2 - 1) - static_cast<double>(p) / kPhases;
            const double w = 2. * kPi * x / kTaps;
            const double window = .42 + .5 * std::cos(w) + .08 * std::cos(2. * w);
            const double sinc = x == 0. ? cutoff : std::sin(cutoff * kPi * x) / (kPi * x);
            kernel[i] = static_cast<float>(window * sinc);
            sum += kernel[i];
        }
        for (auto &tap : kernel)
            tap = static_cast<float>(tap / sum);
    }
}

auto CueBridge::start(double masterRate, int masterFrames, double cueRate, int cueFrames) -> bool
{
    stop();
    if (!supported(masterRate, masterFrames) || !supported(cueRate, cueFrames))
        return false;
    ratio = masterRate / cueRate;
    outputRate = cueRate;
    target = 2U * static_cast<unsigned>(
                      std::max(static_cast<double>(masterFrames), std::ceil(cueFrames * ratio))) +
             kTaps;
    prepareFilter();
    prime(written.load(std::memory_order_acquire));
    if (++generation == 0)
        ++generation;
    route.store(generation, std::memory_order_release);
    return true;
}

void CueBridge::push(unsigned ticket, const float *left, const float *right, int frames) noexcept
{
    if (!ticket || ticket != token() || frames <= 0)
        return;
    const auto begin = written.load(std::memory_order_relaxed);
    const auto used = begin - read.load(std::memory_order_acquire);
    const auto count = static_cast<unsigned>(frames);
    if (!left || !right || frames > kMaxBlock || count > kCapacity - used)
    {
        ++dropped;
        return;
    }
    for (unsigned i = 0; i < count; ++i)
        data->ring[(begin + i) & kMask] = {left[i], right[i], ticket};
    written.store(begin + count, std::memory_order_release);
}

void CueBridge::prime(unsigned end) noexcept
{
    read.store(end, std::memory_order_release);
    seenDrops = dropped.load();
    phase = correction = 0.;
    ready = false;
}

void CueBridge::render(float *left, float *right, int frames, unsigned begin) noexcept
{
    for (int i = 0; i < frames; ++i)
    {
        const auto offset = static_cast<unsigned>(phase);
        const auto bank = static_cast<unsigned>((phase - offset) * kPhases);
        const auto &kernel = data->kernels[bank];
        float l{}, r{};
        for (unsigned j = 0; j < kTaps; ++j)
        {
            const auto &sample = data->ring[(begin + offset + j) & kMask];
            l += sample.left * kernel[j];
            r += sample.right * kernel[j];
        }
        left[i] = std::clamp(l, -1.F, 1.F);
        right[i] = std::clamp(r, -1.F, 1.F);
        phase += ratio * (1. + correction);
    }
    const auto consumed = static_cast<unsigned>(phase);
    phase -= consumed;
    read.store(begin + consumed, std::memory_order_release);
}

void CueBridge::pull(float *left, float *right, int frames) noexcept
{
    if (frames <= 0)
        return;
    if (left)
        std::fill_n(left, frames, 0.F);
    if (right)
        std::fill_n(right, frames, 0.F);
    const auto ticket = token();
    if (!ticket || !left || !right || frames > kMaxBlock)
        return;
    const auto end = written.load(std::memory_order_acquire);
    auto begin = read.load(std::memory_order_relaxed);
    // A producer already copying when the previous route closed can finish just
    // after start(). Only its last block can precede this generation.
    if (!ready)
    {
        while (begin != end && data->ring[begin & kMask].ticket != ticket)
            ++begin;
        read.store(begin, std::memory_order_release);
    }
    const auto available = end - begin;
    if (seenDrops != dropped.load() || available > target * 2U)
    {
        ++starved;
        return prime(end);
    }
    if (!ready && available < target)
        return;
    const double deviation = (static_cast<double>(available) - target) / target;
    const double desired = std::clamp(deviation * .008, -.002, .002);
    correction += (desired - correction) * std::min(1., frames / (.25 * outputRate));
    const auto needed = static_cast<unsigned>(phase + frames * ratio * (1. + correction)) + kTaps;
    if (available < needed)
    {
        ++starved;
        return prime(end);
    }
    ready = true;
    render(left, right, frames, begin);
}
} // namespace dj::audio
