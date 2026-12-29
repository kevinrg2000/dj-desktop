#include "SilentCabin.h"

#include "app/ClipStudio.h"
#include "app/LiveControls.h"
#include "app/OutputPreferences.h"
#include "audio/devices/StereoOutput.h"
#include "features/clips/ClipPanel.h"
#include "infrastructure/PadStore.h"
#include "ui/DeckPads.h"

namespace
{
using namespace dj;
using namespace dj::fixture;

auto phonesBackend() -> std::unique_ptr<audio::test::TestBackend>
{
    auto result = std::make_unique<audio::test::TestBackend>();
    result->hw.names.add("Phones");
    return result;
}
auto preferences(const juce::File &folder) -> juce::File
{
    auto file = folder.getChildFile("simulated-output.json");
    audio::Engine engine;
    audio::StereoOutput output(engine, phonesBackend());
    const audio::OutputSettings settings{"Desk", 48000, 128, 0, false, "Phones"};
    check(output.open(settings).isEmpty(), "configure simulated headphones");
    check(app::OutputPreferences(file).save(output, settings).isEmpty(),
          "remember simulated headphones");
    return file;
}
struct StudioFixture
{
    std::unique_ptr<audio::test::TestBackend> backend = phonesBackend();
    audio::test::Hardware &hardware = backend->hw;
    app::Session session;
    app::ClipStudio studio;

    explicit StudioFixture(const std::filesystem::path &folder, juce::File settings = {})
        : session(std::move(backend), settings), studio(session, folder)
    {
        settle();
        check(studio.ready(), "studio projects opened");
    }

    auto settle() -> app::ViewState
    {
        return waitFor(
            &hardware, session,
            [this](const auto &view)
            {
                studio.update(view);
                return !studio.busy() && !view.tracks[0].loading && !view.tracks[1].loading &&
                       !view.engine.decks[0].commandPending && !view.engine.decks[1].commandPending;
            },
            "studio worker and paused deck publication");
    }
};

struct Workspace
{
    juce::File folder =
        juce::File::getCurrentWorkingDirectory().getNonexistentChildFile("studio-ui-test", "");

    Workspace() { check(folder.createDirectory().wasOk(), "temporary studio workspace"); }
    ~Workspace() { folder.deleteRecursively(); }
    [[nodiscard]] auto path() const -> std::filesystem::path
    {
#if JUCE_WINDOWS
        return folder.getFullPathName().toWideCharPointer();
#else
        return folder.getFullPathName().toRawUTF8();
#endif
    }
};

template <typename Control> auto control(juce::Component &parent, const char *id) -> Control &
{
    auto *found = dynamic_cast<Control *>(parent.findChildWithID(id));
    check(found != nullptr, id);
    return *found;
}

void click(juce::Component &parent, const char *id)
{
    auto &button = control<juce::Button>(parent, id);
    check(button.isEnabled() && static_cast<bool>(button.onClick), id);
    button.onClick();
}

auto form() -> juce::Component &
{
    auto *window =
        dynamic_cast<juce::DialogWindow *>(juce::Component::getCurrentlyModalComponent());
    check(window && window->getContentComponent(), "open studio form");
    return *window->getContentComponent();
}

void addSound(StudioFixture &fixture, ui::ClipPanel &panel)
{
    click(panel, "clips-make");
    auto &dialog = form();
    control<juce::TextEditor>(dialog, "clips-sound-name").setText("Golpe");
    control<juce::ComboBox>(dialog, "clips-sound-kind")
        .setSelectedId(static_cast<int>(clips::Drum::hat) + 1);
    control<juce::ComboBox>(dialog, "clips-sound-steps").setSelectedId(1);
    control<juce::Slider>(dialog, "clips-sound-tone").setValue(60);
    control<juce::Slider>(dialog, "clips-sound-decay").setValue(30);
    capture(dialog, juce::File::getCurrentWorkingDirectory(), "studio-create");
    click(dialog, "clips-confirm");
    panel.update(fixture.settle());
    const auto &bank = fixture.studio.project().clips;
    check(bank.size() == 1 && bank[0].name == "Golpe" && bank[0].steps == 1 &&
              fixture.studio.wave(0),
          "one user-triggered sound saved with waveform");
    check(control<juce::ListBox>(panel, "clips-bank").getSelectedRow() == 0,
          "select sound after the worker confirms the save");
}

void addSilentSlice(StudioFixture &fixture, ui::ClipPanel &panel, const juce::File &file)
{
    check(fixture.session.load(audio::Deck::a, file) != 0, "load silent studio fixture");
    panel.update(fixture.settle());
    click(panel, "clips-take-a");
    auto &dialog = form();
    fixture.session.seek(audio::Deck::a, 1.0);
    panel.update(fixture.settle());
    click(dialog, "clips-confirm");
    check(fixture.studio.project().clips.size() == 1 &&
              control<juce::Label>(dialog, "clips-form-error").getText().isNotEmpty(),
          "reject a deck slice after its transport changed");
    click(dialog, "clips-cancel");

    click(panel, "clips-take-a");
    auto &current = form();
    control<juce::TextEditor>(current, "clips-sound-name").setText("Silencio");
    control<juce::ComboBox>(current, "clips-sound-steps").setSelectedId(1);
    click(current, "clips-confirm");
    panel.update(fixture.settle());
    const auto &clips = fixture.studio.project().clips;
    check(clips.size() == 2 && clips[1].source == 0 && clips[1].name == "Silencio" &&
              control<juce::ListBox>(panel, "clips-bank").getSelectedRow() == 1,
          "select the captured silent slice after its save completes");
}

void arrange(StudioFixture &fixture, ui::ClipPanel &panel)
{
    click(panel, "clips-pattern-length");
    auto &length = form();
    control<juce::ComboBox>(length, "clips-pattern-bars").setSelectedId(2);
    click(length, "clips-confirm");
    panel.update(fixture.settle());
    auto &line = control<ui::ClipTimeline>(panel, "clips-timeline");
    click(panel, "clips-add");
    panel.update(fixture.settle());
    control<juce::ComboBox>(panel, "clips-snap").setSelectedId(1, juce::sendNotificationSync);
    line.moveCursor(1);
    click(panel, "clips-add");
    panel.update(fixture.settle());
    const auto &base = fixture.studio.project();
    check(base.bars == 2 &&
              base.parts == std::vector<clips::Part>{{1, 0, 0, 0, 1}, {1, 0, 16, 0, 1}},
          "place an occurrence in each of the two bars");
    for (int repeat = 0; repeat < 2; ++repeat)
    {
        click(panel, "clips-repeat");
        panel.update(fixture.session.poll());
        panel.update(fixture.settle());
    }
    click(panel, "clips-variation");
    click(form(), "clips-confirm");
    panel.update(fixture.settle());
    click(line, "clips-lane-mute-1");
    panel.update(fixture.settle());
    const auto &project = fixture.studio.project();
    check(project.sequence.size() == 4 && project.sequence[0] == project.sequence[1] &&
              project.sequence[1] == project.sequence[2] &&
              project.sequence[2] != project.sequence[3] &&
              project.patternId == project.sequence[3],
          "three linked occurrences and an independently editable variation");
    check(project.muted[0] && !clips::pattern(project, project.sequence[0]).muted[0],
          "muting the variation leaves linked originals audible");
}

void previewAndCancel(StudioFixture &fixture, ui::ClipPanel &panel)
{
    auto &studio = fixture.studio;

    const auto view = fixture.settle();
    panel.update(view);
    check(studio.previewAvailable(), "PFL available");
    studio.preview(1, 6, true);
    check(studio.busy() && studio.previewing(), "preparing loop");
    studio.stopPreview();
    panel.update(view);
    check(!control<juce::Button>(panel, "clips-make").isEnabled(), "editing locked while pending");
    panel.update(fixture.settle());
    check(!studio.previewing() && control<juce::Button>(panel, "clips-make").isEnabled(),
          "cancel during PFL preparation releases editor");
    studio.preview(1, 6, true);
    panel.update(fixture.settle());
    check(studio.previewing(), "preview starts only on request");
    auto edit = studio.project();
    edit.levels[0] = 81;
    check(studio.edit(std::move(edit)), "edit during preview");
    panel.update(fixture.settle());
    check(studio.previewing(), "active loop keeps playing while publishing the next revision");
    control<juce::ComboBox>(panel, "clips-bar").setSelectedId(2, juce::sendNotificationSync);
    panel.update(fixture.settle());
    check(control<ui::ClipTimeline>(panel, "clips-timeline").visibleBar() == 1,
          "select one bar without switching tools");
    capture(panel, juce::File::getCurrentWorkingDirectory(), "studio-pattern");
    check(!panel.findChildWithID("clips-paint") && !panel.findChildWithID("clips-select"),
          "selection is the default tool");
    panel.setVisible(true);
    panel.setVisible(false);
    panel.update(fixture.settle());
    check(!studio.previewing(), "hide editor stops PFL");

    panel.update(fixture.settle());
}

void liveTake(bool phones)
{
    using audio::Deck;
    Workspace temp;
    SilentFile input(temp.folder, "live-take", 44100, 16);
    StudioFixture f(temp.path(), phones ? preferences(temp.folder) : juce::File{});
    for (auto deck : {Deck::a, Deck::b})
        check(f.session.load(deck, input.file) != 0, "load two sources for live selection");
    f.settle();
    f.session.play(Deck::a);
    f.session.play(Deck::b);
    f.settle();
    auto &studio = f.studio;
    const auto source = f.session.takeSource(Deck::a);
    check(source && source->cursor > 0 && source->waveform, "freeze independent cursor");
    const auto total = source->waveform->frameCount();
    const auto count = clips::framesAt(4, 44100, studio.project().bpm100);
    check(source->length(total - count, 4, studio.project().bpm100).fits &&
              !source->length(total - count + 1, 4, studio.project().bpm100).fits &&
              !source->length(0, 129, studio.project().bpm100).fits,
          "end is exclusive");
    app::SoundSource selection{Deck::a, source->generation};
    selection.startFrame = source->cursor;
    selection.projectId = studio.project().id;
    f.session.seek(Deck::a, 6.);
    const auto before = f.settle().engine.decks;
    check(before[0].positionSeconds >= 6., "seek after selecting");
    check(studio.previewAvailable() == phones, "route fixture");
    const auto error = studio.previewSound(4, selection);
    check(error.isEmpty() == phones, "only audition a selection with a PFL route");
    f.settle();
    check(studio.previewing() == phones, "PFL is never redirected to master");
    if (phones)
        studio.stopPreview();
    f.settle();
    check(studio.saveSound("Live", 4, selection).isEmpty(), "save while both decks play");
    const auto after = f.settle().engine.decks;
    check(studio.project().clips.size() == 1 && studio.project().clips[0].frames == count,
          "save exactly the selected source length");
    for (std::size_t i = 0; i < before.size(); ++i)
        check(after[i].playRequested && after[i].positionSeconds > before[i].positionSeconds &&
                  after[i].loadGeneration == before[i].loadGeneration,
              "both decks continue");
    const auto current = studio.active();
    studio.create("Other project", 13500);
    f.settle();
    check(studio.project().id != selection.projectId &&
              studio.saveSound("Wrong project", 4, selection).isNotEmpty() &&
              studio.previewSound(4, selection).isNotEmpty() && !studio.busy(),
          "a selection cannot follow a project switch");
    studio.select(current);
    f.settle();
    f.session.pause(Deck::a);
    f.settle();
    if (phones)
        check(studio.previewSound(4, selection).isEmpty(), "prepare before replacing");
    check(f.session.eject(Deck::a), "unload during selection");
    f.settle();
    check(!studio.previewing() && !studio.saveSound("Stale", 4, selection).isEmpty() &&
              studio.project().clips.size() == 1,
          "a stale source cannot preview or save");
}

void testTakeLengths()
{
    Workspace temp;
    const auto settings = preferences(temp.folder);
    SilentFile input(temp.folder, "long-silence", 44100, 16);
    {
        StudioFixture f(temp.path(), settings);
        ui::ClipPanel panel(f.studio, f.session);
        panel.setSize(1280, 510);
        for (const auto deck : {audio::Deck::a, audio::Deck::b})
        {
            check(f.session.load(deck, input.file) != 0, "load a silent minute on each deck");
            panel.update(f.settle());
            for (const auto n : {32, 64, 37, 128})
            {
                click(panel, deck == audio::Deck::a ? "clips-take-a" : "clips-take-b");
                auto &dialog = form();
                auto &length = control<juce::ComboBox>(dialog, "clips-sound-steps");
                auto &field = control<juce::TextEditor>(dialog, "clips-custom-steps");
                check(!field.isVisible() && length.getSelectedId() == 4, "four steps by default");
                length.setSelectedId(64, juce::sendNotificationSync);
                check(
                    control<juce::Label>(dialog, "clips-form-message").getText().contains("8,00 s"),
                    "64 steps at 120 BPM are eight seconds");
                length.setSelectedId(clips::kEnd + 1, juce::sendNotificationSync);
                check(field.isVisible() && field.getText() == "64", "prefill from last preset");
                for (const auto *invalid : {"", "0", "-3", "1.2", "10a", "129", "12345678901"})
                {
                    field.setText(invalid, false);
                    field.onTextChange();
                    check(!control<juce::Button>(dialog, "clips-confirm").isEnabled() &&
                              !control<juce::Button>(dialog, "clips-secondary").isEnabled(),
                          "invalid custom length blocks save and preview");
                }
                field.setText(juce::String(n), false);
                field.onTextChange();
                if (n == 32 || n == 64)
                    length.setSelectedId(n, juce::sendNotificationSync);
                if (n == 37 && deck == audio::Deck::a)
                {
                    capture(dialog, juce::File::getCurrentWorkingDirectory(), "studio-37-steps");
                    click(dialog, "clips-secondary");
                    panel.update(f.settle());
                    check(f.studio.previewing(), "custom duration plays only in PFL");
                    field.setText("38", false);
                    field.onTextChange();
                    check(!f.studio.previewing(), "editing duration stops audition");
                    field.setText("37", false);
                    field.onTextChange();
                }
                if (n == 128)
                    field.onReturnKey();
                else
                    click(dialog, "clips-confirm");
                panel.update(f.settle());
                const auto &bank = f.studio.project().clips;
                check(!bank.empty() && bank.back().ticks() == n &&
                          bank.back().frames == clips::framesAt(n, 44100, 12000) &&
                          bank.back().source == static_cast<int>(deck),
                      "exact slice at source rate from the selected deck");
            }
        }
        f.session.seek(audio::Deck::a, 59.);
        panel.update(f.settle());
        click(panel, "clips-take-a");
        auto &shortForm = form();
        auto &length = control<juce::ComboBox>(shortForm, "clips-sound-steps");
        length.setSelectedId(32, juce::sendNotificationSync);
        check(!control<juce::Button>(shortForm, "clips-confirm").isEnabled() &&
                  control<juce::Label>(shortForm, "clips-form-error")
                      .getText()
                      .contains("suficiente"),
              "short source rejected before copy");
        length.setSelectedId(8, juce::sendNotificationSync);
        check(control<juce::Button>(shortForm, "clips-confirm").isEnabled(),
              "exact file end accepted");
        click(shortForm, "clips-cancel");
    }
    StudioFixture reopened(temp.path(), settings);
    check(reopened.studio.project().clips.size() == 8, "restore both decks' custom takes");
}

void internalPlay(StudioFixture &f, ui::ClipPanel &panel, const std::filesystem::path &root)
{
    auto &selector = control<juce::ComboBox>(panel, "clips-preview-destination");
    check(!control<juce::Button>(panel, "clips-pfl").isEnabled(), "no playback on a muted pattern");
    control<juce::ComboBox>(panel, "clips-scope").setSelectedId(2, juce::sendNotificationSync);
    panel.update(f.settle());
    check(selector.getSelectedId() == 1, "montage play starts private");
    const auto before = f.session.snapshot().decks;
    click(panel, "clips-pfl");
    panel.update(f.settle());
    check(f.studio.previewingMontage(), "Play on headphones");
    selector.setSelectedId(2, juce::sendNotificationSync);
    panel.update(f.settle());
    check(!f.studio.previewing() && control<juce::Label>(panel, "clips-preview-public").isVisible(),
          "switching to master stops private preview");
    click(panel, "clips-pfl");
    panel.update(f.settle());
    check(f.studio.previewingMontage(), "explicit master Play");
    const auto take = root / "files" / ("clip-" + f.studio.project().clips[0].id + ".wav");
    const auto held = root / "unavailable.wav";
    std::filesystem::rename(take, held);
    check(f.studio.renameClip(0, "Banco"), "rename cached take during master playback");
    panel.update(f.settle());
    check(f.studio.previewingMontage(), "keep master on rename");
    f.studio.undo();
    panel.update(f.settle());
    check(f.studio.previewingMontage() && f.studio.project().clips[0].name == "Golpe",
          "undo rename keeps master");
    f.studio.redo();
    panel.update(f.settle());
    std::filesystem::rename(held, take);
    check(f.studio.previewingMontage() && f.studio.project().clips[0].name == "Banco",
          "a metadata edit keeps the cached montage playing even with an offline source");
    for (const int width : {960, 1280, 1920})
    {
        panel.setSize(width, width == 960 ? 430 : 510);
        capture(panel, juce::File::getCurrentWorkingDirectory(),
                "studio-play-" + juce::String(width), width == 1920 ? 2 : 1);
    }
    panel.setSize(1280, 510);
    click(panel, "clips-pfl");
    panel.update(f.settle());
    const auto after = f.session.snapshot().decks;
    check(!f.studio.previewing(), "stop public preview");
    for (std::size_t i = 0; i < before.size(); ++i)
        check(after[i].state == before[i].state &&
                  after[i].positionSeconds == before[i].positionSeconds &&
                  after[i].loadGeneration == before[i].loadGeneration,
              "internal Play leaves deck state unchanged");
    selector.setSelectedId(1, juce::sendNotificationSync);
}

template <typename Control = juce::Button>
auto nested(juce::Component &parent, const char *id) -> Control *
{
    if (parent.getComponentID() == id)
        return dynamic_cast<Control *>(&parent);
    for (auto *child : parent.getChildren())
        if (auto *found = nested<Control>(*child, id))
            return found;
    return nullptr;
}

void sendToInactiveBank(StudioFixture &f, ui::ClipPanel &panel)
{
    click(panel, "clips-send-sampler");
    auto &dialog = form();
    auto *selector = nested<juce::ComboBox>(dialog, "clips-sampler-bank");
    auto *deck = nested(dialog, "clips-sampler-deck-b");
    auto *pad = nested(dialog, "clips-sampler-pad-8");
    check(selector && deck && pad && selector->getSelectedId() == 1 &&
              selector->getNumItems() == 4 &&
              !selector->getBounds().intersects(deck->getBounds()) &&
              !selector->getBounds().intersects(pad->getBounds()),
          "sampler form shows four banks beside the deck row");
    deck->onClick();
    check(selector->getSelectedId() == 1, "form proposes the active bank of deck B");
    pad->onClick();
    auto &confirm = control<juce::Button>(dialog, "clips-confirm");
    check(confirm.isEnabled(), "pad in active bank is selectable");
    selector->setSelectedId(3, juce::sendNotificationSync);
    check(!confirm.isEnabled(), "changing banks clears the previous destination");
    pad->onClick();
    check(confirm.isEnabled() && pad->getTitle().contains("B · Banco 3 · Pad 8"),
          "inactive bank destination names the deck, bank and pad");
    capture(dialog, juce::File::getCurrentWorkingDirectory(), "studio-send-pad-bank-3");
    click(dialog, "clips-confirm");
    panel.update(f.settle());
    waitFor(
        &f.hardware, f.session,
        [&](const auto &view)
        {
            f.studio.update(view);
            juce::Timer::callPendingTimersSynchronously();
            return !f.session.pads().busy() && !juce::Component::getCurrentlyModalComponent();
        },
        "persist sample in an inactive bank");
    auto &shelf = f.session.pads();
    constexpr auto side = audio::Deck::b;
    check(shelf.selected(side) == 0 && shelf.state(side, 7, 2).used() &&
              shelf.state(side, 7, 2).level == 100 && !shelf.state(side, 7).used() &&
              !f.session.snapshot().decks[1].sampleActive[7],
          "inactive bank assignment is independent and silent");
}

void sendToSampler(StudioFixture &f, ui::ClipPanel &panel)
{
    panel.setVisible(true);
    panel.update(f.settle());
    click(panel, "clips-send-sampler");
    auto &cancelled = form();
    auto *unused = nested(cancelled, "clips-sampler-pad-3");
    check(unused != nullptr, "unused pad for cancelled render");
    unused->onClick();
    click(cancelled, "clips-confirm");
    check(f.studio.busy(), "sampler render pending");
    click(cancelled, "clips-cancel");
    panel.update(f.settle());
    check(!f.session.pads().busy() && !f.session.pads().state(audio::Deck::a, 2).used(),
          "modal cancellation prevents a write before the asynchronous close callback");
    sendToInactiveBank(f, panel);
    click(panel, "clips-send-sampler");
    auto &dialog = form();
    for (const auto *id : {"clips-sampler-deck-b", "clips-sampler-pad-8"})
    {
        auto *button = nested(dialog, id);
        check(button && button->isEnabled(), "sampler matrix selects deck B and eighth pad");
        button->onClick();
    }
    capture(dialog, juce::File::getCurrentWorkingDirectory(), "studio-send-pad");
    click(dialog, "clips-confirm");
    panel.update(f.settle());
    auto &session = f.session;
    auto &shelf = session.pads();
    constexpr auto deck = audio::Deck::b;
    waitFor(
        &f.hardware, session,
        [&](const auto &v)
        {
            f.studio.update(v);
            juce::Timer::callPendingTimersSynchronously();
            return !shelf.busy() && !juce::Component::getCurrentlyModalComponent();
        },
        "persist and close the real sample assignment");
    const auto &pad = shelf.state(deck, 7);
    check(pad.used() && pad.seconds == 12. && !session.snapshot().decks[1].sampleActive[7],
          "sequence sent in silence without autoplay");
    check(!shelf.save(deck, 7, 0, "stale", std::make_unique<audio::Track>()),
          "reject obsolete pad assignment");
}

void renameSound(const juce::String &text)
{
    auto &dialog = form();
    auto &editor = control<juce::TextEditor>(dialog, "sound-rename-name");
    editor.setText("   ", false);
    click(dialog, "sound-rename-save");
    check(&dialog == &form() &&
              control<juce::Label>(dialog, "sound-rename-error").getText().isNotEmpty(),
          "reject a blank sound name without closing");
    editor.setText(text, false);
    click(dialog, "sound-rename-save");
}

void sampleLevelEditor(app::LiveControls &live, const auto &tick)
{
    constexpr auto deck = audio::Deck::b;
    auto &shelf = live.sampler();
    ui::CabinLookAndFeel cabinStyle;
    juce::Component cabin;
    cabin.setLookAndFeel(&cabinStyle);
    cabin.setVisible(true);
    cabin.setSize(550, 260);
    ui::DeckSurfaceLookAndFeel look(ui::style::deckColour(deck));
    juce::TextButton start, play;
    ui::DeckPads pads(live, deck, start, play, look);
    cabin.addAndMakeVisible(pads);
    pads.setSize(550, 260);
    pads.show(false, tick().engine.decks[1], {});
    auto &selector = control<juce::ComboBox>(pads, "mode");
    selector.setSelectedId(22, juce::sendNotificationSync);
    check(shelf.blocked(deck) && !shelf.play(deck, 7, true),
          "block new triggers during preparation");
    pads.show(false, tick().engine.decks[1], {});
    check(shelf.selected(deck) == 2 && selector.getText().contains("3"),
          "confirm bank after engine publication");
    auto &pad = control<juce::Component>(pads, "pad8");
    const juce::KeyPress menu{juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0};
    check(pad.keyPressed(menu) && !shelf.active(deck, 7), "open level without play or shift erase");
    auto &panel = control<juce::Component>(cabin, "sampler-level-panel");
    auto &level = control<juce::Slider>(panel, "sampler-level");
    check(panel.isVisible() && level.getValue() == 100., "saved level initially full");
    level.setValue(35, juce::sendNotificationSync);
    check(panel.keyPressed(juce::KeyPress{juce::KeyPress::escapeKey}) && !shelf.busy() &&
              !panel.isVisible() && shelf.state(deck, 7).level == 100,
          "escape cancels level preview");
    check(pad.keyPressed(menu), "reopen sample level");
    live.dispatch("b.pad8", 1.F);
    check(tick().engine.decks[1].sampleActive[7], "live sample underneath level editor");
    level.setValue(49, juce::sendNotificationSync);
    check(level.keyPressed(juce::KeyPress{juce::KeyPress::rightKey}) && level.getValue() == 50,
          "one percent per arrow step");
    check(level.keyPressed(juce::KeyPress{juce::KeyPress::returnKey}), "confirm level");
    pads.show(false, tick().engine.decks[1], {});
    check(shelf.state(deck, 7).level == 50 && shelf.state(deck, 7, 0).level == 100 &&
              shelf.active(deck, 7),
          "change one live sample without stopping it");
    check(panel.isVisible() && level.getValue() == 50, "editor stays open at the confirmed value");
    check(level.isHorizontal() && &level.getLookAndFeel() == &cabinStyle,
          "horizontal gain uses the cabin slider, independent of the platter pitch fader");
    capture(cabin, juce::File::getCurrentWorkingDirectory(), "sampler-level-cabin", 2);
    const auto old = shelf.state(deck, 7).revision;
    click(panel, "sampler-rename");
    renameSound(juce::String::fromUTF8("Muestra única"));
    const auto changed = tick();
    check(shelf.state(deck, 7).name == juce::String::fromUTF8("Muestra única") &&
              shelf.state(deck, 7).level == 50 && changed.engine.decks[1].sampleActive[7] &&
              !shelf.rename(deck, 7, 2, old, "stale"),
          "rename an active pad without touching its level or accepting a stale edit");
    live.dispatch("b.pad8", 0.F);
    tick();
    tick();
    check(!shelf.active(deck, 7), "release reaches audio while editor is open");
}

void samplerRecovery()
{
    constexpr auto deck = audio::Deck::a;
    Workspace workspace;
    const auto file = workspace.folder.getChildFile("sampler-test.json");
    const auto dbPath = workspace.path() / "sampler-v1.sqlite3";
    const audio::Track silence{48000., std::vector<float>(1024), std::vector<float>(1024)};
    {
        io::PadStore store(workspace.path());
        store.save(deck, 0, "Broken", silence, 3);
        store.save(deck, 1, "Good", silence, 3);
        store.level(deck, 1, 3, 70);
    }
    const auto exec = [&](const char *sql)
    { library::sql::execute(library::sql::open(dbPath).get(), sql); };
    exec("PRAGMA ignore_check_constraints=ON; UPDATE pads SET left=x'00' WHERE pad=0;"
         "CREATE TRIGGER reject_edit BEFORE INSERT ON pad_levels BEGIN SELECT RAISE(ABORT,'test'); "
         "END;");
    {
        audio::Engine disconnected;
        app::PadShelf closing(disconnected, file);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (closing.busy() && std::chrono::steady_clock::now() < deadline)
        {
            closing.poll();
            std::this_thread::yield();
        }
        check(closing.select(deck, 2), "start bank change before closing");
    }
    check(io::PadStore(workspace.path()).selected(deck) == 0,
          "closing before confirmation keeps last visible bank");
    audio::Engine engine;
    app::PadShelf shelf(engine, file);
    const auto settle = [&]
    {
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (shelf.busy() && std::chrono::steady_clock::now() < until)
        {
            shelf.poll();
            std::this_thread::yield();
        }
        check(!shelf.busy(), "offline sampler settles without callback");
    };
    settle();
    check(shelf.select(deck, 3), "select bank with one broken pad");
    settle();
    const auto old = shelf.state(deck, 1).revision;
    check(shelf.selected(deck) == 3 && shelf.state(deck, 0).unavailable && !shelf.clear(deck, 0) &&
              !shelf.mark(deck, 0, 0.) && shelf.state(deck, 1).name == "Good",
          "a corrupt pad never hides or replaces a sibling");
    check(shelf.commit(deck, 1, 3, old, 25), "attempt a write with a forced SQLite error");
    settle();
    check(shelf.error().isNotEmpty() && shelf.state(deck, 1).level == 70,
          "failed gain commit rolls back");
    exec("DROP TRIGGER reject_edit; UPDATE pads SET left=zeroblob(frames*4) WHERE pad=0;");
    check(shelf.retry(deck, 0), "explicit retry after repair");
    settle();
    check(!shelf.state(deck, 0).unavailable && shelf.state(deck, 0).name == "Broken",
          "recovered one pad");
    check(shelf.clear(deck, 1), "remove one pad");
    settle();
    check(!shelf.commit(deck, 1, 3, old, 15) && !shelf.state(deck, 1).used(),
          "stale editor cannot touch cleared pad");
    exec("CREATE TRIGGER reject_bank BEFORE INSERT ON selected_banks BEGIN SELECT "
         "RAISE(ABORT,'test'); END;");
    check(shelf.select(deck, 1), "attempt bank when preference fails");
    settle();
    check(shelf.selected(deck) == 3 && shelf.error().isNotEmpty() && shelf.state(deck, 0).used(),
          "failed bank switch preserves the previous bank");
}

void restoreSampler(Workspace &workspace)
{
    const auto settings = workspace.folder.getChildFile("simulated-output.json");
    {
        auto backend = phonesBackend();
        auto &hardware = backend->hw;
        app::Session session(std::move(backend), settings);
        app::LiveControls live(session);
        const auto tick = [&]()
        {
            return waitFor(
                &hardware, session,
                [&](const auto &v)
                {
                    live.update(v);
                    return !session.pads().busy() && !v.engine.decks[1].commandPending;
                },
                "sampler worker and engine acknowledge");
        };
        auto snapshot = tick();
        check(snapshot.engine.decks[1].state == audio::State::empty &&
                  !snapshot.engine.decks[1].sampleActive[7] &&
                  session.pads().state(audio::Deck::b, 7).used(),
              "restored before opening Compases without triggering a pad");
        live.dispatch("b.sampler", 1.F);
        live.dispatch("b.pad8", 1.F);
        const auto deck = audio::Deck::b;
        const auto revision = session.pads().state(deck, 7).revision;
        check(session.pads().active(deck, 7) && !session.pads().clear(deck, 7) &&
                  !session.pads().save(deck, 7, revision, "conflict",
                                       std::make_unique<audio::Track>()),
              "reject replacement or removal before the first audio callback");
        check(tick().engine.decks[1].sampleActive[7],
              "stored sample plays while held on empty deck");
        live.dispatch("b.pad8", 0.F);
        waitFor(
            &hardware, session, [](const auto &v) { return !v.engine.decks[1].sampleActive[7]; },
            "release stored sample");
        live.dispatch("b.shift", 1.F);
        live.dispatch("b.pad8", 1.F);
        live.dispatch("b.pad8", 0.F);
        live.dispatch("b.shift", 0.F);
        tick();
        check(!session.pads().state(audio::Deck::b, 7).used(),
              "Shift removes the assigned pad only");
        sampleLevelEditor(live, tick);
    }
    StudioFixture empty(workspace.path(), settings);
    waitFor(
        &empty.hardware, empty.session, [&](const auto &) { return !empty.session.pads().busy(); },
        "reopen sampler");
    check(!empty.session.pads().state(audio::Deck::b, 7, 0).used(),
          "pad remains removed after restart");
    check(empty.session.pads().selected(audio::Deck::b) == 2 &&
              empty.session.pads().state(audio::Deck::b, 7).level == 50 &&
              empty.session.pads().state(audio::Deck::b, 7).name ==
                  juce::String::fromUTF8("Muestra única") &&
              empty.session.pads().state(audio::Deck::b, 7, 2).used() &&
              !empty.session.snapshot().decks[1].sampleActive[7],
          "the same pad in bank three survives the bank-one removal without autoplay");
}

void editSequence(StudioFixture &f, ui::ClipPanel &panel)
{
    auto &studio = f.studio;
    const auto original = studio.project().sequence;
    const auto patterns = studio.project().others.size();
    auto &first = control<juce::Component>(panel, "clips-block-1");
    const juce::KeyPress back{juce::KeyPress::backspaceKey};
    const juce::KeyPress forward{juce::KeyPress::deleteKey};
    auto &second = control<juce::Component>(panel, "clips-block-2");
    check(second.keyPressed(back) && !studio.busy(), "unselected block ignores delete");
    for (int i = 0; i < 3; ++i)
    {
        click(panel, "clips-block-1");
        check(first.keyPressed(i == 0 ? back : forward), "remove selected sequence block");
        panel.update(f.settle());
        const auto &remaining = studio.project().sequence;
        check(remaining.size() == original.size() - static_cast<std::size_t>(i) - 1 &&
                  std::equal(remaining.begin(), remaining.end(), original.begin() + i + 1) &&
                  studio.project().others.size() == patterns,
              "keep remaining blocks and patterns");
    }
    check(first.keyPressed(back) && !studio.busy() && studio.project().sequence.size() == 1,
          "protect the final sequence block");
    for (int i = 0; i < 3; ++i)
    {
        studio.undo();
        panel.update(f.settle());
    }
    check(studio.project().sequence == original, "undo sequence removal");
}

void editBank(StudioFixture &f, ui::ClipPanel &panel)
{
    auto &studio = f.studio;
    auto &bank = control<juce::ListBox>(panel, "clips-bank");
    const auto original = studio.project().clips[1];
    bank.selectRow(1);
    check(bank.keyPressed(juce::KeyPress{juce::KeyPress::F2Key}), "rename selected take");
    renameSound(juce::String::fromUTF8("Toma única"));
    panel.update(f.settle());
    check(studio.project().clips[1].name == "Toma única" &&
              studio.project().clips[1].id == original.id && studio.wave(1),
          "rename keeps source");
    studio.undo();
    panel.update(f.settle());
    check(studio.project().clips[1].name == original.name, "undo rename");
    studio.redo();
    panel.update(f.settle());
    check(studio.project().clips[1].name == "Toma única", "redo rename");
}

void sendSequence(StudioFixture &fixture, ui::ClipPanel &panel)
{
    control<juce::ComboBox>(panel, "clips-scope").setSelectedId(2, juce::sendNotificationSync);
    click(panel, "clips-send-b");
    auto &dialog = form();
    auto &first = control<juce::ComboBox>(dialog, "clips-send-first");
    auto &last = control<juce::ComboBox>(dialog, "clips-send-last");
    check(first.getSelectedId() == 1 && last.getSelectedId() == 6,
          "suggest only the occupied portion of the sequence");
    last.setSelectedId(8, juce::sendNotificationSync);
    click(dialog, "clips-confirm");
    const auto view = fixture.settle();
    panel.update(view);
    const auto &deck = view.engine.decks[1];
    const auto &wave = view.tracks[1].waveform;
    check(deck.state == audio::State::paused && deck.positionSeconds == 0 && !deck.playRequested &&
              deck.durationSeconds == 16.0 && wave && wave->bpm == 120.0 &&
              wave->firstBeatFrame == 0,
          "eight bars including a silent tail arrive at B with the grid and no autoplay");
}
} // namespace

void checkStudio()
{
    liveTake(false);
    liveTake(true);
    testTakeLengths();
    Workspace workspace;
    {
        SilentFile input(workspace.folder, "studio-silence", 48000, 16);
        StudioFixture fixture(workspace.path(), preferences(workspace.folder));
        ui::ClipPanel panel(fixture.studio, fixture.session);
        panel.setSize(1280, 510);
        panel.update(fixture.settle());
        addSound(fixture, panel);
        addSilentSlice(fixture, panel, input.file);
        arrange(fixture, panel);
        internalPlay(fixture, panel, workspace.path());
        previewAndCancel(fixture, panel);
        sendToSampler(fixture, panel);
        sendSequence(fixture, panel);
        const auto target = workspace.path() / "resultado.wav";
        fixture.studio.exportWav(target, 1, 8, true);
        panel.update(fixture.settle());
        check(std::filesystem::file_size(target) == 56 + 768000 * 8,
              "32-bit float file has an exact silent tail");
        check(!fixture.studio.exporting(), "WAV job released");
        click(panel, "clips-block-1");
        control<juce::ComboBox>(panel, "clips-bar").setSelectedId(2, juce::sendNotificationSync);
        panel.update(fixture.settle());
        capture(panel, juce::File::getCurrentWorkingDirectory(), "studio-sequence");
        editSequence(fixture, panel);
        editBank(fixture, panel);
        std::cout << "PASS: create, capture paused deck, select, repeat, edit PFL, cancel, 16 s "
                     "paused deck and WAV"
                  << std::endl;
    }
    restoreSampler(workspace);
    samplerRecovery();
    StudioFixture reopened(workspace.path());
    const auto &project = reopened.studio.project();
    check(project.clips.size() == 2 && project.clips[1].name == "Toma única" &&
              project.sequence.size() == 4 && reopened.studio.wave(0) && reopened.studio.wave(1) &&
              clips::pattern(project, project.sequence[0]).bars == 2 &&
              !clips::pattern(project, project.sequence[0]).muted[0] &&
              clips::pattern(project, project.sequence[3]).muted[0],
          "reopen restores linked blocks, the independent variation and the sound bank");
    const auto view = reopened.settle();
    check(view.engine.decks[0].state == audio::State::empty &&
              view.engine.decks[1].state == audio::State::empty,
          "reopen the project without starting or replacing a deck");
}
