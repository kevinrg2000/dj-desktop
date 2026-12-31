#include "ui/WaveDisplay.h"

#include "ui/WaveDrawing.h"

#include "app/LiveControls.h"
#include "app/Session.h"
#include "app/Text.h"
#include "features/waveform/Waveform.h"

#include <algorithm>

namespace dj::ui
{
namespace
{
constexpr int kDefaultWindowSeconds = 8;
constexpr int kGridButtonHeight = 26, kGridButtonGap = 6;

auto gridWidth(int width) -> int { return std::clamp(width * 8 / 100, 86, 130); }

auto gridRail(juce::Rectangle<int> area) -> juce::Rectangle<int>
{
    return area.reduced(8, 3).removeFromRight(gridWidth(area.getWidth())).withTrimmedLeft(8);
}

using waveDrawing::Markers;
using waveDrawing::secondsText;
} // namespace

class WaveDisplay::Lane final : public juce::Component
{
  public:
    Lane(WaveDisplay &owner, app::Session &session, audio::Deck deck);
    void show(const audio::DeckSnapshot &current, const app::TrackInfo &track,
              const app::DeckControls *controls);
    void setZoom(int seconds, int percent);
    void setChannels(waveDrawing::Channels);
    void setDeckColours(app::DeckColours pair)
    {
        ink = style::deckColour(deck, pair);
        const auto text = style::deckText(deck, pair);
        clock.setColour(juce::Label::textColourId, text);
        edit.setColour(juce::TextButton::textColourOffId, text);
        edit.setColour(juce::TextButton::buttonOnColourId, ink);
        edit.setColour(juce::TextButton::textColourOnId, style::textOnDeckColour(ink));
        repaint();
    }
    void setWaveOptions(bool colour, bool loops)
    {
        bands = colour;
        savedLoops = loops;
        plot.setTooltip({});
        repaint(detail);
    }
    void setGrid(const grid::BeatGrid &, bool editing, bool canEdit);
    [[nodiscard]] auto beat() const -> waveDrawing::Light { return activeBeat; }
    auto gridButton() -> CabinButton & { return edit; }
    void cancelDrag();
    void resized() override;
    void paint(juce::Graphics &) override;

  private:
    class Detail final : public juce::Slider
    {
      public:
        explicit Detail(Lane &lane);
        void paint(juce::Graphics &) override {}
        void mouseMove(const juce::MouseEvent &) override;
        void mouseExit(const juce::MouseEvent &) override;
        void mouseDown(const juce::MouseEvent &) override;
        void mouseDrag(const juce::MouseEvent &) override;
        void mouseUp(const juce::MouseEvent &) override;
        void focusGained(FocusChangeType) override { lane.repaint(getBounds()); }
        void focusLost(FocusChangeType) override { lane.cancelDrag(); }
        auto keyPressed(const juce::KeyPress &) -> bool override;
        void refreshTooltip();

      private:
        Lane &lane;
        std::optional<float> hoverX;
    };

    void drawDetail(juce::Graphics &);
    auto hasPulseStrip() const -> bool
    {
        return waveform && beatGrid.bpm100 >= grid::kMinBpm100 &&
               beatGrid.bpm100 <= grid::kMaxBpm100;
    }
    void updateBeat();
    void seek(double seconds);
    auto sourceSpan() const -> double { return zoom * nominalSpeed; }

    app::Session &session;
    audio::Deck deck;
    juce::Colour ink{style::deckColour(deck)};
    juce::String letter{style::deckLetter(deck)};
    juce::Label clock, remaining;
    CabinButton edit;
    Detail plot{*this};
    std::shared_ptr<const wave::Waveform> waveform;
    juce::Rectangle<int> detail;
    Markers marks;
    grid::BeatGrid beatGrid;
    double position{}, duration{}, nominalSpeed{1.0};
    double dragOrigin{}, dragPosition{}, dragSpan{};
    std::uint64_t generation{}, dragGeneration{};
    float heightScale{1.F};
    int zoom{kDefaultWindowSeconds};
    waveDrawing::Light activeBeat;
    waveDrawing::Channels channels{waveDrawing::Channels::automatic};
    bool mono{}, ended{}, bands{}, savedLoops{true};
};

WaveDisplay::Lane::Detail::Detail(Lane &owner)
    : juce::Slider(LinearHorizontal, NoTextBox), lane(owner)
{
    setWantsKeyboardFocus(true);
    setScrollWheelEnabled(false);
    setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
    setRange(0.0, 1.0);
    setEnabled(false);
    setTitle(tr("Detalle de onda del deck") + " " + lane.letter);
    setComponentID(lane.deck == audio::Deck::a ? "wave-detail-a" : "wave-detail-b");
    textFromValueFunction = [](double value) { return secondsText(value); };
    onValueChange = [this] { lane.seek(getValue()); };
}

void WaveDisplay::Lane::Detail::mouseMove(const juce::MouseEvent &event)
{
    juce::Slider::mouseMove(event);
    hoverX = event.position.x;
    refreshTooltip();
}

void WaveDisplay::Lane::Detail::mouseExit(const juce::MouseEvent &event)
{
    juce::Slider::mouseExit(event);
    hoverX.reset();
    setTooltip({});
}

void WaveDisplay::Lane::Detail::refreshTooltip()
{
    if (!hoverX)
        return;
    if (!lane.waveform || getWidth() <= 0 || lane.dragGeneration)
        return setTooltip({});
    const auto scale = lane.sourceSpan() / getWidth();
    const auto at = lane.position + (static_cast<double>(*hoverX) - getWidth() * .5) * scale;
    auto visible = lane.marks;
    if (!lane.savedLoops)
    {
        visible.savedLoop.reset();
        visible.namedLoops = {};
    }
    setTooltip(waveDrawing::referenceHelp(visible, at, scale * 5.));
}

void WaveDisplay::Lane::Detail::mouseDown(const juce::MouseEvent &event)
{
    if (!event.mods.isLeftButtonDown() || !isEnabled() || getWidth() <= 0)
        return;
    if (isShowing())
        grabKeyboardFocus();
    lane.dragOrigin = lane.dragPosition = lane.position;
    lane.dragSpan = lane.sourceSpan();
    lane.dragGeneration = lane.generation;
    refreshTooltip();
}

void WaveDisplay::Lane::Detail::mouseDrag(const juce::MouseEvent &event)
{
    if (lane.dragGeneration == 0 || getWidth() <= 0)
        return;
    const auto scale = lane.dragSpan / getWidth();
    lane.dragPosition =
        std::clamp(lane.dragOrigin - event.getDistanceFromDragStartX() * scale, 0.0, lane.duration);
    lane.repaint(getBounds());
}

void WaveDisplay::Lane::Detail::mouseUp(const juce::MouseEvent &event)
{
    if (lane.dragGeneration == 0 || lane.dragGeneration != lane.generation || getWidth() <= 0)
        return lane.cancelDrag();
    const auto delta = event.getDistanceFromDragStartX();
    const auto offset = std::abs(delta) < 3 ? event.position.x - static_cast<float>(getWidth()) / 2
                                            : -static_cast<float>(delta);
    const auto target = lane.dragOrigin + offset * lane.dragSpan / getWidth();
    hoverX = event.position.x;
    lane.cancelDrag();
    lane.seek(target);
}

auto WaveDisplay::Lane::Detail::keyPressed(const juce::KeyPress &key) -> bool
{
    if (key.isKeyCode(juce::KeyPress::escapeKey) && lane.dragGeneration != 0)
    {
        lane.cancelDrag();
        return true;
    }
    const auto step = key.getModifiers().isShiftDown() ? 0.010 : 0.001;
    if (key.isKeyCode(juce::KeyPress::homeKey))
        lane.seek(0.0);
    else if (key.isKeyCode(juce::KeyPress::endKey))
        lane.seek(lane.duration);
    else if (key.isKeyCode(juce::KeyPress::leftKey) || key.isKeyCode(juce::KeyPress::downKey))
        lane.seek(lane.position - step);
    else if (key.isKeyCode(juce::KeyPress::rightKey) || key.isKeyCode(juce::KeyPress::upKey))
        lane.seek(lane.position + step);
    else
        return false;
    return true;
}

void WaveDisplay::Lane::cancelDrag()
{
    dragGeneration = 0;
    plot.refreshTooltip();
    repaint(detail);
}

void WaveDisplay::Lane::updateBeat()
{
    const auto next = waveform && generation != 0 && !ended
                          ? waveDrawing::beatAt(beatGrid, *waveform, position)
                          : waveDrawing::Light{};
    if (activeBeat == next)
        return;
    activeBeat = next;
    using waveDrawing::Guide;
    const auto label = !next.beat                   ? juce::String{}
                       : next.guide == Guide::tempo ? tr("Pulsos estimados por BPM, sin ancla")
                       : next.guide == Guide::bar
                           ? tr("Tiempo del compás ") + juce::String(next.beat)
                           : tr("Pulso relativo, sin primer tiempo ") + juce::String(next.beat);
    setDescription(label);
}

void WaveDisplay::Lane::seek(double seconds)
{
    if (generation != 0 && generation == session.loadGeneration(deck) && waveform)
        session.seek(deck, seconds);
}

WaveDisplay::Lane::Lane(WaveDisplay &owner, app::Session &activeSession, audio::Deck activeDeck)
    : session(activeSession), deck(activeDeck)
{
    setTitle(tr("Onda del deck") + " " + letter);
    setFocusContainerType(FocusContainerType::focusContainer);
    style::describeLabel(clock, style::numberFont(13.0F), ink, juce::Justification::centredLeft);
    style::describeLabel(remaining, style::numberFont(12.0F), style::kSecondary,
                         juce::Justification::centredLeft);
    style::describeButton(edit, tr("Editar rejilla del deck") + " " + letter, style::kWell, ink);
    edit.setButtonText(tr("Rejilla") + " " + letter);
    edit.setComponentID(deck == audio::Deck::a ? "grid-open-a" : "grid-open-b");
    edit.setColour(juce::TextButton::buttonOnColourId, ink);
    edit.setColour(juce::TextButton::textColourOnId, style::kWell);
    edit.onClick = [&owner, activeDeck]
    {
        if (owner.onEdit)
            owner.onEdit(activeDeck);
    };
    setGrid({}, false, false);
    addAndMakeVisible(clock);
    addAndMakeVisible(remaining);
    addAndMakeVisible(plot);
}

void WaveDisplay::Lane::setGrid(const grid::BeatGrid &next, bool editing, bool canEdit)
{
    if (beatGrid != next)
        repaint(detail);
    beatGrid = next;
    updateBeat();
    edit.setEnabled(canEdit);
    edit.setToggleState(editing, juce::dontSendNotification);
    edit.setDescription(!canEdit           ? juce::String{}
                        : !next.firstFrame ? tr("Sin ancla")
                        : editing          ? tr("Vista previa")
                                           : tr("Rejilla activa"));
}

void WaveDisplay::Lane::setZoom(int seconds, int percent)
{
    const auto next =
        std::clamp(seconds, waveDrawing::kMinPlaybackSeconds, waveDrawing::kMaxPlaybackSeconds);
    const auto scale =
        percent == 0 ? 0.F : static_cast<float>(std::clamp(percent, 50, 200)) / 100.F;
    const auto zoomChanged = next != zoom;
    const auto scaleChanged = scale != heightScale;
    zoom = next;
    heightScale = scale;
    if (zoomChanged)
        cancelDrag();
    else if (scaleChanged)
        repaint(detail);
}

void WaveDisplay::Lane::setChannels(waveDrawing::Channels next)
{
    if (next != channels)
    {
        channels = next;
        cancelDrag();
    }
}

void WaveDisplay::Lane::show(const audio::DeckSnapshot &current, const app::TrackInfo &track,
                             const app::DeckControls *controls)
{
    const auto active = current.state != audio::State::empty && !track.loading;
    auto source = active ? track.waveform : nullptr;
    generation = active && current.loadGeneration == track.generation ? track.generation : 0;
    if (dragGeneration != 0 && (dragGeneration != generation || !source))
        cancelDrag();
    const auto nextPosition =
        active ? std::clamp(current.positionSeconds, 0.0, current.durationSeconds) : 0.0;
    const auto nextMarks = active ? waveDrawing::trackMarkers(track, controls) : Markers{};
    const auto monoSource = track.channels == 1;
    const auto nextDuration = active ? current.durationSeconds : 0.0;
    const auto nextSpeed = waveDrawing::speedForTrack(controls, generation);
    const auto changed = source != waveform || position != nextPosition ||
                         duration != nextDuration || nextMarks != marks || mono != monoSource ||
                         nominalSpeed != nextSpeed;
    if (changed)
        repaint(detail);
    waveform = std::move(source);
    position = nextPosition;
    duration = nextDuration;
    nominalSpeed = nextSpeed;
    ended = current.state == audio::State::ended;
    updateBeat();
    marks = nextMarks;
    if (changed)
        plot.refreshTooltip();
    mono = monoSource;
    plot.setEnabled(waveform && generation != 0);
    const auto maxPosition = duration > 0.0 ? duration : 1.0;
    if (plot.getMaximum() != maxPosition)
        plot.setRange(0.0, maxPosition);
    plot.setValue(position, juce::dontSendNotification);
    const auto state = active                     ? secondsText(position)
                       : track.loading            ? tr("Cargando")
                       : track.error.isNotEmpty() ? tr("Error")
                                                  : tr("Sin pista");
    clock.setText(letter + "  " + state, juce::dontSendNotification);
    clock.setDescription(active && !waveform ? tr("Detalle de onda no disponible")
                                             : juce::String{});
    remaining.setText(active ? tr("−") + secondsText(duration - position) : juce::String{},
                      juce::dontSendNotification);
    const auto signalHeight = static_cast<float>(detail.getHeight()) - 4.0F -
                              waveDrawing::kTimeTickHeight -
                              (hasPulseStrip() ? waveDrawing::kPulseStripHeight : 0.0F);
    const auto channelText = mono ? tr("Mono")
                             : waveDrawing::combinesChannels(channels, signalHeight)
                                 ? tr("L/R combinados")
                                 : tr("L / R");
    auto help = tr("Arrastra o usa las flechas para ajustar la posición.");
    if (active && track.channels > 0)
        help += " " + channelText;
    if (hasPulseStrip())
        help += beatGrid.firstFrame ? tr(" Pulsos y primeros tiempos bajo la onda.")
                                    : tr(" Pulso estimado sin primer tiempo.");
    plot.setDescription(help);
}

void WaveDisplay::Lane::resized()
{
    if (dragGeneration != 0)
        cancelDrag();
    auto bounds = getLocalBounds().reduced(8, 3);
    const auto leftWidth = std::clamp(getWidth() * 9 / 100, 91, 144);
    const auto left = bounds.removeFromLeft(leftWidth).withTrimmedRight(8);
    bounds.removeFromRight(gridWidth(getWidth()));
    bounds.reduce(8, 0);
    const bool wide = getWidth() >= 1600;
    auto time = left.withSizeKeepingCentre(left.getWidth(), wide ? 51 : 37);
    const auto info = time.removeFromBottom(wide ? 19 : 14);
    clock.setFont(style::numberFont(wide ? 23.F : getWidth() >= 1280 ? 18.0F : 15.0F));
    remaining.setFont(style::numberFont(wide ? 15.F : 12.F));
    clock.setBounds(time);
    remaining.setBounds(info);
    plot.setBounds(bounds);
    detail = bounds;
}

void WaveDisplay::Lane::paint(juce::Graphics &graphics)
{
    graphics.fillAll(style::kWell);
    graphics.setColour(style::kRule);
    graphics.fillRect(0, getHeight() - 1, getWidth(), 1);
    drawDetail(graphics);
}

void WaveDisplay::Lane::drawDetail(juce::Graphics &graphics)
{
    if (detail.isEmpty())
        return;
    if (!waveform)
    {
        if (duration > 0.0)
        {
            graphics.setColour(style::kSecondary);
            graphics.setFont(style::font(13.0F));
            graphics.drawText(tr("Detalle de onda no disponible"), detail,
                              juce::Justification::centred);
        }
        return;
    }
    const auto bounds = detail.toFloat().reduced(0.0F, 2.0F);
    const auto window = dragGeneration != 0 ? dragSpan : sourceSpan();
    const waveDrawing::Window visible{(dragGeneration != 0 ? dragPosition : position) -
                                          window / 2.0,
                                      window,
                                      heightScale,
                                      channels,
                                      bands,
                                      savedLoops};
    waveDrawing::detail(graphics, {*waveform, beatGrid, marks, visible, bounds, ink, duration, mono,
                                   hasPulseStrip(), zoom});
    if (plot.hasKeyboardFocus(false))
        style::drawFocus(graphics, bounds);
}

WaveDisplay::WaveDisplay(app::Session &session)
    : laneA(std::make_unique<Lane>(*this, session, audio::Deck::a)),
      laneB(std::make_unique<Lane>(*this, session, audio::Deck::b))
{
    setTitle(tr("Ondas de los decks"));
    laneA->setExplicitFocusOrder(1);
    laneA->gridButton().setExplicitFocusOrder(2);
    laneB->setExplicitFocusOrder(3);
    laneB->gridButton().setExplicitFocusOrder(4);
    addAndMakeVisible(*laneA);
    addAndMakeVisible(*laneB);
    addAndMakeVisible(laneA->gridButton());
    addAndMakeVisible(laneB->gridButton());
}

WaveDisplay::~WaveDisplay() = default;

void WaveDisplay::show(const app::ViewState &view)
{
    laneA->show(view.engine.decks[0], view.tracks[0], controls ? &controls->decks[0] : nullptr);
    laneB->show(view.engine.decks[1], view.tracks[1], controls ? &controls->decks[1] : nullptr);
}

auto WaveDisplay::activeBeats() const -> std::array<int, audio::kDeckCount>
{
    return {laneA->beat().beat, laneB->beat().beat};
}

auto WaveDisplay::guides() const -> std::array<waveDrawing::Guide, audio::kDeckCount>
{
    return {laneA->beat().guide, laneB->beat().guide};
}

void WaveDisplay::setGrid(audio::Deck deck, const grid::BeatGrid &grid, bool editing, bool canEdit)
{
    (deck == audio::Deck::a ? *laneA : *laneB).setGrid(grid, editing, canEdit);
}

void WaveDisplay::setZoom(int seconds, int percent)
{
    laneA->setZoom(seconds, percent);
    laneB->setZoom(seconds, percent);
}

void WaveDisplay::setDeckColours(app::DeckColours pair)
{
    laneA->setDeckColours(pair);
    laneB->setDeckColours(pair);
}

void WaveDisplay::setVisibleDecks(VisibleDecks next)
{
    if (next == visibleDecks)
        return;
    laneA->cancelDrag();
    laneB->cancelDrag();
    visibleDecks = next;
    laneA->setVisible(next != VisibleDecks::b);
    laneB->setVisible(next != VisibleDecks::a);
    resized();
}

void WaveDisplay::setWaveOptions(bool bands, bool savedLoops)
{
    laneA->setWaveOptions(bands, savedLoops);
    laneB->setWaveOptions(bands, savedLoops);
}

void WaveDisplay::setChannels(waveDrawing::Channels channels)
{
    laneA->setChannels(channels);
    laneB->setChannels(channels);
}

void WaveDisplay::resized()
{
    auto area = getLocalBounds();
    const auto placeGrid = [](Lane &lane, juce::Rectangle<int> bounds)
    {
        const auto rail = gridRail(bounds);
        lane.gridButton().setBounds(rail.withSizeKeepingCentre(rail.getWidth(), kGridButtonHeight));
    };
    if (visibleDecks == VisibleDecks::both)
    {
        const auto upper = area.removeFromTop(area.getHeight() / 2);
        laneA->setBounds(upper);
        laneB->setBounds(area);
        placeGrid(*laneA, upper);
        placeGrid(*laneB, area);
        return;
    }
    (visibleDecks == VisibleDecks::a ? *laneA : *laneB).setBounds(area);
    const auto rail = gridRail(area);
    auto buttons =
        rail.withSizeKeepingCentre(rail.getWidth(), 2 * kGridButtonHeight + kGridButtonGap);
    laneA->gridButton().setBounds(buttons.removeFromTop(kGridButtonHeight));
    laneB->gridButton().setBounds(buttons.removeFromBottom(kGridButtonHeight));
}
} // namespace dj::ui
