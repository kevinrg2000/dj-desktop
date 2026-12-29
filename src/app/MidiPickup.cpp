#include "LiveControls.h"
#include "Text.h"
#include "features/midi/MidiBindings.h"

#include <algorithm>
#include <cmath>

namespace dj::app
{
namespace
{
auto travel(float value) -> juce::String
{
    return juce::String(juce::roundToInt(value * 100)) + "%";
}
} // namespace

// Use the most recent target accepted by the control thread. The engine's
// snapshot may still describe the previous audio block or a temporary pad cut.
auto LiveControls::targetFor(const String &id) const -> std::optional<float>
{
    if (id == "cross")
        return cross;
    if (id == "master")
        return master;
    if (id == "cueMix")
        return cueMix;
    if (id == "cueGain")
        return cueGain;
    if (id == "wet")
        return decks.front().sound.wet;
    if (!id.startsWith("a.") && !id.startsWith("b."))
        return {};
    const auto i = id.startsWith("a.") ? 0U : 1U;
    const auto name = id.substring(2);
    const auto &d = decks[i];
    if (name == "pitch")
        return d.pitch;
    if (name == "level")
        return d.previousLevel.value_or(levels[i]);
    if (name == "gain")
        return d.sound.gain / 2;
    if (name == "high")
        return (d.sound.high + 1) / 2;
    if (name == "mid")
        return (d.sound.mid + 1) / 2;
    if (name == "low")
        return (d.sound.low + 1) / 2;
    if (name == "filter")
        return (d.sound.filter + 1) / 2;
    return {};
}

auto LiveControls::waitingAt(const String &id) const -> std::optional<float>
{
    const auto it = pickups.find(id);
    if (it != pickups.end() && !it->second.taken)
        return it->second.value;
    return {};
}

void LiveControls::rearm(const String &id)
{
    pickups.erase(id);
    if (id == waitingId)
    {
        waitingId.clear();
        pickupMessage.clear();
    }
}

auto LiveControls::blockedByOtherContact(const String &id, float value, Contact source) -> bool
{
    if (!id.startsWith("a.") && !id.startsWith("b."))
        return false;
    constexpr std::array controls{"shift", "bendMinus", "bendPlus", "fxHold", "cue",
                                  "pad1",  "pad2",      "pad3",     "pad4",   "pad5",
                                  "pad6",  "pad7",      "pad8"};
    const auto name = id.substring(2);
    const auto it = std::ranges::find_if(controls, [&](const char *key) { return name == key; });
    if (it == controls.end())
        return false;
    auto &held = decks[id.startsWith("a.") ? 0U : 1U]
                     .buttonContacts[static_cast<std::size_t>(it - controls.begin())];
    const auto mask = static_cast<unsigned>(source);
    held = value > 0 ? held | mask : held & ~mask;
    return (held & ~mask) != 0;
}

void LiveControls::dispatchFromUi(const String &id, float value)
{
    if (std::isfinite(value) && !blockedByOtherContact(id, value, Contact::ui))
        dispatch(id, value);
}

void LiveControls::dispatchMidi(const midi::Action &action, float value,
                                std::optional<double> receivedMs)
{
    if (!std::isfinite(value))
        return;
    if (action.paddle())
    {
        const auto id = action.id == "a.fxHold" ? Deck::a : Deck::b;
        auto &d = state(id);
        d.paddleUp = value == 1.F;
        d.paddleDown = value == 2.F;
        return apply(id);
    }
    if (action.id == "a.touch" || action.id == "b.touch")
        return touch(action.id == "a.touch" ? Deck::a : Deck::b, value > 0,
                     receivedMs.value_or(wheelClock()));
    if (action.id == "a.jog" || action.id == "b.jog")
        return jog(action.id == "a.jog" ? Deck::a : Deck::b, value,
                   receivedMs.value_or(wheelClock()));
    if (action.type != midi::Control::absolute)
    {
        if (!blockedByOtherContact(action.id, value, Contact::midi))
            routeAction(action.id, value);
        return;
    }
    const auto target = targetFor(action.id);
    if (!target || value < 0 || value > 1)
        return;
    if ((action.id == "a.pitch" && follower == Deck::a) ||
        (action.id == "b.pitch" && follower == Deck::b))
        stopFollowing();
    auto &pickup = pickups[action.id];
    if (pickup.taken)
    {
        if (pickup.value != value)
        {
            pickup.value = value;
            routeAction(action.id, value);
        }
        return;
    }
    pickup.value = value;
    if (std::abs(value - *target) <= 1.0001F / 127)
    {
        pickup.taken = true;
        waitingId.clear();
        pickupMessage.clear();
        // A filter at its physical stop cannot send another step past pickup.
        if ((value == 0.F || value == 1.F) && (action.id == "a.filter" || action.id == "b.filter"))
            routeAction(action.id, value);
        return;
    }
    const bool inverted = action.mapping && action.mapping->invert;
    const auto physical = inverted ? 1 - value : value;
    const auto destination = inverted ? 1 - *target : *target;
    waitingId = action.id;
    pickupMessage = action.label + tr(" · Físico ") + travel(physical) + tr(" · Objetivo ") +
                    travel(destination) + (physical < destination ? tr(" · Sube") : tr(" · Baja"));
    pickupAt = juce::Time::getMillisecondCounterHiRes();
}
} // namespace dj::app
