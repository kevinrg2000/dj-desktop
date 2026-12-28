#include "SilentCabin.h"
#include "app/Text.h"
#include "infrastructure/MasterWriter.h"
#include "infrastructure/WavReader.h"
#include "ui/Cabin.h"

namespace
{
using namespace dj;
using namespace dj::fixture;
using recording::Stage;
namespace fs = std::filesystem;
struct Workspace
{
    juce::File folder =
        juce::File::getCurrentWorkingDirectory().getNonexistentChildFile(tr("Ensayo máster"), "");
    Workspace() { check(folder.createDirectory().wasOk(), "create recording folder"); }
    ~Workspace() { folder.deleteRecursively(); }
    auto path() const -> fs::path
    {
#if JUCE_WINDOWS
        return folder.getFullPathName().toWideCharPointer();
#else
        return folder.getFullPathName().toRawUTF8();
#endif
    }
};
auto button(juce::Component &parent, const char *id) -> juce::Button &
{
    auto *item = dynamic_cast<juce::Button *>(parent.findChildWithID(id));
    check(item && item->getTitle().isNotEmpty(), id);
    return *item;
}
void click(juce::Component &parent, const char *id)
{
    auto &item = button(parent, id);
    check(item.isVisible() && item.isEnabled() && item.onClick && !item.getBounds().isEmpty(), id);
    item.onClick();
}
void snapshot(juce::Component &component, const juce::String &name)
{
    const auto dir = juce::File::getCurrentWorkingDirectory().getChildFile("clip-screens");
    check(dir.createDirectory().wasOk(), "screenshots");
    capture(component, dir, "master-" + name);
}
void until(const auto &ready, const char *reason)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(8);
    do
    {
        juce::Timer::callPendingTimersSynchronously();
        if (ready())
            return;
        std::this_thread::yield();
    } while (std::chrono::steady_clock::now() < deadline);
    throw std::runtime_error(reason);
}
void testCabin(const Workspace &space)
{
    auto device = std::make_unique<audio::test::TestBackend>();
    const auto &hw = device->hw;
    app::Session session(std::move(device));
    ui::Cabin cabin(session, false, space.path() / "catalog.sqlite");
    cabin.setSize(1280, 800);
    auto &run = session.recording();
    auto &toggle = button(cabin, "recording-toggle");
    click(cabin, "recording-toggle");
    auto *panel = dynamic_cast<ui::MasterPanel *>(cabin.findChildWithID("recording-panel"));
    check(panel && panel->isVisible(), "open recording");
    auto &start = button(*panel, "recording-start");
    check(!start.isEnabled(), "requires explicit folder");
    for (int width : {960, 1280, 1920})
    {
        cabin.setSize(width, width == 960 ? 660 : width == 1280 ? 800 : 1080);
        for (auto *child : panel->getChildren())
            if (child->isVisible())
                check(panel->getLocalBounds().contains(child->getBounds()),
                      "controls within panel");
        check(!toggle.getBounds().intersects(button(cabin, "clips-toggle").getBounds()),
              "separate controls");
        snapshot(cabin, "ready-" + juce::String(width));
    }
    cabin.setSize(1280, 800);
    panel->selectFolder(space.folder);
    until([&] { return start.isEnabled(); }, "explicit folder ready");
    click(*panel, "recording-start");
    click(*panel, "recording-stop");
    until([&] { return !run.busy() && start.isEnabled(); }, "retry after cancelled start");
    const auto *preview =
        dynamic_cast<juce::Label *>(panel->findChildWithID("recording-session-name"));
    check(preview && preview->getText().contains("-0001.wav"), "first filename preview");
    const auto planned = preview->getText();
    click(*panel, "recording-start");
    until([&] { return run.result().stage == Stage::starting; }, "arm master via UI");
    for (int i = 0; i < 375; ++i)
        renderSilentBlock(hw);
    until([&] { return toggle.getButtonText().contains("00:00:01"); },
          "UI clock from 48000 frames");
    check(!button(*panel, "recording-folder").isEnabled(), "cannot retarget running take");
    snapshot(cabin, "active");
    click(*panel, "recording-collapse");
    check(!panel->isVisible() && run.busy(), "fold keeps recording");
    snapshot(cabin, "folded");
    click(cabin, "clips-toggle");
    renderSilentBlock(hw);
    click(cabin, "recording-toggle");
    check(panel->isVisible() && run.busy(), "return from Compases");
    click(*panel, "recording-stop");
    renderSilentBlock(hw);
    until([&] { return !run.busy() && run.result().stage == Stage::saved; },
          "publication via panel");
    check(run.result().frames == 48128 && run.result().published.size() == 1,
          "stop on whole block");
    const auto wave = run.result().published.front();
    check(planned.contains(juce::String(wave.filename().string())), "preview agrees with output");
    check(fs::file_size(wave) == 56 + 48128 * 8, "published file length");
    snapshot(cabin, "saved");
    click(*panel, "recording-reset");
    until([&] { return start.isEnabled(); }, "new recording");
    check(run.result().stage == Stage::idle && fs::exists(wave),
          "no automatic restart or deletion");
    click(*panel, "recording-collapse");
    check(button(cabin, "clips-toggle").getToggleState() &&
              button(cabin, "clips-toggle").getButtonText() == tr("Compases"),
          "return to clip editor");
}
void testRecovery(const Workspace &space)
{
    const auto folder = space.path();
    io::MasterWriter interrupted(folder, 48000);
    std::array<float, 512> silence{};
    interrupted.append(silence, silence);
    interrupted.checkpoint();
    interrupted.abort();
    auto backend = std::make_unique<audio::test::TestBackend>();
    backend->hw.refuseOpen = true;
    app::Session session(std::move(backend));
    app::MasterStudio model(session);
    ui::MasterPanel panel(model);
    panel.setSize(960, 420);
    const auto settle = [&]
    {
        until(
            [&]
            {
                model.update();
                return !model.busy();
            },
            "offline recovery scan");
        panel.update();
    };
    model.selectFolder(space.folder.getChildFile("missing"));
    settle();
    check(!model.canStart() && !model.freeBytes() && model.notice().isNotEmpty(), "absent folder");
    model.selectFolder(space.folder);
    settle();
    check(!model.canStart() && model.recoveries().size() == 1, "recovery independent of route");
    const auto choice = model.recoveries().front();
    auto *table = dynamic_cast<juce::TableListBox *>(panel.findChildWithID("recording-parts"));
    check(table && table->getNumRows() == 1, "recovery row");
    table->selectRow(0);
    panel.update();
    check(button(panel, "recording-recover").isEnabled(), "select recovery without output");
    check(!button(panel, "recording-recover")
                  .getBounds()
                  .intersects(button(panel, "recording-start").getBounds()) ||
              !button(panel, "recording-start").isVisible(),
          "recovery does not hide start");
    snapshot(panel, "recovery");
    auto stale = choice;
    ++stale.frames;
    model.recover(stale);
    check(!model.busy(), "reject stale selection");
    model.recover(choice);
    settle();
    const auto recovered = folder / choice.label.toStdString();
    const auto decoded = io::readWav(recovered, [] { return false; });
    check(decoded.track && decoded.track->left.size() == 512 && fs::exists(choice.journal),
          "copy confirmed prefix");
    model.selectFolder(space.folder);
    settle();
    check(model.recoveries().empty() && fs::file_size(recovered) == 56 + 512 * 8, "no duplicate");
    check(fs::remove(recovered), "clear test copy");
    io::MasterWriter second(folder, 44100);
    second.append(silence, silence);
    second.checkpoint();
    second.abort();
    model.selectFolder(space.folder);
    settle();
    check(model.recoveries().size() == 2 && table->getSelectedRow() < 0,
          "require explicit choice across past takes");
    model.recover(choice);
    settle();
    check(model.recoveries().size() == 1 && model.recoveries().front() != choice,
          "keep other recovery after copy");
}
void checkMode(int mode, const fs::path &folder)
{

    {
        auto backend = std::make_unique<audio::test::TestBackend>();
        const auto &hw = backend->hw;
        app::Session session(std::move(backend));
        auto &run = session.recording();
        check(run.begin(folder), "start");
        check(run.result().rate == 48000, "original rate before first block");
        if (mode > 0)
        {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            do
            {
                auto view = session.poll();
                check(view.engine.connected && std::chrono::steady_clock::now() < deadline,
                      "prepare before deadline");
                std::this_thread::yield();
            } while (run.result().stage == Stage::opening);
            check(run.result().stage == Stage::starting && !run.result().id.empty(), "starting id");
        }
        if (mode > 1)
        {
            for (int i = 0; i < 43; i++)
                renderSilentBlock(hw);
            check(session.poll().engine.clockFrames == 43 * 128, "session clock");
            check(run.result().frames == 43 * 128 && run.result().stage == Stage::recording,
                  "progress");
            if (mode == 3)
                run.stop();
        }
        // No callback after this point, including on exit with a full writer backlog.
    }
    const auto count = std::distance(fs::directory_iterator(folder), fs::directory_iterator{});
    check(count == (mode > 1 ? 1 : 0), "nothing left pending");
    if (mode > 1)
    {
        const auto file = fs::directory_iterator(folder)->path();
        check(file.extension() == ".wav", "publication");
        const auto decoded = io::readWav(file, [] { return false; });
        check(decoded.track && decoded.track->left.size() == 43 * 128 &&
                  decoded.track->sampleRateHz == 48000,
              "complete take");
        check(fs::remove(file), "remove fixture");
    }
}

} // namespace
void checkMaster()
{
    Workspace manual, offline, shutdown;
    testCabin(manual);
    testRecovery(offline);
    for (int mode = 0; mode < 4; ++mode)
        checkMode(mode, shutdown.path());
    std::cout << "PASS: master panel, background recording, recovery without output, shutdown in "
                 "four stages"
              << std::endl;
}
