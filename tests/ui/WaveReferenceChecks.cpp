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
    closeReferences();
    columns();
    std::cout
        << "PASS: wave bands, transition flags, saved and active loops, compact marks and hover\n";
}
