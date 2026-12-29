#pragma once
#include "SilentCabin.h"
#include "app/LiveControls.h"
#include "features/midi/MidiBindings.h"
#include "features/midi/MixtrackInput.h"
#include "ui/DeckView.h"

namespace dj::midi::test
{
void connect(MixtrackInput &);
void disconnect(MixtrackInput &);
void inject(MixtrackInput &, const juce::MidiMessage &);
} // namespace dj::midi::test

namespace dj::fixture
{
using audio::Deck;
struct Desk
{
    explicit Desk(std::unique_ptr<audio::test::TestBackend> backend =
                      std::make_unique<audio::test::TestBackend>())
        : hw(backend->hw), session(std::move(backend))
    {
    }
    audio::test::Hardware &hw;
    app::Session session;
    double now{};
    app::LiveControls live{session, [this] { return now; }};
    midi::MidiBindings map;

    void load(Deck id, double bpm, const library::Analysis *cache = nullptr)
    {
        auto track = std::make_unique<audio::Track>();
        track->sampleRateHz = 48000;
        track->left.resize(48000 * 8);
        track->right.resize(track->left.size());
        auto wave =
            wave::analyze(track->left, track->right, 48000, [] { return false; }, bpm, cache);
        check(session.loadMix(id, {std::move(track), wave}, "Silence") != 0, "load silent deck");
        tick();
        check(live.decks[static_cast<std::size_t>(id)].trackReady, "confirmed deck");
    }
    auto tick() -> audio::DeckSnapshot
    {
        renderSilentBlock(hw);
        const auto view = session.poll();
        live.update(view);
        return view.engine.decks[0];
    }
    void note(int channel, int n, bool down)
    {
        midi::Packet packet{{channel, n, true}, down ? 127 : 0, !down};
        auto *action = map.find(packet.address);
        check(action != nullptr, "physical note mapped");
        if (const auto value = action->apply(packet))
            live.dispatchMidi(*action, *value);
    }
    void click(int ch, int n)
    {
        note(ch, n, true);
        note(ch, n, false);
    }
    void turn(int value)
    {
        midi::Packet packet{{1, 6, false}, value};
        auto *action = map.find(packet.address);
        check(action != nullptr, "jog CC mapped");
        live.dispatchMidi(*action, action->apply(packet).value());
    }
};

class TempoMidi
{
  public:
    explicit TempoMidi(Desk &desk) : live(desk.live)
    {
        midi::test::connect(input);
        input.onAction = [this](const auto &action, float value)
        { live.dispatchMidi(action, value); };
    }

    void note(int channel, int number, bool down)
    {
        enqueue(channel, number, down);
        poll();
    }

    void enqueue(int channel, int number, bool down)
    {
        const auto status = (down ? 0x90 : 0x80) + channel - 1;
        midi::test::inject(input, juce::MidiMessage(status, number, down ? 127 : 0));
    }

    void enqueueCC(int channel, int number, int value)
    {
        midi::test::inject(input, juce::MidiMessage::controllerEvent(channel, number, value));
    }

    void disconnect()
    {
        input.onReset = [this] { live.release(); };
        midi::test::disconnect(input);
    }

    void poll() { input.poll(); }

  private:
    app::LiveControls &live;
    midi::MixtrackInput input{false};
};

struct PadDeck
{
    explicit PadDeck(Deck side) : id(side) {}

    Deck id;
    Desk desk;
    TempoMidi midi{desk};
    ui::DeckView view{desk.session, id, desk.live};

    auto index() const -> std::size_t { return static_cast<std::size_t>(id); }

    auto state() const -> const app::DeckControls & { return desk.live.decks[index()]; }

    auto bank() -> ui::DeckPads &
    {
        for (auto *child : view.getChildren())
            if (auto *found = dynamic_cast<ui::DeckPads *>(child))
                return *found;
        throw std::runtime_error("Performance pads in the real deck");
    }

    auto pad(int number) -> juce::TextButton &
    {
        auto *button =
            dynamic_cast<juce::TextButton *>(bank().findChildWithID("pad" + juce::String(number)));
        check(button, "find performance pad");
        return *button;
    }

    auto mode() -> juce::ComboBox &
    {
        auto *combo = dynamic_cast<juce::ComboBox *>(bank().findChildWithID("mode"));
        check(combo && combo->getNumItems() == 9 && combo->getItemText(4) == "Beat Jump" &&
                  combo->getItemText(5) == "Roll" && combo->getItemText(8).startsWith("Sampler "),
              "Beat Jump and Roll follow the four original pad modes");
        return *combo;
    }

    auto tick() -> audio::DeckSnapshot
    {
        desk.tick();
        const auto current = desk.session.poll();
        const auto &snapshot = current.engine.decks[index()];
        view.show(snapshot, current.tracks[index()], true);
        return snapshot;
    }
};

} // namespace dj::fixture
