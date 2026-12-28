#include "features/clips/ClipTimeline.h"

#include "app/ClipStudio.h"
#include "app/Text.h"
#include "features/clips/ClipForm.h"

#include <cmath>
#include <utility>

namespace dj::ui
{
namespace
{
auto percent(int value) -> juce::String { return juce::String{value} + " %"; }
} // namespace

auto ClipTimeline::brushCell(juce::Point<int> pointer) const -> std::optional<BrushCell>
{
    const auto lane = laneAt(pointer.y);
    if (lane < 0 || !laneRect(lane).contains(pointer))
        return {};
    return BrushCell{tickAt(pointer.x), lane};
}

void ClipTimeline::beginStroke(bool erase)
{
    if (!studio.ready() || studio.busy())
        return;
    const auto clip = bankSelection.size() == 1 ? bankSelection.front() : -1;
    if (!erase && !studio.wave(clip))
    {
        if (onNotice)
            onNotice(tr("Elige una toma del Banco para pintar"), true);
        return;
    }
    stroke = Stroke{
        .draft = studio.project(), .version = studio.version(), .erase = erase, .clip = clip};
}

void ClipTimeline::applyBrush(BrushCell cell)
{
    auto &draft = stroke->draft;
    const auto occupied = std::ranges::find_if(draft.parts,
                                               [cell](const clips::Part &part)
                                               {
                                                   return part.lane == cell.lane &&
                                                          part.start <= cell.tick &&
                                                          cell.tick < part.start + part.length;
                                               });
    if (stroke->erase)
    {
        if (occupied != draft.parts.end())
        {
            draft.parts.erase(occupied);
            stroke->edited = true;
        }
        return;
    }
    if (occupied != draft.parts.end() || !studio.wave(stroke->clip))
        return;
    const auto length = draft.clips[static_cast<std::size_t>(stroke->clip)].ticks();
    const auto start = cell.tick / step * step;
    const auto fixed = clips::place(draft, {stroke->clip, cell.lane, start, 0, length});
    stroke->edited = stroke->edited || fixed;
}

void ClipTimeline::extendStroke(juce::Point<int> pointer)
{
    if (!stroke)
        return;
    if (stroke->version != studio.version())
        return cancelStroke();
    const auto cell = brushCell(pointer);
    const auto start = std::exchange(stroke->last, cell);
    if (!cell)
        return;
    if (start)
    {
        // Mouse events may skip narrow cells, especially in the overview.
        const auto ticks = cell->tick - start->tick;
        const auto rows = cell->lane - start->lane;
        const auto distance = std::max(std::abs(ticks), std::abs(rows));
        for (auto i = 1; i < distance; ++i)
        {
            const auto fraction = static_cast<double>(i) / distance;
            applyBrush({start->tick + juce::roundToInt(ticks * fraction),
                        start->lane + juce::roundToInt(rows * fraction)});
        }
    }
    applyBrush(*cell);
    if (onPreview && stroke->erase)
    {
        const auto count = studio.project().parts.size() - stroke->draft.parts.size();
        onPreview(tr("Quitar ") + juce::String(count) + (count == 1 ? tr(" clip") : tr(" clips")),
                  false);
    }
    repaint();
}

void ClipTimeline::finishStroke()
{
    if (!stroke)
        return;
    auto completed = std::move(*stroke);
    cancelStroke();
    if (completed.edited && completed.version == studio.version())
        studio.edit(std::move(completed.draft));
}

void ClipTimeline::cancelStroke()
{
    if (stroke)
    {
        stroke.reset();
        if (onPreview)
            onPreview({}, false);
        repaint();
    }
}

void ClipTimeline::refreshMixControls()
{
    const auto &project = studio.project();
    const auto enabled = studio.ready() && !studio.busy();
    for (std::size_t i = 0; i < levels.size(); ++i)
    {
        levels[i].setEnabled(enabled);
        levels[i].setButtonText(percent(project.levels[i]));
        mutes[i].setEnabled(enabled);
        mutes[i].setButtonText(project.muted[i] ? tr("S") : tr("M"));
        const auto action =
            project.muted[i] ? tr("Quitar silencio del carril ") : tr("Silenciar carril ");
        const auto title = action + juce::String{static_cast<int>(i + 1)};
        mutes[i].setTitle(title);
        mutes[i].setTooltip(title);
        mutes[i].setToggleState(project.muted[i], juce::dontSendNotification);
    }
    const auto part = selected();
    hitLevel.setVisible(selectionCount() > 0);
    hitLevel.setEnabled(enabled && part >= 0);
    const auto guide = part >= 0 ? tr("Intensidad del clip seleccionado")
                                 : tr("Selecciona un solo clip para ajustar el golpe");
    hitLevel.setTitle(guide);
    hitLevel.setTooltip(guide);
    if (part < 0)
        hitLevel.setButtonText(tr("Golpe"));
    if (part >= 0)
        hitLevel.setButtonText(tr("Golpe ") +
                               percent(project.parts[static_cast<std::size_t>(part)].gain));
}

void ClipTimeline::setMuted(int lane)
{
    if (!studio.ready() || studio.busy())
        return;
    auto next = studio.project();
    const auto i = static_cast<std::size_t>(lane);
    next.muted[i] = !next.muted[i];
    studio.edit(std::move(next));
    refreshMixControls();
}

void ClipTimeline::editLevel(int lane, int part)
{
    if (!studio.ready() || studio.busy())
        return;
    const auto revision = studio.version();
    const auto laneIndex = static_cast<std::size_t>(lane);
    const auto partIndex = static_cast<std::size_t>(part);
    const auto &project = studio.project();
    const auto title =
        part >= 0 ? tr("Intensidad del golpe") : tr("Nivel del carril ") + juce::String{lane + 1};
    const auto value = part >= 0 ? project.parts[partIndex].gain : project.levels[laneIndex];
    auto form =
        std::make_unique<ClipForm>(title, tr("Ajusta el nivel de 0 a 100 %."), tr("Aplicar"));
    auto *content = form.get();
    auto &input = content->sliders[0];
    input.setComponentID("clips-level-value");
    input.setRange(0, 100, 1);
    input.setTextBoxStyle(juce::Slider::TextBoxRight, false, 66, 24);
    input.setTextValueSuffix(" %");
    input.setValue(value, juce::dontSendNotification);
    form->field(input, tr("Nivel (%)"));
    form->accepted = [safe = SafePointer<ClipTimeline>{this}, content, revision, laneIndex,
                      partIndex, part]() -> juce::String
    {
        if (!safe || safe->studio.version() != revision || safe->studio.busy())
            return tr("El montaje cambió. Abre el ajuste otra vez.");
        const auto level = juce::roundToInt(content->sliders[0].getValue());
        auto next = safe->studio.project();
        auto &stored = part >= 0 ? next.parts[partIndex].gain : next.levels[laneIndex];
        if (stored == level)
            return {};
        stored = level;
        return safe->studio.edit(std::move(next)) ? juce::String{} : safe->studio.notice();
    };
    openForm(*this, title, std::move(form));
}
} // namespace dj::ui
