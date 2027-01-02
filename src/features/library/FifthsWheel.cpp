#include "features/library/FifthsWheel.h"

#include "app/Text.h"

#include <algorithm>

namespace dj::ui
{
namespace
{
constexpr auto kSlice = juce::MathConstants<float>::twoPi / library::kFifthsSectors;
constexpr float kOuter = 243.F;
constexpr float kJoin = 165.F;
constexpr float kHole = 86.F;
constexpr float kWheelSize = 500.F;
constexpr int kStackedHeight = 330;
constexpr int kSideWidth = 128;

auto wheelNote(int key) -> juce::String
{
    constexpr std::array names{"Do",  "Re♭", "Re",  "Mi♭", "Mi",   "Fa",  "Fa♯", "Sol",
                               "La♭", "La",  "Si♭", "Si",  "Do",   "Do♯", "Re",  "Re♯",
                               "Mi",  "Fa",  "Fa♯", "Sol", "Sol♯", "La",  "Si♭", "Si"};
    return tr(names[static_cast<std::size_t>(key)]);
}

auto wheelPoint(juce::Point<float> centre, float radius, float angle) -> juce::Point<float>
{
    return centre.getPointOnCircumference(radius, angle);
}

void marker(juce::Graphics &g, juce::Point<float> p, float diameter, audio::Deck deck,
            app::DeckColours pair, bool compact)
{
    const auto colour = style::deckColour(deck, pair);
    const auto bounds = juce::Rectangle<float>(diameter, diameter).withCentre(p);
    g.setColour(colour);
    g.fillEllipse(bounds);
    if (compact)
        return;
    g.setColour(style::textOnDeckColour(colour));
    g.setFont(style::font(diameter * .76F, true));
    g.drawText(style::deckLetter(deck), bounds, juce::Justification::centred);
}
} // namespace

auto toneName(int key) -> juce::String
{
    if (!library::validKey(key))
        return tr("Sin tono");
    return wheelNote(key) + (key < 12 ? tr(" mayor") : tr(" menor"));
}

FifthsWheel::FifthsWheel() : all(tr("Todos los tonos")), unknown(tr("Sin tono"))
{
    setTitle(tr("Círculo de quintas"));
    setComponentID("library-fifths-wheel");
    const auto centred = juce::Justification::centred;
    for (auto *label : {&title, &legend, &centreText, &relativeText, &decks[0], &decks[1]})
    {
        style::describeLabel(*label, style::font(13.F), style::kSecondary, centred);
        addAndMakeVisible(*label);
    }
    title.setFont(style::font(16.F, true));
    title.setColour(juce::Label::textColourId, style::kText);
    title.setText(tr("Círculo de quintas"), juce::dontSendNotification);
    legend.setText(tr("Mayores fuera · Menores dentro"), juce::dontSendNotification);
    legend.setTooltip(tr("Los recuentos corresponden a la búsqueda antes del filtro por tono."));
    setDescription(tr("Flechas laterales para recorrer quintas. Arriba y abajo para cambiar de "
                      "anillo. Intro o espacio para filtrar. Esc para quitar el filtro."));
    decks[0].setComponentID("library-fifths-deck-a");
    decks[1].setComponentID("library-fifths-deck-b");
    centreText.setComponentID("library-fifths-selection");
    for (std::size_t i = 0; i < sectors.size(); ++i)
    {
        auto &sector = sectors[i];
        sector.wheel = this;
        sector.index = static_cast<int>(i);
        sector.key = library::keyAtFifthsPosition({sector.index % 12, i >= 12}).value();
        sector.setComponentID("library-fifths-key-" + juce::String(sector.key));
        sector.setToggleable(true);
        sector.onClick = [this, &sector]
        {
            focusSector(sector.index, true);
            if (onFilter)
                onFilter(filter == sector.key ? std::nullopt : std::optional{sector.key});
        };
        addAndMakeVisible(sector);
    }
    all.setComponentID("library-fifths-all");
    unknown.setComponentID("library-fifths-unknown");
    for (auto *button : {&all, &unknown})
    {
        button->setToggleable(true);
        style::describeButton(*button, button->getButtonText());
        addAndMakeVisible(*button);
    }
    all.onClick = [this]
    {
        if (onFilter)
            onFilter({});
    };
    unknown.onClick = [this]
    {
        if (onFilter)
            onFilter(filter == -1 ? std::nullopt : std::optional{-1});
    };
    focusSector(0, false);
    showDecks({}, {-1, -1}, {});
    show({}, {}, {}, false);
}

void FifthsWheel::focusSector(int index, bool grab)
{
    active = index;
    for (auto &sector : sectors)
        sector.setWantsKeyboardFocus(sector.index == active);
    if (grab && isShowing())
        sectors[static_cast<std::size_t>(active)].grabKeyboardFocus();
}

void FifthsWheel::focusWheel() { focusSector(active, true); }

void FifthsWheel::updateSectors()
{
    for (auto &sector : sectors)
        sector.show(counts.keys[static_cast<std::size_t>(sector.key)], selected == sector.key,
                    filter == sector.key, deckKeys[0] == sector.key, deckKeys[1] == sector.key,
                    pending);
}

void FifthsWheel::show(const library::ToneCounts &next, std::optional<int> applied,
                       std::optional<int> row, bool busy)
{
    if (filter == applied && selected == row && counts.keys == next.keys &&
        counts.unknown == next.unknown && pending == busy && centreText.getText().isNotEmpty())
        return;
    if (selected != row && !hasKeyboardFocus(true) && row)
        if (const auto position = library::fifthsPosition(*row))
            focusSector(position->sector + (position->minor ? 12 : 0), false);
    counts = next;
    filter = applied;
    selected = row;
    pending = busy;
    const auto noTone = tr("Sin tono") + tr(" · ") + (busy ? tr("…") : juce::String(next.unknown));
    unknown.setButtonText(noTone);
    unknown.setTitle(noTone);
    all.setToggleState(!filter, juce::dontSendNotification);
    unknown.setToggleState(filter == -1, juce::dontSendNotification);
    const auto centre = row ? toneName(*row) : tr("Sin selección");
    centreText.setText(centre, juce::dontSendNotification);
    centreText.setTitle(row ? tr("Pista seleccionada · ") + centre : centre);
    juce::String relative;
    if (const auto position = row ? library::fifthsPosition(*row) : std::nullopt)
    {
        const auto related = library::keyAtFifthsPosition({position->sector, !position->minor});
        relative = tr("Rel. ") + wheelNote(*related) + (*related >= 12 ? tr(" m") : juce::String{});
        relativeText.setTitle(tr("Tonalidad relativa · ") + toneName(*related));
    }
    else
        relativeText.setTitle({});
    relativeText.setText(relative, juce::dontSendNotification);
    relativeText.setVisible(relative.isNotEmpty());
    updateSectors();
}

void FifthsWheel::showDecks(const std::array<juce::String, 2> &names,
                            const std::array<int, 2> &keys, const std::array<bool, 2> &between)
{
    const bool moved = deckKeys != keys;
    deckKeys = keys;
    for (std::size_t i = 0; i < decks.size(); ++i)
    {
        const auto deck = i == 0 ? audio::Deck::a : audio::Deck::b;
        const auto shortText = style::deckLetter(deck) + tr(" · ") +
                               (names[i].isEmpty() ? tr("Vacío")
                                : between[i]       ? tr("Entre tonos")
                                                   : toneName(keys[i]));
        const auto full = tr("Deck ") + shortText +
                          (names[i].isNotEmpty() ? tr(" · ") + names[i] : juce::String{});
        if (decks[i].getText() == shortText && decks[i].getTitle() == full)
            continue;
        decks[i].setText(shortText, juce::dontSendNotification);
        decks[i].setTitle(full);
        decks[i].setTooltip(full);
    }
    if (moved)
        updateSectors();
}

void FifthsWheel::setDeckColours(app::DeckColours pair)
{
    colours = pair;
    decks[0].setColour(juce::Label::textColourId, style::deckText(audio::Deck::a, colours));
    decks[1].setColour(juce::Label::textColourId, style::deckText(audio::Deck::b, colours));
    repaint();
    for (auto &sector : sectors)
        sector.repaint();
}

void FifthsWheel::paint(juce::Graphics &g)
{
    g.fillAll(style::kDeck);
    g.setColour(style::kRule);
    g.fillRect(getWidth() - 1, 0, 1, getHeight());
}

void FifthsWheel::resized()
{
    auto area = getLocalBounds().reduced(8, 3);
    const auto compact = getHeight() < kStackedHeight;
    all.setButtonText(compact ? tr("Todos") : tr("Todos los tonos"));
    if (compact)
        layoutSideBySide(area);
    else
        layoutStacked(area);
    const auto diameter = static_cast<float>(std::min(area.getWidth(), area.getHeight()));
    const auto centre = area.toFloat().getCentre();
    if (!compact)
    {
        const auto label = juce::Rectangle<float>(diameter * .32F, 20.F).withCentre(centre);
        centreText.setFont(style::font(std::clamp(diameter * .044F, 9.F, 17.F), true));
        centreText.setBounds(label.translated(0.F, -6.F).getSmallestIntegerContainer());
        relativeText.setBounds(label.translated(0.F, 11.F).getSmallestIntegerContainer());
    }
    for (auto &sector : sectors)
        sector.layout(centre, diameter / kWheelSize, sector.index);
}

auto FifthsWheel::preferredWidth(int height) -> int
{
    return std::clamp(height + (height < kStackedHeight ? kSideWidth : 0), 230, 545);
}

void FifthsWheel::layoutStacked(juce::Rectangle<int> &area)
{
    title.setBounds(area.removeFromTop(22));
    title.setFont(style::font(16.F, true));
    auto info = area.removeFromTop(22);
    decks[0].setBounds(info.removeFromLeft(info.getWidth() / 2));
    decks[1].setBounds(info);
    auto controls = area.removeFromBottom(26);
    all.setBounds(controls.removeFromLeft(controls.getWidth() / 2).reduced(2, 0));
    unknown.setBounds(controls.reduced(2, 0));
    legend.setFont(style::font(13.F));
    legend.setBounds(area.removeFromBottom(19));
}

void FifthsWheel::layoutSideBySide(juce::Rectangle<int> &area)
{
    auto info = area.removeFromRight(std::min(kSideWidth, area.getWidth() / 2)).reduced(3, 0);
    const auto contentHeight = std::min(info.getHeight(), 148);
    info = info.withSizeKeepingCentre(info.getWidth(), contentHeight);
    unknown.setBounds(info.removeFromBottom(21));
    info.removeFromBottom(3);
    all.setBounds(info.removeFromBottom(21));
    title.setFont(style::font(13.F, true));
    title.setBounds(info.removeFromTop(contentHeight >= 121 ? 17 : 0));
    decks[0].setBounds(info.removeFromTop(15));
    decks[1].setBounds(info.removeFromTop(15));
    legend.setFont(style::font(10.F));
    legend.setBounds(info.removeFromBottom(contentHeight >= 136 ? 13 : 0));
    centreText.setFont(style::font(12.F, true));
    centreText.setBounds(info.removeFromTop(20));
    relativeText.setBounds(info.removeFromTop(14));
}

void FifthsWheel::Sector::layout(juce::Point<float> centre, float scale, int position)
{
    unit = scale;
    const auto angle = static_cast<float>(position % 12) * kSlice;
    const auto inner = (position >= 12 ? kHole : kJoin) * scale;
    const auto outer = (position >= 12 ? kJoin : kOuter) * scale;
    const auto start = angle - kSlice * .49F;
    const auto end = angle + kSlice * .49F;
    path.clear();
    if (scale <= 0.F)
    {
        setBounds({});
        return;
    }
    path.startNewSubPath(wheelPoint(centre, outer, start));
    path.addCentredArc(centre.x, centre.y, outer, outer, 0.F, start, end, false);
    path.lineTo(wheelPoint(centre, inner, end));
    path.addCentredArc(centre.x, centre.y, inner, inner, 0.F, end, start, false);
    path.closeSubPath();
    const auto bounds = path.getBounds().expanded(2.F).getSmallestIntegerContainer();
    const auto offset = bounds.getPosition().toFloat();
    label = wheelPoint(centre, (outer + inner) * .5F, angle) - offset;
    badge = wheelPoint(centre, inner + (outer - inner) * .18F, angle) - offset;
    path.applyTransform(juce::AffineTransform::translation(-offset.x, -offset.y));
    setBounds(bounds);
}

void FifthsWheel::Sector::show(int amount, bool chosen, bool filtered, bool deckA, bool deckB,
                               bool waiting)
{
    count = amount;
    selected = chosen;
    a = deckA;
    b = deckB;
    busy = waiting;
    auto text = toneName(key) + tr(" · ") +
                (busy ? tr("Buscando pistas…")
                      : juce::String(count) + (count == 1 ? tr(" pista") : tr(" pistas")));
    if (selected)
        text += tr(" · Pista seleccionada");
    if (a)
        text += tr(" · Deck A");
    if (b)
        text += tr(" · Deck B");
    setTitle(text);
    setTooltip(text);
    setToggleState(filtered, juce::dontSendNotification);
    repaint();
}

void FifthsWheel::Sector::paintButton(juce::Graphics &g, bool hovered, bool pressed)
{
    auto fill = index < 12 ? style::kPanel : style::kDeck.interpolatedWith(style::kRail, .16F);
    if (a || b)
        fill = fill.interpolatedWith(
            style::deckColour(a ? audio::Deck::a : audio::Deck::b, wheel->colours), .18F);
    if (selected || hovered || pressed)
        fill = fill.interpolatedWith(style::kText, .13F);
    g.setColour(fill);
    g.fillPath(path);
    g.setColour(hasKeyboardFocus(false) ? style::kFocus
                : getToggleState()      ? style::kLoopActive
                : selected              ? style::kText
                                        : style::kRule);
    g.strokePath(path,
                 juce::PathStrokeType(hasKeyboardFocus(false) || getToggleState() ? 2.F : 1.F));
    const bool minor = index >= library::kFifthsSectors;
    const bool compact = unit < .42F;
    const auto size = std::clamp((minor ? 21.F : 25.F) * unit, 8.F, 18.F);
    const auto width = (minor ? 50.F : 80.F) * unit;
    const auto line = juce::Rectangle<float>(width, size).withCentre(label);
    const auto note = wheelNote(key) + (minor ? tr("m") : juce::String{});
    auto font = style::font(size, true);
    const auto natural = static_cast<float>(juce::GlyphArrangement::getStringWidthInt(font, note));
    if (natural > width && width > 0.F)
        font.setHorizontalScale(font.getHorizontalScale() * width / natural);
    g.setColour(style::kText);
    g.setFont(font);
    g.drawText(note, compact ? line : line.translated(0.F, -size * .42F),
               juce::Justification::centred);
    if (!compact)
    {
        const bool highlightedDeck = (a || b) && (selected || hovered || pressed);
        g.setColour(highlightedDeck ? style::kText : style::kSecondary);
        g.setFont(style::numberFont(size * .82F));
        g.drawFittedText(busy ? tr("…") : juce::String(count),
                         line.translated(0.F, size * .54F).getSmallestIntegerContainer(),
                         juce::Justification::centred, 1);
    }
    const auto diameter =
        compact ? std::clamp(12.F * unit, 2.F, 4.F) : std::clamp(21.F * unit, 8.F, 15.F);
    const auto origin = compact ? badge : label.translated(0.F, -size - diameter * .43F);
    if (a)
        marker(g, origin.translated(b ? -diameter * .56F : 0.F, 0.F), diameter, audio::Deck::a,
               wheel->colours, compact);
    if (b)
        marker(g, origin.translated(a ? diameter * .56F : 0.F, 0.F), diameter, audio::Deck::b,
               wheel->colours, compact);
}

auto FifthsWheel::Sector::hitTest(int x, int y) -> bool
{
    return path.contains(static_cast<float>(x), static_cast<float>(y));
}

auto FifthsWheel::Sector::keyPressed(const juce::KeyPress &press) -> bool
{
    const auto ring = index / 12 * 12;
    const auto column = index % 12;
    if (press.isKeyCode(juce::KeyPress::leftKey))
        wheel->focusSector(ring + (column + 11) % 12, true);
    else if (press.isKeyCode(juce::KeyPress::rightKey))
        wheel->focusSector(ring + (column + 1) % 12, true);
    else if (press.isKeyCode(juce::KeyPress::upKey))
        wheel->focusSector(column, true);
    else if (press.isKeyCode(juce::KeyPress::downKey))
        wheel->focusSector(column + 12, true);
    else if (press.isKeyCode(juce::KeyPress::homeKey))
        wheel->focusSector(ring, true);
    else if (press.isKeyCode(juce::KeyPress::endKey))
        wheel->focusSector(ring + 11, true);
    else if (press.isKeyCode(juce::KeyPress::spaceKey) ||
             press.isKeyCode(juce::KeyPress::returnKey))
    {
        if (isEnabled() && onClick)
            onClick();
    }
    else
        return juce::Button::keyPressed(press);
    return true;
}

} // namespace dj::ui
