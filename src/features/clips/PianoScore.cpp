#include "features/clips/PianoScore.h"

#include "app/ClipStudio.h"
#include "app/Text.h"
#include "features/clips/ClipTimeline.h"

#include <algorithm>

namespace dj::ui
{
namespace
{
auto visibleInBar(const clips::Part &part, int lane, int start) -> bool
{
    return part.lane == lane && part.start < start + clips::kBar &&
           part.start + part.length > start;
}
} // namespace

auto pianoNoteName(int note) -> juce::String
{
    constexpr std::array names{"Do",  "Do♯", "Re",   "Re♯", "Mi",  "Fa",
                               "Fa♯", "Sol", "Sol♯", "La",  "La♯", "Si"};
    if (!clips::validNote(note))
        return {};
    return tr(names[static_cast<std::size_t>(note % 12)]) + juce::String(note / 12 - 1);
}

PianoScore::PianoScore(app::ClipStudio &model) : studio(model)
{
    setComponentID("clips-piano-score");
    setTitle(tr("Rejilla del piano"));
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
}

void PianoScore::open(int lane, int oneBasedBar, int position, std::optional<clips::Part> part)
{
    cancel();
    pending.reset();
    currentLane = lane;
    const auto start = (oneBasedBar - 1) * clips::kBar;
    tick = std::clamp(position, start, std::min(end() - 1, start + clips::kBar - 1));
    selection = part && visibleInBar(*part, lane, start) ? part : std::nullopt;
    lastReference = reference();
    note = selection ? pitch(*selection) : lastReference;
    updateRows();
    update(true, true);
}

void PianoScore::refresh()
{
    if (gesture && (gesture->version != studio.version() || !editable()))
        cancel();
    const auto root = reference();
    const bool referenceChanged = lastReference != root;
    bool reveal = referenceChanged;
    lastReference = root;
    if (pending && !studio.busy())
    {
        if (find(pending) >= 0)
        {
            selection = pending;
            tick = pending->start;
            note = pitch(*pending);
            reveal = true;
        }
        pending.reset();
    }
    if (find(selection) < 0)
        selection.reset();
    if (selection)
        note = pitch(*selection);
    else if (referenceChanged)
        note = root;
    tick = std::clamp(tick, 0, end() - 1);
    updateRows();
    update(reveal, referenceChanged);
}

void PianoScore::setTake(int index)
{
    if (take == index)
        return;
    cancel();
    take = index;
    lastReference = reference();
    if (!selection)
        note = lastReference;
    updateRows();
    update(true, true);
}

void PianoScore::setBar(int oneBased)
{
    cancel();
    tick = std::clamp(oneBased - 1, 0, studio.project().bars - 1) * clips::kBar;
    if (selection && !visibleInBar(*selection, currentLane, tick))
        selection.reset();
    update(true);
}

void PianoScore::centre()
{
    cancel();
    selection.reset();
    note = reference();
    update(true, true);
}

void PianoScore::updateRows()
{
    const auto root = reference();
    auto minimum = std::max(0, root - clips::kOctave);
    auto maximum = std::min(clips::kMaxNote, root + clips::kOctave);
    for (const auto &part : studio.project().parts)
        if (part.lane == currentLane)
        {
            minimum = std::min(minimum, pitch(part));
            maximum = std::max(maximum, pitch(part));
        }
    high = maximum;
    low = minimum;
    note = std::clamp(note, low, high);
    setSize(getWidth(), (high - low + 1) * kRowHeight);
}

void PianoScore::update(bool reveal, bool centred)
{
    const auto part = selected();
    const auto state = !part                     ? tr("Sin selección")
                       : studio.wave(part->clip) ? tr("Nota seleccionada")
                                                 : tr("Nota seleccionada sin audio disponible");
    const auto description = tr("Carril ") + juce::String(currentLane + 1) + tr(" · ") + state +
                             tr(" · ") + readout() +
                             tr(". Intro para colocar o seleccionar. Flechas para "
                                "mover. Mayús y flechas para cambiar duración.");
    setDescription(description);
    if (reveal && revealRow)
        revealRow(high - note, centred);
    if (onChange)
        onChange();
    repaint();
}

auto PianoScore::find(const std::optional<clips::Part> &part) const -> int
{
    if (!part)
        return -1;
    const auto &list = studio.project().parts;
    const auto found = std::ranges::find(list, *part);
    return found == list.end() ? -1 : static_cast<int>(found - list.begin());
}

auto PianoScore::selected() const -> std::optional<clips::Part>
{
    return find(selection) >= 0 ? selection : std::nullopt;
}

void PianoScore::select(int index)
{
    selection = studio.project().parts[static_cast<std::size_t>(index)];
    note = pitch(*selection);
    update();
}

auto PianoScore::editable() const -> bool { return studio.ready() && !studio.busy(); }

auto PianoScore::end() const -> int { return studio.project().bars * clips::kBar; }

auto PianoScore::pitch(const clips::Part &part) const -> int
{
    return studio.project().clips[static_cast<std::size_t>(part.clip)].rootNote + part.semitones;
}

auto PianoScore::reference() const -> int
{
    return juce::isPositiveAndBelow(take, static_cast<int>(studio.project().clips.size()))
               ? studio.project().clips[static_cast<std::size_t>(take)].rootNote
               : 60;
}

auto PianoScore::cursorPart(int position, int row) const -> int
{
    const auto &parts = studio.project().parts;
    const auto found =
        std::ranges::find_if(parts,
                             [&](const clips::Part &part)
                             {
                                 return part.lane == currentLane && part.start <= position &&
                                        position < part.start + part.length && pitch(part) == row;
                             });
    return found == parts.end() ? -1 : static_cast<int>(found - parts.begin());
}

auto PianoScore::durationLimit() const -> int
{
    const auto part = selected();
    if (!part)
        return 0;
    const auto &source = studio.project().clips[static_cast<std::size_t>(part->clip)];
    auto stop = end();
    for (const auto &next : studio.project().parts)
        if (next.lane == part->lane && next.start > part->start)
            stop = std::min(stop, next.start);
    return std::min(stop - part->start, source.ticks() - part->offset);
}

auto PianoScore::partCaption(const clips::Part &part) const -> juce::String
{
    const auto &source = studio.project().clips[static_cast<std::size_t>(part.clip)];
    const auto shift = (part.semitones > 0 ? "+" : "") + juce::String(part.semitones);
    return pianoNoteName(pitch(part)) + " · " + clipPosition(part.start) + " · " +
           juce::String(part.length) + (part.length == 1 ? tr(" paso") : tr(" pasos")) + " · " +
           shift + tr(" st · ") + clipText(source.name);
}

auto PianoScore::readout() const -> juce::String
{
    if (const auto part = selected())
        return partCaption(*part);
    return pianoNoteName(note) + " · " + clipPosition(tick);
}

void PianoScore::refreshPlayhead() { movePlayhead(studio.previewTick()); }

void PianoScore::movePlayhead(int next)
{
    if (playhead == next)
        return;
    playhead = next;
    repaint();
}
} // namespace dj::ui
