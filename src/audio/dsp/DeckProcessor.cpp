#include "DeckProcessor.h"
#include "EffectReturn.h"

#include <numbers>

namespace dj::audio::detail
{
namespace
{
constexpr float kMaxDelaySeconds = 16.0F; // 8 beats at 30 BPM
auto sum(Stereo a, Stereo b) noexcept -> Stereo { return {a.left + b.left, a.right + b.right}; }

auto difference(Stereo a, Stereo b) noexcept -> Stereo
{
    return {a.left - b.left, a.right - b.right};
}

auto clean(float x) noexcept -> float { return std::abs(x) < 1.0e-20F ? 0.0F : x; }

auto lowPass(Stereo &state, Stereo input, float coefficient) noexcept -> Stereo
{
    const auto value = blend(state, input, coefficient);
    state = {clean(value.left), clean(value.right)};
    return state;
}
} // namespace

auto valid(const Performance &p) noexcept -> bool
{
    const auto bipolar = [](float x) { return std::abs(x) <= 1.0F; };
    const bool eq = bipolar(p.high) && bipolar(p.mid) && bipolar(p.low) && bipolar(p.filter);
    const bool timing = p.speed >= 0.4F && p.speed <= 1.6F && p.bpm >= 30 && p.bpm <= 300 &&
                        p.beats >= 0.0625F && p.beats <= 8;
    const bool fx =
        p.effect >= Effect::highPass && p.effect <= Effect::phaser && p.wet >= 0 && p.wet <= 1;
    return eq && timing && fx && p.gain >= 0 && p.gain <= 2 && std::isfinite(p.loopStart) &&
           std::isfinite(p.loopEnd);
}

auto prepareParameters(const Performance &values, double rate) noexcept -> Parameters
{
    const auto period = 60.0 * values.beats * rate / values.bpm;
    // Preserve the sweep up to 90%, then close smoothly at either stop.
    const auto x = std::clamp((1.F - std::abs(values.filter)) * 10.F, 0.F, 1.F);
    const auto closure = x * x * (3.F - 2.F * x);
    return {values, eqTargets(values, rate), static_cast<float>(1.0 / std::max(period, 1.0)),
            static_cast<float>(std::max(period, 1.0)), closure};
}

void DeckProcessor::prepare(double rate)
{
    const auto frames = static_cast<std::size_t>(std::ceil(rate * kMaxDelaySeconds)) + 2;
    if (history.size() != frames)
    {
        // Release the old capacity before allocating at a new device rate.
        std::vector<Stereo>{}.swap(history);
        history.resize(frames);
    }
    sampleRate = static_cast<float>(rate);
    room.prepare(sampleRate);
    damping = 1.F - std::exp(-2.F * std::numbers::pi_v<float> * 4800.F / sampleRate);
    bassCut = 1.F - std::exp(-2.F * std::numbers::pi_v<float> * 125.F / sampleRate);
    eq.prepare(rate);
    fade = rampFrames(rate);
    reset();
}

void DeckProcessor::resetEffect() noexcept
{
    // Logical invalidation avoids clearing up to 16 s of delay memory in render.
    filled = cursor = 0;
    room.reset();
    sendAge = 0;
    feedbackBass = {};
    echoBlend = Ramp{0};
    sweepState = {};
    stages = {};
    phase = 0;
    tailFrames = 0;
    send = Ramp{1};
    echoArrival = Ramp{0};
    tap = nextTap = targetTap;
    tapMix = Ramp{1};
    if (requestedWet == 0)
        wet = Ramp{0};
}

void DeckProcessor::reset() noexcept
{
    eq.reset();
    resetEffect();
}

void DeckProcessor::set(const Parameters &p, bool immediate) noexcept
{
    const auto &v = p.values;
    const auto length = immediate ? 0 : fade;
    gain.set(v.gain, length);
    eq.set(p.eq, length);
    phaseStep.set(p.phaseStep, length);

    requested = v.effect;
    requestedWet = v.fx ? v.wet : 0.0F;
    if (!immediate && !v.fx && v.wet > 0 && wet.current > 0 && active == requested && timeEffect())
        return releaseEffect();

    tailFrames = 0;
    if (requestedWet > 0 && active == requested)
    {
        if (send.target == 0)
            sendAge = 0;
        send.set(1, length);
    }
    targetTap = p.echoFrames;
    if (requested == Effect::reverb)
        room.setDuration(targetTap / sampleRate);
    if (immediate || wet.current == 0)
    {
        tap = nextTap = targetTap;
        tapMix = Ramp{1};
        if (filled < static_cast<std::size_t>(nextTap))
            echoArrival = Ramp{0};
    }
    const bool bypassed = immediate && requestedWet == 0 && wet.current != 0;
    if (bypassed || (active != requested && (immediate || wet.current == 0)))
    {
        resetEffect();
        active = requested;
    }
    wet.set(active == requested ? requestedWet : 0.0F, length);
}

auto DeckProcessor::equalize(Stereo input) noexcept -> Stereo
{
    return eq.process(scaled(input, gain.next()));
}

auto DeckProcessor::delay(float frames) const noexcept -> Stereo
{
    const auto offset = std::clamp(frames, 1.0F, static_cast<float>(history.size() - 1));
    const auto whole = static_cast<std::size_t>(offset);
    if (whole > filled)
        return {};
    const auto index = cursor >= whole ? cursor - whole : cursor + history.size() - whole;
    const auto previous = index == 0 ? history.size() - 1 : index - 1;
    return blend(history[index], filled > whole ? history[previous] : Stereo{},
                 offset - static_cast<float>(whole));
}

void DeckProcessor::push(Stereo frame) noexcept
{
    history[cursor] = {clean(frame.left), clean(frame.right)};
    if (++cursor == history.size())
        cursor = 0;
    filled = std::min(history.size(), filled + 1);
}

auto DeckProcessor::modulatedDelay(Stereo input, float frames) noexcept -> Stereo
{
    const auto delayed = delay(frames);
    push(sum(input, scaled(delayed, 0.45F)));
    return delayed;
}

auto DeckProcessor::echo(Stereo input) noexcept -> Stereo
{
    // A fractional tap first contributes when its earlier neighbour is available.
    const auto ready = [this](float frames) { return sendAge >= static_cast<std::size_t>(frames); };
    if (tapMix.remaining == 0 && targetTap != nextTap)
    {
        // Never crossfade a live tap into uninitialised delay memory.
        // At the first readable frame the old tap has not sounded yet.
        if (echoArrival.current == 0.F)
            tap = nextTap = targetTap;
        else if (ready(targetTap))
        {
            tap = nextTap;
            nextTap = targetTap;
            tapMix = Ramp{0};
            tapMix.set(1, fade * 5);
        }
    }
    // Retained repetitions can already be audible while the new send is still filling.
    if (filled >= static_cast<std::size_t>(nextTap))
        echoArrival.set(1, fade);
    if (send.target > 0)
    {
        if (ready(nextTap))
            echoBlend.set(1, fade);
        sendAge = std::min(history.size(), sendAge + 1);
    }
    auto delayed = delay(nextTap);
    if (tapMix.remaining > 0)
        delayed = blend(delay(tap), delayed, tapMix.next());
    delayed = scaled(delayed, echoArrival.next());
    const auto feedback = lowPass(sweepState, delayed, damping);
    const auto bass = lowPass(feedbackBass, feedback, bassCut);
    push(addReturn(input, scaled(difference(feedback, scaled(bass, .8F)), .41F)));
    return delayed;
}

auto DeckProcessor::timeEffect() const noexcept -> bool
{
    return active == Effect::echo || active == Effect::reverb;
}

void DeckProcessor::releaseEffect() noexcept
{
    if (send.target == 0 || wet.target == 0)
        return;
    // Seal the input. Repeated control snapshots must not extend the return.
    send.set(0, fade);
    echoBlend.set(0, fade);
    wet.set(wet.current, 0);
    const auto limit = active == Effect::echo ? std::clamp(4 * sampleRate, nextTap, 6 * nextTap)
                                              : room.decaySeconds() * sampleRate;
    tailFrames = static_cast<int>(limit) + fade;
}

auto DeckProcessor::mixTimeEffect(Stereo input, float amount) noexcept -> Stereo
{
    const auto excitation = send.next();
    const auto response = effect(scaled(input, excitation));
    if (active == Effect::reverb)
        return room.mix(input, response, amount, excitation);

    const auto square = amount * amount;
    const auto dry = 1 - square * square * echoBlend.next();
    const auto level = amount * (.55F + .45F * amount);
    return addReturn(scaled(input, dry), scaled(response, level));
}

auto DeckProcessor::phaser(Stereo input, float sweep) noexcept -> Stereo
{
    const auto coefficient = 0.92F - 0.77F * sweep;
    auto allpass = input;
    for (auto &stage : stages)
    {
        const auto output = difference(stage, scaled(allpass, coefficient));
        const auto value = sum(allpass, scaled(output, coefficient));
        stage = {clean(value.left), clean(value.right)};
        allpass = output;
    }
    return blend(input, allpass, 0.5F);
}

auto DeckProcessor::effect(Stereo input) noexcept -> Stereo
{
    const auto sweep = 1.0F - std::abs(2.0F * phase - 1.0F);
    const auto coefficient = 0.01F + 0.75F * sweep * sweep;
    switch (active)
    {
    case Effect::lowPass:
        return lowPass(sweepState, input, coefficient);
    case Effect::highPass:
        return difference(input, lowPass(sweepState, input, coefficient));
    case Effect::flanger:
        return blend(input, modulatedDelay(input, sampleRate * (0.001F + 0.006F * sweep)), 0.5F);
    case Effect::echo:
        return echo(input);
    case Effect::reverb:
    {
        const auto response = room.process(history, filled, input);
        filled = std::min(history.size(), filled + 1);
        return response;
    }
    case Effect::phaser:
        return phaser(input, sweep);
    }
    return input;
}

auto DeckProcessor::process(Stereo input) noexcept -> Stereo
{
    return processEffect(equalize(input));
}

auto DeckProcessor::processEffect(Stereo input, bool timeOnly) noexcept -> Stereo
{
    const auto step = phaseStep.next();
    if (tailFrames > 0 && --tailFrames == 0)
        wet.set(0, fade * 8);
    const auto wasWet = wet.current != 0.0F;
    const auto amount = wet.next();
    if (amount == 0.0F)
    {
        if (active != requested || wasWet)
        {
            resetEffect();
            active = requested;
            wet.set(requestedWet, fade);
        }
        return input;
    }
    phase += step;
    if (phase >= 1.0F)
        phase -= 1.0F;
    if (timeEffect())
        return mixTimeEffect(input, amount);
    return timeOnly ? input : blend(input, effect(input), amount);
}
} // namespace dj::audio::detail
