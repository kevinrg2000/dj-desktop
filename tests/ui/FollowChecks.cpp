#include "BrowserMenuFixture.h"
#include "PadFixture.h"

#include <cmath>

namespace
{
using namespace dj;
using namespace dj::fixture;

template <typename Control> auto find(juce::Component &parent, const juce::String &id) -> Control &
{
    auto *result = dynamic_cast<Control *>(parent.findChildWithID(id));
    check(result != nullptr, "find actual follow tempo control");
    return *result;
}

#if JUCE_MAC
void contextClick(juce::Component &target, int modifiers)
{
    const auto stamp = juce::Time::getCurrentTime();
    const auto where = target.getLocalBounds().getCentre().toFloat();
    const juce::MouseEvent event{juce::Desktop::getInstance().getMainMouseSource(),
                                 where,
                                 juce::ModifierKeys{modifiers},
                                 0,
                                 0,
                                 0,
                                 0,
                                 0,
                                 &target,
                                 &target,
                                 stamp,
                                 where,
                                 stamp,
                                 1,
                                 false};
    target.mouseDown(event);
    target.mouseDrag(event);
    target.mouseUp(event);
}

void openSync(juce::Component &sync)
{
    check(sync.keyPressed({juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0}),
          "Shift+F10 opens SYNC popup");
}

auto popupHas(const juce::String &label) -> bool
{
    auto *menu = juce::Component::getCurrentlyModalComponent();
    check(menu != nullptr, "SYNC popup is modal");
    for (auto *item : menu->getChildren())
        if (const auto *handler = item->getAccessibilityHandler())
            if (handler->getTitle() == label)
                return true;
    return false;
}

void checkEmptyMenu(PadDeck &deck, juce::TextButton &sync)
{
    deck.tick();
    check(sync.getWantsKeyboardFocus() && sync.getButtonText() == "SYNC" &&
              sync.getDescription().contains(juce::String::fromUTF8("Mayús + F10")),
          "empty SYNC remains focusable for the menu");
    contextClick(sync, juce::ModifierKeys::rightButtonModifier);
    const auto blocker = deck.desk.live.followBlocker(deck.id);
    check(blocker.isNotEmpty() && popupHas(blocker), "the menu explains why follow is unavailable");
    useTrackMenu(false);
    check(!deck.state().followPending && !deck.state().following,
          "dismissing an empty-deck menu submits no command");
}

void chooseFollow(PadDeck &deck, juce::TextButton &sync)
{
    const auto oldText = sync.getButtonText();
    contextClick(sync, juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::leftButtonModifier);
    check(popupHas("Seguir tempo de B") && !deck.state().followPending && !deck.state().sync,
          "Control click opens follow without dispatching one-shot sync or follow");
    useTrackMenu(true);
    check(deck.state().followPending && !deck.state().following && sync.getButtonText() == oldText,
          "request waits for the real engine block before changing the readout");
    openSync(sync);
    check(popupHas(juce::String::fromUTF8("Iniciando…")),
          "pending start is identified in the menu");
    useTrackMenu(false);
}
#endif

void prepare(PadDeck &deck)
{
    deck.desk.load(Deck::a, 80.);
    deck.desk.load(Deck::b, 158.);
    deck.desk.session.play(Deck::a);
    deck.desk.session.play(Deck::b);
    deck.tick();
    check(deck.desk.live.followBlocker(Deck::a).isEmpty(), "playing silent decks can follow");
}

void checkOnce(PadDeck &deck, juce::Component &sync)
{
    for (const auto key : {juce::KeyPress::spaceKey, juce::KeyPress::returnKey})
    {
        check(sync.keyPressed({key, {}, 0}), "Space and Enter activate one-shot SYNC");
        deck.tick();
        check(deck.state().sync && !deck.state().following &&
                  std::abs(deck.state().effectiveTempo() - 79.) < .01,
              "primary keyboard activation matches BPM once");
    }
    auto &shift = find<juce::Component>(deck.bank(), "shift");
    check(shift.keyPressed({juce::KeyPress::spaceKey, {}, 0}), "hold the deck Shift control");
    check(sync.keyPressed({juce::KeyPress::returnKey, {}, 0}), "activate shifted SYNC");
    shift.focusLost(juce::Component::focusChangedDirectly);
    deck.tick();
    check(!deck.state().sync && deck.state().effectiveTempo() == 80.,
          "shifted keyboard activation leaves Sync and centers the deck");
}

void checkFollowWhileSyncHeld(PadDeck &deck, juce::Component &sync)
{
    const auto &state = deck.state();
    check(state.followPending, "follow waits for the first audio block");
    check(sync.keyPressed({juce::KeyPress::returnKey, {}, 0}), "press SYNC during pending follow");
    check(state.sync && state.followPending, "SYNC preserves pending follow");
    deck.tick();
    check(sync.keyPressed({juce::KeyPress::spaceKey, {}, 0}), "press SYNC during confirmed follow");
    deck.tick();
    check(state.sync && state.following && std::abs(state.effectiveTempo() - 79.) < .01,
          "SYNC preserves following and its current tempo");

    deck.desk.note(2, 32, true);
    deck.desk.click(2, 2);
    deck.desk.note(2, 32, false);
    deck.tick();
    check(state.sync && state.following, "Shift plus SYNC on the reference preserves follow");
}

void checkShiftLeavesFollow(PadDeck &deck)
{
    deck.desk.live.toggleFollow(deck.id);
    deck.tick();
    check(deck.state().following, "follow starts for shifted SYNC test");
    deck.desk.note(1, 32, true);
    deck.desk.click(1, 2);
    deck.desk.note(1, 32, false);
    deck.tick();
    const auto &state = deck.state();
    check(!state.sync && !state.followPending && !state.following && state.effectiveTempo() == 80.,
          "Shift plus SYNC on the follower cancels follow and centers pitch");
}

void checkConfirmed(PadDeck &deck, const juce::TextButton &sync)
{
    for (int i = 0; i < 30; ++i)
        deck.tick();
    auto &unit = find<juce::Label>(deck.view, "tempo-unit");
    check(deck.state().following && sync.getButtonText() == "Sigue B" &&
              sync.getTitle().contains("mitad del tempo") &&
              unit.getText().endsWith(juce::String::fromUTF8("÷2")),
          "confirmation displays the active reference, accessible relation and BPM suffix");
    const auto a = deck.tick();
    const auto b = deck.tick();
    check(std::abs((b.positionSeconds - a.positionSeconds) * 48000. / 128. - 79. / 80.) < 1.e-5,
          "confirmed following changes real playback speed");
}

void leaveFollowing(PadDeck &deck)
{
#if JUCE_MAC
    auto &shortcuts = find<juce::TextButton>(deck.bank(), "pad-shortcuts");
    shortcuts.onClick();
    check(popupHas("Dejar de seguir a B"), "Atajos mirrors the active SYNC action");
    useTrackMenu(true, false, 6);
#else
    deck.desk.live.toggleFollow(deck.id);
#endif
    for (int i = 0; i < 20; ++i)
        deck.tick();
    const auto a = deck.tick();
    const auto b = deck.tick();
    check(!deck.state().following &&
              std::abs((b.positionSeconds - a.positionSeconds) * 48000. / 128. - 79. / 80.) < 1.e-5,
          "leaving follow retains the last nominal pitch");
}

void checkManualTakeover(PadDeck &deck)
{
    auto &live = deck.desk.live;
    auto &bpm = find<juce::Label>(deck.view, "tempo-value");
    live.toggleFollow(deck.id);
    deck.tick();
    check(deck.state().following, "follow restarts after an explicit request");
    const auto reference = deck.desk.session.loadGeneration(Deck::b);
    check(live.setTargetBpm(Deck::b, reference, 16000), "set the reference deck to 160 BPM");
    for (int i = 0; i < 30; ++i)
        deck.tick();
    check(deck.state().following && bpm.getText() == "80.00", "A follows B from 79 to 80 BPM");

    auto &fader = find<juce::Slider>(deck.bank(), "pitch");
    fader.setValue(.75, juce::sendNotificationSync);
    for (int i = 0; i < 30; ++i)
        deck.tick();
    const auto a = deck.tick();
    const auto b = deck.tick();
    check(!deck.state().following && bpm.getText() == "83.20" &&
              std::abs((b.positionSeconds - a.positionSeconds) * 48000. / 128. - 1.04) < 1.e-5,
          "the follower's pitch fader takes over the real clock");
    deck.desk.session.pause(deck.id);
    check(deck.tick().state == audio::State::paused, "pause the former follower");
    deck.desk.session.play(deck.id);
    check(deck.tick().state == audio::State::playing && !deck.state().following &&
              bpm.getText() == "83.20",
          "resuming preserves manual tempo and leaves follow inactive");
}
} // namespace

void checkFollowTempo()
{
    PadDeck deck{Deck::a};
    deck.view.setSize(493, 363);
    deck.view.setVisible(true);
    auto &sync = find<juce::TextButton>(deck.bank(), "sync");
#if JUCE_MAC
    checkEmptyMenu(deck, sync);
#endif
    prepare(deck);
    checkOnce(deck, sync);
#if JUCE_MAC
    chooseFollow(deck, sync);
#else
    deck.desk.live.toggleFollow(deck.id);
#endif
    checkFollowWhileSyncHeld(deck, sync);
    checkConfirmed(deck, sync);
    leaveFollowing(deck);
    check(sync.getButtonText() == "SYNC", "button returns to one-shot after leaving follow");
    checkShiftLeavesFollow(deck);
    checkManualTakeover(deck);
    std::cout << "PASS: follow tempo controls and confirmed silent playback" << std::endl;
}
