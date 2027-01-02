#include "SilentCabin.h"
#include "app/LiveControls.h"
#include "features/midi/MidiBindings.h"
#include "ui/EffectBar.h"

namespace
{
using namespace dj;
using fixture::check;

template <typename T> auto find(juce::Component &root, const char *id) -> T &
{
    auto *item = dynamic_cast<T *>(root.findChildWithID(id));
    check(item != nullptr, id);
    return *item;
}
void click(juce::Component &root, const char *id)
{
    auto &button = find<juce::Button>(root, id);
    check(button.isEnabled() && button.isVisible() && button.onClick, id);
    button.onClick();
}

void checkBlockers(app::LiveControls &live)
{
    midi::MidiBindings midi;
    for (const auto *key : {"a.fxHold", "b.fxHold"})
    {
        auto *paddle = midi.byId(key);
        check(paddle && paddle->paddle(), "factory paddle mapping");
        for (const auto value : {1.F, 2.F})
        {
            live.dispatchMidi(*paddle, value);
            check(!live.prepareEffect(0) && live.currentEffect().wet == 0,
                  "reject active paddle at dry");
            live.dispatchMidi(*paddle, 0);
            check(live.currentEffect().wet == 0 && live.effectBlocker().isEmpty(),
                  "no deferred activation");
        }
    }
    for (const auto *key : {"a.fxLock", "b.fxLock", "a.fxHold", "b.fxHold"})
    {
        live.dispatch(key, 1);
        check(!live.prepareEffect(0) && live.currentEffect().wet == 0, "reject held or locked FX");
        live.dispatch(key, juce::String(key).endsWith("Lock") ? 1.F : 0.F);
    }
    const auto *wet = midi.byId("wet");
    check(wet != nullptr, "factory wet knob");
    live.dispatchMidi(*wet, 0);
    live.dispatchMidi(*wet, .2F);
    check(live.currentEffect().wet == .2F && live.prepareEffect(0), "arm wet pickup before recall");
    live.dispatchMidi(*wet, .1F);
    check(live.currentEffect().wet == .375F && live.waitingAt("wet").has_value(),
          "recall rearms pickup");
}

void checkConfirmation(juce::Component &panel, app::LiveControls &live)
{
    const auto old = live.memories().get(0);
    live.dispatch("flanger", 1);
    click(panel, "fx-memory-save-1");
    live.dispatch("hpf", 1);
    click(panel, "fx-memory-confirm");
    check(old == live.memories().get(0), "moving a control invalidates overwrite confirmation");
    click(panel, "fx-memory-confirm");
    check(live.memories().get(0) == live.currentEffect(), "confirm latest values");
    click(panel, "fx-memory-erase-1");
    check(panel.keyPressed(juce::KeyPress{juce::KeyPress::escapeKey}) && live.memories().get(0),
          "escape keeps memory");
    click(panel, "fx-memory-erase-1");
    const auto current = live.currentEffect();
    click(panel, "fx-memory-confirm");
    check(!live.memories().get(0) && live.currentEffect() == current,
          "erase does not change the mix");
}

void checkSizes(juce::Component &root, ui::EffectBar &bar, juce::Component &panel)
{
    for (const auto size :
         {juce::Point<int>{960, 660}, juce::Point<int>{1280, 800}, juce::Point<int>{1920, 1080}})
    {
        root.setSize(size.x, size.y);
        bar.setBounds(0, size.y * 2 / 3, size.x, size.x == 960 ? 35 : 46);
        bar.show();
        const auto &eq = find<juce::ComboBox>(bar, "eq-mode");
        const auto &hot = find<juce::TextButton>(bar, "fx-hot-cue-loop");
        const auto &access = find<juce::Button>(bar, "fx-memories");
        const auto &right = find<juce::ComboBox>(bar, "fx-choice-b");
        const auto &left = find<juce::Button>(bar, "fx-latch-a");
        const auto eqWidth = size.x == 960 ? 76 : size.x == 1280 ? 106 : 148;
        const auto hotWidth = size.x == 960 ? 68 : size.x == 1280 ? 100 : 104;
        check(panel.isVisible() && root.getLocalBounds().contains(panel.getBounds()) &&
                  !bar.getBounds().intersects(panel.getBounds()) && left.getRight() < eq.getX() &&
                  eq.getRight() + 4 == hot.getX() && hot.getRight() + 4 == access.getX() &&
                  access.getRight() < right.getX() && access.getWidth() >= 68 &&
                  eq.getWidth() == eqWidth && hot.getWidth() == hotWidth &&
                  hot.getHeight() == eq.getHeight(),
              "FX panel fits with EQ, Hot Cue and memories centred in one row");
        for (const auto scale : {1, 2})
            fixture::capture(root, juce::File::getCurrentWorkingDirectory(),
                             "fx-memory-" + juce::String(size.x) + "-" + juce::String(scale),
                             scale);
    }
}

void checkHotCueToggle(ui::EffectBar &bar, app::LiveControls &live)
{
    auto &button = find<juce::TextButton>(bar, "fx-hot-cue-loop");
    check(button.isToggleable() && button.getWantsKeyboardFocus() &&
              button.getExplicitFocusOrder() == 7 &&
              find<juce::Button>(bar, "fx-memories").getExplicitFocusOrder() == 8 &&
              find<juce::ComboBox>(bar, "fx-choice-b").getExplicitFocusOrder() == 9 &&
              button.getButtonText().contains("Mover") && !live.exitLoopOnHotCue,
          "Hot Cue starts in Move and sits before FX memories in the focus order");
    const auto before = live.currentEffect();
    button.setToggleState(true, juce::sendNotificationSync);
    check(live.exitLoopOnHotCue && button.getButtonText().contains("Salir") &&
              button.getTitle().contains("apagar") && button.getTooltip().contains("guardado") &&
              live.currentEffect() == before,
          "Hot Cue toggle changes the shared mode without editing the effects");
    live.exitLoopOnHotCue = false;
    bar.show();
    check(!button.getToggleState() && button.getButtonText().contains("Mover"),
          "the button reflects the shared mode");
}
} // namespace

void checkEffectPanel()
{
    app::Session session(std::make_unique<audio::test::TestBackend>());
    app::LiveControls live(session);
    ui::CabinLookAndFeel style;
    juce::Component root;
    root.setLookAndFeel(&style);
    root.setVisible(true);
    root.setSize(1280, 800);
    ui::EffectBar bar(live);
    root.addAndMakeVisible(bar);
    bar.setBounds(0, 460, 1280, 46);
    checkHotCueToggle(bar, live);
    live.dispatch("reverb", 1);
    live.dispatch("beats", -1);
    live.dispatch("wet", .375F);
    live.dispatch("a.fxLock", 1);
    bar.show();
    click(bar, "fx-memories");
    auto &panel = find<juce::Component>(root, "fx-memory-panel");
    click(panel, "fx-memory-save-1");
    check(live.memories().get(0) == live.currentEffect() && live.decks[0].sound.fx &&
              !find<juce::Button>(panel, "fx-memory-prepare-1").isEnabled(),
          "save during playback, recall blocked");
    live.dispatch("a.fxLock", 1);
    live.dispatch("wet", 0);
    checkBlockers(live);
    live.dispatch("echo", 1);
    live.dispatch("beats", 2);
    live.dispatch("wet", .8F);
    bar.show();
    checkSizes(root, bar, panel);
    click(panel, "fx-memory-prepare-1");
    check(!panel.isVisible() && live.effectBlocker().isEmpty(), "recall closes without activation");
    for (const auto &deck : live.decks)
        check(deck.sound.effect == audio::Effect::reverb && deck.sound.beats == .5F &&
                  deck.sound.wet == .375F && !deck.sound.fx,
              "both decks prepared and off");
    for (const auto *id : {"fx-choice-a", "fx-choice-b"})
        check(find<juce::ComboBox>(bar, id).getSelectedId() == 5, "both selectors reflect recall");
    auto &choice = find<juce::Component>(bar, "fx-choice-b");
    check(choice.keyPressed({juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0}) &&
              panel.isVisible(),
          "open shared memories with keyboard");
    checkConfirmation(panel, live);
    bar.setVisible(false);
    check(!panel.isVisible(), "changing tab closes panel");
    std::cout << "PASS: FX memories, both decks, device pickup, confirmations and layout\n";
}
