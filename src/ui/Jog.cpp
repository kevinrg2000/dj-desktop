#include "ui/DeckPads.h"

#include "app/LiveControls.h"
#include "app/Text.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace dj::ui
{
namespace
{
constexpr auto kFullTurn = juce::MathConstants<float>::twoPi;
constexpr auto kTurnsPerSecond = 5.0 / 9.0;

auto radialPoint(juce::Point<float> centre, float angle, float radius) -> juce::Point<float>
{
    return centre + juce::Point<float>{std::sin(angle), -std::cos(angle)} * radius;
}

void strokeRing(juce::Graphics &graphics, juce::Rectangle<float> bounds, float diameter,
                juce::Colour ink, float width)
{
    graphics.setColour(ink);
    graphics.drawEllipse(bounds.withSizeKeepingCentre(diameter, diameter), width);
}
class JogReadout final : public juce::AccessibilityTextValueInterface
{
  public:
    JogReadout(const juce::String &state, const juce::String &time) : caption(state), elapsed(time)
    {
    }
    auto isReadOnly() const -> bool override { return true; }
    auto getCurrentValueAsString() const -> juce::String override
    {
        return caption + " · " + elapsed;
    }
    void setValueAsString(const juce::String &) override {}

  private:
    const juce::String &caption;
    const juce::String &elapsed;
};
} // namespace

auto formatDeckTime(double seconds) -> juce::String
{
    constexpr int kTenthsPerSecond{10};
    constexpr int kSecondsPerMinute{60};
    const auto value = std::isfinite(seconds) ? std::clamp(seconds, 0.0, 359'999.0) : 0.0;
    const auto tenths = static_cast<int>(value * kTenthsPerSecond);
    const auto wholeSeconds = tenths / kTenthsPerSecond;
    return juce::String{wholeSeconds / kSecondsPerMinute}.paddedLeft('0', 2) + ":" +
           juce::String{wholeSeconds % kSecondsPerMinute}.paddedLeft('0', 2) + "." +
           juce::String{tenths % kTenthsPerSecond};
}

void DeckPads::Jog::show(const audio::DeckSnapshot &snapshot, const app::DeckControls &state,
                         const juce::String &status)
{
    const auto loaded = isEnabled() && snapshot.durationSeconds > 0.0;
    const auto position = loaded ? snapshot.positionSeconds : 0.0;
    const auto nextProgress =
        loaded ? std::clamp(position / snapshot.durationSeconds, 0.0, 1.0) : 0.0;
    const auto nextAngle =
        std::fmod(position * kTurnsPerSecond, 1.0) * static_cast<double>(kFullTurn) +
        (snapshot.state == audio::State::playing && !state.scratch ? state.jogAngle : 0.0);
    const auto nextElapsed = loaded ? formatDeckTime(position) : tr("—");
    const auto nextRemaining = loaded
                                   ? tr("−") + formatDeckTime(snapshot.durationSeconds - position)
                                   : style::deckLetter(controls.deck);
    const auto nextCaption = status.toUpperCase();
    if (nextProgress == progress && nextAngle == angle && state.touch == touched &&
        nextElapsed == elapsed && nextRemaining == remaining && nextCaption == caption)
        return;

    progress = nextProgress;
    angle = nextAngle;
    touched = state.touch;
    elapsed = nextElapsed;
    remaining = nextRemaining;
    caption = nextCaption;
    repaint();
}

void DeckPads::Jog::updateFace(int pixels)
{
    if (face.getWidth() == pixels)
        return;

    face = juce::Image{juce::Image::ARGB, pixels, pixels, true};
    juce::Graphics graphics{face};
    const auto size = static_cast<float>(pixels);
    const auto scale = size / 200.0F;
    const juce::Rectangle<float> bounds{0.0F, 0.0F, size, size};
    const auto centre = bounds.getCentre();
    graphics.setColour(style::kWell);
    graphics.fillEllipse(bounds.reduced(1.0F));
    strokeRing(graphics, bounds, size * 0.982F, style::kRail, 1.5F * scale);
    strokeRing(graphics, bounds, size * 0.82F, style::kRule, 3.0F * scale);
    constexpr int kTickCount{120};
    for (int i = 0; i < kTickCount; ++i)
    {
        const auto major = i % 5 == 0;
        const auto tick = kFullTurn * static_cast<float>(i) / static_cast<float>(kTickCount);
        graphics.setColour(major ? style::kSecondary : style::kRail);
        graphics.drawLine({radialPoint(centre, tick, size * 0.47F),
                           radialPoint(centre, tick, size * (major ? 0.435F : 0.455F))},
                          (major ? 2.0F : 1.0F) * scale);
    }
    for (int i = 0; i < 5; ++i)
        strokeRing(graphics, bounds, size * (0.77F - static_cast<float>(i) * 0.03F), style::kRule,
                   scale);

    const auto label = bounds.reduced(size * 0.21F);
    graphics.setColour(style::kDeck.interpolatedWith(style::kPanel, 0.5F));
    graphics.fillEllipse(label);
    graphics.setColour(style::kRule);
    graphics.drawEllipse(label, 1.5F * scale);
}

void DeckPads::Jog::drawReadout(juce::Graphics &graphics, float radius) const
{
    const auto centre = getLocalBounds().getCentre();
    const auto width = juce::roundToInt(radius * 1.09F);
    const auto row = [&](float offset, float size)
    {
        const auto height = juce::roundToInt(size + 3.0F);
        return juce::Rectangle<int>{0, 0, width, height}.withCentre(
            centre.translated(0, juce::roundToInt(radius * offset)));
    };
    const auto statusFont = std::clamp(radius * 0.13F, 10.0F, 16.0F);
    const auto timeFont = std::clamp(radius * 0.28F, 16.0F, 34.0F);
    const auto remainingFont = std::clamp(radius * 0.17F, 11.0F, 20.0F);
    graphics.setColour(controls.accentText);
    graphics.setFont(style::font(statusFont, true));
    graphics.drawFittedText(caption, row(-0.29F, statusFont), juce::Justification::centred, 1);
    graphics.setColour(style::kText);
    graphics.setFont(style::numberFont(timeFont));
    graphics.drawFittedText(elapsed, row(0.0F, timeFont), juce::Justification::centred, 1);
    graphics.setColour(style::kSecondary);
    graphics.setFont(style::numberFont(remainingFont));
    graphics.drawFittedText(remaining, row(0.25F, remainingFont), juce::Justification::centred, 1);
}

void DeckPads::Jog::paint(juce::Graphics &graphics)
{
    if (getWidth() <= 0)
        return;
    const auto body = getLocalBounds().toFloat();
    const auto scale = graphics.getInternalContext().getPhysicalPixelScaleFactor();
    updateFace(std::max(1, juce::roundToInt(body.getWidth() * scale)));
    graphics.drawImage(face, body);

    const auto radius = body.getWidth() / 2.0F;
    const auto centre = body.getCentre();
    if (isEnabled())
    {
        graphics.setColour(controls.accent);
        if (progress > 0.0)
        {
            auto groove = body.reduced(radius * 0.18F);
            juce::Path arc;
            arc.addCentredArc(centre.x, centre.y, groove.getWidth() / 2.0F,
                              groove.getHeight() / 2.0F, 0.0F, 0.0F,
                              static_cast<float>(progress) * kFullTurn, true);
            graphics.strokePath(arc, juce::PathStrokeType{radius * 0.042F});
        }
        const auto radians = static_cast<float>(angle);
        graphics.drawLine({radialPoint(centre, radians, radius * 0.78F),
                           radialPoint(centre, radians, radius * 0.61F)},
                          radius * (touched ? 0.06F : 0.042F));
    }
    drawReadout(graphics, radius);
    if (hasKeyboardFocus(false))
        style::drawFocus(graphics, body);
}

auto DeckPads::Jog::createAccessibilityHandler() -> std::unique_ptr<juce::AccessibilityHandler>
{
    juce::AccessibilityHandler::Interfaces interfaces;
    interfaces.value = std::make_unique<JogReadout>(caption, elapsed);
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::slider,
                                                        juce::AccessibilityActions{},
                                                        std::move(interfaces));
}

void DeckPads::Jog::mouseDown(const juce::MouseEvent &event)
{
    if (!isEnabled() || !event.mods.isLeftButtonDown())
        return;
    if (isShowing())
        grabKeyboardFocus();
    previous = event.position;
    controls.send("touch", 1.0F);
    mouseHeld = true;
}

void DeckPads::Jog::mouseDrag(const juce::MouseEvent &event)
{
    if (!mouseHeld)
        return;
    const auto change = event.position - previous;
    previous = event.position;
    controls.send("jog", (change.x - change.y) * 0.2F);
}

void DeckPads::Jog::mouseUp(const juce::MouseEvent &) { endGesture(false); }

auto DeckPads::Jog::keyPressed(const juce::KeyPress &key) -> bool
{
    if (key.isKeyCode(juce::KeyPress::escapeKey) && mouseHeld)
    {
        endGesture(true);
        return true;
    }
    if (!isEnabled() ||
        (!key.isKeyCode(juce::KeyPress::leftKey) && !key.isKeyCode(juce::KeyPress::rightKey)))
        return false;
    if (!mouseHeld)
        controls.send("touch", 1.0F);
    controls.send("jog", key.isKeyCode(juce::KeyPress::leftKey) ? -2.0F : 2.0F);
    if (!mouseHeld)
        controls.send("touch", 0.0F);
    return true;
}

void DeckPads::Jog::endGesture(bool cancelled)
{
    if (mouseHeld)
        controls.send(cancelled ? "touchCancel" : "touch", cancelled ? 1.0F : 0.0F);
    mouseHeld = false;
    repaint();
}

void DeckPads::Jog::focusLost(FocusChangeType) { endGesture(true); }

void DeckPads::Jog::enablementChanged()
{
    if (!isEnabled())
        endGesture(true);
}
} // namespace dj::ui
