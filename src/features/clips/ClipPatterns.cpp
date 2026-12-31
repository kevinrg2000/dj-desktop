#include "features/clips/ClipPanel.h"

#include "app/ClipStudio.h"
#include "app/Text.h"
#include "domain/Sequence.h"
#include "features/clips/ClipForm.h"
#include "features/clips/StudioForms.h"

namespace dj::ui
{
namespace
{
constexpr auto kQuiet = juce::dontSendNotification;
void describe(juce::TextButton &button, const juce::String &text)
{
    if (button.getButtonText() == text)
        return;
    button.setButtonText(text);
    button.setTitle(text);
}
void highlight(juce::TextButton &button, bool active)
{
    button.setColour(juce::TextButton::buttonColourId, active ? style::kLoopActive : style::kPanel);
    button.setColour(juce::TextButton::textColourOffId, active ? style::kWell : style::kText);
}
} // namespace
auto ClipPanel::PatternBlock::keyPressed(const juce::KeyPress &key) -> bool
{
    if (!key.getModifiers().isAnyModifierKeyDown() &&
        (key.isKeyCode(juce::KeyPress::backspaceKey) || key.isKeyCode(juce::KeyPress::deleteKey)))
    {
        if (isEnabled() && current && onRemove)
            onRemove();
        return true;
    }
    return juce::TextButton::keyPressed(key);
}

void ClipPanel::PatternBlock::paintButton(juce::Graphics &g, bool hovered, bool down)
{
    if (getHeight() < 43 || pattern.id < 0)
        return juce::TextButton::paintButton(g, hovered, down);
    const auto bounds = getLocalBounds().toFloat().reduced(1);
    const auto colour = current ? style::kLoopActive : style::kText;
    g.setColour(current   ? style::kWell.interpolatedWith(colour, .13F)
                : hovered ? style::kRule
                          : style::kPanel);
    g.fillRoundedRectangle(bounds, 4);
    g.setColour(current ? colour : style::kRail);
    g.drawRoundedRectangle(bounds, 4, 1);
    auto area = getLocalBounds().reduced(9, 5);
    g.setFont(style::font(14, true));
    g.setColour(colour);
    g.drawFittedText(getButtonText(), area.removeFromTop(21), juce::Justification::centredLeft, 1);
    const auto height = static_cast<float>(area.getHeight()) / 4.F;
    const auto width =
        static_cast<float>(area.getWidth()) / static_cast<float>(pattern.bars * clips::kBar);
    for (int i = 0; i < 4; ++i)
    {
        const auto y = static_cast<float>(area.getY()) + static_cast<float>(i) * height;
        g.setColour(style::kWell);
        g.fillRect(static_cast<float>(area.getX()), y, static_cast<float>(area.getWidth()),
                   height - 1.F);
    }
    for (const auto &part : pattern.parts)
    {
        const auto lane = static_cast<size_t>(part.lane);
        const auto level = pattern.muted[lane] ? 0 : pattern.levels[lane] * part.gain;
        g.setColour(colour.withAlpha(.22F + .78F * static_cast<float>(level) / 10000.F));
        g.fillRect(static_cast<float>(area.getX()) + static_cast<float>(part.start) * width,
                   static_cast<float>(area.getY()) + static_cast<float>(part.lane) * height,
                   std::max(1.F, static_cast<float>(part.length) * width - 1.F), height - 1.F);
    }
    if (hasKeyboardFocus(false))
        style::drawFocus(g, bounds);
}
void ClipPanel::visibilityChanged()
{
    if (!isVisible())
    {
        piano.cancel();
        studio.cancelSamplerRender();
    }
    previewDestination.setSelectedId(1, juce::dontSendNotification);
    clearPlaybackRange();
    refreshPlaybackRange();
    resized();
    refreshPlayback();
}
void ClipPanel::configureStudio()
{
    configurePatterns();
    wire(makeSound, "clips-make", tr("Crear sonido…"),
         [this] { showSoundForm(*this, studio, session, -1); });
    highlight(makeSound, true);
    for (int i = 0; i < 2; ++i)
        wire(take[static_cast<std::size_t>(i)], i ? "clips-take-b" : "clips-take-a",
             i ? tr("Tomar de B") : tr("Tomar de A"),
             [this, i] { showSoundForm(*this, studio, session, i); });
    wire(hearSound, "clips-audition", tr("PFL"),
         [this]
         {
             if (studio.previewingMontage())
                 return;
             if (!studio.previewAvailable())
                 return session.showOutputMenu(hearSound);
             if (studio.previewing())
                 return studio.stopPreview();
             if (bank.getNumSelectedRows() == 1)
                 studio.listenTo(bank.getSelectedRow());
         });
    hearSound.setTooltip(tr("Escuchar la toma seleccionada en los audífonos"));
    configurePlayback();
    wire(samplerSend, "clips-send-sampler", tr("Enviar a Sampler…"),
         [this]
         {
             showSamplerForm(*this, studio, session, scope.getSelectedId() == 2,
                             [safe = SafePointer<ClipPanel>{this}](const juce::String &message)
                             {
                                 if (safe)
                                     safe->showNotice(message);
                             });
         });
    wire(saveWav, "clips-wav", tr("Exportar WAV…"),
         [this]
         {
             if (studio.exporting())
                 return studio.cancelExport();
             showOutputForm(*this, studio, session, 3, scope.getSelectedId() == 2);
         });
    caption(route, {});
    route.setFont(style::font(12.F));
    for (auto *box : {&scope, &visibleBar, &patterns})
        addAndMakeVisible(box);
    scope.setComponentID("clips-scope");
    scope.setTitle(tr("Tramo para escuchar, exportar o enviar"));
    scope.addItemList({tr("Patrón actual"), tr("Secuencia")}, 1);
    scope.setSelectedId(1, kQuiet);
    scope.onChange = [this]
    {
        clearPlaybackRange();
        refreshPatterns();
        refreshOutput();
        refreshDestinations();
    };
    visibleBar.setComponentID("clips-bar");
    visibleBar.setTitle(tr("Compás visible"));
    visibleBar.onChange = [this] { timeline.setBar(visibleBar.getSelectedId() - 1); };
    timeline.onBarChanged = [this](int bar) { visibleBar.setSelectedId(bar + 1, kQuiet); };
}
void ClipPanel::configurePatterns()
{
    caption(duration, tr("Secuencia"), true);
    patterns.setTitle(tr("Patrones guardados"));
    patterns.setComponentID("clips-patterns");
    patterns.onChange = [this]
    {
        const auto index = patterns.getSelectedItemIndex() - 1;
        const auto &others = studio.project().others;
        if (juce::isPositiveAndBelow(index, static_cast<int>(others.size())))
            studio.choosePattern(others[static_cast<size_t>(index)].id);
    };
    for (int i = 0; i < 4; ++i)
    {
        auto &block = blocks[static_cast<size_t>(i)];
        wire(block, "clips-block-" + juce::String(i + 1), {}, [this, i] { chooseBlock(i); });
        block.setWantsKeyboardFocus(true);
        block.setMouseClickGrabsKeyboardFocus(true);
        block.onRemove = [this, i]
        {
            if (blockIndex == i && !studio.busy() && unlink.isEnabled())
                changeBlock(0);
        };
    }
    wire(shorten, "clips-pattern-length", tr("Duración…"), [this] { patternForm(0); });
    wire(variation, "clips-variation", tr("Duplicar patrón…"), [this] { patternForm(1); });
    wire(newPattern, "clips-new-pattern", tr("Nuevo patrón…"), [this] { patternForm(2); });
    wire(repeat, "clips-repeat", tr("Repetir"), [this] { repeatPattern(); });
    wire(prevBlock, "clips-left", tr("‹"), [this] { changeBlock(-1); });
    wire(nextBlock, "clips-right", tr("›"), [this] { changeBlock(1); });
    wire(unlink, "clips-unlink", tr("Quitar"), [this] { changeBlock(0); });
    prevBlock.setTitle(tr("Mover bloque a la izquierda"));
    nextBlock.setTitle(tr("Mover bloque a la derecha"));
    unlink.setTitle(tr("Quitar bloque sin borrar el patrón"));
}
void ClipPanel::chooseBlock(int index)
{
    const auto &p = studio.project();
    if (studio.busy())
        return;
    if (index >= static_cast<int>(p.sequence.size()))
        return repeatPattern();
    blockIndex = index;
    studio.choosePattern(p.sequence[static_cast<size_t>(index)]);
    refreshPatterns();
}
void ClipPanel::changeBlock(int delta)
{
    auto next = studio.project();
    auto &order = next.sequence;
    const auto size = static_cast<int>(order.size());
    if (!juce::isPositiveAndBelow(blockIndex, size) ||
        !juce::isPositiveAndBelow(blockIndex + delta, size))
        return;
    if (delta == 0)
    {
        if (size <= 1)
            return;
        order.erase(order.begin() + blockIndex);
        blockIndex = std::min(blockIndex, size - 2);
        clips::switchPattern(next, order[static_cast<size_t>(blockIndex)]);
    }
    else
    {
        std::iter_swap(order.begin() + blockIndex, order.begin() + blockIndex + delta);
        pendingBlock = blockIndex + delta;
    }
    studio.edit(std::move(next));
}
void ClipPanel::repeatPattern()
{
    auto next = studio.project();
    if (next.sequence.size() >= clips::kMaxBlocks)
        return;
    pendingBlock = blockIndex < 0 ? static_cast<int>(next.sequence.size()) : blockIndex + 1;
    next.sequence.insert(next.sequence.begin() + pendingBlock, next.patternId);
    studio.edit(std::move(next));
}

void ClipPanel::refreshOutput()
{
    refreshPlayback();
    const auto montage = studio.previewingMontage();
    const auto running = studio.previewing() && !montage;
    const auto ready = studio.ready() && !studio.busy();
    describe(saveWav, studio.exporting() ? tr("Cancelar WAV") : tr("Exportar WAV…"));
    describe(hearSound, running ? tr("Parar") : tr("PFL"));
    saveWav.setEnabled(studio.exporting() || (ready && hasAudio));
    samplerSend.setEnabled(ready && hasAudio);
    const auto single = bank.getNumSelectedRows() == 1;
    hearSound.setEnabled(!montage &&
                         (running || (ready && single && studio.wave(bank.getSelectedRow()))));
    const auto help = montage  ? tr("Detén el montaje para probar una toma.")
                      : single ? tr("Escuchar la toma seleccionada en los audífonos")
                               : tr("Elige una toma del Banco para escuchar.");
    hearSound.setTooltip(help);
    hearSound.setDescription(help);
}
void ClipPanel::refreshPatterns()
{
    const auto &p = studio.project();
    const bool enabled = studio.ready() && !studio.busy();
    patterns.clear(kQuiet);
    patterns.addItem(clipText(p.title), 1);
    for (const auto &item : p.others)
        patterns.addItem(clipText(item.title), patterns.getNumItems() + 1);
    patterns.setSelectedId(1, kQuiet);
    visibleBar.clear(kQuiet);
    visibleBar.addItem(tr("Vista completa"), 1);
    for (int bar = 1; bar <= p.bars; ++bar)
        visibleBar.addItem(tr("Compás ") + juce::String(bar) + tr(" de ") + juce::String(p.bars),
                           bar + 1);
    visibleBar.setSelectedId(std::min(timeline.visibleBar(), p.bars) + 1, kQuiet);
    const auto size = static_cast<int>(p.sequence.size());
    if (enabled && pendingBlock >= 0)
        blockIndex = std::exchange(pendingBlock, -1);
    if (blockIndex < 0 || blockIndex >= size ||
        p.sequence[static_cast<size_t>(blockIndex)] != p.patternId)
    {
        const auto found = std::ranges::find(p.sequence, p.patternId);
        blockIndex = found == p.sequence.end() ? -1 : static_cast<int>(found - p.sequence.begin());
    }
    for (int i = 0; i < 4; ++i)
    {
        auto &button = blocks[static_cast<size_t>(i)];
        button.setVisible(!piano.isVisible() && i <= size);
        button.setEnabled(enabled);
        if (i >= size)
        {
            button.current = false;
            button.pattern.id = -1;
            button.setTooltip(tr("Insertar una repetición del patrón seleccionado"));
            describe(button, tr("+ Añadir patrón"));
            highlight(button, false);
            continue;
        }
        const auto id = p.sequence[static_cast<size_t>(i)];
        button.current = blockIndex == i;
        button.pattern = clips::pattern(p, id);
        button.repaint();
        const auto &item = button.pattern;
        const auto linked = std::ranges::count(p.sequence, id) > 1;
        describe(button, juce::String(i + 1) + " · " + clipText(item.title) +
                             (linked ? tr(" ↔ ") : tr(" · ")) + juce::String(item.bars) +
                             tr(" c."));
        button.setTooltip(linked ? tr("Vinculado. Los cambios afectan a todas las repeticiones.")
                                 : clipText(item.title));
        highlight(button, blockIndex == i);
    }
    const auto seconds = 24000. * studio.outputBars(true) / p.bpm100;
    duration.setText(
        tr("Secuencia · ") + juce::String(seconds, 1).replaceCharacter('.', ',') + " s", kQuiet);
    hasAudio = studio.outputRange(scope.getSelectedId() == 2).has_value();
    prevBlock.setEnabled(enabled && blockIndex > 0);
    nextBlock.setEnabled(enabled && blockIndex >= 0 && blockIndex + 1 < size);
    unlink.setEnabled(enabled && blockIndex >= 0 && size > 1);
    repeat.setEnabled(enabled && size < 4);
    describe(repeat, blockIndex < 0 ? tr("Añadir") : tr("Repetir"));
    newPattern.setEnabled(enabled && p.others.size() < clips::kMaxPatterns - 1);
    variation.setEnabled(newPattern.isEnabled());
    for (auto *control : std::array<juce::Component *, 3>{&makeSound, &patterns, &shorten})
        control->setEnabled(enabled);
    scope.setEnabled(studio.ready());
    refreshPlaybackRange();
    refreshOutput();
}
} // namespace dj::ui
