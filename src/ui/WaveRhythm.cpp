#include "ui/WaveDrawing.h"

#include "domain/BeatGrid.h"
#include "features/waveform/Waveform.h"
#include "ui/CabinetStyle.h"

#include <algorithm>
#include <cmath>

namespace dj::ui::waveDrawing
{
namespace
{

struct Reference
{
    grid::BeatGrid grid;
    Guide guide{};
};

auto reference(grid::BeatGrid value, const wave::Waveform &wave) -> Reference
{
    if (value.bpm100 < grid::kMinBpm100 || value.bpm100 > grid::kMaxBpm100 || !wave.frameCount())
        return {};
    auto kind = Guide::bar;
    if (!value.firstFrame)
    {
        if (value.beatFrames || wave.beatFrames.empty())
            value.firstFrame = wave.pulseAtTempo(value.bpm100);
        kind = value.firstFrame ? Guide::pulse : Guide::tempo;
        if (!value.firstFrame)
            value.firstFrame = 0;
    }
    if (*value.firstFrame < 0 || static_cast<std::size_t>(*value.firstFrame) >= wave.frameCount())
        return {};
    return {value, kind};
}

struct Lines
{
    Guide kind;
    juce::Colour ink;
    bool overview;
    bool barsOnly;
};

void estimatedStroke(juce::Graphics &g, juce::Rectangle<float> area, float left, bool division,
                     juce::Colour ink)
{
    const auto dash = division ? 7.F : 4.F;
    const auto width = division ? 2.F : 1.F;
    const auto foreground = ink.interpolatedWith(style::kText, .30F);
    const auto period = dash + 3.F;
    const auto count = static_cast<int>(std::ceil(area.getHeight() / period));
    for (int i = 0; i < count; ++i)
    {
        const auto y = area.getY() + static_cast<float>(i) * period;
        const auto height = std::min(dash, area.getBottom() - y);
        g.setColour(style::kWell.withAlpha(.94F));
        g.fillRect(left - 1.F, y, width + 2.F, height);
        g.setColour(foreground);
        g.fillRect(left, y, width, height);
    }
}

void stroke(juce::Graphics &g, juce::Rectangle<float> area, float x, bool division, Lines lines)
{
    const auto left = std::floor(x);
    if (!lines.overview && lines.kind != Guide::bar)
        return estimatedStroke(g, area, left, division && lines.kind == Guide::pulse, lines.ink);
    const bool confirmed = lines.kind == Guide::bar && division;
    const auto width = division && !lines.overview ? 2.F : 1.F;
    const auto colour = confirmed ? style::kFocus : lines.ink;
    const auto opacity = division ? (lines.overview ? .52F : .98F) : .55F;
    const auto dash = lines.kind == Guide::tempo ? 3.F
                      : division && !confirmed   ? 7.F
                                                 : area.getHeight();
    const auto count = static_cast<int>(std::ceil(area.getHeight() / (dash + 3.F)));
    for (int i = 0; i < count; ++i)
    {
        const auto y = area.getY() + static_cast<float>(i) * (dash + 3.F);
        const auto height = std::min(dash, area.getBottom() - y);
        if (!lines.overview)
        {
            g.setColour(style::kWell.withAlpha(division ? .9F : .6F));
            g.fillRect(left - 1.F, y, width + 2.F, height);
        }
        g.setColour(colour.withAlpha(opacity));
        g.fillRect(left, y, width, height);
    }
}

void drawLines(juce::Graphics &graphics, juce::Rectangle<float> area, Window view,
               const grid::BeatGrid &grid, const wave::Waveform &waveform, Lines lines)
{
    if (!grid.firstFrame || *grid.firstFrame < 0 ||
        static_cast<std::size_t>(*grid.firstFrame) >= waveform.frameCount() ||
        grid.bpm100 < grid::kMinBpm100 || grid.bpm100 > grid::kMaxBpm100 || area.isEmpty() ||
        !std::isfinite(view.start) || !std::isfinite(view.span) || view.span <= 0.0 ||
        !std::isfinite(view.start + view.span))
        return;
    const auto rate = waveform.sampleRate();
    if (rate != 44100.0 && rate != 48000.0)
        return;
    auto window = gridWindow(waveform, view);
    const auto spacing = 24000.0 / grid.bpm100 / view.span * area.getWidth();
    std::int64_t stride = 4;
    // Base the threshold on the portion that actually contains audio.
    const auto barCount = std::max(1.0, static_cast<double>(window.end - window.begin) *
                                            grid.bpm100 / (24000.0 * rate));
    while (lines.overview && spacing * (static_cast<double>(stride) / 4) < 3.0 &&
           static_cast<double>(stride) / 4 <= barCount)
        stride *= 2;
    const juce::Graphics::ScopedSaveState saved{graphics};
    graphics.reduceClipRegion(area.toNearestInt());
    const bool showPulses = !lines.barsOnly && !lines.overview;
    std::array<grid::BeatMark, 321> marks{};
    while (window.begin < window.end)
    {
        const auto count = grid::marksIn(grid, static_cast<int>(rate), window, marks);
        if (count == 0)
            break;
        for (const auto &mark : std::span(marks).first(count))
        {
            const auto time = static_cast<double>(mark.frame) / rate;
            const bool division = mark.index % stride == 0;
            if ((division || showPulses) && time >= view.start && time < view.start + view.span)
                stroke(graphics, area, at(area, view, time), division, lines);
        }
        window.begin = marks[count - 1].frame + 1;
    }
}

} // namespace

void barLines(juce::Graphics &graphics, juce::Rectangle<float> area, Window view,
              const grid::BeatGrid &grid, const wave::Waveform &waveform, bool overview)
{
    drawLines(graphics, area, view, grid, waveform, {Guide::bar, style::kFocus, overview, true});
}

void rhythmLines(juce::Graphics &graphics, juce::Rectangle<float> area, Window view,
                 const grid::BeatGrid &grid, const wave::Waveform &waveform, juce::Colour ink,
                 bool overview)
{
    const auto ref = reference(grid, waveform);
    if (ref.guide == Guide::none)
        return;
    if (overview && ref.guide == Guide::bar)
        return barLines(graphics, area, view, grid, waveform, true);
    drawLines(graphics, area, view, ref.grid, waveform, {ref.guide, ink, overview, false});
}

auto beatAt(const grid::BeatGrid &input, const wave::Waveform &waveform, double seconds) -> Light
{
    const auto ref = reference(input, waveform);
    const auto &grid = ref.grid;
    const auto rate = waveform.sampleRate();
    const auto frame = seconds * rate;
    if (ref.guide == Guide::none || !std::isfinite(frame) || frame < 0.0 ||
        frame >= static_cast<double>(waveform.frameCount()))
        return {};
    const auto last = static_cast<std::int64_t>(std::nextafter(frame, frame + 1.0));
    if (grid.beatFrames)
    {
        const auto current = grid::beatAtFrame(grid, last);
        return current ? Light{current->beatInBar(), ref.guide} : Light{};
    }
    const auto period = static_cast<std::int64_t>(std::ceil(6000.0 * rate / grid.bpm100));
    std::array<grid::BeatMark, 3> marks{};
    const auto count = grid::marksIn(grid, static_cast<int>(rate),
                                     {std::max<std::int64_t>(0, last - period), last + 1}, marks);

    if (count)
        return {marks[count - 1].beatInBar(), ref.guide};
    // The preceding tick can fall just before frame zero.
    if (last < period &&
        grid::marksIn(grid, static_cast<int>(rate), {last + 1, last + period + 2}, marks))
    {
        --marks[0].index;
        return {marks[0].beatInBar(), ref.guide};
    }
    return {};
}
void beatLights(juce::Graphics &graphics, juce::Rectangle<int> bounds,
                const std::array<int, 2> &activeBeats, bool compact, std::array<Guide, 2> guides,
                app::DeckColours pair)
{
    if (bounds.isEmpty())
        return;
    constexpr int kGap = 4;
    const int width = compact ? 12 : 15, height = compact ? 6 : 7;
    bounds = bounds.withSizeKeepingCentre(4 * width + 3 * kGap, height * 2 + kGap);
    const std::array colours{style::deckColour(audio::Deck::a, pair),
                             style::deckColour(audio::Deck::b, pair)};
    for (std::size_t row = 0; row < activeBeats.size(); ++row)
    {
        auto strip = bounds.removeFromTop(height);
        bounds.removeFromTop(kGap);
        for (int beat = 1; beat <= 4; ++beat)
        {
            const auto cell = strip.removeFromLeft(width).toFloat();
            const auto active = beat == activeBeats[row] && guides[row] != Guide::none;
            graphics.setColour(active && guides[row] == Guide::bar ? colours[row] : style::kRule);
            graphics.fillRoundedRectangle(cell, 3.F);
            if (active && guides[row] != Guide::bar)
            {
                graphics.setColour(
                    colours[row].withAlpha(guides[row] == Guide::pulse ? 1.F : .72F));
                graphics.drawRoundedRectangle(cell.reduced(.8F), 2.F, 1.6F);
            }
            strip.removeFromLeft(kGap);
        }
    }
}

} // namespace dj::ui::waveDrawing
