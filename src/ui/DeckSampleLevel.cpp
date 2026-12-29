#include "ui/DeckPads.h"

#include "app/LiveControls.h"
#include "app/PadShelf.h"
#include "app/Text.h"
#include "ui/SoundNameDialog.h"

#include <algorithm>

namespace dj::ui
{
namespace
{
constexpr int kPanelWidth = 264;
constexpr int kPanelHeight = 144;
constexpr int kAnchorGap = 6;
constexpr unsigned kFullLevel = 100;

// The editor belongs to the window, not the pads. Close it when a layout
// hides its anchor, including in an embedded component without a native peer.
auto visibleAnchor(const juce::Component &anchor) -> bool
{
    for (auto *part = &anchor; part != nullptr; part = part->getParentComponent())
        if (!part->isVisible())
            return false;
    const auto *peer = anchor.getPeer();
    return !peer || !peer->isMinimised();
}

auto targetTitle(audio::Deck deck, unsigned bank, unsigned slot) -> juce::String
{
    return style::deckLetter(deck) + tr(" · Banco ") + juce::String(bank + 1) + tr(" · Pad ") +
           juce::String(slot + 1);
}
} // namespace

DeckPads::SampleLevelPanel::LevelSlider::LevelSlider(SampleLevelPanel &panel)
    : CabinSlider(tr("Nivel de la muestra"), juce::Slider::LinearHorizontal, style::kDeckA),
      editor(panel)
{
}

auto DeckPads::SampleLevelPanel::LevelSlider::keyPressed(const juce::KeyPress &key) -> bool
{
    if (key.isKeyCode(juce::KeyPress::homeKey) || key.isKeyCode(juce::KeyPress::endKey))
    {
        setValue(key.isKeyCode(juce::KeyPress::homeKey) ? 0 : kFullLevel,
                 juce::sendNotificationSync);
        return true;
    }
    if (key.isKeyCode(juce::KeyPress::returnKey))
    {
        editor.save();
        return true;
    }
    return CabinSlider::keyPressed(key);
}

void DeckPads::SampleLevelPanel::LevelSlider::focusLost(FocusChangeType type)
{
    if (!editor.dragging)
        editor.save();
    CabinSlider::focusLost(type);
}

DeckPads::SampleLevelPanel::SampleLevelPanel(DeckPads &deckOwner) : owner(deckOwner)
{
    setComponentID("sampler-level-panel");
    setAlwaysOnTop(true);
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);
    style::describeLabel(heading, style::font(15.F, true), style::kText,
                         juce::Justification::centredLeft);
    style::describeLabel(name, style::font(13.F), style::kSecondary,
                         juce::Justification::centredLeft);
    name.setInterceptsMouseClicks(true, false);
    style::describeLabel(percent, style::numberFont(14.F), style::kText,
                         juce::Justification::centredRight);
    level.setComponentID("sampler-level");
    level.setRange(0, kFullLevel, 1);
    level.setTextValueSuffix(" %");
    level.setTooltip(tr("Flechas ajustan 1 %. Inicio y Fin ajustan 0 y 100 %. Intro guarda."));
    level.onValueChange = [this] { change(); };
    level.onDragStart = [this] { dragging = true; };
    level.onDragEnd = [this]
    {
        dragging = false;
        save();
    };
    reset.setComponentID("sampler-level-reset");
    reset.setButtonText(tr("Restablecer al 100 %"));
    style::describeButton(reset, reset.getButtonText());
    reset.onClick = [this] { resetToFull(); };
    rename.setComponentID("sampler-rename");
    rename.setButtonText(tr("Renombrar…"));
    style::describeButton(rename, tr("Renombrar muestra"));
    rename.onClick = [this] { renameSample(); };
    level.setExplicitFocusOrder(1);
    reset.setExplicitFocusOrder(2);
    rename.setExplicitFocusOrder(3);
    for (auto *control :
         std::array<juce::Component *, 6>{&heading, &name, &level, &percent, &reset, &rename})
        addAndMakeVisible(*control);
}

DeckPads::SampleLevelPanel::~SampleLevelPanel() { close(); }

void DeckPads::SampleLevelPanel::open(SampleTarget selected)
{
    close();
    target = selected;
    if (!valid())
    {
        target.reset();
        return;
    }
    const auto &info = owner.controls.sampler().state(owner.deck, selected.slot);
    confirmed = info.level;
    previewed = confirmed;
    const auto title = targetTitle(owner.deck, selected.bank, selected.slot);
    setTitle(tr("Nivel de la muestra · ") + title);
    heading.setText(title, juce::dontSendNotification);
    name.setText(info.name, juce::dontSendNotification);
    name.setTooltip(info.name);
    level.setTitle(getTitle() + " · " + info.name);
    setPercent(confirmed);

    auto *root = owner.getTopLevelComponent();
    root->addChildComponent(this);
    place();
    setVisible(true);
    if (isShowing())
        level.grabKeyboardFocus();
}

auto DeckPads::SampleLevelPanel::valid() const -> bool
{
    if (!target)
        return false;
    const auto &shelf = owner.controls.sampler();
    const auto &info = shelf.state(owner.deck, target->slot);
    return shelf.selected(owner.deck) == target->bank && info.revision == target->revision &&
           !info.unavailable && info.name.isNotEmpty();
}

void DeckPads::SampleLevelPanel::place()
{
    if (auto *root = getParentComponent())
    {
        const auto limits = root->getLocalBounds();
        const auto anchor = root->getLocalArea(&owner.pads[target->slot],
                                               owner.pads[target->slot].getLocalBounds());
        const auto width = std::min(kPanelWidth, limits.getWidth());
        const auto y = anchor.getBottom() + kAnchorGap + kPanelHeight <= limits.getBottom()
                           ? anchor.getBottom() + kAnchorGap
                           : anchor.getY() - kAnchorGap - kPanelHeight;
        setBounds(juce::Rectangle<int>(width, kPanelHeight)
                      .withCentre({anchor.getCentreX(), y + kPanelHeight / 2})
                      .constrainedWithin(limits));
    }
}

void DeckPads::SampleLevelPanel::refresh()
{
    if (!target)
        return;
    if (!valid() || !visibleAnchor(owner.mode) ||
        owner.controls.decks[static_cast<std::size_t>(owner.deck)].mode != app::PadMode::sampler)
        return close();

    const auto &shelf = owner.controls.sampler();
    if (saving && !shelf.busy())
    {
        saving = false;
        confirmed = shelf.state(owner.deck, target->slot).level;
        previewed = confirmed;
        setPercent(confirmed);
        if (resetPending)
            resetToFull();
    }
    place();
}

void DeckPads::SampleLevelPanel::close(bool returnFocus)
{
    if (!target)
        return;
    if (valid() && !saving && previewed != confirmed)
        owner.controls.sampler().preview(owner.deck, target->slot, target->bank, target->revision,
                                         confirmed);
    auto &anchor = owner.pads[target->slot];
    target.reset();
    saving = false;
    dragging = false;
    resetPending = false;
    renameOpen = false;
    setVisible(false);
    if (auto *parent = getParentComponent())
        parent->removeChildComponent(this);
    if (returnFocus && anchor.isShowing() && anchor.isEnabled())
        anchor.grabKeyboardFocus();
}

void DeckPads::SampleLevelPanel::change()
{
    if (!valid())
        return;
    const auto next = value();
    if (saving)
        return setPercent(previewed);
    if (next != previewed)
    {
        if (!owner.controls.sampler().preview(owner.deck, target->slot, target->bank,
                                              target->revision, next))
            return setPercent(previewed);
        previewed = next;
    }
    setPercent(previewed);
}

void DeckPads::SampleLevelPanel::save()
{
    if (!valid() || saving)
        return;
    change();
    if (previewed == confirmed)
        return;
    auto &shelf = owner.controls.sampler();
    saving = shelf.commit(owner.deck, target->slot, target->bank, target->revision, previewed);
    if (saving)
        return;
    shelf.preview(owner.deck, target->slot, target->bank, target->revision, confirmed);
    previewed = confirmed;
    setPercent(confirmed);
    const auto error = tr("No se guardó el nivel. Inténtalo de nuevo.");
    owner.controls.inform(error);
    juce::AccessibilityHandler::postAnnouncement(
        error, juce::AccessibilityHandler::AnnouncementPriority::medium);
}

void DeckPads::SampleLevelPanel::resetToFull()
{
    resetPending = saving;
    if (!saving)
    {
        level.setValue(kFullLevel, juce::sendNotificationSync);
        save();
    }
}

void DeckPads::SampleLevelPanel::renameSample()
{
    if (!valid() || renameOpen)
        return;

    renameOpen = true;
    save();
    const auto selected = *target;
    const auto &info = owner.controls.sampler().state(owner.deck, selected.slot);
    SoundNameDialog::launch(
        rename, tr("Renombrar muestra"), info.name,
        [safe = SafePointer<SampleLevelPanel>{this}, selected](juce::String value)
        {
            if (!safe || safe->target != selected || !safe->valid())
                return tr("La muestra cambió. Vuelve a elegir el pad.");
            auto &shelf = safe->owner.controls.sampler();
            if (shelf.busy())
                return tr("Espera a que termine el guardado.");
            if (!shelf.rename(safe->owner.deck, selected.slot, selected.bank, selected.revision,
                              std::move(value)))
                return tr("No se pudo guardar el nombre. Reintenta.");
            return juce::String{};
        },
        [safe = SafePointer<SampleLevelPanel>{this}, selected]
        {
            if (safe && safe->target == selected)
                safe->renameOpen = false;
        });
}

auto DeckPads::SampleLevelPanel::keyPressed(const juce::KeyPress &key) -> bool
{
    if (!key.isKeyCode(juce::KeyPress::escapeKey))
        return false;
    close(true);
    return true;
}

void DeckPads::SampleLevelPanel::focusOfChildComponentChanged(FocusChangeType)
{
    if (target && !hasKeyboardFocus(true) && !dragging && !renameOpen)
        close();
}

void DeckPads::SampleLevelPanel::paint(juce::Graphics &g)
{
    const auto bounds = getLocalBounds().toFloat().reduced(0.5F);
    g.setColour(style::kPanel);
    g.fillRoundedRectangle(bounds, 6.F);
    g.setColour(style::kRail);
    g.drawRoundedRectangle(bounds, 6.F, 1.F);
}

void DeckPads::SampleLevelPanel::resized()
{
    auto area = getLocalBounds().reduced(12, 10);
    heading.setBounds(area.removeFromTop(21));
    auto sampleRow = area.removeFromTop(23);
    rename.setBounds(sampleRow.removeFromRight(98));
    name.setBounds(sampleRow.withTrimmedRight(6));
    area.removeFromTop(6);
    auto row = area.removeFromTop(34);
    percent.setBounds(row.removeFromRight(54));
    level.setBounds(row.withTrimmedRight(6));
    area.removeFromTop(6);
    reset.setBounds(area.removeFromTop(30));
}

void DeckPads::SampleLevelPanel::setAccent(juce::Colour colour)
{
    level.setColour(juce::Slider::trackColourId, colour);
}

auto DeckPads::SampleLevelPanel::value() const -> unsigned
{
    return static_cast<unsigned>(juce::roundToInt(level.getValue()));
}

void DeckPads::SampleLevelPanel::setPercent(unsigned next)
{
    level.setValue(next, juce::dontSendNotification);
    const auto title = next == 0 ? tr("Silenciado") : juce::String(next) + " %";
    percent.setTitle(title);
    percent.setText(juce::String(next) + " %", juce::dontSendNotification);
}
} // namespace dj::ui
