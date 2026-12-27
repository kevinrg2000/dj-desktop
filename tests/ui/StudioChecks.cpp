#include "SilentCabin.h"

#include "app/ClipStudio.h"
#include "app/OutputPreferences.h"
#include "audio/devices/StereoOutput.h"
#include "features/clips/ClipPanel.h"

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
    click(panel, "clips-paint");
    panel.update(fixture.settle());
    check(control<ui::ClipTimeline>(panel, "clips-timeline").visibleBar() == 1,
          "Pintar opens a single bar");
    capture(panel, juce::File::getCurrentWorkingDirectory(), "studio-pattern");
    click(panel, "clips-select");
    panel.setVisible(true);
    panel.setVisible(false);
    panel.update(fixture.settle());
    check(!studio.previewing(), "hide editor stops PFL");

    panel.update(fixture.settle());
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
        previewAndCancel(fixture, panel);
        sendSequence(fixture, panel);
        const auto target = workspace.path() / "resultado.wav";
        fixture.studio.exportWav(target, 1, 8, true);
        panel.update(fixture.settle());
        check(std::filesystem::file_size(target) == 56 + 768000 * 8,
              "32-bit float file has an exact silent tail");
        check(!fixture.studio.exporting(), "WAV job released");
        click(panel, "clips-block-1");
        click(panel, "clips-paint");
        panel.update(fixture.settle());
        capture(panel, juce::File::getCurrentWorkingDirectory(), "studio-sequence");
        std::cout << "PASS: create, capture paused deck, select, repeat, edit PFL, cancel, 16 s "
                     "paused deck and WAV"
                  << std::endl;
    }
    StudioFixture reopened(workspace.path());
    const auto &project = reopened.studio.project();
    check(project.clips.size() == 2 && project.sequence.size() == 4 && reopened.studio.wave(0) &&
              reopened.studio.wave(1) && clips::pattern(project, project.sequence[0]).bars == 2 &&
              !clips::pattern(project, project.sequence[0]).muted[0] &&
              clips::pattern(project, project.sequence[3]).muted[0],
          "reopen restores linked blocks, the independent variation and the sound bank");
    const auto view = reopened.settle();
    check(view.engine.decks[0].state == audio::State::empty &&
              view.engine.decks[1].state == audio::State::empty,
          "reopen the project without starting or replacing a deck");
}
