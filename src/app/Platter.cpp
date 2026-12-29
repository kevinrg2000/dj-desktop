#include "LiveControls.h"
#include "Text.h"

#include <algorithm>
#include <cmath>

namespace dj::app
{
namespace
{
constexpr double kWheelGapMs = WheelMotion::kGapMs;
constexpr float kTempoPushStart = .005F, kTempoPushLimit = .10F, kTempoBrake = -.04F;
constexpr double kTempoPushMs = 500.;

auto shiftDistance(double ticks) -> double
{
    const auto first = std::min(ticks, 24.);
    return .025 * ticks + .0008 * first * first + .0384 * (ticks - first);
}

auto turnDistance(DeckControls &d, double delta, double now) -> double
{
    const auto elapsed = std::max(0., now - d.lastJog);
    if (elapsed > 90. || delta * d.shiftRun < 0. || !d.shift)
        d.shiftRun = 0.;
    if (!d.shift)
    {
        if (d.vinylHeld)
            d.wheel.add(delta, now);
        return delta * WheelMotion::kSecondsPerCount;
    }
    d.shiftedTouch = d.vinylHeld;
    const auto run = std::abs(d.shiftRun);
    d.shiftRun = std::clamp(d.shiftRun + delta, -24., 24.);
    return std::copysign(shiftDistance(run + std::abs(delta)) - shiftDistance(run), delta);
}

auto releaseSpeed(const DeckControls &d, double now) -> float
{
    return d.shiftedTouch || d.shift ? 0.F : d.wheel.launch(now);
}

} // namespace

void LiveControls::cancelTouch(Deck id)
{
    auto &d = state(id);
    if (d.spinLaunched)
        session.cancelSpin(id);
    d.followingWheel = d.spinLaunched = false;
    d.shiftedTouch = false;
    d.wheel = {};
    d.shiftRun = 0.;
    session.protectPlatter(id, false);
    d.uiContact = d.midiContact = false;
    d.touch = d.vinylHeld = d.resumeAfterTouch = false;
}

auto LiveControls::validTouch(Deck id) -> bool
{
    const auto &d = state(id);
    return d.vinylHeld && d.scratch && d.touch && d.touchActivity == session.activity(id) &&
           d.touchEpoch == session.captureStatus().epoch && tempoDeckReady(id, session.snapshot());
}

auto LiveControls::wheelClock() const -> double
{
    return tapClock ? tapClock() : juce::Time::getMillisecondCounterHiRes();
}

void LiveControls::touch(Deck id, bool down, std::optional<double> midiTime)
{
    auto &d = state(id);
    auto &contact = midiTime ? d.midiContact : d.uiContact;
    if (contact == down)
        return;
    if (down)
        stopFollowing();
    contact = down;
    if ((d.uiContact || d.midiContact) == d.touch)
        return;
    if (!down)
    {
        const auto snapshot = session.snapshot();
        const auto &deck = snapshot.decks[static_cast<std::size_t>(id)];
        const bool resume = d.resumeAfterTouch && snapshot.connected && validTouch(id) &&
                            d.jogTarget < deck.durationSeconds;
        const auto now = wheelClock();
        const auto released = midiTime.value_or(now);
        const auto fresh = released <= now && now - released <= kWheelGapMs;
        const auto speed = fresh ? releaseSpeed(d, released) : 0.F;
        const auto age = released - d.lastJog;
        const auto recent = d.wheel.empty() || (age >= 0. && age <= kWheelGapMs);
        const auto follow = midiTime && fresh && recent && !d.shiftedTouch && !d.shift;
        const auto motion = d.wheel;
        cancelTouch(id);
        if (resume)
        {
            session.play(id, speed);
            d.spinLaunched = speed != 0.F;
            d.followingWheel = follow;
            d.releaseMs = released;
            d.lastJog = released;
            if (follow)
            {
                d.wheel = motion;
                if (d.wheel.empty())
                    d.wheel.start(released);
            }
            d.touchActivity = session.activity(id);
        }
        return;
    }
    d.followingWheel = false;
    d.wheel.start(midiTime.value_or(wheelClock()));
    d.touch = true;
    if (d.scratch)
        beginVinylHold(id);
}

void LiveControls::beginVinylHold(Deck id)
{
    auto &d = state(id);
    const auto snapshot = session.snapshot();
    if (!d.touch || d.vinylHeld || d.audition || !snapshot.connected ||
        !tempoDeckReady(id, snapshot))
        return;
    const auto &deck = snapshot.decks[static_cast<std::size_t>(id)];
    clearJog(id);
    d.spinLaunched = false;
    d.resumeAfterTouch = deck.playRequested;
    d.vinylHeld = true;
    session.protectPlatter(id, true);
    d.jogTarget = deck.positionSeconds;
    d.touchEpoch = session.captureStatus().epoch;
    // The stop-and-position command coalesces even if a whole MIDI batch arrives in one block.
    session.returnToCue(id, d.jogTarget);
    d.touchActivity = session.activity(id);
}

auto LiveControls::followWheel(Deck id, double now, double delta) -> bool
{
    auto &d = state(id);
    if (!d.followingWheel)
        return false;
    const auto elapsed = now - d.lastJog;
    // A brief gap can break the estimate without ending an audible throw.
    // WheelMotion discards its old counts and requires a new measured interval.
    const auto gapLimit = d.spinLaunched ? 2. * kWheelGapMs : kWheelGapMs;
    const auto stale = elapsed < 0. || elapsed > gapLimit || wheelClock() - now > kWheelGapMs;
    if (!d.scratch || stale || d.touchActivity != session.activity(id) ||
        d.generation != session.loadGeneration(id) ||
        d.touchEpoch != session.captureStatus().epoch ||
        (!d.spinLaunched && now - d.releaseMs > 75.))
    {
        d.followingWheel = false;
        return false;
    }
    d.wheel.add(delta, now);
    const auto velocity = d.spinLaunched ? d.wheel.speed() : d.wheel.launch(now);
    if (velocity != 0.F)
    {
        session.followSpin(id, velocity);
        d.spinLaunched = true;
    }
    return true;
}

void LiveControls::jog(Deck id, float delta, std::optional<double> receivedMs)
{
    auto &d = state(id);
    const auto t = transport(id);
    if (t.state == audio::State::empty)
        return;
    const auto now = receivedMs.value_or(wheelClock());
    if (delta != 0.F)
        stopFollowing();
    delta = std::clamp(delta, -64.F, 64.F);
    d.jogAngle = std::fmod(d.jogAngle + delta * 0.04, juce::MathConstants<double>::twoPi);
    if (d.vinylHeld && !validTouch(id))
        return cancelTouch(id);
    if (d.shift || d.vinylHeld || !t.playRequested)
    {
        clearJog(id);
        if (!d.vinylHeld &&
            (now - d.lastJog > 90 || !t.commandPending || d.jogActivity != session.activity(id)))
            d.jogTarget = t.positionSeconds;
        const auto position = d.jogTarget + turnDistance(d, delta, now);
        d.jogTarget = d.sound.loop
                          ? audio::loopPosition(position, d.sound.loopStart, d.sound.loopEnd)
                          : std::clamp(position, 0., t.durationSeconds);
        if (d.vinylHeld || !t.playRequested)
        {
            session.returnToCue(id, d.jogTarget);
            d.touchActivity = session.activity(id);
        }
        else
            session.jog(id, d.jogTarget);
        d.jogActivity = session.activity(id);
    }
    else if ((!receivedMs || !followWheel(id, now, delta)) && !d.spinLaunched && !t.spinning)
        adjustJog(id, now, delta);
    d.lastJog = now;
}

void LiveControls::clearJog(Deck id)
{
    auto &d = state(id);
    d.jogDrive = 0;
    if (d.jogBend == 0)
        return;
    d.jogBend = 0;
    apply(id);
}

void LiveControls::bendTempo(Deck id, bool faster, bool down)
{
    auto &d = state(id);
    auto &held = d.bendButtons[faster ? 1U : 0U];
    if (std::exchange(held, down) == down)
        return;
    if (down)
        stopFollowing();
    if (!down)
    {
        if (!faster && d.reverseHeld)
            return releaseReverse(id);
        if (faster ? d.bend <= 0.F : d.bend >= 0.F)
            return;
        d.bendStartedMs = 0.;
        d.bend = 0.F;
    }
    else if (d.shift && !(faster && d.reversing(transport(id))))
    {
        if (!faster)
            return startReverse(id);
        return press(id, "keyLock");
    }
    else
    {
        if (!session.snapshot().connected)
            return;
        d.bendStartedMs = faster ? wheelClock() : 0.;
        d.bend = faster ? kTempoPushStart : kTempoBrake;
    }
    apply(id);
}

void LiveControls::updateTempoBend(Deck id, double now, bool validRoute)
{
    auto &d = state(id);
    if (!validRoute && d.bend != 0.F)
    {
        d.bendStartedMs = 0.;
        d.bend = 0.F;
        return apply(id);
    }
    if (d.bend <= 0.F || d.bend >= kTempoPushLimit)
        return;
    const auto elapsed = std::clamp((now - d.bendStartedMs) / kTempoPushMs, 0., 1.);
    const auto curve = static_cast<float>(elapsed * elapsed * (3. - 2. * elapsed));
    const auto value = std::lerp(kTempoPushStart, kTempoPushLimit, curve);
    if (value > d.bend)
    {
        d.bend = value;
        apply(id);
    }
}

void LiveControls::updatePlatters()
{
    const auto now = wheelClock();
    for (const auto id : {Deck::a, Deck::b})
    {
        const auto i = static_cast<std::size_t>(id);
        const auto &d = decks[i];
        if (d.bend == 0.F && d.jogDrive == 0 && d.jogBend == 0)
            continue;
        const auto snapshot = session.snapshot();
        const auto validRoute = snapshot.connected && d.generation == session.loadGeneration(id);
        updateTempoBend(id, now, validRoute);
        if (d.jogDrive == 0 && d.jogBend == 0)
            continue;
        if (!validRoute || !snapshot.decks[i].playRequested)
            clearJog(id);
        else
            adjustJog(id, now, 0.);
    }
}

void LiveControls::adjustJog(Deck id, double now, double delta)
{
    // Integrate a decaying wheel impulse followed by a slower-than-MIDI response.
    // The closed form gives the same motion regardless of the UI refresh interval.
    constexpr double kDecayMs = 75, kResponseMs = 37.5;
    constexpr double kStep = .00125, kLimit = .03, kInitial = .001;
    auto &d = state(id);
    const auto elapsed = std::max(0., now - d.jogUpdatedMs);
    d.jogUpdatedMs = now;
    const auto decay = std::exp(-elapsed / kDecayMs);
    const auto response = std::exp(-elapsed / kResponseMs);
    auto bend = d.jogBend * response +
                d.jogDrive * (decay - response) * kDecayMs / (kDecayMs - kResponseMs);
    d.jogDrive *= decay;
    if (std::abs(bend) < .00001 && std::abs(d.jogDrive) < .00001)
    {
        bend = std::clamp(delta, -1., 1.) * kInitial;
        d.jogDrive = 0;
    }
    if (d.jogDrive * delta < 0)
        d.jogDrive = 0;
    d.jogDrive = std::clamp(d.jogDrive + delta * kStep, -kLimit, kLimit);
    const auto value = static_cast<float>(std::clamp(bend, -kLimit, kLimit));
    if (value == d.jogBend)
        return;
    d.jogBend = value;
    apply(id);
}

} // namespace dj::app
