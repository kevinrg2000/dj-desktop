#include "MixtrackLights.h"
#include "app/LiveControls.h"

#include <algorithm>
#include <cmath>

namespace dj::midi
{
void MixtrackLights::attach(Send sink)
{
    send = std::move(sink);
    for (auto &row : last)
        row.fill(-1);
    if (send)
    {
        constexpr std::array<juce::uint8, 4> kInquiry{0x7e, 0x00, 0x06, 0x01};
        send(juce::MidiMessage::createSysExMessage(kInquiry.data(),
                                                   static_cast<int>(kInquiry.size())));
    }
}

void MixtrackLights::detach()
{
    if (!send)
        return;
    for (std::size_t group = 0; group < last.size(); ++group)
        for (std::size_t i = 0; i < last[group].size(); ++i)
            if (last[group][i] >= 0)
                emit(static_cast<int>(group) + (group < 10 ? 0x90 : 0xb0 - 10), static_cast<int>(i),
                     group < 10 ? 1 : 0);
    send = {};
}

void MixtrackLights::emit(int status, int number, int value)
{
    const int row = status >= 0xb0 ? status - 0xb0 + 10 : status - 0x90;
    auto &previous = last.at(static_cast<std::size_t>(row)).at(static_cast<std::size_t>(number));
    if (value != previous)
    {
        send(juce::MidiMessage(status, number, value));
        previous = value;
    }
}

void MixtrackLights::deckLights(int index, const app::LiveControls &live,
                                const audio::Snapshot &engine, const MidiBindings &bindings)
{
    using app::PadMode;
    const auto i = static_cast<std::size_t>(index);
    const auto &d = live.decks[i];
    const auto &t = engine.decks[i];
    const auto held = [&](const char *name)
    {
        const auto id = juce::String(index == 0 ? "a." : "b.") + name;
        return std::ranges::any_of(bindings.actions(),
                                   [&](const auto &entry) { return entry.held && entry.id == id; });
    };
    const auto lamp = [&](int number, bool on) { emit(0x90 + index, number, on ? 127 : 1); };
    const auto button = [&](int number, bool on) { emit(0x94 + index, number, on ? 127 : 1); };
    const bool playing = engine.connected && t.state == audio::State::playing;
    lamp(0, playing && !d.audition);
    lamp(1, held("cue") || d.audition ||
                (!playing && d.trackReady && std::abs(t.positionSeconds - d.cue) < .03));
    lamp(2, d.sync);
    lamp(7, d.scratch);
    lamp(27, d.pfl && live.monitor);
    button(64, d.sound.loop);
    button(52, held("half"));
    button(53, held("double"));
    button(0, d.mode == PadMode::hot);
    button(13, d.mode == PadMode::automatic);
    emit(0x94 + index, 7, d.mode == PadMode::cuts ? 9 : 1);
    button(11, d.mode == PadMode::sampler);
    for (std::size_t p = 0; p < d.pads.size(); ++p)
    {
        const bool playingSample =
            p < t.sampleActive.size() && d.mode == PadMode::sampler && t.sampleActive[p];
        const bool rolling = playing && d.mode == PadMode::roll &&
                             t.loadGeneration == d.generation && t.rollSlot == p;
        button(20 + static_cast<int>(p), d.activePad(p) || playingSample || rolling);
    }
    const auto peak =
        engine.connected && std::isfinite(t.peak) ? std::clamp(t.peak, 0.F, 1.F) : 0.F;
    emit(0xb0 + index, 31, static_cast<int>(std::round(peak * 90.F)));
}

void MixtrackLights::update(const app::LiveControls &live, const audio::Snapshot &engine,
                            const MidiBindings &bindings)
{
    if (!send)
        return;
    deckLights(0, live, engine, bindings);
    deckLights(1, live, engine, bindings);
    for (int i = 0; i < 6; ++i)
        emit(i < 3 ? 0x98 : 0x99, i, static_cast<int>(live.decks[0].sound.effect) == i ? 127 : 1);
}
} // namespace dj::midi
