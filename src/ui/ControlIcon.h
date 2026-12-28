#pragma once

#include "ui/CabinetStyle.h"

namespace dj::ui
{
inline void drawControlIcon(juce::Graphics &graphics, const juce::String &name, float x, float y)
{
    juce::Path icon;
    if (name == "play")
    {
        icon.addTriangle(5.0F, 3.0F, 15.0F, 9.0F, 5.0F, 15.0F);
        graphics.fillPath(icon, juce::AffineTransform::translation(x, y));
        return;
    }
    if (name == "pause")
    {
        graphics.fillRect(x + 4.0F, y + 3.0F, 3.0F, 12.0F);
        graphics.fillRect(x + 11.0F, y + 3.0F, 3.0F, 12.0F);
        return;
    }
    if (name == "start")
    {
        icon.addTriangle(14.0F, 3.0F, 6.0F, 9.0F, 14.0F, 15.0F);
        icon.addRectangle(3.0F, 3.0F, 1.8F, 12.0F);
        graphics.fillPath(icon, juce::AffineTransform::translation(x, y));
        return;
    }
    if (name == "load")
    {
        icon.startNewSubPath(2.0F, 14.5F);
        icon.lineTo(2.0F, 3.5F);
        icon.lineTo(7.2F, 3.5F);
        icon.lineTo(9.3F, 6.1F);
        icon.lineTo(15.6F, 6.1F);
        icon.lineTo(15.6F, 8.4F);
        icon.startNewSubPath(2.0F, 14.5F);
        icon.lineTo(5.1F, 8.4F);
        icon.lineTo(17.0F, 8.4F);
        icon.lineTo(14.0F, 14.5F);
        icon.closeSubPath();
    }
    else if (name == "cancel")
    {
        icon.startNewSubPath(4.0F, 4.0F);
        icon.lineTo(14.0F, 14.0F);
        icon.startNewSubPath(14.0F, 4.0F);
        icon.lineTo(4.0F, 14.0F);
    }
    else if (name == "clips-toggle")
    {
        icon.addRectangle(1.F, 3.F, 8.F, 4.F);
        icon.addRectangle(12.F, 3.F, 4.F, 4.F);
        icon.addRectangle(1.F, 11.F, 4.F, 4.F);
        icon.addRectangle(8.F, 11.F, 8.F, 4.F);
    }
    else if (name == "recording-toggle")
    {
        graphics.setColour(style::kDanger);
        graphics.fillEllipse(x + 3.F, y + 3.F, 12.F, 12.F);
        return;
    }
    else if (name.startsWith("grid-open-"))
    {
        for (int i = 0; i < 5; ++i)
        {
            const float h = i % 2 == 0 ? 12.F : 6.F;
            graphics.fillRect(x + 2.F + static_cast<float>(i) * 3.F, y + 9.F - h * .5F, 1.F, h);
        }
        return;
    }
    else if (name == "output" || name == "cabin-tab")
    {
        icon.startNewSubPath(2.0F, 5.0F);
        icon.lineTo(5.0F, 5.0F);
        icon.startNewSubPath(9.0F, 5.0F);
        icon.lineTo(16.0F, 5.0F);
        icon.addEllipse(5.0F, 3.0F, 4.0F, 4.0F);
        icon.startNewSubPath(2.0F, 13.0F);
        icon.lineTo(10.0F, 13.0F);
        icon.startNewSubPath(14.0F, 13.0F);
        icon.lineTo(16.0F, 13.0F);
        icon.addEllipse(10.0F, 11.0F, 4.0F, 4.0F);
    }
    graphics.strokePath(
        icon,
        juce::PathStrokeType{1.4F, juce::PathStrokeType::curved, juce::PathStrokeType::rounded},
        juce::AffineTransform::translation(x, y));
}
} // namespace dj::ui
