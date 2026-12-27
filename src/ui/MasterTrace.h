#pragma once

#include "app/Session.h"
#include "app/Text.h"
#include "ui/CabinetStyle.h"

namespace dj::ui
{
// The last two seconds of actual master samples. One envelope combines both
// channels without downmixing, so opposite-polarity signals stay visible.
class MasterTrace final : public juce::Component
{
  public:
    MasterTrace() { setTitle(tr("Onda del máster estéreo · últimos dos segundos")); }

    void show(app::Session &session, const app::ViewState &view)
    {
        std::array<audio::ScopePoint, 64> incoming{};
        const auto count = session.readScope(incoming);
        const bool changed = connected != view.engine.connected || route != view.route;
        if (changed)
        {
            route = view.route;
            connected = view.engine.connected;
            history.fill({});
            next = 0;
            lastSequence = 0;
        }
        for (std::size_t i = 0; i < count; ++i)
        {
            if (incoming[i].sequence != lastSequence + 1)
            {
                history.fill({});
                next = 0;
            }
            lastSequence = incoming[i].sequence;
            history[next] = incoming[i];
            next = (next + 1) % history.size();
        }
        if (count != 0 || changed)
            repaint();
    }

    void paint(juce::Graphics &g) override
    {
        if (!connected || getWidth() < 175)
            return;
        auto area = getLocalBounds().reduced(3, 2);
        g.setFont(style::font(13, true));
        g.setColour(style::kSecondary);
        g.drawText(tr("Máster"), area.removeFromLeft(54), juce::Justification::centredLeft);
        g.setColour(style::kDeck);
        g.fillRoundedRectangle(area.toFloat(), 4);
        area.reduce(5, 3);
        const int width = area.getWidth();
        const float centre = static_cast<float>(area.getCentreY());
        const float scale = static_cast<float>(area.getHeight()) * .5F;
        g.setColour(style::kRail);
        g.fillRect(area.getX(), area.getCentreY(), width, 1);
        g.setColour(style::kDeckA);
        for (int x = 0; x < width; ++x)
        {
            const auto point = column(static_cast<std::size_t>(x), static_cast<std::size_t>(width));
            if (point.maximum != 0 || point.minimum != 0)
                g.drawVerticalLine(area.getX() + x, centre - point.maximum * scale,
                                   centre - point.minimum * scale + 1);
        }
    }

  private:
    auto column(std::size_t x, std::size_t width) const -> audio::ScopePoint
    {
        auto value = audio::ScopePoint{1, -1};
        for (auto i = x * history.size() / width; i < (x + 1) * history.size() / width; ++i)
        {
            const auto &point = history[(next + i) % history.size()];
            value.minimum = std::min(value.minimum, point.minimum);
            value.maximum = std::max(value.maximum, point.maximum);
        }
        return value;
    }

    std::array<audio::ScopePoint, 400> history{};
    std::size_t next{};
    std::uint64_t lastSequence{};
    juce::String route;
    bool connected{};
};
} // namespace dj::ui
