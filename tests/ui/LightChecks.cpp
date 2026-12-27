#include "features/midi/MixtrackInput.h"

#include "SilentCabin.h"
#include "app/LiveControls.h"

#include <algorithm>
#include <initializer_list>
#include <limits>
#include <span>
#include <utility>

namespace dj::midi::test
{
void connect(MixtrackInput &);
void inject(MixtrackInput &, const juce::MidiMessage &);
} // namespace dj::midi::test

namespace
{
using namespace dj::midi;
using dj::fixture::check;
using Message = juce::MidiMessage;
using Event = std::pair<juce::String, float>;

struct InputProtocol
{
    MixtrackInput input{false};
    std::vector<Event> events;

    InputProtocol()
    {
        test::connect(input);
        input.onAction = [this](const auto &action, float value)
        { events.emplace_back(action.id, value); };
    }

    void send(const Message &message) { test::inject(input, message); }
    void cc(int channel, int number, int value)
    {
        send(Message::controllerEvent(channel, number, value));
    }
    void expect(const std::vector<Event> &expected)
    {
        input.poll();
        check(events == expected, "unexpected Mixtrack action, order or value");
        events.clear();
    }
};

void checkPresets()
{
    InputProtocol s;
    MidiBindings defaults;
    for (const auto &action : defaults.actions())
    {
        check(defaults.byId(action.id) == &action, "duplicate MIDI target");
        if (action.mapping)
            check(defaults.find(action.mapping->address) == &action,
                  "duplicate default MIDI address");
    }
    s.send(Message(0x90, 0, 127));
    s.send(Message(0x90, 0, 22));
    s.send(Message(0x80, 0, 64));
    s.send(Message(0x91, 32, 1));
    s.send(Message(0x91, 32, 0));
    s.send(Message(0x95, 27, 127));
    s.send(Message(0x95, 27, 0));
    check(s.events.empty(), "MIDI callback must defer commands");
    s.expect({{"a.play", 1},
              {"a.play", 0},
              {"b.shift", 1},
              {"b.shift", 0},
              {"b.pad8", 1},
              {"b.pad8", 0}});
    s.send(Message::midiClock());
    s.send(Message::programChange(1, 11));
    s.cc(16, 8, 0);
    s.cc(16, 8, 127);
    s.cc(15, 35, 64);
    s.cc(1, 6, 1);
    s.cc(2, 6, 127);
    s.cc(1, 6, 0);
    s.expect({{"cross", 0}, {"cross", 1}, {"master", 64.0F / 127.0F}, {"a.jog", 1}, {"b.jog", -1}});
    s.cc(10, 99, 34);
    s.expect({});
    check(s.input.status().contains("10") && s.input.status().contains("CC 99") &&
              s.input.status().contains("34") && s.input.status().contains("B9 63 22") &&
              s.input.status().contains("Sin asignar"),
          "unmapped monitor");
}

void checkShiftedLayer()
{
    InputProtocol s;
    const auto note = [&](int on, int number, const juce::String &id)
    {
        s.send(Message(on, number, 127));
        s.send(Message(on - 16, number, 39));
        s.send(Message(on, number, 127));
        s.send(Message(on, number, 0));
        s.expect({{id, 1}, {id, 0}, {id, 1}, {id, 0}});
    };
    for (int i = 0; i < 2; ++i)
    {
        const juce::String side = i == 0 ? "a." : "b.";
        note(0x90 + i, 7, side + "scratch");
        note(0x90 + i, 32, side + "shift");
        note(0x90 + i, 43, side + "bendPlus");
        note(0x90 + i, 44, side + "bendMinus");
        note(0x94 + i, 52, side + "half");
        note(0x94 + i, 53, side + "double");
        note(0x94 + i, 54, side + "half");
        note(0x94 + i, 55, side + "double");
        note(0x94 + i, 64, side + "loop");
        note(0x94 + i, 65, side + "loop");
        for (int pad = 0; pad < 8; ++pad)
            note(0x94 + i, 28 + pad, side + "pad" + juce::String{pad + 1});
    }
    note(0x9f, 2, "a.load");
    note(0x9f, 3, "b.load");
    note(0x9f, 7, "browsePress");
    note(0x9f, 6, "browsePress");
    for (int number : {0, 1})
    {
        s.cc(16, number, 1);
        s.cc(16, number, 127);
        s.expect({{"browse", 1}, {"browse", -1}});
    }

    s.send(Message(0x90, 32, 127));
    s.send(Message(0x94, 54, 127));
    s.send(Message(0x90, 32, 0));
    s.send(Message(0x84, 54, 45));
    s.expect({{"a.shift", 1}, {"a.half", 1}, {"a.shift", 0}, {"a.half", 0}});
}

void checkShiftedLearn()
{
    InputProtocol s;
    juce::TemporaryFile profile(".djmap");
    s.input.learn("b.load", Encoding::standard, false);
    s.send(Message(0x84, 54, 20));
    s.send(Message(0x94, 54, 0));
    s.expect({});
    check(!s.input.canAssign(), "shifted note releases do not start Learn");
    s.send(Message(0x94, 54, 127));
    s.expect({});
    check(s.input.confirm() && s.input.save(profile.getFile()), "learn exact shifted address");
    s.send(Message(0x94, 54, 127));
    s.send(Message(0x94, 54, 0));
    s.expect({{"b.load", 1}, {"b.load", 0}});

    InputProtocol restored;
    check(restored.input.load(profile.getFile()), "reload explicit shifted Learn assignment");
    restored.send(Message(0x94, 54, 127));
    restored.send(Message(0x84, 54, 39));
    restored.expect({{"b.load", 1}, {"b.load", 0}});

    check(profile.getFile().replaceWithText("DJ-MIDI-1\nb.half 5 52 1 0 0\nEND\n"),
          "provide custom profile with a conflicting base note");
    s.send(Message(0x94, 54, 127));
    check(s.input.load(profile.getFile()), "replace profile while a packet is queued");
    s.expect({});
    s.send(Message(0x94, 54, 127));
    s.send(Message(0x84, 54, 16));
    s.expect({});
    s.send(Message(0x94, 52, 127));
    s.send(Message(0x94, 52, 0));
    s.expect({{"b.half", 1}, {"b.half", 0}});
}

struct LightFixture
{
    dj::app::Session session{std::make_unique<dj::audio::test::TestBackend>()};
    dj::app::LiveControls live{session};
    dj::audio::Snapshot engine{};
    MidiBindings bindings;
    std::vector<Message> messages;
    MixtrackLights lights;

    void attach()
    {
        lights.attach([this](const Message &message) { messages.push_back(message); });
    }
    void update() { lights.update(live, engine, bindings); }
    void value(int status, int number, int level, const char *action) const
    {
        check(contains({status, number, level}), action);
    }

    [[nodiscard]] auto contains(std::initializer_list<int> bytes) const -> bool
    {
        return std::ranges::any_of(
            messages,
            [bytes](const Message &message)
            {
                return static_cast<std::size_t>(message.getRawDataSize()) == bytes.size() &&
                       std::ranges::equal(bytes, std::span(message.getRawData(), bytes.size()));
            });
    }

    void button(const juce::String &id, bool held)
    {
        auto *action = bindings.byId(id);
        check(action && action->mapping, "expected mapped light button");
        const auto &address = action->mapping->address;
        check(action->apply({address, held ? 127 : 0, !held}).has_value(),
              "valid press or release for held light");
    }
};

void checkLightLifecycle()
{
    LightFixture fixture;
    fixture.update();
    check(fixture.messages.empty(), "detached feedback has no destination");
    fixture.attach();
    check(fixture.messages.size() == 1 && fixture.contains({0xf0, 0x7e, 0, 6, 1, 0xf7}),
          "attach sends exactly the device inquiry");
    fixture.engine.connected = true;
    fixture.engine.decks[0].state = dj::audio::State::playing;
    fixture.engine.decks[1].peak = 0.5F;
    fixture.messages.clear();
    fixture.update();
    const auto first = fixture.messages.size();
    check(first == 48, "initial frame includes all deck indicators and six FX selectors");
    fixture.value(0x90, 0, 127, "A playing lamp");
    fixture.value(0xb1, 31, 45, "B half-scale VU");
    fixture.messages.clear();
    fixture.update();
    check(fixture.messages.empty(), "deduplicate an unchanged snapshot");

    fixture.lights.detach();
    check(fixture.messages.size() == 5,
          "detach clears both active signals and default mode lights");
    fixture.value(0x99, 3, 1, "detach clears Echo");
    fixture.value(0x90, 0, 1, "detach clears playing lamp");
    fixture.value(0xb1, 31, 0, "detach clears VU");
    for (int status : {0x94, 0x95})
        fixture.value(status, 0, 1, "detach clears default Hot Cue lamp");

    fixture.messages.clear();
    fixture.update();
    fixture.lights.detach();
    check(fixture.messages.empty(), "detached updates and repeated detach stay silent");
    fixture.attach();
    fixture.update();
    check(fixture.messages.size() == first + 1, "reattach forces complete current-state sync");
    fixture.value(0x90, 0, 127, "reattach republishes A transport");
    fixture.value(0xb1, 31, 45, "reattach republishes B VU");
}

void checkTransportLights()
{
    LightFixture fixture;
    fixture.attach();
    fixture.engine.connected = true;
    fixture.live.monitor = true;
    check(fixture.bindings.assign("a.play", Mapping{{11, 99, true}}),
          "replace A play input address");
    for (std::size_t i = 0; i < fixture.live.decks.size(); ++i)
    {
        auto &deck = fixture.live.decks[i];
        deck.scratch = deck.pfl = deck.sound.loop = true;
        fixture.engine.decks[i].state = dj::audio::State::playing;
    }
    fixture.button("a.half", true);
    fixture.button("b.double", true);
    fixture.update();
    for (int deck : {0, 1})
    {
        fixture.value(0x90 + deck, 0, 127, "playing uses fixed controller note");
        fixture.value(0x90 + deck, 7, 127, "Scratch indicator");
        fixture.value(0x90 + deck, 27, 127, "PFL when monitor route is usable");
        fixture.value(0x94 + deck, 64, 127, "active loop indicator");
        fixture.value(0x94 + deck, 52, deck == 0 ? 127 : 1, "independent half press");
        fixture.value(0x94 + deck, 53, deck == 1 ? 127 : 1, "independent double press");
    }
    check(!fixture.contains({0x9a, 99, 127}), "feedback ignores learned address");

    fixture.messages.clear();
    fixture.live.monitor = false;
    fixture.live.decks[0].audition = true;
    fixture.live.decks[1].scratch = fixture.live.decks[1].sound.loop = false;
    fixture.button("a.half", false);
    fixture.button("b.double", false);
    fixture.update();
    fixture.value(0x90, 0, 1, "audition excludes Play lamp");
    fixture.value(0x90, 1, 127, "audition shows Cue lamp");
    fixture.value(0x90, 27, 1, "monitor loss clears A PFL");
    fixture.value(0x91, 27, 1, "monitor loss clears B PFL");
    fixture.value(0x91, 7, 1, "leaving Scratch clears its own indicator");
    fixture.value(0x95, 64, 1, "ending the loop clears its own indicator");
    fixture.value(0x94, 52, 1, "release clears half");
    fixture.value(0x95, 53, 1, "release clears double");
}

void checkEffects()
{
    LightFixture f;
    f.attach();
    f.update();
    f.value(0x99, 3, 127, "initial Echo LED");
    InputProtocol input;
    input.input.onAction = [&](const auto &action, float value)
    { f.live.dispatchMidi(action, value); };
    for (int i = 0; i < 6; ++i)
    {
        const int status = i < 3 ? 0x98 : 0x99;
        input.send(Message(status, i, 127));
        input.send(Message(status, i, 0));
        input.input.poll();
        f.messages.clear();
        f.update();
        f.value(status, i, 127, "selected effect light");
    }
    for (int i = 0; i < 2; ++i)
    {
        const auto &d = f.live.decks[static_cast<std::size_t>(i)];
        for (int value : {1, 2, 0, 2})
        {
            input.cc(9 + i, 3, value);
            input.input.poll();
            check(d.paddleUp == (value == 1) && d.paddleDown == (value == 2) &&
                      d.sound.fx == (value != 0),
                  "FX switch tracks all three positions");
        }
        f.live.release();
        check(!d.sound.fx, "FX paddle clears on disconnect");
    }
}

void checkPadAndMeterLights()
{
    using dj::app::PadMode;
    LightFixture fixture;
    fixture.attach();
    fixture.engine.connected = true;
    auto &[a, b] = fixture.live.decks;
    a.marks[0] = 0.0;
    b.mode = PadMode::sampler;
    b.samples[0] = 0.0;
    b.pads[7] = true;
    fixture.engine.decks[1].sampleActive[1] = true;
    fixture.engine.decks[0].peak = 1.25F;
    fixture.engine.decks[1].peak = -0.25F;
    fixture.update();
    fixture.value(0x94, 20, 127, "Hot Cue saved at zero lights the corresponding pad");
    fixture.value(0x95, 11, 127, "Sampler mode indicator");
    fixture.value(0x95, 20, 127, "saved sample lights the corresponding pad");
    fixture.value(0x95, 21, 127, "active sample lights the corresponding pad");
    fixture.value(0x95, 27, 127, "held final pad stays independent of saved sample slots");
    fixture.value(0xb0, 31, 90, "clamp A peak to full-scale VU");
    fixture.value(0xb1, 31, 0, "clamp negative B peak to zero");

    fixture.messages.clear();
    a.mode = PadMode::automatic;
    a.sound.loop = true;
    a.loopBeats = 4;
    b.mode = PadMode::cuts;
    b.pads[7] = false;
    fixture.engine.decks[0].peak = std::numeric_limits<float>::quiet_NaN();
    fixture.engine.decks[1].peak = 0.75F;
    fixture.update();
    fixture.value(0x94, 13, 127, "Auto Loop mode indicator");
    fixture.value(0x94, 20, 1, "leaving Hot Cue clears preserved marks from pad lamps");
    fixture.value(0x94, 22, 127, "four-beat loop lights the third Auto Loop pad");
    fixture.value(0x95, 7, 9, "Cuts uses its native special lamp intensity");
    fixture.value(0x95, 21, 1, "leaving Sampler clears active sample lamp");
    fixture.value(0x95, 27, 1, "release clears the final pad");
    fixture.value(0xb0, 31, 0, "ignore a non-finite peak");
    fixture.value(0xb1, 31, 68, "round B peak to native VU steps");

    fixture.messages.clear();
    fixture.engine.connected = false;
    fixture.update();
    fixture.value(0xb1, 31, 0, "connection loss clears a previously active meter");
}
} // namespace

void checkLights()
{
    checkPresets();
    checkShiftedLayer();
    checkShiftedLearn();
    checkLightLifecycle();
    checkTransportLights();
    checkEffects();
    checkPadAndMeterLights();
    std::cout
        << "PASS: MIDI shift, Learn, lamp bytes, FX selectors, VU, deduplication and reconnect"
        << std::endl;
}
