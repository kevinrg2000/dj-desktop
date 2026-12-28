#include "BrowserMenuFixture.h"
#include "app/OutputPreferences.h"
#include "ui/MixerView.h"

namespace
{
using namespace dj;
using audio::CrossfaderCurve;
using fixture::check;

struct CurveFiles
{
    juce::File root =
        juce::File::getCurrentWorkingDirectory().getNonexistentChildFile("curve-check", {});
    ~CurveFiles() { root.deleteRecursively(); }
};

void exerciseCurve(const juce::File &file)
{
    auto backend = std::make_unique<audio::test::TestBackend>();
    const auto &hardware = backend->hw;
    app::Session session(std::move(backend), file);
    app::LiveControls live(session);
    ui::MixerView mixer(live);
    mixer.setSize(300, 360);
    mixer.setVisible(true);
    const auto tick = [&]
    {
        fixture::renderSilentBlock(hardware);
        const auto view = session.poll();
        live.update(view);
        mixer.show(view.engine);
        return view.engine;
    };
    session.setCrossfader(.25F);
    const auto before = tick();
    auto *slider = mixer.findChildWithID("crossfader");
    check(slider && slider->getTitle().contains("Lineal") && before.crossfader == .25F,
          "initial crossfader position");
#if JUCE_MAC
    const auto now = juce::Time::getCurrentTime();
    const juce::Point<float> pos{3.F, 5.F};
    const juce::MouseEvent down{juce::Desktop::getInstance().getMainMouseSource(),
                                pos,
                                juce::ModifierKeys{juce::ModifierKeys::rightButtonModifier},
                                0.F,
                                0.F,
                                0.F,
                                0.F,
                                0.F,
                                slider,
                                slider,
                                now,
                                pos,
                                now,
                                1,
                                false};
    slider->mouseDown(down);
    slider->mouseDrag(down);
    slider->mouseUp(down);
    auto *popup = juce::Component::getCurrentlyModalComponent();
    check(popup != nullptr, "secondary click opens curve menu");
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("curve-screens");
    check(folder.createDirectory().wasOk(), "curve screenshots folder");
    fixture::capture(*popup, folder, "curvas");
    fixture::useTrackMenu(false);
    const auto canceled = tick();
    check(canceled.crossfader == before.crossfader &&
              canceled.crossfaderCurve == CrossfaderCurve::linear,
          "secondary click and Escape leave gain unchanged");
    check(slider->keyPressed({juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0}),
          "open curve menu with keyboard");
    fixture::useTrackMenu(true, false, 2);
#else
    live.setCrossfaderCurve(CrossfaderCurve::power);
#endif
    check(slider->getTitle().contains("Lineal"), "curve waits for the audio snapshot");
    const auto next = tick();
    check(next.crossfader == before.crossfader && next.crossfaderCurve == CrossfaderCurve::power &&
              slider->getTitle().contains("Potencia constante"),
          "curve change leaves handle alone");
    check(slider->getDescription().contains("máster"),
          "higher gain disclosed to assistive devices");
    live.setCrossfaderCurve(CrossfaderCurve::cut);
    check(tick().crossfaderCurve == CrossfaderCurve::cut, "cut curve accepted");
}
} // namespace

void checkCurves()
{
    CurveFiles files;
    check(files.root.createDirectory().wasOk(), "create curve folder");
    const auto file = files.root.getChildFile("output-v1.json");
    const app::OutputPreferences prefs(file);
    exerciseCurve(file);
    check(prefs.curve() == CrossfaderCurve::cut, "persist chosen crossfader curve");
    auto backend = std::make_unique<audio::test::TestBackend>();
    const auto &hardware = backend->hw;
    app::Session restored(std::move(backend), file);
    fixture::renderSilentBlock(hardware);
    check(restored.poll().engine.crossfaderCurve == CrossfaderCurve::cut, "restore at startup");
    const auto curve = files.root.getChildFile("crossfader-v1.txt");
    check(curve.replaceWithText("invalid") && prefs.curve() == CrossfaderCurve::linear,
          "invalid curve uses safe default");
    check(curve.deleteFile() && curve.createDirectory().wasOk() &&
              !prefs.saveCurve(CrossfaderCurve::power),
          "directory cannot be overwritten");
    restored.setCrossfaderCurve(CrossfaderCurve::power);
    fixture::renderSilentBlock(hardware);
    const auto failed = restored.poll();
    check(failed.engine.crossfaderCurve == CrossfaderCurve::power &&
              failed.warning.contains("solo en esta sesión"),
          "inform when persistence fails");
    std::cout << "PASS: crossfader menu, confirmation, persistence and corrupt settings\n";
}
