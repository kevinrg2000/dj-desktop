#include "features/library/BrowserFavorites.h"

#include "app/Text.h"
#include "features/library/BrowserTable.h"

#include <memory>
#include <utility>

namespace dj::ui
{
void drawFavoriteStar(juce::Graphics &graphics, juce::Rectangle<int> bounds, bool filled)
{
    constexpr auto radius = 8.0F;
    juce::Path star;
    star.addStar(bounds.toFloat().getCentre(), 5, radius * 0.47F, radius, 0.0F);
    graphics.setColour(filled ? juce::Colour{0xffffdb68} : style::kSecondary);
    if (filled)
        graphics.fillPath(star);
    else
        graphics.strokePath(star, juce::PathStrokeType{1.35F, juce::PathStrokeType::curved});
}

class BrowserTable::FavoriteButton final : public juce::Button
{
  public:
    explicit FavoriteButton(BrowserTable &owner) : juce::Button(tr("Favorita"))
    {
        setComponentID("library-row-favorite");
        setToggleable(true);
        setMouseClickGrabsKeyboardFocus(false);
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        onClick = [this, &owner]
        {
            if (track > 0 && owner.onFavorite)
                owner.onFavorite(track, !getToggleState());
        };
    }

    void update(const BrowserRow &row)
    {
        if (track != row.trackId)
        {
            pressedTrack = 0;
            if (hasKeyboardFocus(false))
                giveAwayKeyboardFocus();
        }
        track = row.trackId;
        setToggleState(row.favorite, juce::dontSendNotification);
        const auto action = row.favorite ? tr("Quitar de Favoritas") : tr("Añadir a Favoritas");
        setTitle(action + " · " + row.title);
        setTooltip(action);
    }

    void mouseDown(const juce::MouseEvent &event) override
    {
        if (event.getNumberOfClicks() != 1 || event.mods.isPopupMenu() ||
            !event.mods.isLeftButtonDown())
            return;
        pressedTrack = track;
        juce::Button::mouseDown(event);
    }

    void mouseUp(const juce::MouseEvent &event) override
    {
        if (std::exchange(pressedTrack, 0) != track || event.mouseWasDraggedSinceMouseDown())
            setState(buttonNormal);
        else
            juce::Button::mouseUp(event);
    }

    auto keyPressed(const juce::KeyPress &press) -> bool override
    {
        if (!isEnabled() || (!press.isKeyCode(juce::KeyPress::spaceKey) &&
                             !press.isKeyCode(juce::KeyPress::returnKey)))
            return false;
        onClick();
        return true;
    }

    void paintButton(juce::Graphics &graphics, bool hovered, bool pressed) override
    {
        const auto bounds = getLocalBounds();
        if (hovered || pressed)
        {
            graphics.setColour(style::kText.withAlpha(pressed ? 0.18F : 0.10F));
            graphics.fillRoundedRectangle(bounds.toFloat().reduced(2.0F), 4.0F);
        }
        drawFavoriteStar(graphics, bounds, getToggleState());
        if (hasKeyboardFocus(false))
            style::drawFocus(graphics, bounds.toFloat().reduced(2.0F));
    }

  private:
    class FavoriteAccessibility final : public juce::AccessibilityHandler
    {
      public:
        explicit FavoriteAccessibility(FavoriteButton &control)
            : juce::AccessibilityHandler(
                  control, juce::AccessibilityRole::button,
                  juce::AccessibilityActions{}
                      .addAction(juce::AccessibilityActionType::press, control.onClick)
                      .addAction(juce::AccessibilityActionType::toggle, control.onClick)),
              button(control)
        {
        }

        auto getCurrentState() const -> juce::AccessibleState override
        {
            const auto state = juce::AccessibilityHandler::getCurrentState().withCheckable();
            return button.getToggleState() ? state.withChecked() : state;
        }

      private:
        FavoriteButton &button;
    };

    auto createAccessibilityHandler() -> std::unique_ptr<juce::AccessibilityHandler> override
    {
        // Both actions request the change. The catalog owns the checked state.
        return std::make_unique<FavoriteAccessibility>(*this);
    }

    library::Id track{}, pressedTrack{};
};

auto BrowserTable::refreshComponentForCell(int row, int column, bool, juce::Component *existing)
    -> juce::Component *
{
    std::unique_ptr<juce::Component> previous{existing};
    if (column != favoriteStar || !juce::isPositiveAndBelow(row, getNumRows()))
        return nullptr;
    const auto &item = displayRow(row);
    if (item.trackId <= 0 || item.markFolder)
        return nullptr;
    if (auto *button = static_cast<FavoriteButton *>(existing))
    {
        button->update(item);
        return previous.release();
    }
    auto button = std::make_unique<FavoriteButton>(*this);
    button->update(item);
    return button.release();
}
} // namespace dj::ui
