#include "SilentCabin.h"
#include "features/waveform/Waveform.h"
#include "ui/Cabin.h"

#include <cmath>

namespace
{
using namespace dj;
using namespace dj::fixture;
using audio::Deck;
using audio::State;

struct GestureWorkspace
{
    juce::File path =
        juce::File::getCurrentWorkingDirectory().getNonexistentChildFile("cabin-gestures", "");

    GestureWorkspace() { check(path.createDirectory().wasOk(), "create cabin gesture workspace"); }
    ~GestureWorkspace() { path.deleteRecursively(); }
};

template <typename Control>
auto childOfType(juce::Component &parent, int focusOrder = 0) -> Control &
{
    for (auto *child : parent.getChildren())
        if (focusOrder == 0 || child->getExplicitFocusOrder() == focusOrder)
            if (auto *control = dynamic_cast<Control *>(child))
                return *control;
    throw std::runtime_error("missing cabin gesture control");
}

auto findControl(juce::Component &component, const char *id) -> juce::Component *
{
    if (component.getComponentID() == id)
        return &component;
    for (auto *child : component.getChildren())
        if (auto *found = findControl(*child, id))
            return found;
    return nullptr;
}

template <typename Control = juce::Component>
auto control(juce::Component &component, const char *id) -> Control &
{
    auto *item = dynamic_cast<Control *>(findControl(component, id));
    check(item != nullptr, id);
    return *item;
}

void click(juce::Component &parent, const char *id)
{
    auto &button = control<juce::Button>(parent, id);
    check(button.isEnabled() && button.isVisible() && button.onClick, id);
    button.onClick();
}

struct Rig
{
    std::unique_ptr<audio::test::TestBackend> backend =
        std::make_unique<audio::test::TestBackend>();
    const audio::test::Hardware &hw = backend->hw;
    app::Session session{std::move(backend)};
    ui::Cabin cabin;
    ui::DeckView &deckA = childOfType<ui::DeckView>(cabin, 4);
    juce::Slider &overview = childOfType<ui::WaveOverview>(deckA);
    juce::Slider &detail = control<juce::Slider>(cabin, "wave-detail-a");

    explicit Rig(const juce::File &directory)
        : cabin(session, false,
                std::filesystem::path{
                    directory.getChildFile("catalog.sqlite").getFullPathName().toStdString()})
    {
        cabin.setSize(1280, 800);
    }

    void load(const juce::File &file, bool refresh)
    {
        const auto generation = session.load(Deck::a, file);
        check(generation != 0, "load gesture fixture");
        waitFor(
            &hw, session,
            [&](const auto &view)
            {
                if (refresh)
                    juce::Timer::callPendingTimersSynchronously();
                const auto &deck = view.engine.decks[0];
                return deck.loadGeneration == generation && deck.state == State::ready &&
                       (!refresh || (overview.isEnabled() && detail.isEnabled() &&
                                     overview.getValue() == 0.0 && detail.getValue() == 0.0));
            },
            "gesture fixture ready");
    }

    auto snapshot() const -> audio::DeckSnapshot { return session.snapshot().decks[0]; }

    void render() { renderSilentBlock(hw); }

    void position(double seconds)
    {
        session.seek(Deck::a, seconds);
        waitFor(
            &hw, session,
            [&](const auto &view)
            {
                juce::Timer::callPendingTimersSynchronously();
                return view.engine.decks[0].positionSeconds == seconds &&
                       overview.getValue() == seconds && detail.getValue() == seconds;
            },
            "both waveform controls show confirmed position");
    }
};

void checkDeckGroups(ui::DeckView &deck, bool left)
{
    const auto &jog = control(deck, "jog");
    const auto &pitch = control<juce::Slider>(deck, "pitch");
    const auto &pad = control(deck, "pad1");
    check(jog.getWidth() == jog.getHeight() && jog.getWidth() >= 130 && pitch.isVertical() &&
              pad.getHeight() >= 24,
          "large jog, vertical pitch and usable pads");
    check(left ? pitch.getX() < jog.getX() && jog.getRight() <= pad.getX()
               : pad.getRight() <= jog.getX() && jog.getRight() <= pitch.getX(),
          "pitch faces outwards and pads face the mixer");
    const auto &scratch = control(deck, "scratch");
    const auto &start = control(deck, "start");
    const auto &cue = control(deck, "cue");
    const auto &loop = control(deck, "loop");
    const auto &mode = control(deck, "mode");
    const auto &shortcuts = control<juce::Button>(deck, "pad-shortcuts");
    const auto &range = control(deck, "range");
    const auto &tap = control(deck, "tap");
    const auto &key = control(deck, "keyLock");
    check(scratch.getBottom() <= jog.getY() && start.getY() == scratch.getY() &&
              start.getX() >= scratch.getRight() && cue.getY() >= jog.getBottom(),
          "scratch and start sit above the jog and transport below");
    check(range.getX() == pitch.getX() && tap.getX() == pitch.getX() &&
              key.getX() == pitch.getX() && range.getY() >= pitch.getBottom() &&
              tap.getY() >= range.getBottom() && key.getY() >= tap.getBottom(),
          "range, Tap and Key sit in the tempo group");
    check(control(deck, "half").getY() == loop.getY() &&
              control(deck, "double").getY() == loop.getY() && mode.getY() >= loop.getBottom() &&
              pad.getY() >= mode.getBottom() && control(deck, "pad5").getY() >= pad.getBottom(),
          "loop and pads are separate groups");
    check(pitch.getExplicitFocusOrder() < scratch.getExplicitFocusOrder() &&
              cue.getExplicitFocusOrder() < loop.getExplicitFocusOrder() &&
              loop.getExplicitFocusOrder() < shortcuts.getExplicitFocusOrder() &&
              shortcuts.getExplicitFocusOrder() < mode.getExplicitFocusOrder() &&
              mode.getExplicitFocusOrder() < pad.getExplicitFocusOrder(),
          "keyboard traversal follows control groups");
    check(shortcuts.getBottom() <= mode.getY() && !shortcuts.getTitle().isEmpty() &&
              shortcuts.getWantsKeyboardFocus() && shortcuts.isEnabled(),
          "Atajos fits beside the Pads heading and remains reachable with an empty deck");
}

void checkLayout(Rig &rig)
{
    struct Size
    {
        int width, height, rows;
    };
    auto &cabin = rig.cabin;
    auto &deckB = childOfType<ui::DeckView>(cabin, 6);
    auto &browser = childOfType<ui::TrackBrowser>(cabin);
    auto &waves = childOfType<ui::WaveDisplay>(cabin);
    auto &results = control<juce::TableListBox>(browser, "library-results");
    auto &search = control<juce::TextEditor>(browser, "library-search");
    search.setText("consulta de prueba", false);

    for (const auto size : {Size{960, 660, 4}, Size{1280, 800, 5}, Size{1920, 1080, 8}})
    {
        cabin.setSize(size.width, size.height);
        check(rig.deckA.isVisible() && deckB.isVisible() && browser.isVisible() &&
                  waves.isVisible() && results.getNumRowsOnScreen() >= size.rows &&
                  rig.deckA.getBottom() <= browser.getY(),
              "cabin and complete dock rows fit each reference size");
        for (auto *deck : {&rig.deckA, &deckB})
            checkDeckGroups(*deck, deck == &rig.deckA);

        click(cabin, "clips-toggle");
        check(!rig.deckA.isVisible() && !deckB.isVisible() && browser.isVisible() &&
                  waves.isVisible() && control(cabin, "clips-timeline").isVisible(),
              "Compases replaces the decks while keeping waves and dock");
        auto &editor = childOfType<ui::ClipPanel>(cabin);
        click(browser, "library-toggle");
        check(browser.expanded() && !editor.isVisible(), "expanded browser hides the clip editor");
        click(cabin, "clips-toggle");
        check(!browser.expanded() && editor.isVisible() && !rig.deckA.isVisible(),
              "Compases tab restores hidden montage from expanded library");
        click(cabin, "cabin-tab");
        check(rig.deckA.isVisible() && deckB.isVisible() && !browser.expanded() &&
                  search.getText() == "consulta de prueba",
              "Cabina restores decks and preserves library search");
    }
    click(browser, "library-toggle");
    check(browser.expanded() && !rig.deckA.isVisible() && waves.isVisible(),
          "library expands while waves stay visible");
    click(cabin, "cabin-tab");
    check(!browser.expanded() && rig.deckA.isVisible() && search.getText() == "consulta de prueba",
          "return from expanded library preserves the query");
    cabin.setSize(1280, 800);
}

void checkWaveGeneration(Rig &rig, juce::Slider &wave, const juce::File &replacement)
{
    rig.position(20.0);
    const Drag drag{wave};
    wave.mouseDown(drag.event(0.0F, true));
    wave.mouseDrag(drag.event(-45.0F, true));
    rig.render();
    check(rig.snapshot().positionSeconds == 20.0, "wave drag previews before release");
    rig.load(replacement, false);
    wave.mouseUp(drag.event(-45.0F, false));
    check(static_cast<juce::Component &>(wave).keyPressed(juce::KeyPress{juce::KeyPress::rightKey}),
          "wave consumes arrows");
    rig.render();
    check(rig.snapshot().positionSeconds == 0.0,
          "stale wave drag and stale key cannot seek replacement");
}

void checkWaveScale(Rig &rig)
{
    auto &zoom = control<juce::ComboBox>(rig.cabin, "wave-zoom");
    check(zoom.getSelectedId() == 8 && zoom.getText().endsWith("Auto") &&
              zoom.getDescription().contains(juce::String::fromUTF8("automática por pista")),
          "wave scale defaults to eight seconds and automatic height");
    rig.position(20.0);
    for (int percent : {50, 75, 100, 150, 200})
    {
        zoom.setSelectedId(percent, juce::sendNotificationSync);
        for (int seconds : {1, 2, 4, 8, 16, 32})
        {
            zoom.setSelectedId(seconds, juce::sendNotificationSync);
            check(zoom.getSelectedId() == seconds &&
                      zoom.getText() == juce::String(seconds) + juce::String::fromUTF8(" s · ") +
                                            juce::String(percent) + " %",
                  "the height and time controls are independent");
            rig.render();
            check(rig.snapshot().positionSeconds == 20.0 && !rig.snapshot().playRequested,
                  "scale cannot move or play a paused deck");
        }
    }
    for (const auto key : {juce::KeyPress::downKey, juce::KeyPress::rightKey})
    {
        check(static_cast<juce::Component &>(zoom).keyPressed(juce::KeyPress{key}),
              "time zoom consumes keys at the upper bound");
        check(zoom.getSelectedId() == 32 && zoom.getText().contains("200 %"),
              "stepping beyond 32 seconds never selects a height");
    }
    zoom.setSelectedId(8, juce::sendNotificationSync);
    const Drag drag{rig.detail};
    rig.detail.mouseDown(drag.event(0.F, true));
    rig.detail.mouseDrag(drag.event(-45.F, true));
    zoom.setSelectedId(2, juce::sendNotificationSync);
    rig.detail.mouseUp(drag.event(-45.F, false));
    rig.render();
    check(rig.snapshot().positionSeconds == 20., "changing time cancels stale drag distance");
    check(static_cast<juce::Component &>(zoom).keyPressed(juce::KeyPress{juce::KeyPress::upKey}),
          "wave selector processes arrow keys");
    check(zoom.getSelectedId() == 1, "keyboard moves to the one-second window");
    zoom.onChange();
    check(zoom.getText().contains("200 %"), "keyboard retains height");
    zoom.setSelectedId(209, juce::sendNotificationSync);
    check(zoom.getSelectedId() == 1 && zoom.getText().endsWith("Auto"),
          "restoring automatic height preserves the selected timescale");
    zoom.setSelectedId(100, juce::sendNotificationSync);
    check(zoom.getText().endsWith("100 %"), "manual unity scale is still available");
}

void checkWaveZoom(Rig &rig)
{
    auto &zoom = control<juce::ComboBox>(rig.cabin, "wave-zoom");
    constexpr float kDistance{48.0F};
    const auto dragAtZoom = [&](int seconds)
    {
        zoom.setSelectedId(seconds, juce::sendNotificationSync);
        rig.position(20.0);
        const Drag drag{rig.detail};
        rig.detail.mouseDown(drag.event(0.0F, true));
        rig.detail.mouseDrag(drag.event(-kDistance, true));
        rig.detail.mouseUp(drag.event(-kDistance, false));
        rig.render();
        const auto delta = rig.snapshot().positionSeconds - 20.0;
        const auto expected = static_cast<double>(kDistance) * seconds / rig.detail.getWidth();
        check(std::abs(delta - expected) < 0.001, "wave drag uses selected zoom");
    };
    for (int seconds : {1, 2, 4, 8, 16, 32})
        dragAtZoom(seconds);

    rig.position(20.0);
    const Drag drag{rig.overview};
    rig.overview.mouseDown(drag.event(0.0F, true));
    rig.overview.mouseDrag(drag.event(45.0F, true));
    const auto target = rig.overview.getValue();
    rig.overview.mouseUp(drag.event(45.0F, false));
    rig.render();
    check(target > 20.0 && std::abs(rig.snapshot().positionSeconds - target) < 0.001,
          "current overview drag seeks to its preview");
    rig.position(20.0);
    check(static_cast<juce::Component &>(rig.overview)
              .keyPressed(juce::KeyPress{juce::KeyPress::rightKey}),
          "overview right arrow");
    rig.render();
    check(rig.snapshot().positionSeconds == 21.0, "overview arrow seeks by one second");
}

void checkScratch(Rig &rig)
{
    rig.position(18.0);
    auto &scratch = control<juce::Button>(rig.deckA, "scratch");
    auto &jog = control(rig.deckA, "jog");
    scratch.triggerClick();
    waitFor(
        &rig.hw, rig.session,
        [&](const auto &)
        {
            juce::Timer::callPendingTimersSynchronously();
            return scratch.getToggleState();
        },
        "Scratch reflects active mode");
    rig.session.play(Deck::a);
    rig.render();
    check(rig.snapshot().state == State::playing, "play before Scratch touch");

    const Drag drag{jog};
    jog.mouseDown(drag.event(0.0F, true));
    rig.render();
    const auto held = rig.snapshot().positionSeconds;
    check(rig.snapshot().state == State::paused, "Scratch touch holds playback");
    jog.mouseDrag(drag.event(36.0F, true));
    rig.render();
    check(rig.snapshot().state == State::paused && rig.snapshot().positionSeconds > held,
          "held platter moves position with the pointer");
    jog.mouseUp(drag.event(36.0F, false));
    rig.render();
    check(rig.snapshot().state == State::playing, "Scratch release resumes previous playback");

    jog.mouseDown(drag.event(0.0F, true));
    rig.render();
    jog.focusLost(juce::Component::focusChangedDirectly);
    jog.mouseUp(drag.event(0.0F, false));
    rig.render();
    check(rig.snapshot().state == State::paused, "lost focus cancels Scratch resume");

    const auto before = rig.snapshot().positionSeconds;
    check(jog.keyPressed(juce::KeyPress{juce::KeyPress::rightKey}), "paused jog keyboard");
    rig.render();
    check(rig.snapshot().state == State::paused && rig.snapshot().positionSeconds > before,
          "paused jog key moves position without starting playback");
}

void checkReverseAndRange(Rig &rig)
{
    auto &shift = control(rig.deckA, "shift");
    rig.position(6.);
    check(shift.keyPressed(juce::KeyPress{juce::KeyPress::spaceKey}), "manual loop Shift");
    click(rig.deckA, "half");
    rig.position(8.);
    click(rig.deckA, "double");
    shift.focusLost(juce::Component::focusChangedDirectly);
    rig.render();
    click(rig.deckA, "loop");
    rig.render();
    rig.position(10.);
    auto &range = control<juce::Button>(rig.deckA, "range");
    for (const auto *expected : {"16%", "50%", "8%"})
    {
        click(rig.deckA, "range");
        waitFor(
            &rig.hw, rig.session,
            [&](const auto &)
            {
                juce::Timer::callPendingTimersSynchronously();
                return range.getButtonText().endsWith(expected);
            },
            "range button cycles independently");
    }

    rig.session.play(Deck::a);
    rig.render();
    auto &plus = control(rig.deckA, "bendPlus");
    const Drag clickPlus{plus};
    const auto blockSpeed = [&]
    {
        rig.render();
        rig.render();
        const auto start = rig.snapshot().positionSeconds;
        rig.render();
        return (rig.snapshot().positionSeconds - start) * 48000. / 128.;
    };
    const auto base = blockSpeed();
    plus.mouseDown(clickPlus.event(0.F, true));
    check(blockSpeed() > base, "holding plus advances the output cursor faster");
    plus.focusLost(juce::Component::focusChangedDirectly);
    check(std::abs(blockSpeed() - base) < 1.e-6, "losing focus on plus restores tempo");
    plus.mouseUp(clickPlus.event(0.F, false));
    auto &minus = control(rig.deckA, "bendMinus");
    check(shift.keyPressed(juce::KeyPress{juce::KeyPress::spaceKey}), "hold Shift in the cabin");
    const Drag clickMinus{minus};
    minus.mouseDown(clickMinus.event(0.F, true));
    rig.render();
    check(rig.snapshot().reversing, "Shift and the minus button reverse the deck");
    plus.mouseDown(clickPlus.event(0.F, true));
    click(rig.deckA, "loop");
    rig.render();
    const auto recalled = rig.snapshot();
    check(recalled.reversing && recalled.positionSeconds > 7.98 && recalled.positionSeconds < 8.,
          "reverse with plus recalls the loop from its upper boundary");
    check(blockSpeed() < -base, "plus accelerates backwards with Shift still held");
    plus.mouseUp(clickPlus.event(0.F, false));
    check(std::abs(blockSpeed() + base) < 1.e-6, "letting go of plus keeps reverse");
    shift.focusLost(juce::Component::focusChangedDirectly);
    rig.render();
    const auto held = rig.snapshot();
    check(held.reversing, "Shift released before holding minus ends");
    minus.focusLost(juce::Component::focusChangedDirectly);
    minus.mouseUp(clickMinus.event(0.F, false));
    rig.render();
    const auto forward = rig.snapshot();
    check(!forward.reversing && forward.positionSeconds > held.positionSeconds &&
              range.getButtonText().endsWith("8%"),
          "losing focus on minus resumes forward playback at the selected range");
}

auto waveformData(double bpm = 120.) -> app::RenderedMix
{
    auto track = std::make_unique<audio::Track>();
    track->sampleRateHz = 48000.;
    track->left.resize(48000 * 12);
    track->right.resize(track->left.size());
    // Filtered, non-musical test noise with independent channel polarity.
    std::uint32_t sequence = 17;
    float filtered{};
    for (std::size_t i = 0; i < track->left.size(); ++i)
    {
        sequence = sequence * 1664525U + 1013904223U;
        const auto sample = static_cast<float>(sequence >> 8U) / 8388608.F - 1.F;
        const auto section = (i / 24000) % 3;
        const auto coefficient = section == 0 ? .012F : section == 1 ? .16F : .98F;
        filtered += coefficient * (sample - filtered);
        const auto gain = section == 0 ? 3.F : section == 1 ? .95F : .48F;
        track->left[i] = std::clamp(filtered * gain, -.95F, .95F);
        track->right[i] = -track->left[i] * .7F;
    }
    for (std::size_t f = 1000; f < track->left.size(); f += 10619)
    {
        const auto peak = static_cast<float>((f / 10619) % 6 + 1) / 7.F;
        track->left[f] = peak;
        track->right[f] = -peak;
    }
    auto analyzed = wave::analyze(track->left, track->right, 48000., [] { return false; }, bpm);
    return {std::move(track), std::move(analyzed)};
}

void waitPausedTempo(Rig &rig, ui::DeckView &deck, double bpm, double position)
{
    const auto &label = control<juce::Label>(deck, "tempo-value");
    waitFor(
        &rig.hw, rig.session,
        [&](const auto &view)
        {
            juce::Timer::callPendingTimersSynchronously();
            const auto &snapshot = view.engine.decks[1];
            return label.getText() == juce::String(bpm, 2) && !snapshot.playRequested &&
                   snapshot.positionSeconds == position;
        },
        "paused deck shows the requested tempo at the same file position");
}

auto sameWaveFrame(const juce::Image &first, const juce::Image &second) -> bool
{
    if (first.getBounds() != second.getBounds())
        return false;
    for (int y = 0; y < first.getHeight(); ++y)
        for (int x = 0; x < first.getWidth(); ++x)
            if (first.getPixelAt(x, y) != second.getPixelAt(x, y))
                return false;
    return true;
}

void checkWavePlaybackScale(const juce::File &screenshots)
{
    const GestureWorkspace workspace;
    Rig rig(workspace.path);
    auto &deckB = childOfType<ui::DeckView>(rig.cabin, 6);
    auto &detail = control<juce::Slider>(rig.cabin, "wave-detail-b");
    auto &waves = *detail.getParentComponent()->getParentComponent();
    constexpr double kSource = 87.99, kMatched = 96., kPosition = 4.;
    check(rig.session.loadMix(Deck::a, waveformData(kMatched), "Referencia 96") != 0 &&
              rig.session.loadMix(Deck::b, waveformData(kSource), "Pista 87.99") != 0,
          "load two silent-output decks with different source tempi");
    waitPausedTempo(rig, deckB, kSource, 0.);
    rig.session.seek(Deck::b, kPosition);
    rig.position(kPosition);
    waitPausedTempo(rig, deckB, kSource, kPosition);
    const auto snapshot = [&] { return waves.createComponentSnapshot(waves.getLocalBounds()); };
    const auto original = snapshot();
    capture(waves, screenshots, "ondas-tempo-original");
    click(deckB, "sync");
    waitPausedTempo(rig, deckB, kMatched, kPosition);
    const auto synced = snapshot();
    check(!sameWaveFrame(original, synced), "Sync redraws the waveform with both decks paused");
    capture(waves, screenshots, "ondas-tempo-sync");

    const Drag drag{detail};
    constexpr float kDistance = 64.F;
    detail.mouseDown(drag.event(0.F, true));
    detail.mouseDrag(drag.event(-kDistance, true));
    auto &shift = control(deckB, "shift");
    check(shift.keyPressed(juce::KeyPress{juce::KeyPress::spaceKey}), "hold Shift for Sync reset");
    click(deckB, "sync");
    shift.focusLost(juce::Component::focusChangedDirectly);
    waitPausedTempo(rig, deckB, kSource, kPosition);
    detail.mouseUp(drag.event(-kDistance, false));
    rig.render();
    const auto expected = kPosition + kDistance * (8. * kMatched / kSource) / detail.getWidth();
    check(std::abs(rig.session.snapshot().decks[1].positionSeconds - expected) < .001,
          "the seek gesture retains its initial playback scale during pitch changes");

    rig.session.seek(Deck::b, kPosition);
    waitPausedTempo(rig, deckB, kSource, kPosition);
    auto &tempo = control(deckB, "tempo-value");
    auto &editor = control<juce::TextEditor>(deckB, "tempo-editor");
    check(tempo.keyPressed(juce::KeyPress{juce::KeyPress::F2Key}), "open manual tempo editor");
    editor.setText("96.00", false);
    check(static_cast<juce::Component &>(editor).keyPressed(
              juce::KeyPress{juce::KeyPress::returnKey}),
          "set the same tempo manually");
    waitPausedTempo(rig, deckB, kMatched, kPosition);
    waitFor(
        &rig.hw, rig.session,
        [&](const auto &)
        {
            juce::Timer::callPendingTimersSynchronously();
            return sameWaveFrame(synced, snapshot());
        },
        "manual tempo matches the complete waveform frame from Sync");
    capture(waves, screenshots, "ondas-tempo-manual");
}

void selectWaveOption(juce::ComboBox &box, const juce::String &label)
{
    for (int i = 0; i < box.getNumItems(); ++i)
        if (box.getItemText(i).startsWith(label))
        {
            box.setSelectedItemIndex(i, juce::sendNotificationSync);
            check(box.getItemText(i).endsWith("(actual)"), "wave option is marked as current");
            return;
        }
    check(false, "wave presentation option");
}

void captureWaveViews(Rig &rig, juce::ComboBox &zoom, const juce::File &screenshots)
{
    auto &a = *rig.detail.getParentComponent();
    auto &b = *control(rig.cabin, "wave-detail-b").getParentComponent();
    auto &waves = *a.getParentComponent();
    const auto &search = control(rig.cabin, "library-search");
    auto &gridA = control<juce::Button>(rig.cabin, "grid-open-a");
    auto &gridB = control<juce::Button>(rig.cabin, "grid-open-b");
    for (const auto [width, height] : {std::pair{1280, 800}, std::pair{1920, 1080}})
    {
        rig.cabin.setSize(width, height);
        const auto searchArea = rig.cabin.getLocalArea(&search, search.getLocalBounds());
        const auto key = juce::String(width);
        selectWaveOption(zoom, "A y B");
        selectWaveOption(zoom, "Dos ondas L y R");
        check(a.isVisible() && b.isVisible() && a.getHeight() + b.getHeight() == waves.getHeight(),
              "two visible lanes share the same waveform area");
        capture(rig.cabin, screenshots, "ondas-dos-decks-lr-" + key);
        selectWaveOption(zoom, "Solo A");
        selectWaveOption(zoom, "Una onda combinada");
        check(a.isVisible() && !b.isVisible() && a.getBounds() == waves.getLocalBounds(),
              "Solo A takes the full waveform area");
        capture(rig.cabin, screenshots, "ondas-solo-a-combinada-" + key);
        selectWaveOption(zoom, "Solo B");
        check(!a.isVisible() && b.isVisible() && b.getBounds() == waves.getLocalBounds(),
              "Solo B takes the full waveform area");
        check(gridA.isVisible() && gridB.isVisible() && gridA.isEnabled() && gridB.isEnabled() &&
                  gridA.getBounds().getBottom() <= gridB.getBounds().getY(),
              "both deck grids stay accessible and separated in solo mode");
        check(rig.cabin.getLocalArea(&search, search.getLocalBounds()) == searchArea,
              "wave modes preserve the position and height of Biblioteca");
        capture(rig.cabin, screenshots, "ondas-solo-b-combinada-" + key);
    }
}

void checkPadMode(Rig &rig, ui::DeckView &deck, int selection)
{
    constexpr std::array labels{
        std::array{"1", "2", "3", "4", "5", "6", "7", "8"},
        std::array{"1 beat", "2 beats", "4 beats", "8 beats", "⅛", "¼", "½", "16 beats"},
        std::array{"0%", "33%", "67%", "100%", "10%", "25%", "50%", "75%"},
    };
    auto &mode = control<juce::ComboBox>(deck, "mode");
    mode.setSelectedId(selection, juce::sendNotificationSync);
    const auto name = mode.getText();
    const auto &lastPad = control<juce::TextButton>(deck, "pad8");
    waitFor(
        &rig.hw, rig.session,
        [&](const auto &)
        {
            juce::Timer::callPendingTimersSynchronously();
            return lastPad.getTitle().contains(name);
        },
        "show all pads in the selected mode");
    const auto &expected = labels[selection == 4 ? 0U : static_cast<std::size_t>(selection - 1)];
    for (std::size_t i = 0; i < expected.size(); ++i)
    {
        const auto id = "pad" + juce::String(static_cast<int>(i + 1));
        const auto &pad = control<juce::TextButton>(deck, id.toRawUTF8());
        check(pad.isEnabled() && pad.getWantsKeyboardFocus() && pad.getHeight() >= 24 &&
                  pad.getButtonText() == juce::String::fromUTF8(expected[i]) &&
                  pad.getTitle().contains(mode.getText()),
              "each loaded pad shows the selected mode and has an accessible control");
    }
}

void checkPadBank(Rig &rig, const juce::File &screenshots)
{
    auto &deckB = childOfType<ui::DeckView>(rig.cabin, 6);
    for (const auto [width, height] : {std::pair{960, 660}, std::pair{1920, 1080}})
    {
        rig.cabin.setSize(width, height);
        checkPadMode(rig, rig.deckA, 1);
        checkPadMode(rig, deckB, 4);
        capture(rig.cabin, screenshots, "pad-cue-sampler-" + juce::String(width));
        checkPadMode(rig, rig.deckA, 2);
        checkPadMode(rig, deckB, 3);
        capture(rig.cabin, screenshots, "pad-loop-cuts-" + juce::String(width));
    }
    rig.cabin.setSize(1280, 800);
    checkPadMode(rig, rig.deckA, 1);
    checkPadMode(rig, deckB, 1);
}

void checkTransitionViews(Rig &rig, juce::ComboBox &zoom, const juce::File &screenshots)
{
    check(rig.session.waveOptions() == app::WaveOptions{},
          "start in band colour with saved loops visible");
    const auto before = rig.snapshot();
    selectWaveOption(zoom, "Por deck");
    check(!rig.session.waveOptions().bands && !zoom.getTooltip().contains("graves"),
          "switch back to one colour");
    selectWaveOption(zoom, "Por bandas");
    zoom.setSelectedId(208, juce::sendNotificationSync);
    check(rig.session.waveOptions() == app::WaveOptions{true, false} && zoom.getSelectedId() == 8 &&
              zoom.getDescription().contains("Por bandas") && zoom.getTooltip().contains("graves"),
          "saved loops are independent of colour and time");
    zoom.setSelectedId(208, juce::sendNotificationSync);
    for (const auto [width, height] : {std::pair{960, 660}, {1280, 800}, {1920, 1080}})
    {
        rig.cabin.setSize(width, height);
        for (const int span : {1, 32})
        {
            zoom.setSelectedId(span, juce::sendNotificationSync);
            selectWaveOption(zoom, span == 1 ? "Dos ondas L y R" : "Una onda combinada");
            capture(rig.cabin, screenshots,
                    "bandas-" + juce::String(span) + "-" + juce::String(width),
                    width == 1920 ? 2 : 1);
        }
    }
    selectWaveOption(zoom, "Por deck");
    zoom.setSelectedId(8, juce::sendNotificationSync);
    check(rig.snapshot().positionSeconds == before.positionSeconds &&
              rig.snapshot().loadGeneration == before.loadGeneration &&
              !rig.snapshot().playRequested,
          "colour and reference views never transport");
}

void checkWavePresentations(const juce::File &screenshots)
{
    const GestureWorkspace workspace;
    Rig rig(workspace.path);
    auto &zoom = control<juce::ComboBox>(rig.cabin, "wave-zoom");
    check(zoom.getNumItems() == 20 && zoom.getSelectedId() == 8 && zoom.getText().endsWith("Auto"),
          "all waveform settings share the existing zoom selector");
    check(rig.session.loadMix(Deck::a, waveformData(), "Forma de prueba A") != 0 &&
              rig.session.loadMix(Deck::b, waveformData(), "Forma de prueba B") != 0,
          "load two paused waveform fixtures");
    waitFor(
        &rig.hw, rig.session,
        [&](const auto &)
        {
            juce::Timer::callPendingTimersSynchronously();
            return control<juce::Button>(rig.cabin, "grid-open-a").isEnabled() &&
                   control<juce::Button>(rig.cabin, "grid-open-b").isEnabled();
        },
        "load both waveform and grid fixtures");
    checkPadBank(rig, screenshots);
    rig.session.seek(Deck::b, 4.);
    rig.position(4.);
    checkTransitionViews(rig, zoom, screenshots);
    const Drag stale{rig.detail};
    rig.detail.mouseDown(stale.event(0.F, true));
    rig.detail.mouseDrag(stale.event(-43.F, true));
    selectWaveOption(zoom, "Solo B");
    rig.detail.mouseUp(stale.event(-43.F, false));
    rig.render();
    check(rig.snapshot().positionSeconds == 4. && !rig.snapshot().playRequested,
          "changing decks cancels the hidden seek gesture");
    zoom.setSelectedId(16, juce::sendNotificationSync);
    zoom.setSelectedId(150, juce::sendNotificationSync);
    selectWaveOption(zoom, "Una onda combinada");
    check(zoom.getSelectedId() == 16 && zoom.getText().endsWith("150 %") &&
              zoom.getDescription().contains("Solo B"),
          "channel changes preserve both zoom settings and deck choice");
    zoom.setSelectedId(8, juce::sendNotificationSync);
    zoom.setSelectedId(209, juce::sendNotificationSync);
    check(zoom.getSelectedId() == 8 && zoom.getText().endsWith("Auto"),
          "restoring automatic height preserves the selected timescale");
    zoom.setSelectedId(100, juce::sendNotificationSync);
    check(zoom.getText().endsWith("100 %"), "manual unity scale is still available");
    captureWaveViews(rig, zoom, screenshots);
}
} // namespace

void checkGestures()
{
    GestureWorkspace temporary;
    const SilentFile first(temporary.path, "original", 48000, 16);
    const SilentFile second(temporary.path, "replacement", 44100, 16);
    Rig rig(temporary.path);
    checkLayout(rig);
    rig.load(first.file, true);
    rig.position(1.0);
    click(rig.deckA, "start");
    rig.render();
    check(rig.snapshot().positionSeconds == 0.0 && !rig.snapshot().playRequested,
          "grouped Inicio returns the paused deck to its first sample");
    const auto screenshots = juce::File::getCurrentWorkingDirectory().getChildFile("deck-screens");
    check(screenshots.createDirectory().wasOk(), "grouped deck screenshots");
    for (auto [width, height] : {std::pair{960, 660}, std::pair{1280, 800}, std::pair{1920, 1080}})
    {
        rig.cabin.setSize(width, height);
        capture(rig.cabin, screenshots, "deck-groups-" + juce::String(width));
    }
    rig.cabin.setSize(1280, 800);
    checkWaveGeneration(rig, rig.detail, second.file);
    checkWaveGeneration(rig, rig.overview, first.file);
    checkWaveScale(rig);
    checkWaveZoom(rig);
    checkScratch(rig);
    checkReverseAndRange(rig);
    checkWavePresentations(screenshots);
    checkWavePlaybackScale(screenshots);
    std::cout << "PASS: three cabin sizes, tabs and library dock, wave zoom and generation guards, "
                 "Scratch mouse, focus and keyboard"
              << std::endl;
}
