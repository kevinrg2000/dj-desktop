#include "PadFixture.h"
#include "ui/CabinetStyle.h"
#include "ui/WaveDrawing.h"

#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace
{
using namespace dj::ui;
using namespace dj::ui::waveDrawing;

void check(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}

auto render(const Markers &marks, Window view, bool overview, int width = 320, int scale = 1)
    -> juce::Image
{
    const auto height = overview ? 24 : 64;
    juce::Image result(juce::Image::RGB, width * scale, height * scale, true);
    juce::Graphics graphics(result);
    graphics.addTransform(juce::AffineTransform::scale(static_cast<float>(scale)));
    graphics.fillAll(style::kWell);
    const juce::Rectangle<float> area{0.F, 0.F, static_cast<float>(width),
                                      static_cast<float>(height)};
    markers(graphics, area, marks, view, style::kDeckA, area.getCentreX(), overview);
    playhead(graphics, area, area.getCentreX(), !overview);
    return result;
}

auto sameRegion(const juce::Image &a, const juce::Image &b, juce::Rectangle<int> region) -> bool
{
    for (int y = region.getY(); y < region.getBottom(); ++y)
        for (int x = region.getX(); x < region.getRight(); ++x)
            if (a.getPixelAt(x, y) != b.getPixelAt(x, y))
                return false;
    return true;
}

void loops()
{
    Window view{0., 32.};
    Markers marks;
    marks.sampleRate = 48000.;
    marks.namedLoops[1] = dj::io::NamedLoop{"Build", 8., 12.};
    const auto none = render({}, view, true);
    const auto under = render(marks, view, true);
    check(under.getPixelAt(101, 22) != none.getPixelAt(101, 22), "saved bracket appears at bottom");
    check(sameRegion(under, none, {0, 0, 320, 15}), "saved bracket has no fill");
    marks.savedLoop = {8., 12.};
    const auto duplicate = render(marks, view, true);
    check(sameRegion(under, duplicate, under.getBounds()), "automatic duplicate collapses");
    marks.namedLoops[2] = marks.namedLoops[1];
    check(sameRegion(under, render(marks, view, true), under.getBounds()),
          "named duplicate collapses");

    marks.loopStart = 8.;
    marks.loopEnd = 12.;
    const auto active = render(marks, view, true);
    view.savedLoops = false;
    check(sameRegion(active, render(marks, view, true), active.getBounds()),
          "active loop replaces all matching saved brackets even with saved loops hidden");
    check(active.getPixelAt(100, 22) != under.getPixelAt(100, 22),
          "loop active paint stays distinct");
    marks.loopStart = marks.loopEnd = 0.;
    check(sameRegion(none, render(marks, view, true), none.getBounds()), "inactive loops hide");
}

constexpr std::array kSourceBpm{145., 82.51}, kPlaybackBpm{145., 80.};
constexpr std::array kAuto{"a.auto", "b.auto"}, kPad{"a.pad3", "b.pad3"}, kPlay{"a.play", "b.play"};
constexpr int kLoopBeats = 4;
constexpr double kRate = 48000.;

void press(dj::fixture::Desk &desk, const char *action)
{
    desk.live.dispatch(action, 1.F);
    desk.live.dispatch(action, 0.F);
}

auto liveMarkers(dj::fixture::Desk &desk, std::size_t i) -> Markers
{
    return trackMarkers(desk.session.poll().tracks[i], &desk.live.decks[i]);
}

auto visibleFill(const juce::Image &active, const juce::Image &bare) -> int
{
    const auto middle = active.getHeight() / 2;
    auto pixels = 0;
    for (auto x = 0; x < active.getWidth(); ++x)
        pixels += active.getPixelAt(x, middle) != bare.getPixelAt(x, middle) ? 1 : 0;
    return pixels;
}

void verifyLoopFill(const Markers &marks, double sourceSeconds)
{
    Window view{.0, 8.};
    view.savedLoops = false;
    for (const auto width : {960, 1280, 1920})
    {
        for (const auto scale : {1, 2})
        {
            const auto bare = render({}, view, false, width, scale);
            const auto expected = sourceSeconds / view.span * bare.getWidth();
            const auto full = render(marks, view, false, width, scale);
            const auto measured = visibleFill(full, bare);
            check(std::abs(measured - expected) <= 2. * scale, "fill width measures source time");
            auto taller = view;
            taller.heightScale = 2.F;
            check(sameRegion(full, render(marks, taller, false, width, scale), full.getBounds()),
                  "amplitude zoom does not change the loop marker");
        }
    }
}

void verifyWraps(dj::fixture::Desk &desk)
{
    std::array<double, 2> previous{};
    std::array<std::uint64_t, 2> first{}, second{};
    for (const auto *action : kPlay)
        press(desk, action);
    constexpr int kBlock = 128;
    constexpr int kMaxBlocks = static_cast<int>(8. * kRate) / kBlock;
    for (auto block = 0; block < kMaxBlocks && (!second[0] || !second[1]); ++block)
    {
        desk.tick();
        const auto snapshot = desk.session.snapshot();
        for (std::size_t i = 0; i < previous.size(); ++i)
        {
            const auto position = snapshot.decks[i].positionSeconds;
            if (position < previous[i] && !second[i])
            {
                if (!first[i])
                    first[i] = snapshot.clockFrames;
                else
                    second[i] = snapshot.clockFrames;
            }
            previous[i] = position;
        }
    }
    for (std::size_t i = 0; i < first.size(); ++i)
    {
        const auto seconds = kLoopBeats * 60. / kPlaybackBpm[i];
        check(second[i] > first[i] && std::abs(static_cast<double>(second[i] - first[i]) / kRate -
                                               seconds) < 2. * kBlock / kRate,
              "engine loop wrap period follows BPM after adjusting speed");
    }
}

void fourBeatDeckLoops()
{
    dj::fixture::Desk desk;
    using dj::audio::Deck;
    desk.load(Deck::a, kSourceBpm[0]);
    desk.load(Deck::b, kSourceBpm[1]);
    check(desk.live.setTargetBpm(Deck::b, desk.live.decks[1].generation, 8000),
          "set deck B to 80 playback BPM");
    desk.session.seek(Deck::a, 1.);
    desk.session.seek(Deck::b, 1.);
    desk.tick();
    for (std::size_t i = 0; i < kPad.size(); ++i)
    {
        press(desk, kAuto[i]);
        press(desk, kPad[i]);
        desk.tick();
        const auto &state = desk.live.decks[i];
        const auto marks = liveMarkers(desk, i);
        const auto sourceSeconds = kLoopBeats * 60. / kSourceBpm[i];
        check(state.sound.loop && state.loopPadBeats() == kLoopBeats &&
                  std::abs(state.effectiveTempo() - kPlaybackBpm[i]) < .001 &&
                  std::abs(marks.loopStart - 1.) < 1. / kRate &&
                  std::abs(marks.loopEnd - marks.loopStart - sourceSeconds) <= 1. / kRate,
              "both controls show four beats but source marker intervals use the original BPM");
        verifyLoopFill(marks, sourceSeconds);
    }
    verifyWraps(desk);
    for (std::size_t i = 0; i < kPad.size(); ++i)
    {
        press(desk, kPad[i]);
        desk.tick();
        const auto marks = liveMarkers(desk, i);
        Window view{.0, 8.};
        view.savedLoops = false;
        const auto image = render(marks, view, false);
        check(marks.loopStart == 0. && marks.loopEnd == 0. &&
                  sameRegion(image, render({}, view, false), image.getBounds()),
              "exit removes active loop fill without testing saved-reference visibility");
    }
}

void closeReferences()
{
    const Window zoom{10., 1.};
    Markers marks;
    marks.entry = 10.37;
    marks.exit = 10.38;
    marks.cues[0] = marks.entry;
    marks.namedLoops[0] = dj::io::NamedLoop{"Prueba", 10.72, 10.7201};
    for (int width : {320, 960, 1280, 1920})
    {
        const auto image = render(marks, zoom, false, width, 2);
        const auto bare = render({}, zoom, false, width, 2);
        const auto x = static_cast<int>(std::round(.72 * width)) * 2;
        check(!sameRegion(image, bare, {x - 2, 112, 4, 14}), "subpixel saved loop shows a notch");
        check(sameRegion(image, bare, {x - 8, 84, 16, 20}), "subpixel mark does not fill signal");
    }
    const auto near = referenceHelp(marks, 10.369, .002);
    check(near.contains("Entrada") && near.contains("00:10,37") && !near.contains("Salida"),
          "hover uses the corresponding source position");
    const auto all = referenceHelp(marks, 0., -1.);
    check(all.contains("Entrada") && all.contains("Salida") && all.contains("Loop 1") &&
              all.contains("Prueba"),
          "all markers have readable labels and positions");
}

void columns()
{
    juce::Image result{juce::Image::RGB, 5, 34, true};
    juce::Graphics graphics(result);
    graphics.fillAll(style::kWell);
    bandColumn(graphics, style::kDeckA, 1, 4.F, 28.F, 16.F, {.34F, .33F, .33F});
    bandColumn(graphics, style::kDeckB, 3, 18.F, 23.F, 16.F, {1.F, 0.F, 0.F});
    check(result.getPixelAt(1, 3) == style::kWell && result.getPixelAt(1, 28) == style::kWell,
          "bands respect envelope");
    check(result.getPixelAt(1, 5) == style::kText && result.getPixelAt(1, 15) == style::kDeckA &&
              result.getPixelAt(1, 11) != style::kDeckA && result.getPixelAt(1, 11) != style::kText,
          "bright attack, middle body and deck-colour base remain distinct");
    check(result.getPixelAt(3, 16) == style::kWell && result.getPixelAt(3, 22) == style::kDeckB,
          "positive-only and negative-only columns can stay away from the centre");
}
} // namespace

void checkWaveReferences()
{
    loops();
    fourBeatDeckLoops();
    closeReferences();
    columns();
    std::cout << "PASS: wave bands, transition flags, saved and active loops, compact marks, hover "
                 "and four-beat deck loops\n";
}
