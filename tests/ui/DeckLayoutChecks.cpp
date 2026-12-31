#include "PadFixture.h"
#include "app/OutputPreferences.h"
#include "ui/Cabin.h"

namespace
{
using namespace dj;
using app::DeckLayout;
using fixture::check;
struct FixtureDirectory
{
    juce::File root =
        juce::File::getCurrentWorkingDirectory().getNonexistentChildFile("deck-settings", {});
    ~FixtureDirectory() { root.deleteRecursively(); }
};

template <class T> auto child(juce::Component &owner, const juce::String &id) -> T &
{
    auto *match = dynamic_cast<T *>(owner.findChildWithID(id));
    check(match != nullptr, id.toRawUTF8());
    return *match;
}
template <class T> auto part(juce::Component &owner) -> T &
{
    for (auto *c : owner.getChildren())
        if (auto *result = dynamic_cast<T *>(c))
            return *result;
    throw std::runtime_error("missing cabin section");
}

auto layoutId(DeckLayout layout) -> int { return 1 + static_cast<int>(layout); }

auto menu(ui::Cabin &cabin) -> juce::ComboBox &
{
    return child<juce::ComboBox>(cabin, "deck-layout");
}

void choose(ui::Cabin &cabin, DeckLayout layout)
{
    menu(cabin).setSelectedId(layoutId(layout), juce::sendNotificationSync);
}

void checkLayout(ui::Cabin &cabin, DeckLayout layout)
{
    auto &selector = menu(cabin);
    check(selector.getSelectedId() == layoutId(layout) && selector.getNumItems() == 4 &&
              selector.getWantsKeyboardFocus() && selector.getTitle().isNotEmpty(),
          "layout selector is accessible and reflects the current view");
    for (const auto *name : {"deck-a", "deck-b"})
    {
        auto &deck = child<ui::DeckView>(cabin, name);
        auto &bank = child<ui::DeckPads>(deck, "deck-controls");
        const auto visible = [&](const char *id)
        { return child<juce::Component>(bank, id).isVisible(); };
        for (const auto *id : {"mode", "shift", "pad1", "pad8", "scratch", "start", "bendPlus",
                               "bendMinus", "pad-shortcuts"})
            check(visible(id) == (layout != DeckLayout::basic), id);
        for (const auto *id : {"keyLock", "tap"})
            check(visible(id) == (layout == DeckLayout::full), id);
        for (const auto *id : {"loop", "half", "double", "sync", "cue", "range", "jog"})
            check(visible(id), id);
        for (auto *item : bank.getChildren())
            if (item->isVisible())
                check(!item->getBounds().isEmpty() &&
                          bank.getLocalBounds().contains(item->getBounds()),
                      "every visible deck control fits");
    }
}

void captureLayouts(ui::Cabin &cabin, app::Session &session)
{
    const auto gallery = juce::File::getCurrentWorkingDirectory().getChildFile("layout-screens");
    check(gallery.createDirectory().wasOk(), "create layout gallery");
    for (const auto [width, height] : {std::pair{960, 660}, {1280, 800}, {1429, 856}, {1920, 1080}})
    {
        cabin.setSize(width, height);
        auto &mixer = part<ui::MixerView>(cabin);
        const auto original = mixer.getBounds();
        const auto pixels = mixer.createComponentSnapshot(mixer.getLocalBounds());
        auto &bank = child<ui::DeckPads>(child<ui::DeckView>(cabin, "deck-a"), "deck-controls");
        const auto padWidth = child<juce::Component>(bank, "pad1").getWidth();
        const auto jogHeight = child<juce::Component>(bank, "jog").getHeight();
        for (const auto choice : {DeckLayout::basic, DeckLayout::pads, DeckLayout::full})
        {
            choose(cabin, choice);
            checkLayout(cabin, choice);
            check(session.deckLayout() == choice && original == mixer.getBounds(),
                  "preserve mixer geometry");
            const auto image = mixer.createComponentSnapshot(mixer.getLocalBounds());
            for (int y = 0; y < image.getHeight(); ++y)
                for (int x = 0; x < image.getWidth(); ++x)
                    check(pixels.getPixelAt(x, y) == image.getPixelAt(x, y),
                          "mixer pixels remain unchanged");
            if (choice == DeckLayout::pads)
                check(child<juce::Component>(bank, "pad1").getWidth() > padWidth,
                      "pad layout uses wider pads");
            if (choice == DeckLayout::basic)
                check(child<juce::Component>(bank, "jog").getHeight() >= jogHeight,
                      "basic platter keeps its height");
            fixture::capture(cabin, gallery,
                             "deck-layout-" + juce::String(layoutId(choice)) + "-" +
                                 juce::String(width),
                             width == 1429 ? 2 : 1);
        }
    }
}

void reopen(const juce::File &file, DeckLayout expected, DeckLayout next)
{
    app::Session session(std::make_unique<audio::test::TestBackend>(), file);
    ui::Cabin cabin(session, false, ":memory:");
    cabin.setSize(1280, 800);
    checkLayout(cabin, expected);
    check(!session.snapshot().decks[0].playRequested && !session.snapshot().decks[1].playRequested,
          "restoring a view never plays a track");
    choose(cabin, next);
    checkLayout(cabin, next);
}
void checkSettings()
{
    FixtureDirectory directory;
    check(directory.root.createDirectory().wasOk(), "isolated settings");
    const auto file = directory.root.getChildFile("output-v1.json");
    const auto data = file.getSiblingFile("deck-layout-v1.txt");
    {
        app::Session first(std::make_unique<audio::test::TestBackend>(), file);
        check(first.waveOptions().bands && first.preferFileAnalysis(),
              "default bands and file data");
        check(first.setPreferFileAnalysis(false), "save local analysis preference");
    }
    {
        app::Session second(std::make_unique<audio::test::TestBackend>(), file);
        check(!second.preferFileAnalysis() && second.setPreferFileAnalysis(true),
              "restore own analysis then choose file");
    }
    for (const auto options : {app::WaveOptions{true, false}, app::WaveOptions{true, true},
                               app::WaveOptions{false, false}, app::WaveOptions{false, true}})
    {
        {
            app::Session session(std::make_unique<audio::test::TestBackend>(), file);
            session.setWaveOptions(options);
        }
        app::Session session(std::make_unique<audio::test::TestBackend>(), file);
        ui::Cabin cabin(session, false, ":memory:");
        const auto &box = child<juce::ComboBox>(cabin, "wave-zoom");
        check(session.waveOptions() == options &&
                  box.getDescription().contains("Por bandas") == options.bands &&
                  box.getDescription().contains("Loops guardados visibles") == options.savedLoops,
              "persist both waveform settings");
    }
    const auto prefs = file.getSiblingFile("wave-v1.txt");
    check(prefs.replaceWithData("1", 2) &&
              app::OutputPreferences(file).waveOptions() == app::WaveOptions{},
          "reject malformed waveform preference");
    reopen(file, DeckLayout::full, DeckLayout::basic);
    reopen(file, DeckLayout::basic, DeckLayout::pads);
    reopen(file, DeckLayout::pads, DeckLayout::full);
    check(data.loadFileAsString() == "full", "persist full too");
    check(data.replaceWithText("???"), "corrupt saved choice");
    reopen(file, DeckLayout::full, DeckLayout::basic);
    check(data.replaceWithData("pads", 5), "valid prefix with trailing NUL byte");
    reopen(file, DeckLayout::full, DeckLayout::basic);
    check(data.deleteFile() && data.createDirectory().wasOk(), "simulate unwritable setting");
    app::Session session(std::make_unique<audio::test::TestBackend>(), file);
    session.setDeckLayout(DeckLayout::pads);
    check(data.isDirectory() && !file.exists() && session.deckLayout() == DeckLayout::pads &&
              session.poll().warning.contains(juce::String::fromUTF8("solo en esta sesión")),
          "failure preserves setting in memory and warns");
}

auto openColours(ui::Cabin &cabin) -> juce::Component &
{
    auto &selector = menu(cabin);
    const auto previous = selector.getSelectedId();
    selector.setSelectedId(4, juce::sendNotificationSync);
    auto &panel = child<juce::Component>(cabin, "deck-colours");
    check(panel.isVisible() && selector.getSelectedId() == previous,
          "colour action opens the editor and restores the active view");
    return panel;
}

void press(juce::Component &panel, const char *id)
{
    auto &button = child<juce::Button>(panel, id);
    const bool tabStop = button.getRadioGroupId() == 0 || button.getToggleState();
    check(button.isVisible() && button.isEnabled() && button.getWantsKeyboardFocus() == tabStop &&
              button.getTitle().isNotEmpty(),
          id);
    button.onClick();
}

auto coloursOpen(ui::Cabin &cabin) -> bool
{
    auto *panel = cabin.findChildWithID("deck-colours");
    return panel && panel->isVisible();
}

void checkColourSettings()
{
    FixtureDirectory directory;
    check(directory.root.createDirectory().wasOk(), "isolated colour settings");
    const auto file = directory.root.getChildFile("output-v1.json");
    const auto data = file.getSiblingFile("deck-colours-v1.txt");
    constexpr app::DeckColours initial{}, saved{12, 5};
    {
        app::Session session(std::make_unique<audio::test::TestBackend>(), file);
        ui::Cabin cabin(session, false, ":memory:");
        cabin.setSize(1280, 800);
        choose(cabin, DeckLayout::pads);
        auto &panel = openColours(cabin);
        press(panel, "colour-a-5");
        press(panel, "colour-b-12");
        press(panel, "colour-a-12");
        check(session.deckColours() == initial && !data.exists(),
              "swatches preview without changing the cabin or writing");
        press(panel, "colour-apply");
        check(!coloursOpen(cabin) && session.deckColours() == saved &&
                  data.loadFileAsString() == "C5",
              "applying swaps both decks on collision and persists the resulting pair");
    }
    {
        app::Session session(std::make_unique<audio::test::TestBackend>(), file);
        ui::Cabin cabin(session, false, ":memory:");
        cabin.setSize(1280, 800);
        checkLayout(cabin, DeckLayout::pads);
        check(session.deckColours() == saved && !session.snapshot().decks[0].playRequested &&
                  !session.snapshot().decks[1].playRequested,
              "restart restores colours and view without playback");
        auto &panel = openColours(cabin);
        press(panel, "colour-reset");
        check(panel.keyPressed(juce::KeyPress{juce::KeyPress::escapeKey}) && !coloursOpen(cabin) &&
                  session.deckColours() == saved && data.loadFileAsString() == "C5",
              "Escape discards the pending reset");
        press(openColours(cabin), "colour-cancel");
        check(!coloursOpen(cabin) && session.deckColours() == saved, "Cancel discards editing");
    }

    for (const auto *invalid : {"55", "CX", "C50", ""})
    {
        check(data.replaceWithText(invalid), "write malformed colour preference");
        check(app::OutputPreferences(file).deckColours() == initial,
              "malformed colour preference restores the defaults");
    }
    check(data.replaceWithData("C", 2) && app::OutputPreferences(file).deckColours() == initial,
          "reject trailing NUL in the colour preference");
    check(data.replaceWithText("C5"), "restore known colour preference before save failure");
    app::Session session(std::make_unique<audio::test::TestBackend>(), file);
    ui::Cabin cabin(session, false, ":memory:");
    cabin.setSize(1280, 800);
    check(data.deleteFile() && data.createDirectory().wasOk(), "block colour preference write");
    auto &panel = openColours(cabin);
    press(panel, "colour-reset");
    press(panel, "colour-apply");
    check(coloursOpen(cabin) && session.deckColours() == saved && data.isDirectory() &&
              session.poll().warning.contains("colores"),
          "failed save keeps the original colours and offers a retry");
    check(data.deleteFile(), "permit colour preference write again");
    press(panel, "colour-apply");
    check(!coloursOpen(cabin) && session.deckColours() == initial &&
              data.loadFileAsString() == "01",
          "retry persists the reset colours");
}

auto anyPixel(const juce::Image &image, juce::Colour colour) -> bool
{
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = 0; x < image.getWidth(); ++x)
            if (image.getPixelAt(x, y) == colour)
                return true;
    return false;
}

auto pixelsDiffer(const juce::Image &before, const juce::Image &after) -> bool
{
    check(before.getBounds() == after.getBounds(), "unchanged colour test region");
    for (int y = 0; y < before.getHeight(); ++y)
        for (int x = 0; x < before.getWidth(); ++x)
            if (before.getPixelAt(x, y) != after.getPixelAt(x, y))
                return true;
    return false;
}

auto snapshot(juce::Component &component) -> juce::Image
{
    return component.createComponentSnapshot(component.getLocalBounds());
}

void checkDeckInk(ui::Cabin &cabin, audio::Deck side, app::DeckColours colours)
{
    namespace style = ui::style;
    const bool a = side == audio::Deck::a;
    const auto accent = style::deckColour(side, colours);
    const auto text = style::deckText(side, colours);
    auto &deck = child<ui::DeckView>(cabin, a ? "deck-a" : "deck-b");
    auto &bank = child<ui::DeckPads>(deck, "deck-controls");
    auto &waves = part<ui::WaveDisplay>(cabin);
    auto &effects = part<ui::EffectBar>(cabin);
    auto &hold = child<juce::Button>(effects, a ? "fx-hold-a" : "fx-hold-b");
    auto &edit = child<juce::Button>(waves, a ? "grid-open-a" : "grid-open-b");
    auto &mode = child<juce::ComboBox>(bank, "mode");
    auto &play = child<juce::Button>(bank, "play");
    check(anyPixel(snapshot(deck), accent), "deck badge receives the solid accent");
    check(play.findColour(juce::TextButton::textColourOffId) == text &&
              hold.findColour(juce::TextButton::textColourOffId) == text &&
              mode.findColour(juce::ComboBox::textColourId) == text &&
              edit.findColour(juce::TextButton::buttonOnColourId) == accent,
          "accent propagated to transport, FX, pads and waveform grid");
    auto &mixer = part<ui::MixerView>(cabin);
    for (auto *part : mixer.getChildren())
        if (const auto *button = dynamic_cast<juce::TextButton *>(part);
            button && button->getTitle() == (a ? "Preescucha del deck A" : "Preescucha del deck B"))
        {
            check(button->findColour(juce::TextButton::buttonOnColourId) == accent,
                  "mixer prelisten receives deck accent");
            return;
        }
    throw std::runtime_error("missing mixer prelisten control");
}

void captureColours(ui::Cabin &cabin, app::Session &session)
{
    cabin.setVisible(true);
    const auto gallery = juce::File::getCurrentWorkingDirectory().getChildFile("layout-screens");
    check(gallery.createDirectory().wasOk(), "create colour gallery");
    for (const auto [width, height] : {std::pair{960, 660}, {1280, 800}, {1920, 1080}})
    {
        cabin.setSize(width, height);
        auto &selector = menu(cabin);
        auto &route = child<juce::Component>(cabin, "output-route");
        check(cabin.getComponentAt(route.getBounds().getCentre()) == &route,
              "the full route tooltip is reachable in compact and expanded layouts");
        auto &output = child<juce::Component>(cabin, "output");
        auto &zoom = child<juce::Component>(cabin, "wave-zoom");
        check(!route.getBounds().isEmpty() && output.getRight() <= selector.getX() &&
                  selector.getRight() <= zoom.getX(),
              "route is visible and layout selector sits between output and zoom");
        choose(cabin, DeckLayout::full);
        check(static_cast<juce::Component &>(selector).keyPressed(
                  juce::KeyPress{juce::KeyPress::downKey}) &&
                  selector.getSelectedId() == 3 && !coloursOpen(cabin),
              "closed selector arrow keys stop at the final view");
        const auto scale = width == 1280 ? 2 : 1;
        const auto suffix = "-" + juce::String(width);
        fixture::capture(cabin, gallery, "colours-default" + suffix, scale);
        auto &waves = part<ui::WaveDisplay>(cabin);
        auto &deck = child<ui::DeckView>(cabin, "deck-a");
        auto &overview = child<ui::WaveOverview>(deck, "wave-overview");
        const auto before = snapshot(waves);
        const auto overviewBefore = snapshot(overview);
        auto &panel = openColours(cabin);
        check(cabin.getLocalBounds().contains(panel.getBounds()), "palette fits cabin");
        press(panel, "colour-a-5");
        press(panel, "colour-b-12");
        fixture::capture(cabin, gallery, "colours-dialog" + suffix, scale);
        press(panel, "colour-apply");
        constexpr app::DeckColours selected{5, 12};
        check(session.deckColours() == selected, "applied red and vivid blue");
        checkDeckInk(cabin, audio::Deck::a, selected);
        checkDeckInk(cabin, audio::Deck::b, selected);
        check(pixelsDiffer(before, snapshot(waves)) &&
                  pixelsDiffer(overviewBefore, snapshot(overview)),
              "both detail and cached overview repaint on paused tracks");
        fixture::capture(cabin, gallery, "colours-applied" + suffix, scale);
        auto &reset = openColours(cabin);
        press(reset, "colour-reset");
        press(reset, "colour-apply");
    }
}

void simultaneousHolds()
{
    fixture::PadDeck deck(audio::Deck::a);
    deck.view.setSize(475, 320);
    deck.desk.load(audio::Deck::a, 120.);
    auto &live = deck.desk.live;
    live.dispatch("a.loop", 1);
    live.dispatch("a.fxLock", 1);
    deck.tick();
    const auto original = deck.state().sound;
    check(original.loop && original.fx, "loop and latched FX enabled");
    live.dispatch("a.cuts", 1);
    deck.tick();
    juce::Component &pad = deck.pad(1);
    const midi::Action press{"a.pad1", "Pad 1", midi::Control::button, {}, true};
    live.dispatchMidi(press, 1);
    check(pad.keyPressed(juce::KeyPress{juce::KeyPress::spaceKey}), "keyboard pad down");
    deck.view.setLayout(DeckLayout::basic);
    check(deck.state().pads[0] && deck.tick().level == 0, "hiding held UI leaves MIDI cut intact");
    live.dispatchMidi(press, 0);
    check(!deck.state().pads[0] && deck.tick().level == 1, "last release restores fader");
    deck.view.setLayout(DeckLayout::pads);
    check(pad.keyPressed(juce::KeyPress{juce::KeyPress::spaceKey}) && deck.state().pads[0],
          "pad rearmed");
    deck.view.setLayout(DeckLayout::basic);
    check(!deck.state().pads[0], "UI-only cut released on hide");
    const auto &result = deck.state().sound;
    check(result.loop && result.loopStart == original.loopStart &&
              result.loopEnd == original.loopEnd && result.fx && result.effect == original.effect,
          "view changes preserve loop and latched FX");
    const midi::Action hold{"b.fxHold", "FX B", midi::Control::button, {}, true};
    live.dispatchFromUi(hold.id, 1);
    live.dispatchMidi(hold, 1);
    live.dispatchFromUi(hold.id, 0);
    check(live.decks[1].sound.fx, "independent FX holds");
    live.dispatchMidi(hold, 0);
    check(!live.decks[1].sound.fx, "FX released");
}
} // namespace

void checkDeckLayouts()
{
    checkSettings();
    checkColourSettings();
    simultaneousHolds();
    {
        fixture::Desk paused;
        paused.load(audio::Deck::a, 120.);
        paused.load(audio::Deck::b, 126.);
        ui::Cabin cabin(paused.session, false, ":memory:");
        captureColours(cabin, paused.session);
    }
    fixture::Desk desk;
    desk.load(audio::Deck::a, 120.);
    desk.load(audio::Deck::b, 126.);
    desk.session.play(audio::Deck::a);
    desk.tick();
    const auto before = desk.session.snapshot();
    ui::Cabin cabin(desk.session, false, ":memory:");
    captureLayouts(cabin, desk.session);
    desk.tick();
    const auto after = desk.session.snapshot();
    check(after.decks[0].loadGeneration == before.decks[0].loadGeneration &&
              after.decks[0].playRequested &&
              after.decks[1].loadGeneration == before.decks[1].loadGeneration &&
              !after.decks[1].playRequested &&
              after.decks[0].positionSeconds > before.decks[0].positionSeconds,
          "layout leaves the transport running");
    std::cout << "PASS: deck layouts, MIDI/UI holds, palette persistence and screenshots\n";
}
