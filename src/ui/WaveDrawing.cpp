#include "ui/WaveDrawing.h"

#include "app/LiveControls.h"
#include "app/Session.h"
#include "app/Text.h"
#include "domain/BeatGrid.h"
#include "features/waveform/Waveform.h"
#include "ui/CabinetStyle.h"

#include <algorithm>
#include <cmath>

namespace dj::ui::waveDrawing
{
namespace
{
auto frameAt(const wave::Waveform &waveform, double seconds) -> std::size_t
{
    return static_cast<std::size_t>(std::clamp(seconds * waveform.sampleRate(), 0.0,
                                               static_cast<double>(waveform.frameCount())));
}

void drawBeat(juce::Graphics &graphics, juce::Rectangle<float> area, float x, float spacing,
              grid::BeatMark mark, juce::Colour pulseColour)
{
    const auto beat = mark.beatInBar();
    const auto anchor = mark.index == 0;
    if (beat != 1)
    {
        graphics.setColour(pulseColour);
        graphics.fillRect(x, area.getY() + kBeatLabelHeight, 1.0F,
                          std::min(5.0F, area.getHeight() - kBeatLabelHeight));
        if (spacing >= 20.0F)
            graphics.drawText(
                juce::String{beat},
                juce::Rectangle<float>{x - 5.0F, area.getY(), 10.0F, kBeatLabelHeight},
                juce::Justification::centred);
        return;
    }

    graphics.setColour(style::kWell);
    graphics.fillRect(x - 1.0F, area.getY(), 3.0F, area.getHeight());
    graphics.setColour(style::kFocus);
    graphics.fillRect(x, area.getY(), anchor ? 2.0F : 1.0F, area.getHeight());
    if (spacing < 10.0F && !anchor)
        return;
    const auto label =
        anchor && spacing >= 35.0F && x > area.getX() + 27.0F && x < area.getRight() - 27.0F;
    const auto width = label ? 54.0F : 14.0F;
    const auto left =
        std::clamp(label ? x - width / 2.0F : x, area.getX(), area.getRight() - width);
    const juce::Rectangle<float> badge{left, area.getY(), width, kBeatLabelHeight};
    graphics.fillRect(badge);
    graphics.setColour(style::kWell);
    graphics.drawText(label ? tr("1 Ancla") : juce::String{"1"}, badge,
                      juce::Justification::centred);
}

void drawEstimatedTick(juce::Graphics &graphics, juce::Rectangle<float> area, float x,
                       float spacing, juce::Colour ink)
{
    const auto width = std::min(4.0F, spacing * 0.6F);
    const juce::Rectangle<float> tick{x - width / 2.0F, area.getCentreY() - 2.0F, width, 4.0F};
    graphics.setColour(ink.interpolatedWith(style::kText, .28F));
    graphics.drawRect(tick, 1.0F);
}

void drawCompactBeat(juce::Graphics &graphics, juce::Rectangle<float> area, float x, float spacing,
                     grid::BeatMark mark, juce::Colour ink, bool hasAnchor)
{
    const auto downbeat = hasAnchor && mark.beatInBar() == 1;
    const auto width = std::min(downbeat ? 5.0F : 2.0F, spacing * 0.6F);
    const auto height = downbeat ? 8.0F : 4.0F;
    const juce::Rectangle<float> tick{x - width / 2.0F, area.getCentreY() - height / 2.0F, width,
                                      height};
    graphics.setColour(downbeat ? style::kFocus : ink);
    graphics.fillRect(tick);

    const auto labelX = x + 5.0F;
    const auto labelWidth = std::min(spacing - 8.0F, area.getRight() - labelX);
    if (!downbeat || labelWidth < 17.0F || mark.index < 0)
        return;
    graphics.setColour(style::kSecondary);
    graphics.drawText(juce::String{static_cast<juce::int64>(mark.index / 4 + 1)},
                      juce::Rectangle<float>{labelX, area.getY(), labelWidth, area.getHeight()},
                      juce::Justification::centredLeft);
}
} // namespace

auto at(juce::Rectangle<float> area, Window view, double seconds) -> float
{
    return area.getX() + static_cast<float>((seconds - view.start) / view.span) * area.getWidth();
}

auto gridWindow(const wave::Waveform &waveform, Window view) -> grid::FrameWindow
{
    const auto rate = waveform.sampleRate();
    const auto duration = static_cast<double>(waveform.frameCount());
    const auto asFrame = [duration, rate](double seconds, double extraFrame)
    {
        return static_cast<std::int64_t>(
            std::clamp(std::floor(seconds * rate) + extraFrame, 0.0, duration));
    };
    return {asFrame(view.start, 0.0), asFrame(view.start + view.span, 1.0)};
}

auto secondsText(double seconds, bool withTenths) -> juce::String
{
    const auto tenths = static_cast<int>(std::clamp(seconds, 0.0, 36000.0) * 10.0);
    auto text = juce::String{tenths / 600}.paddedLeft('0', 2) + ":" +
                juce::String{tenths / 10 % 60}.paddedLeft('0', 2);
    if (withTenths)
        text += "." + juce::String{tenths % 10};
    return text;
}

auto trackMarkers(const app::TrackInfo &track, const app::DeckControls *controls) -> Markers
{
    if (!controls || !track.generation || track.loading || track.generation != controls->generation)
        return {};
    const auto &sound = controls->sound;
    return {controls->marks, sound.loop ? sound.loopStart : 0.0, sound.loop ? sound.loopEnd : 0.0};
}

auto combinesChannels(Channels channels, float height) -> bool
{
    return channels == Channels::combined ||
           (channels == Channels::automatic && height < kSeparateChannelHeight);
}

void detail(juce::Graphics &graphics, const Detail &wave)
{
    const juce::Graphics::ScopedSaveState saved{graphics};
    graphics.reduceClipRegion(wave.bounds.toNearestInt());
    auto signal = wave.bounds.withTrimmedBottom(kTimeTickHeight);
    const auto pulses = signal.removeFromBottom(wave.pulseStrip ? kPulseStripHeight : 0.F);
    peaks(graphics, wave.waveform, signal, wave.view, wave.mono, wave.ink);
    rhythmLines(graphics, signal, wave.view, wave.grid, wave.waveform, wave.ink, false);
    markers(graphics, signal, wave.marks, wave.view, wave.ink);
    if (!pulses.isEmpty())
    {
        graphics.setColour(style::kWell);
        graphics.fillRect(pulses);
        beats(graphics, pulses, wave.view, wave.grid, wave.waveform, wave.ink, true);
    }
    timeTicks(graphics, wave.bounds, wave.view, wave.duration);
    playhead(graphics, signal, wave.bounds.getCentreX(), true);
}

void peaks(juce::Graphics &graphics, const wave::Waveform &waveform, juce::Rectangle<float> area,
           Window view, bool mono, std::optional<juce::Colour> detailInk)
{
    const auto width = static_cast<int>(area.getWidth());
    if (width <= 0 || area.getHeight() <= 0.0F || !std::isfinite(view.span) ||
        !std::isfinite(view.start) || view.span <= 0.0)
        return;
    const auto columnDuration = view.span / static_cast<double>(width);
    const auto combined = !mono && combinesChannels(view.channels, area.getHeight());
    const auto singleBand = mono || combined;
    const auto zoom =
        std::isfinite(view.heightScale) ? std::clamp(view.heightScale, .5F, 2.F) : 1.F;
    const auto scale = area.getHeight() * (singleBand ? 0.47F : 0.23F) * zoom;
    const auto halfBand = area.getHeight() * (singleBand ? .5F : .25F);
    const auto leftY = area.getY() + area.getHeight() * (singleBand ? 0.5F : 0.25F);
    const auto rightY = area.getY() + area.getHeight() * 0.75F;
    const auto line =
        [&graphics, scale, halfBand, detailInk](int x, float low, float high, float origin)
    {
        const auto bandTop = origin - halfBand;
        const auto bandBottom = origin + halfBand;
        const auto minStroke = std::min(1.F, 2.F * halfBand);
        const auto top = std::clamp(origin - std::clamp(high, -1.F, 1.F) * scale, bandTop,
                                    bandBottom - minStroke);
        const auto bottom = std::clamp(origin - std::clamp(low, -1.F, 1.F) * scale,
                                       std::min(bandBottom, top + minStroke), bandBottom);
        if (detailInk)
            graphics.setColour(detailInk->withAlpha(0.65F));
        graphics.drawVerticalLine(x, top, bottom);
        if (detailInk)
        {
            graphics.setColour(detailInk->brighter(0.44F));
            const auto middle = (top + bottom) / 2.0F;
            const auto core = std::max(minStroke * .5F, (bottom - top) * 0.29F);
            graphics.drawVerticalLine(x, middle - core, middle + core);
        }
    };
    for (int col = 0; col < width; ++col)
    {
        const auto begin =
            frameAt(waveform, view.start + static_cast<double>(col) * columnDuration);
        const auto end =
            frameAt(waveform, view.start + static_cast<double>(col + 1) * columnDuration);
        if (begin >= end)
            continue;
        const auto peak = waveform.range(begin, end);
        const auto x = static_cast<int>(area.getX()) + col;
        line(x, combined ? std::min(peak.leftMin, peak.rightMin) : peak.leftMin,
             combined ? std::max(peak.leftMax, peak.rightMax) : peak.leftMax, leftY);
        if (!singleBand)
            line(x, peak.rightMin, peak.rightMax, rightY);
    }
}

void beats(juce::Graphics &graphics, juce::Rectangle<float> area, Window view,
           const grid::BeatGrid &beatGrid, const wave::Waveform &waveform, juce::Colour pulse,
           bool compact)
{
    auto guide = beatGrid;
    if (!guide.firstFrame && (guide.beatFrames || waveform.beatFrames.empty()))
        guide.firstFrame = waveform.pulseAtTempo(guide.bpm100);
    const auto estimated = compact && !guide.firstFrame;
    if (estimated && guide.bpm100 >= grid::kMinBpm100 && guide.bpm100 <= grid::kMaxBpm100)
        guide.firstFrame = 0;
    const auto minHeight = compact ? 8.0F : kBeatLabelHeight + 1.0F;
    if (!guide.firstFrame || area.getWidth() < 14.0F || area.getHeight() < minHeight ||
        !std::isfinite(view.start) || !std::isfinite(view.span) || view.span <= 0.0)
        return;
    const auto rate = waveform.sampleRate();
    if (rate != 44100.0 && rate != 48000.0)
        return;
    // The detail windows span at most 64 seconds, with up to five beats per second.
    std::array<grid::BeatMark, 321> marks{};
    const auto end = view.start + view.span;
    const auto count =
        grid::marksIn(guide, static_cast<int>(rate), gridWindow(waveform, view), marks);
    if (count == 0)
        return;
    const auto spacing = static_cast<float>(6000.0 / beatGrid.bpm100 / view.span) * area.getWidth();
    const juce::Graphics::ScopedSaveState saved{graphics};
    graphics.reduceClipRegion(area.toNearestInt());
    graphics.setFont(style::numberFont(compact ? 9.0F : area.getWidth() > 1300.F ? 12.F : 10.F));
    for (std::size_t i = 0; i < count; ++i)
    {
        // Use the same conversion as the x coordinate for frame-aligned view edges.
        const auto time = static_cast<double>(marks[i].frame) / rate;
        if (time < view.start || time >= end)
            continue;
        const auto x = at(area, view, time);
        if (estimated)
            drawEstimatedTick(graphics, area, x, spacing, pulse);
        else if (compact)
            drawCompactBeat(graphics, area, x, spacing, marks[i], pulse,
                            beatGrid.firstFrame.has_value());
        else if (!beatGrid.firstFrame)
        {
            graphics.setColour(pulse.withAlpha(.55F));
            graphics.fillRect(x, area.getY(), 1.F, area.getHeight());
        }
        else
            drawBeat(graphics, area, x, spacing, marks[i], pulse);
    }
}

namespace
{
void drawLoop(juce::Graphics &g, juce::Rectangle<float> area, const Markers &marks, Window view)
{
    const auto end = view.start + view.span;
    if (area.isEmpty() || !std::isfinite(view.start) || !std::isfinite(end) || view.span <= 0. ||
        !std::isfinite(marks.loopStart) || !std::isfinite(marks.loopEnd) || marks.loopStart < 0. ||
        marks.loopEnd <= marks.loopStart || marks.loopStart >= end || marks.loopEnd <= view.start)
        return;

    const auto left = at(area, view, std::max(view.start, marks.loopStart));
    const auto right = at(area, view, std::min(end, marks.loopEnd));
    const juce::Graphics::ScopedSaveState saved{g};
    g.reduceClipRegion(area.toNearestInt());
    g.setColour(style::kLoopActive.withAlpha(.31F));
    g.fillRect(left, area.getY(), right - left, area.getHeight());

    const auto base = area.getBottom() - 4.F;
    const auto stroke = [&](juce::Rectangle<float> line)
    {
        g.setColour(style::kWell.withAlpha(.94F));
        g.fillRect(line.expanded(1.F));
        g.setColour(style::kLoopActive);
        g.fillRect(line);
    };
    if (right - left < 7.F && marks.loopStart >= view.start && marks.loopEnd <= end)
    {
        // Keep subpixel loops visible around the playhead without widening the fill.
        const auto width = std::min(13.F, area.getWidth());
        const auto x = std::clamp(std::floor((left + right - width) * .5F), area.getX(),
                                  area.getX() + (area.getWidth() - width));
        stroke({x, base, width, 2.F});
        stroke({x, base - 5.F, 2.F, 7.F});
        stroke({x + width - 2.F, base - 5.F, 2.F, 7.F});
        return;
    }
    stroke({left, base, right - left, 2.F});
    if (marks.loopStart >= view.start)
        stroke({std::floor(left), area.getY(), 2.F, area.getHeight() - 2.F});
    if (marks.loopEnd <= end)
        stroke({std::ceil(right) - 2.F, area.getY(), 2.F, area.getHeight() - 2.F});
}
} // namespace

void markers(juce::Graphics &graphics, juce::Rectangle<float> area, const Markers &marks,
             Window view, juce::Colour ink)
{
    drawLoop(graphics, area, marks, view);
    graphics.setFont(style::numberFont(10.0F));
    for (std::size_t i = 0; i < marks.cues.size(); ++i)
    {
        const auto mark = marks.cues[i];
        if (!mark || *mark < view.start || *mark >= view.start + view.span)
            continue;
        const auto x = at(area, view, *mark);
        const auto badgeWidth = 11.0F;
        const auto flagX = std::max(area.getX(), std::min(x, area.getRight() - badgeWidth));
        const auto flagHeight = std::min(12.0F, area.getHeight());
        const juce::Rectangle<float> flag{flagX, area.getY(), badgeWidth, flagHeight};
        graphics.setColour(ink);
        graphics.fillRect(x, area.getY(), 1.0F, area.getHeight());
        graphics.fillRect(flag);
        graphics.setColour(style::kWell);
        graphics.drawText(juce::String{static_cast<int>(i + 1)}, flag,
                          juce::Justification::centred);
    }
}

void timeTicks(juce::Graphics &graphics, juce::Rectangle<float> area, Window view, double duration)
{
    if (area.isEmpty() || !std::isfinite(view.start) || !std::isfinite(view.span) ||
        !std::isfinite(duration) || view.span <= 0.0 || duration < 0.0)
        return;
    const juce::Graphics::ScopedSaveState saved{graphics};
    graphics.reduceClipRegion(area.toNearestInt());
    graphics.setColour(style::kScale);
    graphics.setFont(style::numberFont(11.0F));
    const bool fractions = view.span <= 2.0;
    const int step = fractions
                         ? (view.span <= 1.0 ? 10 : 25)
                         : 100 * static_cast<int>(std::ceil(std::min(view.span, 36000.0) / 8.0));
    const auto end = std::min({view.start + view.span, duration, 36000.0}) * 100.0;
    const auto start = std::clamp(view.start, 0.0, 36000.0);
    const auto first = static_cast<int>(std::ceil(start * 100.0 / step)) * step;
    const auto labelWidth = fractions ? 49.F : 35.F;
    float nextLabel = area.getX();
    for (auto mark = first; mark <= end; mark += step)
    {
        const auto x = at(area, view, mark / 100.0);
        graphics.fillRect(x, area.getBottom() - 4.0F, 1.0F, 4.0F);
        if (x < nextLabel || x + 3.F + labelWidth >= area.getRight())
            continue;
        auto label = secondsText(mark / 100, false);
        if (fractions)
            label += "." + juce::String(mark % 100).paddedLeft('0', 2);
        graphics.drawText(label,
                          juce::Rectangle<float>{x + 3.F, area.getBottom() - kTimeTickHeight,
                                                 labelWidth, kTimeTickHeight},
                          juce::Justification::centredLeft);
        nextLabel = x + labelWidth + 5.F;
    }
}

void playhead(juce::Graphics &graphics, juce::Rectangle<float> area, float x, bool flag)
{
    graphics.setColour(style::kWell);
    graphics.fillRect(x - 2.0F, area.getY(), 4.0F, area.getHeight());
    graphics.setColour(style::kText);
    graphics.fillRect(x - 1.0F, area.getY(), 2.0F, area.getHeight());
    if (flag)
    {
        juce::Path pointer;
        pointer.addTriangle(x - 5.0F, area.getY(), x + 5.0F, area.getY(), x, area.getY() + 6.0F);
        graphics.fillPath(pointer);
    }
}
} // namespace dj::ui::waveDrawing
