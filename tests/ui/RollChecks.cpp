#include "PadFixture.h"

#include <cmath>

namespace
{
using namespace dj;
using namespace dj::fixture;

void selectRoll(PadDeck &deck)
{
    deck.tick();
    deck.mode().setSelectedId(6, juce::sendNotificationSync);
    deck.tick();
    check(deck.mode().getText() == "Roll", "Roll follows Beat Jump");
}

void prepare(PadDeck &deck)
{
    deck.view.setSize(350, 363);
    selectRoll(deck);
    check(!deck.pad(1).isEnabled(), "empty deck cannot roll");
    deck.desk.load(deck.id, 0.);
    selectRoll(deck);
    check(!deck.pad(1).isEnabled(), "paused deck cannot roll");
    deck.desk.session.play(deck.id);
    deck.tick();
    check(!deck.pad(1).isEnabled() && deck.pad(1).getTooltip().contains("Rejilla"),
          "missing tempo explains the required grid");
    deck.desk.live.gridTempo(deck.id, 120.);
    deck.tick();
    const std::array labels{"1/32", "1/16", "1/8", "1/4", "1/2", "1", "2", "4"};
    for (int i = 0; i < 8; ++i)
    {
        const auto &button = deck.pad(i + 1);
        check(button.isEnabled() && button.getButtonText() == labels[static_cast<std::size_t>(i)] &&
                  button.getTitle().isNotEmpty(),
              "named Roll pads with ascending lengths");
    }
}

void keyboard(PadDeck &deck, const juce::File &shots)
{
    auto &button = deck.pad(1);
    juce::Component &target = button;
    const auto letter = deck.id == Deck::a ? "A" : "B";
    for (int width : {350, 493, 770})
    {
        deck.view.setSize(width, 363);
        deck.tick();
        const auto name = juce::String("roll-") + letter + "-" + juce::String(width);
        capture(deck.view, shots, name + "-idle");
        const auto code = width == 493 ? juce::KeyPress::returnKey : juce::KeyPress::spaceKey;
        const juce::KeyPress key{code, {}, 0};
        const auto before = deck.tick();
        check(target.keyPressed(key) && target.keyPressed(key), "keyboard repeats consumed");
        for (int i = 0; i < 30; ++i)
            deck.desk.tick();
        const auto held = deck.tick();
        check(held.rollSlot == 0U && button.getToggleState(), "maintained Roll is confirmed");
        check(std::abs(held.positionSeconds - before.positionSeconds - 31. * 128. / 48000.) < 1.e-8,
              "Roll keeps transport moving across multiple repeats");
        capture(deck.view, shots, name + "-held", 2);
        check(target.keyStateChanged(false), "keyboard release consumed");
        check(!deck.tick().rollSlot && !button.getToggleState(), "key up ends Roll");
    }
}

void pointerAndAccessible(PadDeck &deck)
{
    auto &pad = deck.pad(1);
    const Drag drag{pad};
    juce::Component &target = pad;
    target.mouseDown(drag.event(0.F, true));
    check(deck.tick().rollSlot == 0U, "pointer starts Roll");
    target.mouseUp(drag.event(0.F, false));
    check(!deck.tick().rollSlot, "pointer release returns to running timeline");
    pad.triggerClick();
    check(deck.tick().rollSlot == 0U, "accessible action starts a real repeat");
    for (int i = 0; i < 15; ++i)
        deck.desk.tick();
    check(!deck.tick().rollSlot, "accessible action ends automatically");
}

void stack(PadDeck &deck)
{
    const int ch = deck.id == Deck::a ? 5 : 6;
    const auto note = [&](int pad, bool pressed) { deck.midi.note(ch, 20 + pad, pressed); };
    note(2, true);
    note(6, true);
    note(6, true);
    check(deck.tick().rollSlot == 6U && !deck.pad(3).getToggleState() &&
              deck.pad(7).getToggleState(),
          "only the most recent MIDI pad lights");
    note(6, false);
    check(deck.tick().rollSlot == 2U, "release falls back to earlier held pad");
    note(3, true);
    note(2, false);
    check(deck.tick().rollSlot == 3U, "releasing an inactive pad keeps the other one");
    deck.desk.live.releaseRolls();
    check(!deck.tick().rollSlot, "window deactivation releases MIDI hold");
    note(3, true);
    check(!deck.tick().rollSlot, "duplicate held note after focus loss stays off");
    note(3, false);
    note(4, true);
    check(deck.tick().rollSlot == 4U, "MIDI works again after focus change");
    deck.mode().setSelectedId(5, juce::sendNotificationSync);
    check(!deck.tick().rollSlot, "leaving the Roll page cancels the effect");
    note(4, false);
    selectRoll(deck);
    note(1, true);
    check(deck.tick().rollSlot == 1U, "new Roll after mode switch");
    deck.desk.session.pause(deck.id);
    check(!deck.tick().rollSlot && !deck.pad(2).isEnabled(), "pause interrupts held Roll");
    check(deck.tick().state == audio::State::paused, "held pad cannot resume a paused deck");
    deck.desk.session.play(deck.id);
    deck.tick();
    note(1, true);
    check(!deck.tick().rollSlot, "repeated note after resuming is not a fresh press");
    note(1, false);
    note(0, true);
    check(deck.tick().rollSlot == 0U, "arm before simulated MIDI disconnect");
    deck.midi.disconnect();
    check(!deck.tick().rollSlot && !deck.pad(1).getToggleState(), "disconnect cancels Roll");
}

void checkLoop(const juce::File &shots)
{
    PadDeck deck{Deck::a};
    prepare(deck);
    deck.desk.click(5, 13);
    deck.desk.click(5, 20);
    deck.tick();
    const auto original = deck.state().sound;
    check(original.loop, "automatic loop started");
    selectRoll(deck);
    check(deck.pad(6).isEnabled() && !deck.pad(7).isEnabled() && !deck.pad(8).isEnabled(),
          "larger pads disabled in one-beat loop");
    deck.midi.note(5, 24, true);
    check(deck.tick().rollSlot == 4U, "Roll inside active loop");
    capture(deck.view, shots, "roll-loop", 2);
    for (int i = 0; i < 240; ++i)
        deck.desk.tick();
    deck.midi.note(5, 24, false);
    const auto after = deck.tick();
    const auto &loop = deck.state().sound;
    check(loop.loop && loop.loopStart == original.loopStart && loop.loopEnd == original.loopEnd &&
              !after.rollSlot && after.positionSeconds >= original.loopStart &&
              after.positionSeconds < original.loopEnd,
          "return within unchanged loop");
    deck.midi.note(5, 21, true);
    check(deck.tick().rollSlot == 1U, "start before loading replacement");
    deck.desk.session.pause(deck.id);
    deck.tick();
    // A pause can publish a separate release from LiveControls on the next block.
    check(!deck.tick().rollSlot, "pause acknowledged before eject");
    check(deck.desk.session.eject(deck.id), "unload the stopped deck before sending another mix");
    deck.tick();
    deck.desk.load(deck.id, 120.);
    deck.midi.note(5, 21, false);
    const auto replacement = deck.tick();
    check(!replacement.rollSlot && !replacement.playRequested, "replacement never inherits Roll");
}
} // namespace

void checkRoll()
{
    const auto shots = juce::File::getCurrentWorkingDirectory().getChildFile("roll-screens");
    check(shots.createDirectory().wasOk(), "prepare Roll screenshots");
    for (auto id : {Deck::a, Deck::b})
    {
        PadDeck deck{id};
        prepare(deck);
        keyboard(deck, shots);
        pointerAndAccessible(deck);
        stack(deck);
    }
    checkLoop(shots);
    std::cout << "PASS: Roll on both decks, keyboard, pointer, accessible trigger, MIDI and loop\n";
}
