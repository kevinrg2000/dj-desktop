#include "features/midi/MixtrackInput.h"
#include "ui/MidiPanel.h"

#include <stdexcept>
#include <thread>
#include <utility>

namespace dj::midi
{
struct MidiProbe
{
    static void connect(MixtrackInput &input) { input.portName = "MixTrack Pro FX"; }
    static void disconnect(MixtrackInput &input) { input.disconnect(); }
    static auto uniquePort(const juce::Array<juce::MidiDeviceInfo> &ports)
    {
        return MixtrackInput::uniquePort(ports);
    }
    static void send(MixtrackInput &input, const juce::MidiMessage &message)
    {
        input.handleIncomingMidiMessage(nullptr, message);
    }
};

namespace test
{
void connect(MixtrackInput &input) { MidiProbe::connect(input); }
void disconnect(MixtrackInput &input) { MidiProbe::disconnect(input); }
void inject(MixtrackInput &input, const juce::MidiMessage &message)
{
    MidiProbe::send(input, message);
}
} // namespace test
} // namespace dj::midi

namespace
{
using namespace dj::midi;
using Message = juce::MidiMessage;
using Event = std::pair<juce::String, float>;
using Events = std::vector<Event>;

void require(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}

struct Session
{
    Session()
    {
        input.poll();
        require(!input.connected(), "disabled hardware must stay disconnected");
        MidiProbe::connect(input);
        input.onAction = [this](const auto &action, float value)
        { events.emplace_back(action.id, value); };
        input.onReset = [this] { ++resets; };
    }
    void send(const Message &message) { MidiProbe::send(input, message); }
    void cc(int channel, int number, int value)
    {
        send(Message::controllerEvent(channel, number, value));
    }
    void check(const Events &expected)
    {
        input.poll();
        require(events == expected, "unexpected MIDI action, order or value");
        events.clear();
    }
    MixtrackInput input{false};
    Events events;
    int resets{};
};

void checkPorts()
{
    using Port = juce::MidiDeviceInfo;
    juce::Array<Port> ports{Port{"Mixtrack Pro", "older"}, Port{"Mixtrack Platinum FX", "platinum"},
                            Port{"Virtual Mixtrack Pro FX", "virtual"}};
    require(!MidiProbe::uniquePort(ports), "ignore unrelated and virtual ports");
    const juce::MidiDeviceInfo input{"Numark Mixtrack Pro FX MIDI 1", "native-input"};
    ports.add(input);
    require(MidiProbe::uniquePort(ports) == input, "exactly one recognized input");
    ports.add({"Mixtrack Pro FX USB MIDI", "another-unit"});
    require(!MidiProbe::uniquePort(ports), "ambiguity blocks automatic pairing");
    ports.removeRange(3, 2);
    const juce::MidiDeviceInfo output{"Mixtrack Pro FX MIDI OUT", "native-output"};
    ports.add(output);
    require(MidiProbe::uniquePort(ports) == output, "recognize the independently listed output");
}

void checkClipBindings()
{
    Session s;
    juce::TemporaryFile profile(".djmap");
    int note = 100;
    for (const auto *target : {"clipsView", "clipsMark", "clipsRecord"})
    {
        s.input.learn(target, Encoding::standard, false);
        s.send(Message(0x9e, note, 127));
        s.check({});
        require(s.input.confirm(), "learn clip command");
        s.send(Message(0x8e, note, 0));
        s.send(Message(0x9e, note, 127));
        s.send(Message(0x9e, note, 120));
        s.send(Message(0x8e, note++, 0));
        s.check({{target, 1}, {target, 0}});
    }
    Session restored;
    require(s.input.save(profile.getFile()) && restored.input.load(profile.getFile()),
            "clip mapping round trip");
    restored.send(Message(0x9e, 102, 127));
    restored.send(Message(0x8e, 102, 0));
    restored.check({{"clipsRecord", 1}, {"clipsRecord", 0}});
}

void checkLearn()
{
    Session s;
    s.input.learn("browse", Encoding::centred, true);
    s.send(Message(0x90, 0, 127));
    s.check({});
    require(!s.input.canAssign(), "relative mapping must wait for a CC");
    s.cc(16, 8, 65);
    s.cc(15, 35, 1);
    s.check({});
    require(s.input.preview().contains("Crossfader") && s.input.preview().contains("65"),
            "freeze conflict and first packet");
    s.input.cancel();
    require(!s.input.confirm(), "cancelled mappings must not take effect");
    s.cc(16, 8, 127);
    s.check({{"cross", 1}});
    s.input.learn("browse", Encoding::centred, true);
    s.cc(16, 8, 63);
    s.check({});
    require(s.input.confirm(), "confirm relative mapping");
    s.cc(16, 8, 65);
    s.cc(16, 8, 63);
    s.cc(16, 8, 64);
    s.check({{"browse", -1}, {"browse", 1}});
    s.input.learn("a.load", Encoding::standard, false);
    s.send(Message(0x90, 0, 0));
    s.check({});
    require(!s.input.canAssign(), "release cannot start a new note mapping");
    s.send(Message(0x90, 0, 127));
    s.check({});
    require(s.input.confirm(), "confirm button mapping");
    s.send(Message(0x90, 0, 0));
    s.send(Message(0x90, 0, 1));
    s.send(Message(0x80, 0, 0));
    s.check({{"a.load", 1}, {"a.load", 0}});
    s.input.learn("a.fxHold", Encoding::standard, false);
    s.cc(8, 1, 0);
    s.check({});
    require(s.input.confirm(), "learn CC hold");
    s.cc(8, 1, 1);
    s.cc(8, 1, 127);
    s.cc(8, 1, 0);
    s.check({{"a.fxHold", 1}, {"a.fxHold", 0}});
    s.input.learn("b.fxLock", Encoding::pulse, false);
    s.cc(8, 2, 127);
    s.check({});
    require(s.input.confirm(), "learn CC pulses");
    s.cc(8, 2, 127);
    s.cc(8, 2, 0);
    s.check({{"b.fxLock", 1}, {"b.fxLock", 0}, {"b.fxLock", 1}, {"b.fxLock", 0}});
}

void checkDisconnectAndOverflow()
{
    Session s;
    s.send(Message(0x91, 32, 127));
    s.check({{"b.shift", 1}});
    s.send(Message(0x90, 0, 127));
    MidiProbe::disconnect(s.input);
    s.check({});
    require(s.resets == 1 && !s.input.connected(),
            "disconnect must reset held actions and discard stale input");
    MidiProbe::connect(s.input);
    s.send(Message(0x91, 32, 127));
    s.check({{"b.shift", 1}});
    for (int i = 0; i < 300; ++i)
        s.cc(1, 6, 1);
    s.check({});
    require(s.resets == 2 && s.input.status().contains("llena"),
            "saturation must reset held actions");
    s.cc(1, 6, 127);
    s.check({{"a.jog", -1}});
    s.input.learn("browse", Encoding::standard, false);
    s.cc(1, 6, 1);
    s.check({});
    MidiProbe::disconnect(s.input);
    require(!s.input.learning() && !s.input.confirm() && !s.input.canAssign(),
            "disconnect invalidates captured packets");
    s.input.learn("cross", Encoding::standard, false);
    require(!s.input.learning(), "cannot learn offline");
}

void checkProfiles()
{
    juce::TemporaryFile file(".djmap");
    const auto &path = file.getFile();
    Session s;
    s.input.learn("cross", Encoding::standard, true);
    s.cc(3, 4, 90);
    s.check({});
    require(s.input.confirm() && s.input.save(path), "save named inverted mapping");
    Session restored;
    require(restored.input.load(path) &&
                restored.input.profile() == path.getFileNameWithoutExtension(),
            "reload named map");
    restored.cc(3, 4, 127);
    restored.cc(3, 4, 0);
    restored.cc(16, 8, 64);
    restored.check({{"cross", 0}, {"cross", 1}});
    for (const auto *rows :
         {"cross 17 1 0 0 0", "cross 1 128 0 0 0", "cross 6 2 1 0 0", "a.play 1 0 1 0 1",
          "unknown 1 0 1 0 0", "cross 1 8 0 4 0", "cross 1 8 0 0 0\nmaster 1 8 0 0 0",
          "cross 1 8 0 0 0\ncross 1 9 0 0 0"})
    {
        require(path.replaceWithText(juce::String("DJ-MIDI-1\n") + rows + "\nEND\n") &&
                    !restored.input.load(path),
                "reject corrupt or duplicate MIDI mappings");
    }
    require(path.replaceWithText("DJ-MIDI-1\ncross 1 8 0 0 0\n") && !restored.input.load(path),
            "reject truncated mapping");
    require(path.replaceWithText(juce::String::repeatedString("x", 8193)) &&
                !restored.input.load(path),
            "reject oversized mapping");
    restored.cc(3, 4, 0);
    restored.check({{"cross", 1}});
}

void checkPartialNavigation()
{
    juce::TemporaryFile file(".djmap");
    Session s;
    const auto probe = [&](const char *rows, const Events &events)
    {
        require(file.getFile().replaceWithText(juce::String("DJ-MIDI-1\n") + rows + "\nEND\n") &&
                    s.input.load(file.getFile()),
                "open partial navigation map");
        for (int number : {2, 3, 10})
        {
            s.send(Message(0x9f, number, 127));
            s.send(Message(0x8f, number, 0));
        }
        s.check(events);
    };
    probe("browse 16 0 0 0 0", {{"a.load", 1}, {"a.load", 0}, {"b.load", 1}, {"b.load", 0}});
    probe("browse 16 0 0 0 0\na.load 16 10 1 0 0",
          {{"b.load", 1}, {"b.load", 0}, {"a.load", 1}, {"a.load", 0}});
    probe("browse 16 0 0 0 0\na.cue 16 2 1 0 0",
          {{"a.cue", 1}, {"a.cue", 0}, {"b.load", 1}, {"b.load", 0}});
    probe("browse 3 5 0 0 0", {});
    probe("cross 1 8 0 0 0", {});
}

void checkBrowseSetup()
{
    for (int right : {1, 127, 65, 63})
    {
        Session s;
        s.input.configureBrowse();
        s.cc(16, 8, right);
        s.cc(16, 8, 128 - right);
        s.send(Message(0x90, 0, 127));
        s.send(Message(0x90, 0, 0));
        s.send(Message(0x95, 51, 127));
        s.cc(9, 33, 127);
        s.cc(9, 33, 0);
        s.check({});
        require(s.input.canAssign() && s.input.preview().contains("Crossfader") &&
                    s.input.preview().contains("Reproducir"),
                "wizard must preview all conflicts");
        require(s.input.confirm() && !s.input.learning(), "commit the complete browse mapping");
        juce::TemporaryFile file(".djmap");
        Session replay;
        require(s.input.save(file.getFile()) && replay.input.load(file.getFile()),
                "persist guided setup");
        replay.cc(16, 8, right);
        replay.cc(16, 8, 128 - right);
        replay.send(Message(0x90, 0, 127));
        replay.send(Message(0x90, 0, 0));
        replay.send(Message(0x95, 51, 127));
        replay.send(Message(0x85, 51, 0));
        replay.cc(9, 33, 127);
        replay.cc(9, 33, 0);
        replay.check({{"browse", 1},
                      {"browse", -1},
                      {"browsePress", 1},
                      {"browsePress", 0},
                      {"a.load", 1},
                      {"a.load", 0},
                      {"b.load", 1},
                      {"b.load", 0}});
    }
}

void checkBrowseRejection()
{
    Session s;
    s.input.configureBrowse();
    s.send(Message(0x90, 0, 127));
    s.cc(16, 8, 2);
    s.check({});
    require(s.input.instruction().startsWith("1 de 5"), "reject unsupported relative steps");
    s.cc(16, 8, 1);
    s.cc(16, 8, 1);
    s.cc(15, 8, 127);
    s.cc(16, 7, 127);
    s.cc(16, 8, 63);
    s.check({});
    require(!s.input.confirm() && s.input.instruction().startsWith("2 de 5"),
            "require the opposite step on the same CC");
    s.cc(16, 8, 127);
    s.cc(16, 8, 1);
    s.check({});
    require(s.input.instruction().startsWith("3 de 5"), "cannot reuse rotation CC for a button");
    s.send(Message(0x90, 0, 127));
    s.send(Message(0x90, 0, 127));
    s.send(Message(0x80, 0, 50));
    s.check({});
    require(s.input.instruction().startsWith("4 de 5") && s.input.preview().contains("repetido"),
            "duplicate note cannot advance the guide");
    s.cc(1, 4, 127);
    s.cc(1, 4, 0);
    s.cc(1, 4, 127);
    s.check({});
    require(!s.input.canAssign(), "duplicate CC cannot complete the guide");
    s.send(Message(0x91, 0, 127));
    s.check({});
    require(s.input.canAssign(), "wizard ready for review");
    s.input.cancel();
    require(!s.input.confirm(), "cancel must discard even a complete review");
    s.cc(16, 8, 127);
    s.send(Message(0x90, 0, 127));
    s.check({{"cross", 1}, {"a.play", 1}});
    s.input.configureBrowse();
    s.cc(16, 8, 65);
    s.check({});
    MidiProbe::disconnect(s.input);
    require(!s.input.guided() && !s.input.confirm(),
            "disconnect discards partial navigation setup");
}

void checkProducer()
{
    Session s;
    std::atomic<bool> done{};
    std::jthread producer(
        [&]
        {
            for (int i = 0; i < 240; ++i)
                s.cc(16, 8, i % 128);
            done.store(true);
        });
    while (!done.load())
        s.input.poll();
    producer.join();
    s.input.poll();
    require(s.events.size() == 240 && s.resets == 0, "MIDI producer lost a packet below capacity");
    for (size_t i = 0; i < s.events.size(); ++i)
        require(s.events[i] == Event{"cross", static_cast<float>(i % 128) / 127.0F},
                "SPSC ordering");
}

template <typename T> auto field(dj::ui::MidiPanel &panel, int index) -> T &
{
    for (auto *child : panel.getChildren())
        if (child->getExplicitFocusOrder() == index)
            return dynamic_cast<T &>(*child);
    throw std::runtime_error("missing MIDI panel control");
}

void checkPanel()
{
    Session s;
    dj::ui::MidiPanel panel(s.input);
    require(panel.getWidth() == 540 && panel.getHeight() == 450, "MIDI panel dimensions");
    auto &guide = field<juce::Button>(panel, 1);
    auto &group = field<juce::ComboBox>(panel, 2);
    auto &learn = field<juce::Button>(panel, 6);
    auto &cancel = field<juce::Button>(panel, 7);
    auto &assign = field<juce::Button>(panel, 8);
    guide.onClick();
    require(s.input.guided() && !group.isVisible() && !assign.isEnabled(), "guided panel mode");
    s.cc(15, 8, 63);
    s.check({});
    learn.onClick();
    require(s.input.instruction().startsWith("1 de 5"), "restart discards captured steps");
    cancel.onClick();
    require(group.isVisible() && guide.isEnabled(), "restore individual learn");
    group.setSelectedId(3, juce::sendNotificationSync);
    learn.onClick();
    require(!group.isEnabled() && !assign.isEnabled() && cancel.isEnabled(), "MIDI Learn state");
    s.send(Message(0x90, 22, 127));
    s.check({});
    panel.focusInitialControl();
    require(assign.isEnabled(), "captured mapping needs explicit confirmation");
    assign.onClick();
    s.send(Message(0x90, 22, 126));
    s.check({{"b.load", 1}});
    MidiProbe::disconnect(s.input);
    panel.focusInitialControl();
    require(!learn.isEnabled() && !assign.isEnabled() && group.isEnabled(), "offline MIDI panel");
}
} // namespace

void checkLights();

void checkMidi()
{
    checkPorts();
    checkClipBindings();
    checkLearn();
    checkDisconnectAndOverflow();
    checkProfiles();
    checkPartialNavigation();
    checkProducer();
    checkBrowseSetup();
    checkBrowseRejection();
    checkPanel();
    checkLights();
}
