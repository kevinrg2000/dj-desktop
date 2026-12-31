#include "ui/Cabin.h"

#include "app/Text.h"

#include <algorithm>

namespace dj::ui
{
namespace
{
auto scale(int dimension, int small, int normal, int large, bool width = false) -> int
{
    const int mid = width ? 1280 : 800;
    const int low = width ? 960 : 660;
    const int high = width ? 1920 : 1080;
    const int size = std::clamp(dimension, low, high);
    return size < mid ? small + (normal - small) * (size - low) / (mid - low)
                      : normal + (large - normal) * (size - mid) / (high - mid);
}
constexpr std::array kWindows{1, 2, 4, 8, 16, 32};
constexpr std::array kHeights{50, 75, 100, 150, 200};
constexpr std::array kDeckLayouts{app::DeckLayout::basic, app::DeckLayout::pads,
                                  app::DeckLayout::full};
constexpr int kColoursItem = 4;

template <typename Mode> struct WaveChoice
{
    int id;
    Mode mode;
    const char *label;
};

using VisibleDecks = WaveDisplay::VisibleDecks;
using Channels = waveDrawing::Channels;
constexpr int kSavedLoops = 208;
constexpr int kAutoHeight = 209;
constexpr std::array kColours{WaveChoice{206, false, "Por deck"},
                              WaveChoice{207, true, "Por bandas"}};
constexpr std::array kDeckViews{WaveChoice{201, VisibleDecks::both, "A y B"},
                                WaveChoice{202, VisibleDecks::a, "Solo A"},
                                WaveChoice{203, VisibleDecks::b, "Solo B"}};
constexpr std::array kChannelViews{WaveChoice{204, Channels::combined, "Una onda combinada"},
                                   WaveChoice{205, Channels::separate, "Dos ondas L y R"}};

void addWaveViews(juce::ComboBox &box, const char *heading, const auto &views)
{
    box.addSeparator();
    box.addSectionHeading(tr(heading));
    for (const auto &view : views)
        box.addItem(tr(view.label), view.id);
}

auto updateWaveViews(juce::ComboBox &box, const auto &views, int choice, auto &mode) -> juce::String
{
    for (const auto &view : views)
        if (choice == view.id)
            mode = view.mode;
    auto description = tr("Automático");
    for (const auto &view : views)
    {
        const auto label = tr(view.label);
        const auto current = mode == view.mode;
        box.changeItemText(view.id, current ? label + tr(" (actual)") : label);
        if (current)
            description = label;
    }
    return description;
}
} // namespace

auto Cabin::DeckLayoutMenu::keyPressed(const juce::KeyPress &key) -> bool
{
    // Keep closed-menu arrow navigation within the three views.
    if ((key == juce::KeyPress::downKey || key == juce::KeyPress::rightKey) &&
        getSelectedId() == kColoursItem - 1)
        return true;
    return FocusedComboBox::keyPressed(key);
}

void Cabin::configureDeckLayout()
{
    deckLayout.setComponentID("deck-layout");
    deckLayout.setTitle(tr("Vista y colores de los decks"));
    deckLayout.setTooltip(deckLayout.getTitle());
    deckLayout.setExplicitFocusOrder(2);
    deckLayout.setColour(juce::ComboBox::backgroundColourId, style::kPanel);
    deckLayout.addItem(tr("Básica"), 1);
    deckLayout.addItem(tr("Pads + FX"), 2);
    deckLayout.addItem(tr("Completa"), 3);
    deckLayout.addSeparator();
    deckLayout.addItem(tr("Colores de A y B…"), kColoursItem);
    const auto initial = session.deckLayout();
    const auto currentId = [this]
    {
        const auto current = std::ranges::find(kDeckLayouts, session.deckLayout());
        return current == kDeckLayouts.end() ? kColoursItem - 1
                                             : 1 + static_cast<int>(current - kDeckLayouts.begin());
    };
    deckLayout.setSelectedId(currentId(), juce::dontSendNotification);
    deckA.setLayout(initial);
    deckB.setLayout(initial);
    deckLayout.onChange = [this, currentId]
    {
        const auto id = deckLayout.getSelectedId();
        if (id == kColoursItem)
        {
            deckLayout.setSelectedId(currentId(), juce::dontSendNotification);
            showDeckColours();
        }
        else if (id != currentId() &&
                 juce::isPositiveAndBelow(id - 1, static_cast<int>(kDeckLayouts.size())))
        {
            const auto next = kDeckLayouts[static_cast<std::size_t>(id - 1)];
            deckA.setLayout(next);
            deckB.setLayout(next);
            session.setDeckLayout(next);
        }
    };
    addAndMakeVisible(deckLayout);
}

auto Cabin::WaveZoom::keyPressed(const juce::KeyPress &key) -> bool
{
    // With the list closed, arrow keys step only through the time choices.
    if ((key == juce::KeyPress::downKey || key == juce::KeyPress::rightKey) &&
        getSelectedId() == kWindows.back())
        return true;
    return FocusedComboBox::keyPressed(key);
}

void Cabin::configureZoom()
{
    zoom.setComponentID("wave-zoom");
    zoom.setTitle(tr("Ajustes de las ondas"));
    zoom.setExplicitFocusOrder(3);
    zoom.setTooltip(tr("Tiempo visible, altura, decks y canales de las ondas superiores."));
    zoom.setColour(juce::ComboBox::backgroundColourId, style::kPanel);
    zoom.addSectionHeading(tr("Tiempo visible"));
    for (int seconds : kWindows)
        zoom.addItem(juce::String(seconds) + tr(" s"), seconds);
    zoom.addSeparator();
    zoom.addSectionHeading(tr("Altura de la onda"));
    zoom.addItem(tr("Auto por canción"), kAutoHeight);
    for (int percent : kHeights)
        zoom.addItem(juce::String(percent) + " %", percent);
    addWaveViews(zoom, "Ondas visibles", kDeckViews);
    addWaveViews(zoom, "Canales por pista", kChannelViews);
    addWaveViews(zoom, "Color", kColours);
    zoom.addSeparator();
    zoom.addSectionHeading(tr("Marcas"));
    zoom.addItem(tr("Mostrar loops guardados"), kSavedLoops);
    zoom.onChange = [this] { setWaveZoom(zoom.getSelectedId()); };
    setWaveZoom(waveSeconds);
}

void Cabin::setWaveZoom(int choice)
{
    if (std::ranges::find(kWindows, choice) != kWindows.end())
        waveSeconds = choice;
    else if (choice == kAutoHeight)
        wavePercent = 0;
    else if (std::ranges::find(kHeights, choice) != kHeights.end())
        wavePercent = choice;
    const auto heightLabel = wavePercent == 0 ? tr("Auto") : juce::String(wavePercent) + " %";
    zoom.changeItemText(kAutoHeight, wavePercent == 0 ? tr("Auto por canción (actual)")
                                                      : tr("Auto por canción"));
    for (int seconds : kWindows)
    {
        auto label = juce::String(seconds) + tr(" s");
        if (seconds == waveSeconds)
            label += tr(" · ") + heightLabel;
        zoom.changeItemText(seconds, label);
    }
    for (int percent : kHeights)
    {
        auto label = juce::String(percent) + " %";
        if (percent == wavePercent)
            label += tr(" (actual)");
        zoom.changeItemText(percent, label);
    }
    const auto decks = updateWaveViews(zoom, kDeckViews, choice, waveDecks);
    const auto channels = updateWaveViews(zoom, kChannelViews, choice, waveChannels);
    auto options = session.waveOptions();
    const auto colour = updateWaveViews(zoom, kColours, choice, options.bands);
    if (choice == kSavedLoops)
        options.savedLoops = !options.savedLoops;
    zoom.changeItemText(kSavedLoops, options.savedLoops ? tr("Mostrar loops guardados (activo)")
                                                        : tr("Mostrar loops guardados"));
    zoom.setDescription(
        tr("Ondas visibles · ") + decks + tr(". Canales por pista · ") + channels +
        tr(". Color · ") + colour +
        (wavePercent == 0 ? tr(". Altura automática por pista") : tr(". Altura · ") + heightLabel) +
        (options.savedLoops ? tr(". Loops guardados visibles") : tr(". Loops guardados ocultos")));
    session.setWaveOptions(options);
    describeWaveMode(preparingBands, unavailableBands);
    waves.setWaveOptions(options.bands, options.savedLoops);
    deckA.setWaveOptions(options.bands, options.savedLoops);
    deckB.setWaveOptions(options.bands, options.savedLoops);
    zoom.setSelectedId(waveSeconds, juce::dontSendNotification);
    waves.setVisibleDecks(waveDecks);
    waves.setChannels(waveChannels);
    waves.setZoom(waveSeconds, wavePercent);
    deckA.setZoom(waveSeconds);
    deckB.setZoom(waveSeconds);
}

void Cabin::describeWaveMode(bool preparing, bool unavailable)
{
    preparingBands = preparing;
    unavailableBands = unavailable;
    auto help = zoom.getDescription();
    if (session.waveOptions().bands)
    {
        help += tr(". El centro muestra graves y los bordes muestran agudos. Más brillo indica más "
                   "energía en ese tramo.");
        if (preparing)
            help += tr(" Preparando bandas…");
        if (unavailable)
            help += tr(" Bandas no disponibles. Usa Reanalizar esta pista en Biblioteca.");
    }
    zoom.setTooltip(help);
}

void Cabin::layoutHeader(juce::Rectangle<int> area)
{
    const bool compact = getWidth() < 1120;
    const int h = compact ? 28 : 32;
    identityMark = area.removeFromLeft(32).withSizeKeepingCentre(32, 30);
    area.removeFromLeft(6);
    productName.setBounds(area.removeFromLeft(compact ? 114 : 128));
    cabinButton.setBounds(area.removeFromLeft(compact ? 85 : 104).reduced(1, 2));
    clipsButton.setBounds(area.removeFromLeft(compact ? 108 : 128).reduced(1, 2));
    const auto button = [&](juce::Component &c, int w)
    {
        c.setBounds(area.removeFromRight(w).withSizeKeepingCentre(w, h));
        area.removeFromRight(compact ? 5 : 7);
    };
    button(recordingButton, compact ? 96 : 116);
    button(midiButton, compact ? 44 : 56);
    button(zoom, compact ? 94 : 106);
    button(deckLayout, compact ? 100 : 108);
    button(output, compact ? 68 : 74);
    constexpr int kLightsWidth = 84, kMasterMinimum = 175, kMasterMaximum = 320;
    const auto lightsX = std::clamp(getWidth() / 2 - kLightsWidth / 2, area.getX(),
                                    std::max(area.getX(), area.getRight() - kLightsWidth));
    const auto masterWidth = std::min(kMasterMaximum, lightsX - area.getX());
    constexpr int kRouteMinimumWithInsets = 86;
    if (masterWidth >= kMasterMinimum &&
        area.getRight() - lightsX - kLightsWidth >= kRouteMinimumWithInsets)
    {
        trace.setBounds(
            juce::Rectangle<int>{lightsX - masterWidth, area.getY(), masterWidth, area.getHeight()}
                .reduced(0, 4));
        rhythmLights = {lightsX, area.getCentreY() - 9, kLightsWidth, 18};
        area.removeFromLeft(rhythmLights.getRight() - area.getX());
    }
    else
    {
        trace.setBounds({});
        rhythmLights = {lightsX, area.getY() + 3, kLightsWidth, 16};
        area.removeFromTop(21);
        area.removeFromBottom(2);
    }
    route.setFont(style::font(compact ? 12.F : 13.F));
    route.setBounds(area.reduced(3, 0));
    refreshRoute();
}

void Cabin::refreshRoute()
{
    auto summary = route.getTooltip();
    if (trace.getWidth() > 0 && route.getWidth() >= 320)
        summary = summary.replace("   ·   ", " · ").replace(" frames", " fr");
    else if (session.clipPreviewAvailable(audio::PreviewRoute::master))
    {
        const auto channels = [this](audio::PreviewRoute destination)
        { return session.clipPreviewRoute(destination).fromLastOccurrenceOf(" ", false, false); };
        summary = tr("Máster ") + channels(audio::PreviewRoute::master);
        if (session.clipPreviewAvailable(audio::PreviewRoute::headphones))
        {
            summary += trace.getWidth() == 0 ? " · " : "\n";
            summary += tr("PFL ") + channels(audio::PreviewRoute::headphones);
        }
    }
    route.setText(summary, juce::dontSendNotification);
}

void Cabin::resized()
{
    colourPanel.setBounds(getLocalBounds());
    auto bounds = getLocalBounds();
    const auto height = getHeight();
    const auto inset = scale(getWidth(), 8, 12, 18, true);
    layoutHeader(bounds.removeFromTop(scale(height, 39, 46, 54)).reduced(inset, 0));
    auto footer = bounds.removeFromBottom(scale(height, 23, 25, 25)).reduced(inset, 0);
    footerTop = footer.getY();
    warning.setBounds(footer);
    diagnostics.setBounds(footer.removeFromRight(std::min(430, getWidth() * 45 / 100)));
    midiMessage.setBounds(footer);
    const auto panel = recordingPanel.isVisible() || gridPanel.isVisible();
    const auto expanded = !panel && browser.expanded();
    const auto mixing = !panel && !expanded && !editing;
    const auto montage = !panel && !expanded && editing;
    cabinButton.setToggleState(mixing, juce::dontSendNotification);
    clipsButton.setToggleState(montage, juce::dontSendNotification);
    waves.setBounds(bounds.removeFromTop(gridPanel.isVisible() ? std::clamp(height / 4, 166, 246)
                                                               : scale(height, 104, 128, 173)));
    browser.setVisible(!panel);
    deckA.setVisible(mixing);
    deckB.setVisible(mixing);
    mixer.setVisible(mixing);
    effects.setVisible(mixing);
    if (clips)
        clips->setVisible(montage);
    if (gridPanel.isVisible())
        gridPanel.setBounds(bounds);
    if (recordingPanel.isVisible())
        recordingPanel.setBounds(bounds);
    if (panel)
        return;
    const auto fx = scale(height, 35, 40, 48);
    const auto mainHeight =
        montage ? scale(height, 396, 453, 592) : scale(height, 274, 320, 424) + fx;
    browser.setBounds(bounds.removeFromBottom(
        expanded ? bounds.getHeight() : std::max(0, bounds.getHeight() - mainHeight)));
    if (montage && clips)
        clips->setBounds(bounds);
    if (!mixing)
        return;
    effects.setBounds(bounds.removeFromBottom(fx));
    const auto mixerWidth = scale(getWidth(), 232, 294, 380, true);
    effects.setMixerWidth(mixerWidth);
    deckA.setBounds(bounds.removeFromLeft((bounds.getWidth() - mixerWidth) / 2));
    mixer.setBounds(bounds.removeFromLeft(mixerWidth));
    deckB.setBounds(bounds);
}

void Cabin::drawIdentity(juce::Graphics &graphics) const
{
    constexpr std::array<float, 5> kBarHeights{8.0F, 18.0F, 12.0F, 23.0F, 10.0F};
    auto x = static_cast<float>(identityMark.getX()) + 2.0F;
    auto index = 0;
    for (const auto height : kBarHeights)
    {
        graphics.setColour(index < 3 ? style::kDeckA : style::kDeckB);
        graphics.fillRect(x, static_cast<float>(identityMark.getCentreY()) - height / 2.0F, 3.0F,
                          height);
        x += 6.0F;
        ++index;
    }
}
} // namespace dj::ui
