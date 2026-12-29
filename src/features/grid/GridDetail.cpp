#include "features/grid/GridPanel.h"

#include "app/GridStudio.h"
#include "app/Text.h"
#include "ui/WaveDrawing.h"

#include <algorithm>
#include <cmath>

namespace dj::ui
{
namespace
{
constexpr double kWindowSeconds = 2.0;
constexpr int kClockStepMs = 250;
constexpr double kMillisecondsInSecond = 1000.0;

auto canSeek(const app::GridEdit &edit) -> bool
{
    return edit.available && !edit.saving && edit.rate > 0 && edit.frames > 0;
}

auto toFrames(double seconds, unsigned rate) -> std::int64_t
{
    return std::llround(seconds * rate);
}
} // namespace

auto GridPanel::clock(double seconds) -> juce::String
{
    const auto ms = std::llround(seconds * kMillisecondsInSecond);
    return juce::String(ms / 60000).paddedLeft('0', 2) + ":" +
           juce::String(ms / 1000 % 60).paddedLeft('0', 2) + "." +
           juce::String(ms % 1000).paddedLeft('0', 3);
}

GridPanel::Detail::Detail(app::GridStudio &model)
    : juce::Slider(LinearHorizontal, NoTextBox), studio(model)
{
    setComponentID("grid-fine");
    setWantsKeyboardFocus(true);
    setScrollWheelEnabled(false);
    setNumDecimalPlacesToDisplay(0);
    setMouseCursor(juce::MouseCursor::CrosshairCursor);
    setDescription(tr("Usa las flechas para mover el cabezal 1 milisegundo. "
                      "Mantén Mayús para moverlo 10 milisegundos."));
    setTooltip(getDescription());
    textFromValueFunction = [this](double value)
    {
        const auto rate = studio.current().rate;
        return rate > 0 ? GridPanel::clock(value / rate) : tr("—");
    };
    onValueChange = [this]
    {
        if (canSeek(studio.current()))
            studio.seek(std::llround(getValue()));
    };
}

void GridPanel::Detail::update()
{
    const auto title = tr("Posición de ajuste fino del deck ") + style::deckLetter(studio.deck());
    if (getTitle() != title)
        setTitle(title);
    const auto &edit = studio.current();
    setEnabled(canSeek(edit));
    const auto end = static_cast<double>(std::max<std::int64_t>(1, edit.frames));
    const auto interval =
        static_cast<double>(std::max<std::int64_t>(1, toFrames(0.001, edit.rate)));
    if (getMaximum() != end || getInterval() != interval)
        setRange(0.0, end, interval);
    setValue(static_cast<double>(edit.position), juce::dontSendNotification);
    if (isShowing())
        repaint();
}

auto GridPanel::Detail::plot() const -> juce::Rectangle<float>
{
    return getLocalBounds().toFloat().reduced(1.0F);
}

void GridPanel::Detail::paint(juce::Graphics &graphics)
{
    const auto &edit = studio.current();
    const auto bounds = getLocalBounds().toFloat();
    graphics.setColour(style::kDeck);
    graphics.fillRect(bounds);
    graphics.setColour(style::kRule);
    graphics.drawRect(bounds);
    if (edit.available && edit.waveform && edit.rate > 0)
        paintWave(graphics, edit);
    else
    {
        graphics.setColour(style::kSecondary);
        graphics.setFont(style::font(14.0F));
        graphics.drawText(tr("Sin onda disponible"), bounds, juce::Justification::centred);
    }
    if (hasKeyboardFocus(false))
        style::drawFocus(graphics, bounds);
}

void GridPanel::Detail::paintWave(juce::Graphics &graphics, const app::GridEdit &edit) const
{
    auto area = plot();
    const auto tickArea = area.removeFromBottom(14.0F);
    const auto positionSeconds = static_cast<double>(edit.position) / edit.rate;
    const waveDrawing::Window view{positionSeconds - kWindowSeconds / 2.0, kWindowSeconds};
    const auto ink = style::deckColour(studio.deck(), colours);
    graphics.setColour(ink);
    waveDrawing::peaks(graphics, *edit.waveform, area.reduced(0, 14.0F), view, edit.mono);
    waveDrawing::beats(graphics, area, view, edit.draft, *edit.waveform, ink);
    const auto line = area.withTrimmedTop(14.0F);
    const auto x = line.getCentreX();
    const auto y = line.getY();
    waveDrawing::playhead(graphics, line, x);
    juce::Path needle;
    needle.addTriangle(x - 5.0F, y, x + 5.0F, y, x, y + 6.0F);
    graphics.fillPath(needle);
    paintScale(graphics, tickArea, view.start, static_cast<double>(edit.frames) / edit.rate);
}

void GridPanel::Detail::paintScale(juce::Graphics &graphics, juce::Rectangle<float> area,
                                   double start, double duration) const
{
    const auto step = kClockStepMs / kMillisecondsInSecond;
    const auto first = static_cast<std::int64_t>(std::ceil(std::max(0.0, start) / step));
    const auto limit =
        static_cast<std::int64_t>(std::floor(std::min(start + kWindowSeconds, duration) / step));
    graphics.setColour(style::kSecondary);
    graphics.setFont(style::numberFont(11.0F));
    for (auto tick = first; tick <= limit; ++tick)
    {
        const auto seconds = static_cast<double>(tick) * step;
        const auto x =
            area.getX() + area.getWidth() * static_cast<float>((seconds - start) / kWindowSeconds);
        if (x + 67.0F <= area.getRight())
            graphics.drawText(GridPanel::clock(seconds),
                              juce::Rectangle<float>{x, area.getY(), 67.0F, area.getHeight()},
                              juce::Justification::centredLeft);
    }
}

auto GridPanel::Detail::seekableGesture() const -> bool
{
    const auto &edit = studio.current();
    return dragging && dragDeck == studio.deck() && generation == edit.generation &&
           canSeek(edit) && plot().getWidth() > 0.0F;
}

void GridPanel::Detail::seekOffset(double pixels)
{
    const auto &edit = studio.current();
    const auto offset = toFrames(pixels * kWindowSeconds / plot().getWidth(), edit.rate);
    studio.seek(std::clamp(dragPosition + offset, std::int64_t{0}, edit.frames));
}

void GridPanel::Detail::mouseDown(const juce::MouseEvent &event)
{
    const auto &edit = studio.current();
    dragging = canSeek(edit) && event.mods.isLeftButtonDown();
    if (!dragging)
        return;
    grabKeyboardFocus();
    dragDeck = studio.deck();
    generation = edit.generation;
    dragPosition = edit.position;
}

void GridPanel::Detail::mouseDrag(const juce::MouseEvent &event)
{
    const auto distance = event.getDistanceFromDragStartX();
    if (seekableGesture() && event.mouseWasDraggedSinceMouseDown())
        seekOffset(-static_cast<double>(distance));
}

void GridPanel::Detail::mouseUp(const juce::MouseEvent &event)
{
    if (seekableGesture())
    {
        if (!event.mouseWasDraggedSinceMouseDown())
            seekOffset(event.position.getX() - plot().getCentreX());
        else
            seekOffset(-static_cast<double>(event.getDistanceFromDragStartX()));
    }
    dragging = false;
}

void GridPanel::Detail::step(int milliseconds)
{
    const auto &edit = studio.current();
    if (canSeek(edit))
    {
        const auto delta = toFrames(milliseconds / kMillisecondsInSecond, edit.rate);
        studio.seek(std::clamp(edit.position + delta, std::int64_t{0}, edit.frames));
    }
}

auto GridPanel::Detail::keyPressed(const juce::KeyPress &key) -> bool
{
    const auto stepMs = key.getModifiers().isShiftDown() ? 10 : 1;
    using juce::KeyPress;
    const auto code = key.getKeyCode();
    if (code == KeyPress::leftKey || code == KeyPress::downKey)
        step(-stepMs);
    else if (code == KeyPress::rightKey || code == KeyPress::upKey)
        step(stepMs);
    else if ((code == KeyPress::homeKey || code == KeyPress::endKey) && canSeek(studio.current()))
        studio.seek(code == KeyPress::homeKey ? 0 : studio.current().frames);
    else
        return false;
    return true;
}
} // namespace dj::ui
