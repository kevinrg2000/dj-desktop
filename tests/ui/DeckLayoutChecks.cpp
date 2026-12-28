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

auto control(ui::Cabin &cabin, DeckLayout layout) -> juce::Button &
{
    const auto tag = layout == DeckLayout::full   ? "full"
                     : layout == DeckLayout::pads ? "pads"
                                                  : "basic";
    return child<juce::Button>(part<ui::EffectBar>(cabin), juce::String("deck-layout-") + tag);
}

void checkLayout(ui::Cabin &cabin, DeckLayout layout)
{
    for (auto choice : {DeckLayout::basic, DeckLayout::pads, DeckLayout::full})
    {
        auto &button = control(cabin, choice);
        check(button.getToggleState() == (layout == choice) && button.getWantsKeyboardFocus() &&
                  button.getTitle().isNotEmpty(),
              "selected layout is exclusive, accessible and focusable");
    }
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
            auto &button = control(cabin, choice);
            button.onClick();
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
            fixture::capture(cabin, gallery, button.getComponentID() + "-" + juce::String(width),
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
    control(cabin, next).onClick();
    checkLayout(cabin, next);
}
void checkSettings()
{
    FixtureDirectory directory;
    check(directory.root.createDirectory().wasOk(), "isolated settings");
    const auto file = directory.root.getChildFile("output-v1.json");
    const auto data = file.getSiblingFile("deck-layout-v1.txt");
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
    simultaneousHolds();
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
    std::cout << "PASS: three deck layouts, mixer pixels, MIDI/UI holds and local persistence\n";
}
