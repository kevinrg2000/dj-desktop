#include "ui/WaveOverview.h"

#include "app/LiveControls.h"
#include "app/Session.h"
#include "app/Text.h"
#include "features/waveform/Waveform.h"

#include <algorithm>
#include <cmath>

namespace dj::ui
{
using waveDrawing::secondsText;
namespace
{
// Combine channel energies, not phases. Use a fixed curve across the whole song
// so that transients cannot turn the overview into a full-height rectangle.
void drawEnvelope(juce::Graphics &graphics, const wave::Waveform &waveform,
                  juce::Rectangle<float> area, juce::Colour ink, bool bands)
{
    if (area.isEmpty() || !waveform.frameCount())
        return;
    const auto width = static_cast<std::size_t>(area.getWidth());
    const auto mid = area.getCentreY();
    const auto half = area.getHeight() * .5F;
    const auto reference = waveform.displayReference();
    for (std::size_t column = 0; column < width; ++column)
    {
        const auto start = column * waveform.frameCount() / width;
        const auto end = std::max(start + 1, (column + 1) * waveform.frameCount() / width);
        const auto peaks = waveform.range(start, end);
        const auto peak =
            std::min(1.F, std::max({std::abs(peaks.leftMin), std::abs(peaks.leftMax),
                                    std::abs(peaks.rightMin), std::abs(peaks.rightMax)}));
        if (peak <= 0.F)
            continue;
        const auto rms = waveform.rms(start, end);
        const auto boundedRms = std::min(1.F, rms);
        const auto edge = half * waveDrawing::kOverviewPeakFraction * peak;
        const auto body = std::min(edge, half * .7F * boundedRms * (2.F - boundedRms));
        const auto x = static_cast<int>(area.getX()) + static_cast<int>(column);
        graphics.setColour(ink.withAlpha(.20F));
        graphics.drawVerticalLine(x, mid - edge, mid + edge);
        if (bands && waveDrawing::bandColumn(graphics, ink, x, mid - body, mid + body, mid,
                                             waveform.bands(start, end), rms / reference))
            continue;
        graphics.setColour(ink.withAlpha(.92F));
        graphics.drawVerticalLine(x, mid - body, mid + body);
    }
}
} // namespace

WaveOverview::WaveOverview(audio::Deck id, app::LiveControls *controls)
    : juce::Slider(LinearHorizontal, NoTextBox), deck(id), live(controls),
      ink(style::deckColour(deck))
{
    setComponentID("wave-overview");
    setTitle(tr("Posición global del deck") + " " + style::deckLetter(deck));
    describeMarks();
    setWantsKeyboardFocus(true);
    setScrollWheelEnabled(false);
    textFromValueFunction = [](double value) { return secondsText(value); };
}

WaveOverview::~WaveOverview() { closeTransitionMenu(); }

void WaveOverview::show(const app::TrackInfo &track, const app::DeckControls &controls,
                        double positionSeconds, double durationSeconds, int zoomSeconds)
{
    auto source = !track.loading && durationSeconds > 0.0 ? track.waveform : nullptr;
    const auto nextMarks = waveDrawing::trackMarkers(track, &controls);
    const auto speed = waveDrawing::speedForTrack(
        &controls, !track.loading && durationSeconds > 0.0 ? track.generation : 0);
    const auto nextWindow = std::clamp(zoomSeconds, waveDrawing::kMinPlaybackSeconds,
                                       waveDrawing::kMaxPlaybackSeconds) *
                            speed;
    if (position != positionSeconds || duration != durationSeconds || window != nextWindow ||
        marks != nextMarks)
        repaint();
    position = positionSeconds;
    duration = durationSeconds;
    window = nextWindow;
    const auto transitionChanged = marks.entry != nextMarks.entry || marks.exit != nextMarks.exit;
    marks = nextMarks;
    updateMarkContext(track, controls);
    if (transitionChanged)
        describeMarks();
    if (waveform != source)
    {
        waveform = std::move(source);
        rebuild();
    }
}

void WaveOverview::setWaveOptions(bool bands, bool savedLoops)
{
    const auto changed = drawBands != bands;
    drawBands = bands;
    drawSavedLoops = savedLoops;
    if (changed)
        rebuild();
    else
        repaint();
}

void WaveOverview::setAccent(juce::Colour colour)
{
    if (ink == colour)
        return;
    ink = colour;
    rebuild();
}

void WaveOverview::setGrid(const grid::BeatGrid &next)
{
    if (beatGrid == next)
        return;
    beatGrid = next;
    rebuild();
}

void WaveOverview::rebuild()
{
    cache = {};
    if (waveform && getWidth() > 0 && getHeight() > 0)
    {
        cache = juce::Image{juce::Image::ARGB, getWidth(), getHeight(), true};
        juce::Graphics graphics{cache};
        const auto area = getLocalBounds().toFloat().reduced(4.F, 2.F);
        const waveDrawing::Window view{0., static_cast<double>(waveform->frameCount()) /
                                               waveform->sampleRate()};
        drawEnvelope(graphics, *waveform, area, ink, drawBands);
        waveDrawing::rhythmLines(graphics, area, view, beatGrid, *waveform, ink, true);
    }
    repaint();
}

void WaveOverview::paint(juce::Graphics &graphics)
{
    auto bounds = getLocalBounds().toFloat();
    graphics.setColour(style::kPanel);
    graphics.fillRoundedRectangle(bounds, 3.0F);
    if (duration > 0.0)
    {
        const auto area = bounds.reduced(4.0F, 2.0F);
        const auto at = [area, this](double time)
        {
            return area.getX() +
                   static_cast<float>(std::clamp(time / duration, 0.0, 1.0)) * area.getWidth();
        };
        const auto start = at(position - window / 2.0);
        const auto finish = at(position + window / 2.0);
        graphics.setColour(style::kText.withAlpha(0.13F));
        graphics.fillRect(start, area.getY(), finish - start, area.getHeight());
        graphics.setOpacity(1.0F);
        if (cache.isValid())
            graphics.drawImageAt(cache, 0, 0);
        graphics.setColour(style::kWell.withAlpha(0.35F));
        graphics.fillRect(area.getX(), area.getY(), at(position) - area.getX(), area.getHeight());
        const waveDrawing::Window view{
            0.0, duration, 1.F, waveDrawing::Channels::automatic, drawBands, drawSavedLoops};
        waveDrawing::markers(graphics, area, marks, view, ink, at(position), true);
        graphics.setColour(style::kSecondary);
        graphics.drawRect({start, area.getY(), finish - start, area.getHeight()}, 1.0F);
        waveDrawing::playhead(graphics, area, at(position));
        if (!juce::approximatelyEqual(position, getValue()))
        {
            graphics.setColour(style::kFocus);
            graphics.fillRect(at(getValue()) - 1.0F, area.getY(), 2.0F, area.getHeight());
        }
    }
    if (hasKeyboardFocus(false))
        style::drawFocus(graphics, bounds);
}

void WaveOverview::resized()
{
    juce::Slider::resized();
    rebuild();
}

auto WaveOverview::keyPressed(const juce::KeyPress &key) -> bool
{
    if (key.isKeyCode(juce::KeyPress::F10Key) && key.getModifiers().isShiftDown())
    {
        openTransitionMenu(position, getScreenBounds());
        return true;
    }
    if (key.isKeyCode(juce::KeyPress::leftKey) || key.isKeyCode(juce::KeyPress::rightKey))
    {
        const auto step = key.isKeyCode(juce::KeyPress::leftKey) ? -1.0 : 1.0;
        setValue(getValue() + step, juce::sendNotificationSync);
        return true;
    }
    return juce::Slider::keyPressed(key);
}

} // namespace dj::ui
