#include "ClipSound.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>
#include <stdexcept>

namespace dj::clips
{
namespace
{
constexpr double kRate = 48000.;
constexpr double kTurn = 2. * std::numbers::pi;

struct Transient
{
    std::minstd_rand random{1941};
    double low{}, upper{};

    auto air(double cutoff) -> double
    {
        const auto noise = 2. * static_cast<double>(random()) / random.max() - 1.;
        low += (-std::expm1(-kTurn * cutoff / kRate)) * (noise - low);
        upper += .86 * (noise - upper);
        return upper - low;
    }

    auto sample(Drum drum, double time, double tone) -> double
    {
        switch (drum)
        {
        case Drum::kick:
        {
            // Integrate a fast pitch fall so the phase stays continuous.
            const auto phase = (38. + 46. * tone) * time - 2.4 * std::expm1(-time / .017);
            return .80 * std::sin(kTurn * phase) + .09 * air(1200.) * std::exp(-time / .006);
        }
        case Drum::snare:
        {
            const auto skin = std::sin(kTurn * (142. + 118. * tone) * time);
            return .36 * skin * std::exp(-time / .055) + .58 * air(550. + 2000. * tone);
        }
        case Drum::hat:
            return .92 * air(3200. + 5200. * tone);
        case Drum::count:
            break;
        }
        throw std::runtime_error("Elige un instrumento de percusión.");
    }
};
} // namespace

auto percussion(Hit hit, std::size_t frames) -> std::unique_ptr<audio::Track>
{
    if (frames == 0 || frames > 192000 || hit.tone < 0 || hit.tone > 100 || hit.decay < 0 ||
        hit.decay > 100)
        throw std::runtime_error("Revisa la duración, el tono y el decaimiento.");
    auto result = std::make_unique<audio::Track>();
    result->sampleRateHz = kRate;
    result->left.resize(frames);
    const auto release =
        (.014 + .238 * std::pow(hit.decay / 100., 2.)) * (hit.drum == Drum::hat ? .46 : 1.);
    Transient voice;
    for (std::size_t i = 0; i < frames; ++i)
    {
        const auto t = static_cast<double>(i) / kRate;
        const auto envelope = std::min(1., t / .0004) * std::exp(-t / release);
        const auto end = std::min(1., static_cast<double>(frames - 1 - i) / (.004 * kRate));
        const auto x = voice.sample(hit.drum, t, hit.tone / 100.);
        result->left[i] = static_cast<float>(std::clamp(x, -.95, .95) * envelope * end);
    }
    result->right = result->left;
    return result;
}

void softenEdges(audio::Track &take)
{
    const auto frames = take.left.size();
    if (take.right.size() != frames || frames < 2 ||
        (take.sampleRateHz != 44100. && take.sampleRateHz != kRate))
        throw std::runtime_error("El fragmento no tiene un formato válido.");
    const auto ramp = std::min(frames / 2, static_cast<std::size_t>(take.sampleRateHz * .002));
    for (std::size_t i = 0; i < ramp; ++i)
    {
        const auto gain =
            static_cast<float>(.5 - .5 * std::cos(std::numbers::pi * static_cast<double>(i) /
                                                  static_cast<double>(ramp)));
        for (auto *channel : {&take.left, &take.right})
        {
            (*channel)[i] *= gain;
            (*channel)[frames - 1 - i] *= gain;
        }
    }
}
} // namespace dj::clips
