#include "features/clips/ClipTimeline.h"

#include "app/ClipStudio.h"
#include "app/Text.h"

#include <algorithm>
#include <utility>

namespace dj::ui
{
void ClipTimeline::remapSelection()
{
    const auto &bank = studio.project().clips;
    if (std::ranges::equal(bankIds, bank, {}, std::identity{}, &clips::Clip::id))
        return;
    // Removing an unused take renumbers the surviving clips without reordering parts.
    for (auto &part : chosen)
    {
        const auto index = static_cast<std::size_t>(part.clip);
        if (index >= bankIds.size())
            continue;
        const auto found = std::ranges::find(bank, bankIds[index], &clips::Clip::id);
        part.clip = found == bank.end() ? -1 : static_cast<int>(found - bank.begin());
    }
    bankIds.clear();
    for (const auto &clip : bank)
        bankIds.push_back(clip.id);
}

auto ClipTimeline::selectedIndices() const -> std::vector<int>
{
    std::vector<int> indices;
    const auto &parts = studio.project().parts;
    for (const auto &part : chosen)
        if (const auto found = std::ranges::find(parts, part); found != parts.end())
            indices.push_back(static_cast<int>(found - parts.begin()));
    return indices;
}

auto ClipTimeline::selected() const -> int
{
    if (chosen.size() != 1)
        return -1;
    const auto &parts = studio.project().parts;
    const auto found = std::ranges::find(parts, chosen.front());
    return found == parts.end() ? -1 : static_cast<int>(found - parts.begin());
}

auto ClipTimeline::selectionCount() const -> int { return static_cast<int>(chosen.size()); }

auto ClipTimeline::hiddenSelectionCount() const -> int
{
    return static_cast<int>(std::ranges::count_if(
        chosen, [this](const clips::Part &part)
        { return part.start >= viewEnd() || part.start + part.length <= viewStart(); }));
}

auto ClipTimeline::selectionStatus() const -> juce::String
{
    return juce::String(selectionCount()) + (chosen.size() == 1 ? tr(" clip") : tr(" clips"));
}

auto ClipTimeline::gestureHint() const -> juce::String
{
    return overPart ? tr("⌘ + arrastrar para duplicar") : tr("⌘ + arrastrar para pintar");
}

auto ClipTimeline::partAt(juce::Point<int> pointer) const -> int
{
    const auto lane = laneAt(pointer.y);
    if (lane < 0 || !laneRect(lane).contains(pointer))
        return -1;
    const auto tick = tickAt(pointer.x);
    const auto &parts = studio.project().parts;
    const auto found = std::ranges::find_if(
        parts, [=](const clips::Part &part)
        { return part.lane == lane && tick >= part.start && tick < part.start + part.length; });
    return found == parts.end() ? -1 : static_cast<int>(found - parts.begin());
}

void ClipTimeline::selectRange(int index)
{
    const auto &parts = studio.project().parts;
    const auto &last = parts[static_cast<std::size_t>(index)];
    const auto first = selectionAnchor.value_or(last);
    const auto left = std::min(first.start, last.start);
    const auto end = std::max(first.start + first.length, last.start + last.length);
    const auto [low, high] = std::minmax(first.lane, last.lane);
    chosen.clear();
    for (const auto &part : parts)
        if (part.lane >= low && part.lane <= high && part.start < end &&
            part.start + part.length > left)
            chosen.push_back(part);
    selectionAnchor = first;
}

void ClipTimeline::selectAt(juce::Point<int> pointer, juce::ModifierKeys mods)
{
    const auto lane = laneAt(pointer.y);
    const auto tick = tickAt(pointer.x);
    const auto selected = partAt(pointer);
    if (selected < 0)
    {
        if (mods.isCommandDown() || mods.isAltDown())
            return;
        chosen.clear();
        selectionAnchor.reset();
        return setCursor(quantize(tick), lane < 0 ? currentLane : lane);
    }
    const auto &part = studio.project().parts[static_cast<std::size_t>(selected)];
    if (mods.isAltDown())
        return;
    if (mods.isShiftDown())
        selectRange(selected);
    else
    {
        if (mods.isCommandDown())
        {
            if (std::erase(chosen, part) == 0)
                chosen.push_back(part);
        }
        else
            chosen = {part};
        selectionAnchor = part;
    }
    setCursor(std::clamp(quantize(tick), part.start, part.start + part.length - 1), lane);
}

void ClipTimeline::commitDraft(clips::Project draft, std::vector<clips::Part> selectedParts)
{
    if (studio.edit(std::move(draft)))
        pendingSelection = std::move(selectedParts);
}

void ClipTimeline::setBankClips(std::span<const int> clips)
{
    bankSelection.assign(clips.begin(), clips.end());
}

void ClipTimeline::setBankClip(int clip)
{
    if (clip < 0)
        bankSelection.clear();
    else
        setBankClips(std::span(&clip, 1));
}

void ClipTimeline::addClip(int clip) { addClips(std::span(&clip, 1)); }

void ClipTimeline::addClips(std::span<const int> clips)
{
    if (clips.empty() || studio.busy())
        return;
    Drag insertion{
        .bank = {clips.begin(), clips.end()}, .start = quantize(cursor), .lane = currentLane};
    bankTargets(insertion);
    auto draft = studio.project();
    const auto result = placement(insertion);
    if (result == Placement::available &&
        clips::insertClips(draft, clips, insertion.start, insertion.lane))
        return commitDraft(std::move(draft), std::move(insertion.targets));
    if (onNotice)
        onNotice(result == Placement::outside
                     ? tr("Coloca el cursor antes o amplía el patrón.")
                     : issue(result == Placement::available ? Placement::unavailable : result),
                 true);
}

void ClipTimeline::deleteSelected()
{
    if (studio.busy())
        return;
    auto draft = studio.project();
    if (clips::removeParts(draft, selectedIndices()))
        commitDraft(std::move(draft), {});
}

void ClipTimeline::editGroup(std::span<const int> indices, int ticks, int lanes, bool copy)
{
    if (indices.empty() || studio.busy() || (ticks == 0 && lanes == 0))
        return;
    auto draft = studio.project();
    const auto changed = copy ? clips::duplicateParts(draft, indices, ticks, lanes)
                              : clips::moveParts(draft, indices, ticks, lanes);
    if (!changed)
    {
        if (onNotice)
            onNotice(tr("El grupo no cabe en el patrón"), true);
        return;
    }
    std::vector<clips::Part> destination;
    for (std::size_t offset = 0; offset < indices.size(); ++offset)
    {
        const auto position = copy ? draft.parts.size() - indices.size() + offset
                                   : static_cast<std::size_t>(indices[offset]);
        const auto &part = draft.parts[position];
        if (!studio.wave(part.clip))
        {
            if (onNotice)
                onNotice(issue(Placement::unavailable), true);
            return;
        }
        destination.push_back(part);
    }
    commitDraft(std::move(draft), std::move(destination));
}

void ClipTimeline::groupTargets(Drag &proposal, juce::Point<int> pointer) const
{
    const auto &parts = studio.project().parts;
    const auto &anchor = parts[static_cast<std::size_t>(proposal.reference)];
    const auto rawDelta = tickAt(pointer.x) - proposal.grab - anchor.start;
    proposal.tickDelta = juce::roundToInt(static_cast<double>(rawDelta) / step) * step;
    proposal.laneDelta = proposal.lane - anchor.lane;
    proposal.targets.clear();
    for (const auto index : proposal.indices)
    {
        auto part = parts[static_cast<std::size_t>(index)];
        part.start += proposal.tickDelta;
        part.lane += proposal.laneDelta;
        proposal.targets.push_back(part);
    }
}

auto ClipTimeline::dragStatus(const Drag &proposal) -> juce::String
{
    const auto qty = juce::String(proposal.targets.size()) +
                     (proposal.targets.size() == 1 ? tr(" clip") : tr(" clips"));
    if (proposal.reference < 0)
        return tr("Añadir ") + qty + tr(" · carril ") + juce::String(proposal.lane + 1) + " · " +
               clipPosition(proposal.start);
    auto description = proposal.copy ? tr("Copiar ") + qty : qty;
    if (proposal.tickDelta)
    {
        const auto value = (proposal.tickDelta > 0 ? juce::String("+") : juce::String{}) +
                           juce::String(proposal.tickDelta / 4., 2)
                               .trimCharactersAtEnd("0")
                               .trimCharactersAtEnd(".")
                               .replaceCharacter('.', ',');
        description += tr(" · ") + value + tr(" tiempos");
    }
    if (proposal.laneDelta)
    {
        const auto number = std::abs(proposal.laneDelta);
        description += (proposal.laneDelta > 0 ? tr(" · ↓ ") : tr(" · ↑ ")) + juce::String(number) +
                       (number == 1 ? tr(" carril") : tr(" carriles"));
    }
    return description;
}

void ClipTimeline::duplicateSelected()
{
    if (chosen.empty() || drag || stroke || press)
        return;
    int first = clips::kEnd, end = 0;
    for (const auto &part : chosen)
    {
        first = std::min(first, part.start);
        end = std::max(end, part.start + part.length);
    }
    editGroup(selectedIndices(), end - first, 0, true);
}

void ClipTimeline::moveSelected(int direction, int laneDelta)
{
    if (chosen.empty())
        return setCursor(quantize(cursor + direction * step), currentLane + laneDelta);
    editGroup(selectedIndices(), direction * step, laneDelta, false);
}
} // namespace dj::ui
