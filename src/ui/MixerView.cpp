#include "ui/MixerView.h"

#include "app/Session.h"
#include "app/Text.h"

#include <algorithm>
#include <cmath>

namespace dj::ui
{
namespace
{
[[nodiscard]] auto formatCrossfader(double value) -> juce::String
{
    const auto bias = static_cast<int>(std::lround((value * 2.0 - 1.0) * 100.0));
    if (bias == 0)
    {
        return tr("Centro");
    }
    return juce::String{std::abs(bias)} + (bias < 0 ? tr(" % hacia A") : tr(" % hacia B"));
}

[[nodiscard]] auto formatLevel(double value) -> juce::String
{
    return juce::String{static_cast<int>(std::lround(value * 100.0))} + " %";
}
} // namespace

MixerView::Channel::Channel(app::LiveControls &controls, audio::Deck deck)
    : fader(tr("Volumen del canal") + " " + style::deckLetter(deck), juce::Slider::LinearVertical,
            style::deckColour(deck))
{
    const auto ink = style::deckColour(deck);
    style::describeLabel(label, style::font(15.0F, true), ink, juce::Justification::centred);
    style::describeLabel(level, style::numberFont(12.5F), ink, juce::Justification::centred);
    label.setAccessible(false);
    label.setText(style::deckLetter(deck), juce::dontSendNotification);
    fader.setRange(0.0, 1.0, 0.01);
    fader.setValue(1.0, juce::dontSendNotification);
    fader.textFromValueFunction = formatLevel;
    fader.onValueChange = [this, &controls, deck]
    {
        const auto value = fader.getValue();
        controls.dispatch(deck == audio::Deck::a ? "a.level" : "b.level",
                          static_cast<float>(value));
        level.setText(formatLevel(value), juce::dontSendNotification);
    };
    fader.onDragStart = [this] { dragging = true; };
    fader.onDragEnd = [this] { dragging = false; };
}

void MixerView::Channel::setAccent(juce::Colour colour, juce::Colour text)
{
    label.setColour(juce::Label::textColourId, text);
    level.setColour(juce::Label::textColourId, text);
    fader.setColour(juce::Slider::trackColourId, colour);
}

void MixerView::Channel::layout(juce::Rectangle<int> area)
{
    label.setBounds(area.removeFromTop(16));
    area.removeFromTop(2);
    level.setBounds(area.removeFromBottom(17));
    area.removeFromBottom(2);
    fader.setBounds(area.withSizeKeepingCentre(std::min(area.getWidth(), 94), area.getHeight()));
}

void MixerView::Channel::show(float confirmedLevel)
{
    if (!dragging)
    {
        fader.setValue(static_cast<double>(confirmedLevel), juce::dontSendNotification);
        level.setText(formatLevel(static_cast<double>(confirmedLevel)), juce::dontSendNotification);
    }
}

MixerView::MixerView(app::LiveControls &controls)
    : live(controls), channelA(controls, audio::Deck::a), channelB(controls, audio::Deck::b),
      crossfader(tr("Crossfader A a B"), juce::Slider::LinearHorizontal, style::kText)
{
    setTitle(tr("Mezclador"));
    setDescription(tr("Medidores de izquierda a derecha, A antes del fader, máster izquierdo y "
                      "derecho, B antes del fader."));
    setFocusContainerType(FocusContainerType::focusContainer);
    const auto centre = juce::Justification::centred;

    style::describeLabel(endpointA, style::font(15.0F, true), style::kDeckA, centre);
    style::describeLabel(endpointB, style::font(15.0F, true), style::kDeckB, centre);
    endpointA.setAccessible(false);
    endpointB.setAccessible(false);

    endpointA.setText("A", juce::dontSendNotification);
    endpointB.setText("B", juce::dontSendNotification);
    master[0].connect(live, "master", tr("Máster"), 1, style::kText);
    master[1].connect(live, "cueMix", tr("Cue mix"), 0, style::kText);
    master[2].connect(live, "cueGain", tr("Cue vol"), .5F, style::kText);
    for (auto &knob : master)
    {
        knob.setPresentation(ConsoleKnob::Presentation::stacked);
        addAndMakeVisible(knob);
    }
    master[1].setExplicitFocusOrder(1);
    master[0].setExplicitFocusOrder(2);
    master[2].setExplicitFocusOrder(3);
    constexpr std::array ids{"gain", "high", "mid", "low", "filter"};
    constexpr std::array labels{"Gain", "High", "Mid", "Low", "Filtro"};
    for (std::size_t i = 0; i < 2; ++i)
    {
        const juce::String prefix = i == 0 ? "a." : "b.";
        const auto colour = style::deckColour(static_cast<audio::Deck>(i));
        for (std::size_t j = 0; j < ids.size(); ++j)
        {
            eq[i][j].connect(live, prefix + ids[j], tr(labels[j]), .5F, colour);
            eq[i][j].setExplicitFocusOrder(4 + static_cast<int>(i * 7 + j));
            addAndMakeVisible(eq[i][j]);
        }
        auto &button = pfl[i];
        button.setButtonText(i == 0 ? "PFL A" : "PFL B");
        button.setTitle(tr("Preescucha del deck ") + (i == 0 ? "A" : "B"));
        button.onClick = [this, prefix] { live.dispatch(prefix + "pfl", 1); };
        button.setColour(juce::TextButton::buttonColourId, style::kPanel);
        button.setExplicitFocusOrder(10 + static_cast<int>(i * 7));
        addAndMakeVisible(button);
    }
    crossfader.setComponentID("crossfader");
    crossfader.onMenu = [this] { selectCurve(); };
    describeCurve(curve);
    crossfader.setRange(0.0, 1.0, 0.005);
    crossfader.setValue(0.5, juce::dontSendNotification);
    crossfader.textFromValueFunction = formatCrossfader;
    crossfader.onValueChange = [this]
    { live.dispatch("cross", static_cast<float>(crossfader.getValue())); };
    crossfader.onDragStart = [this] { draggingCrossfader = true; };
    crossfader.onDragEnd = [this] { draggingCrossfader = false; };
    channelA.fader.setExplicitFocusOrder(9);
    channelB.fader.setExplicitFocusOrder(16);
    crossfader.setExplicitFocusOrder(18);
    const std::array<juce::Component *, 9> components{
        &channelA.label, &channelA.fader, &channelA.level, &channelB.label, &channelB.fader,
        &channelB.level, &crossfader,     &endpointA,      &endpointB};
    for (auto *component : components)
    {
        addAndMakeVisible(*component);
    }
    setDeckColours({});
}

void MixerView::setDeckColours(app::DeckColours colours)
{
    deckColours = colours;
    for (std::size_t i = 0; i < eq.size(); ++i)
    {
        const auto deck = static_cast<audio::Deck>(i);
        const auto accent = style::deckColour(deck, colours);
        const auto text = style::deckText(deck, colours);
        auto &channel = i == 0 ? channelA : channelB;
        channel.setAccent(accent, text);
        auto &endpoint = i == 0 ? endpointA : endpointB;
        endpoint.setColour(juce::Label::textColourId, text);
        for (auto &knob : eq[i])
            knob.setAccent(accent);
        pfl[i].setColour(juce::TextButton::buttonOnColourId, accent);
        pfl[i].setColour(juce::TextButton::textColourOnId, style::textOnDeckColour(accent));
    }
    repaint(meterArea);
}

void MixerView::show(const audio::Snapshot &snapshot)
{
    master[0].show(live.master);
    for (auto *knob : {&master[1], &master[2]})
    {
        knob->setEnabled(live.monitor);
        knob->setAlpha(live.monitor ? 1.F : .48F);
    }
    master[1].show(live.cueMix);
    master[2].show(live.cueGain);
    for (std::size_t i = 0; i < 2; ++i)
    {
        const auto &s = live.decks[i].sound;
        const std::array values{s.gain - 1.F, s.high, s.mid, s.low, s.filter};
        for (std::size_t j = 0; j < values.size(); ++j)
            eq[i][j].show((values[j] + 1) * .5F);
        const auto tag = style::deckLetter(static_cast<audio::Deck>(i));
        pfl[i].setButtonText("PFL " + tag + (live.monitor ? juce::String{} : tr(" · sin ruta")));
        pfl[i].setToggleState(live.monitor && live.decks[i].pfl, juce::dontSendNotification);
        pfl[i].setTooltip(live.monitor ? tr("Escuchar antes del fader")
                                       : tr("Elige audífonos USB o canales 3–4 en Salida."));
    }
    const std::array incoming{snapshot.decks[0].peak, snapshot.peakLeft, snapshot.peakRight,
                              snapshot.decks[1].peak};
    for (std::size_t i = 0; i < peaks.size(); ++i)
        peaks[i] = std::max(incoming[i], peaks[i] * .88F);
    repaint(meterArea);
    channelA.show(snapshot.decks[0].level);
    channelB.show(snapshot.decks[1].level);
    if (snapshot.crossfaderCurve != curve)
        describeCurve(snapshot.crossfaderCurve);
    if (!draggingCrossfader)
        crossfader.setValue(static_cast<double>(snapshot.crossfader), juce::dontSendNotification);
}

void MixerView::paint(juce::Graphics &graphics)
{
    graphics.fillAll(style::kWell);
    graphics.setColour(style::kRule);
    graphics.fillRect(0, 0, 1, getHeight());
    graphics.fillRect(getWidth() - 1, 0, 1, getHeight());
    graphics.fillRect(8, headingBottom - 1, getWidth() - 16, 1);
    graphics.fillRect(8, crossBounds.getY(), getWidth() - 16, 1);
    drawMeters(graphics);
}
void MixerView::resized()
{
    auto area = getLocalBounds().reduced(8, 0);
    auto top = area.removeFromTop(std::clamp(getHeight() * 17 / 100, 44, 72));
    headingBottom = top.getBottom();
    master[1].setBounds(top.removeFromLeft(top.getWidth() / 3));
    master[0].setBounds(top.removeFromLeft(top.getWidth() / 2));
    master[2].setBounds(top);
    crossBounds = area.removeFromBottom(std::clamp(getHeight() * 13 / 100, 35, 58));
    layoutCrossfader(crossBounds);
    auto pf = area.removeFromBottom(std::clamp(getHeight() / 10, 26, 39));
    pfl[0].setBounds(pf.removeFromLeft(pf.getWidth() / 2).reduced(5, 1));
    pfl[1].setBounds(pf.reduced(5, 1));
    const bool compact = getWidth() < 270;
    const int w = area.getWidth() * 24 / 100;
    area.removeFromTop(3);
    area.removeFromBottom(2);
    for (std::size_t i = 0; i < 2; ++i)
    {
        auto rail = i == 0 ? area.removeFromLeft(w) : area.removeFromRight(w);
        for (std::size_t j = 0; j < 5; ++j)
        {
            eq[i][j].setPresentation(compact ? ConsoleKnob::Presentation::beside
                                             : ConsoleKnob::Presentation::stacked);
            eq[i][j].setBounds(rail.removeFromTop(rail.getHeight() / static_cast<int>(5 - j)));
        }
    }
    const int faderWidth = area.getWidth() * 31 / 100;
    channelA.layout(area.removeFromLeft(faderWidth));
    channelB.layout(area.removeFromRight(faderWidth));
    meterArea = area.reduced(3, 17);
}
void MixerView::layoutCrossfader(juce::Rectangle<int> area)
{
    area.reduce(4, 2);
    endpointA.setBounds(area.removeFromLeft(17));
    endpointB.setBounds(area.removeFromRight(17));
    crossfader.setBounds(area);
}
void MixerView::drawMeters(juce::Graphics &g) const
{
    if (meterArea.isEmpty())
        return;
    constexpr int kSegmentPitch = 5;
    const auto n = std::max(1, meterArea.getHeight() / kSegmentPitch);
    const auto width = std::max(1, meterArea.getWidth() / static_cast<int>(peaks.size()));
    for (std::size_t i = 0; i < peaks.size(); ++i)
    {
        const auto level = 20.F * std::log10(std::max(.003981F, peaks[i]));
        const auto lit = juce::roundToInt((level + 48) * static_cast<float>(n) / 48.F);
        const auto colour = i == 0   ? style::deckColour(audio::Deck::a, deckColours)
                            : i == 3 ? style::deckColour(audio::Deck::b, deckColours)
                                     : style::kText;
        for (int j = 0; j < n; ++j)
        {
            const auto segment = j == n - 1       ? style::kDanger
                                 : j >= n * 4 / 5 ? style::kFocus
                                                  : colour;
            g.setColour(j >= lit ? style::kRule : segment);
            g.fillRect(meterArea.getX() + static_cast<int>(i) * width,
                       meterArea.getBottom() - kSegmentPitch * (j + 1), std::max(1, width - 2),
                       kSegmentPitch - 1);
        }
    }
}
} // namespace dj::ui
