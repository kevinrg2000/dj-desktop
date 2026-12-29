#include "ConsoleKnob.h"
#include "app/Text.h"

namespace dj::ui
{
ConsoleKnob::ConsoleKnob() : juce::Slider(RotaryHorizontalVerticalDrag, NoTextBox)
{
    setWantsKeyboardFocus(true);
    setRange(0, 1, .001);
    setScrollWheelEnabled(false);
    setMouseDragSensitivity(150);
    onDragStart = [this] { dragging = true; };
    onDragEnd = [this] { dragging = false; };
}
void ConsoleKnob::setPresentation(Presentation next)
{
    if (presentation == next)
        return;
    presentation = next;
    setSliderStyle(next == Presentation::horizontal ? LinearHorizontal
                                                    : RotaryHorizontalVerticalDrag);
    repaint();
}
void ConsoleKnob::setAccent(juce::Colour colour)
{
    if (ink == colour)
        return;
    ink = colour;
    repaint();
}

void ConsoleKnob::connect(app::LiveControls &controller, const juce::String &id,
                          const juce::String &name, float home, juce::Colour colour)
{
    controls = &controller;
    action = id;
    caption = name;
    setAccent(colour);
    bipolar = home == .5F && id.containsChar('.');
    setTitle(name +
             (id.containsChar('.') ? " " + id.substring(0, 1).toUpperCase() : juce::String{}));
    setTooltip(getTitle() + tr(" · Arrastra para ajustar. Doble clic para restablecer."));
    setDoubleClickReturnValue(true, home);
    textFromValueFunction = [this](double v)
    {
        const int n = juce::roundToInt(bipolar ? (2 * v - 1) * 100 : v * 100);
        return (bipolar && n > 0 ? juce::String("+") : juce::String{}) + juce::String(n) + "%";
    };
    setValue(home, juce::dontSendNotification);
    onValueChange = [this, &controller, id]
    { controller.dispatch(id, static_cast<float>(getValue())); };
}
void ConsoleKnob::show(float v)
{
    const auto wait = controls ? controls->waitingAt(action) : std::nullopt;
    if (wait != physical)
    {
        physical = wait;
        repaint();
    }
    if (!dragging)
        setValue(v, juce::dontSendNotification);
}
auto ConsoleKnob::getTooltip() -> juce::String
{
    return juce::Slider::getTooltip() + " " + getTextFromValue(getValue());
}

void ConsoleKnob::paint(juce::Graphics &g)
{
    auto area = getLocalBounds().reduced(2, 1);
    if (presentation == Presentation::horizontal)
        drawHorizontal(g, area);
    else
    {
        const auto stack = presentation == Presentation::stacked;
        auto label = stack ? area.removeFromBottom(13) : area.removeFromRight(27);
        const auto size = std::min({area.getWidth(), area.getHeight(), 44});
        if (size > 4)
            drawDial(g, area.withSizeKeepingCentre(size, size).toFloat().reduced(2));
        g.setColour(style::kSecondary);
        g.setFont(style::font(12.F));
        g.drawFittedText(caption, label,
                         stack ? juce::Justification::centred : juce::Justification::centredLeft,
                         1);
    }
    if (hasKeyboardFocus(false))
        style::drawFocus(g, getLocalBounds().toFloat());
}

void ConsoleKnob::drawDial(juce::Graphics &g, juce::Rectangle<float> b) const
{
    const float angle = 2.4F * (static_cast<float>(getValue()) * 2 - 1);
    const float start = bipolar ? 0.F : -2.4F;
    const auto ring = [&](float a, float z, juce::Colour c)
    {
        juce::Path path;
        path.addCentredArc(b.getCentreX(), b.getCentreY(), b.getWidth() * .5F, b.getHeight() * .5F,
                           0, a, z, true);
        g.setColour(c);
        g.strokePath(path, juce::PathStrokeType(2.4F));
    };
    ring(-2.4F, 2.4F, style::kRail);
    ring(std::min(start, angle), std::max(start, angle), ink);
    g.setColour(isMouseOverOrDragging() ? style::kRule : style::kPanel);
    g.fillEllipse(b.reduced(3));
    const auto c = b.getCentre();
    g.setColour(style::kText);
    g.drawLine({c.getPointOnCircumference(2.F, angle),
                c.getPointOnCircumference(b.getWidth() * .5F - 3, angle)},
               2);
    if (physical)
    {
        const float theta = 2.4F * (2 * *physical - 1);
        const auto outer = b.getWidth() * .5F + 1;
        juce::Path pointer;
        pointer.startNewSubPath(c.getPointOnCircumference(outer - 5, theta));
        pointer.lineTo(c.getPointOnCircumference(outer, theta - .21F));
        pointer.lineTo(c.getPointOnCircumference(outer, theta + .21F));
        pointer.closeSubPath();
        g.setColour(style::kFocus);
        g.strokePath(pointer, juce::PathStrokeType(1.5F));
    }
}

void ConsoleKnob::drawHorizontal(juce::Graphics &g, juce::Rectangle<int> area) const
{
    auto rail = area.toFloat().reduced(6.F, 0.F);
    rail = rail.withSizeKeepingCentre(rail.getWidth(), 6.F);
    g.setColour(style::kWell);
    g.fillRoundedRectangle(rail, 3.F);
    g.setColour(style::kRail);
    g.drawRoundedRectangle(rail, 3.F, 1.F);
    const auto x = getPositionOfValue(getValue());
    g.setColour(ink);
    g.fillRoundedRectangle(x - 9.F, rail.getCentreY() - 6.F, 18.F, 12.F, 6.F);
    if (physical)
    {
        g.setColour(style::kFocus);
        const auto pickup = getPositionOfValue(*physical);
        g.drawLine(pickup, rail.getY() - 4.F, pickup, rail.getBottom() + 4.F, 1.F);
    }
}
} // namespace dj::ui
