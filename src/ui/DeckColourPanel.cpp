#include "ui/DeckColourPanel.h"

#include "app/Text.h"
#include "ui/Cabin.h"
#include <cmath>

namespace dj::ui
{
namespace
{
constexpr int kColumns = 5, kGroupHeight = 170, kFirstGroup = 145;
constexpr auto kCentre = juce::Justification::centred;

void drawSample(juce::Graphics &g, juce::Rectangle<int> row, audio::Deck deck,
                app::DeckColours pair)
{
    const auto fill = style::deckColour(deck, pair);
    const auto block = row.removeFromLeft(31);
    g.setColour(fill);
    g.fillRoundedRectangle(block.toFloat(), 3.F);
    g.setColour(style::textOnDeckColour(fill));
    g.setFont(style::font(18.F, true));
    g.drawText(style::deckLetter(deck), block, kCentre);
    g.setColour(style::deckText(deck, pair));
    g.setFont(style::font(15.F, true));
    g.drawText(tr(style::deckInk(deck, pair).name), row.removeFromRight(92),
               juce::Justification::centredRight);
    row.removeFromLeft(12);
    g.setColour(fill);
    // Illustrative, deterministic envelope. No audio buffers or live transport.
    for (int i = 0; i < row.getWidth(); ++i)
    {
        const auto x = static_cast<float>(i) + (deck == audio::Deck::a ? 0.F : 31.F);
        const auto height = 2.F + std::abs(std::sin(x * .081F) * 7.F + std::cos(x * .17F) * 3.F +
                                           std::sin(x * 1.7F) * 2.F);
        g.fillRect(static_cast<float>(row.getX() + i),
                   static_cast<float>(row.getCentreY()) - height, 1.F, 2.F * height);
    }
    g.setColour(style::kWell);
    g.fillRect(row.getCentreX() - 2, row.getY(), 5, row.getHeight());
    g.setColour(style::kText);
    g.fillRect(row.getCentreX(), row.getY(), 1, row.getHeight());
}
} // namespace

void DeckColourPanel::Swatch::paintButton(juce::Graphics &g, bool over, bool pressed)
{
    auto area = getLocalBounds();
    const auto bar = area.removeFromTop(32).toFloat().reduced(6.F, 4.F);
    g.setColour(ink);
    g.fillRoundedRectangle(bar, 4.F);
    if (getToggleState())
    {
        g.setColour(style::textOnDeckColour(ink));
        const auto x = bar.getCentreX(), y = bar.getCentreY();
        g.drawLine(x - 7, y, x - 2, y + 5, 3.F);
        g.drawLine(x - 2, y + 5, x + 7, y - 5, 3.F);
    }
    if (hasKeyboardFocus(false))
        style::drawFocus(g, bar.expanded(4.F));
    else if (over || pressed || getToggleState())
    {
        g.setColour(getToggleState() ? style::kText : style::kScale);
        g.drawRoundedRectangle(bar.expanded(2.F), 5.F, 1.F);
    }
    g.setColour(style::kText);
    g.setFont(style::font(13.F, true));
    g.drawText(getButtonText(), area, kCentre);
}

DeckColourPanel::DeckColourPanel()
{
    setComponentID("deck-colours");
    setTitle(tr("Colores de A y B"));
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    for (std::size_t row = 0; row < choices.size(); ++row)
        for (std::size_t i = 0; i < choices[row].size(); ++i)
        {
            auto &item = choices[row][i];
            item.ink = style::kDeckInks[i].solid;
            const auto name = tr(style::kDeckInks[i].name);
            item.setComponentID(juce::String(row == 0 ? "colour-a-" : "colour-b-") +
                                juce::String(static_cast<int>(i)));
            item.setButtonText(name);
            item.setTitle((row == 0 ? tr("Deck A, ") : tr("Deck B, ")) + name);
            item.setRadioGroupId(static_cast<int>(row) + 1);
            item.onClick = [this, row, i] { select(static_cast<int>(row), static_cast<int>(i)); };
            addAndMakeVisible(item);
        }
    style::describeLabel(hint, style::font(14.F), style::kSecondary,
                         juce::Justification::centredLeft);
    addAndMakeVisible(hint);
    const auto configure = [this](juce::TextButton &button, const char *name, const char *id)
    {
        button.setComponentID(id);
        button.setButtonText(tr(name));
        style::describeButton(button, tr(name));
        addAndMakeVisible(button);
    };
    configure(reset, "Restablecer", "colour-reset");
    configure(cancel, "Cancelar", "colour-cancel");
    configure(apply, "Aplicar", "colour-apply");
    style::describeButton(apply, tr("Aplicar colores"), style::kText, style::kWell);
    reset.onClick = [this] { preview({}); };
    cancel.onClick = [this] { close(); };
    apply.onClick = [this]
    {
        if (save && save(pair))
            return close();
        hint.setColour(juce::Label::textColourId, style::kDanger);
        hint.setText(tr("No se guardaron los colores. Comprueba el acceso y el espacio."),
                     juce::dontSendNotification);
    };
}

void DeckColourPanel::open(app::DeckColours value)
{
    preview(value);
    setVisible(true);
    toFront(false);
    if (isShowing())
    {
        enterModalState(false);
        choices[0][static_cast<std::size_t>(pair.a)].grabKeyboardFocus();
    }
}

void DeckColourPanel::close()
{
    if (isCurrentlyModal(false))
        exitModalState(0);
    setVisible(false);
    if (onClose)
        onClose();
}

void DeckColourPanel::select(int row, int index)
{
    auto next = pair;
    auto &current = row == 0 ? next.a : next.b;
    auto &other = row == 0 ? next.b : next.a;
    const bool swapped = index == other;
    if (swapped)
        other = current;
    current = index;
    preview(next);
    if (isShowing())
        choices[static_cast<std::size_t>(row)][static_cast<std::size_t>(index)].grabKeyboardFocus();
    if (swapped)
    {
        const auto message = tr("Colores intercambiados. A · ") +
                             tr(style::deckInk(audio::Deck::a, pair).name) + tr("    B · ") +
                             tr(style::deckInk(audio::Deck::b, pair).name);
        hint.setText(message, juce::dontSendNotification);
        if (isShowing())
            juce::AccessibilityHandler::postAnnouncement(
                message, juce::AccessibilityHandler::AnnouncementPriority::medium);
    }
}

void DeckColourPanel::preview(app::DeckColours value)
{
    pair = value;
    for (std::size_t row = 0; row < choices.size(); ++row)
    {
        const auto index = static_cast<std::size_t>(row == 0 ? pair.a : pair.b);
        choices[row][index].setToggleState(true, juce::dontSendNotification);
        for (auto &item : choices[row])
            item.setWantsKeyboardFocus(item.getToggleState());
    }
    hint.setColour(juce::Label::textColourId, style::kSecondary);
    hint.setText(tr("Si eliges el color del otro deck, los colores se intercambian."),
                 juce::dontSendNotification);
    repaint();
}

auto DeckColourPanel::keyPressed(const juce::KeyPress &key) -> bool
{
    if (key == juce::KeyPress::escapeKey)
    {
        close();
        return true;
    }
    const int offset = key == juce::KeyPress::leftKey    ? -1
                       : key == juce::KeyPress::rightKey ? 1
                       : key == juce::KeyPress::upKey    ? -kColumns
                       : key == juce::KeyPress::downKey  ? kColumns
                                                         : 0;
    if (offset)
        for (auto &row : choices)
            for (std::size_t i = 0; i < row.size(); ++i)
                if (row[i].hasKeyboardFocus(false))
                {
                    const auto next = (static_cast<int>(i) + offset + app::kDeckColourCount) %
                                      app::kDeckColourCount;
                    auto &item = row[static_cast<std::size_t>(next)];
                    item.onClick();
                    return true;
                }
    return key.getKeyCode() != juce::KeyPress::tabKey;
}

void DeckColourPanel::resized()
{
    card = getLocalBounds().withSizeKeepingCentre(600, 606);
    const auto area = card.reduced(20, 0);
    for (std::size_t row = 0; row < choices.size(); ++row)
        for (std::size_t i = 0; i < choices[row].size(); ++i)
        {
            const int left = area.getX() + static_cast<int>(i % kColumns) * 112;
            const int top = area.getY() + kFirstGroup + 22 + static_cast<int>(row) * kGroupHeight +
                            static_cast<int>(i / kColumns) * 48;
            choices[row][i].setBounds(left, top, 112, 47);
        }
    hint.setBounds(area.getX(), area.getY() + 492, area.getWidth(), 26);
    auto foot = area.withTop(area.getBottom() - 60).withHeight(40);
    reset.setBounds(foot.removeFromLeft(120));
    apply.setBounds(foot.removeFromRight(105));
    foot.removeFromRight(8);
    cancel.setBounds(foot.removeFromRight(105));
}

void DeckColourPanel::paint(juce::Graphics &g)
{
    g.fillAll(style::kWell.withAlpha(.72F));
    g.setColour(style::kDeck);
    g.fillRoundedRectangle(card.toFloat(), 7.F);
    g.setColour(style::kRail);
    g.drawRoundedRectangle(card.toFloat(), 7.F, 1.F);
    auto area = card.reduced(20, 0);
    g.setColour(style::kText);
    g.setFont(style::font(21.F, true));
    g.drawText(getTitle(), area.withHeight(53), juce::Justification::centredLeft);
    auto sample = area.withTrimmedTop(53).withHeight(82);
    g.setColour(style::kWell);
    g.fillRoundedRectangle(sample.toFloat(), 4.F);
    sample.reduce(10, 6);
    drawSample(g, sample.removeFromTop(31), audio::Deck::a, pair);
    drawSample(g, sample.removeFromBottom(31), audio::Deck::b, pair);
    g.setColour(style::kText);
    g.setFont(style::font(15.F, true));
    for (int row = 0; row < 2; ++row)
        g.drawText(row == 0 ? tr("Deck A") : tr("Deck B"),
                   area.withTrimmedTop(kFirstGroup + row * kGroupHeight).withHeight(22),
                   juce::Justification::centredLeft);
    g.setColour(style::kRule);
    g.fillRect(area.getX(), area.getY() + 530, area.getWidth(), 1);
}

void Cabin::applyDeckColours()
{
    const auto pair = session.deckColours();
    deckA.setDeckColours(pair);
    deckB.setDeckColours(pair);
    mixer.setDeckColours(pair);
    effects.setDeckColours(pair);
    waves.setDeckColours(pair);
    gridPanel.setDeckColours(pair);
    browser.setDeckColours(pair);
    if (clips)
        clips->setDeckColours(pair);
    repaint();
}

void Cabin::showDeckColours()
{
    if (!colourPanel.getParentComponent())
    {
        addChildComponent(colourPanel);
        colourPanel.save = [this](app::DeckColours value)
        {
            if (!session.setDeckColours(value))
                return false;
            applyDeckColours();
            return true;
        };
        colourPanel.onClose = [this]
        {
            if (deckLayout.isShowing())
                deckLayout.grabKeyboardFocus();
        };
    }
    colourPanel.open(session.deckColours());
}
} // namespace dj::ui
