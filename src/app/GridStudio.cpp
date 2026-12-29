#include "app/GridStudio.h"

#include "app/Library.h"
#include "app/Text.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace dj::app
{
namespace
{
auto valid(int n) -> bool { return n >= grid::kMinBpm100 && n <= grid::kMaxBpm100; }

auto atFrame(double seconds, unsigned rate) -> std::int64_t
{
    if (!std::isfinite(seconds) || seconds < 0 || seconds * rate > audio::kMaxTrackFrames + 1)
        return -1;
    return std::llround(seconds * rate);
}
} // namespace

GridStudio::GridStudio(Session &owner, LiveControls &controls, library::Library &library,
                       LiveControls::TapClock clock)
    : session(owner), live(controls), catalog(library), tapClock(std::move(clock))
{
}

void GridStudio::update(const ViewState &view)
{
    for (std::size_t i = 0; i < slots.size(); ++i)
    {
        auto &entry = slots[i];
        auto &v = entry.view;
        const auto &info = view.tracks[i];
        const auto &control = live.decks[i];
        if (v.generation != info.generation)
            entry = {};
        v.available = control.trackReady && info.frames && info.frames <= audio::kMaxTrackFrames &&
                      (info.sampleRate == 44100 || info.sampleRate == 48000);
        if (!v.available)
            continue;
        if (!v.generation)
        {
            v.generation = info.generation;
            v.name = info.name;
            v.rate = static_cast<unsigned>(info.sampleRate);
            v.frames = static_cast<std::int64_t>(info.frames);
            v.mono = info.channels == 1;
        }
        if (v.waveform != info.waveform)
        {
            v.waveform = info.waveform;
            v.detectedBpm100 = control.detected >= 30 && control.detected <= 300
                                   ? static_cast<int>(std::lround(control.detected * 100))
                                   : 0;
            if (!v.corrected)
            {
                if (v.applied != v.estimated())
                    session.invalidateCaptureGrid(static_cast<Deck>(i));
                v.applied = v.estimated();
                if (!v.dirty)
                    v.draft = v.applied;
            }
        }
        v.position = atFrame(view.engine.decks[i].positionSeconds, v.rate);
        if (info.source)
            sync(i, info);
    }
}

void GridStudio::accept(Deck id, std::optional<grid::BeatGrid> value)
{
    auto &v = slots[static_cast<std::size_t>(id)].view;
    const auto applied = value.value_or(v.estimated());
    if (applied != v.applied)
        session.invalidateCaptureGrid(id);
    v.applied = applied;
    v.corrected = value.has_value();
    v.temporary = false;
    if (!v.dirty)
    {
        v.draft = v.applied;
        v.resetting = false;
    }
    else
    {
        v.dirty = v.draft != v.applied || (v.resetting && v.corrected);
        v.notice = tr("Cambió la rejilla guardada. Revisa tu borrador.");
    }
    // A measured beat cannot serve as the origin of a constant-rate sync clock.
    auto frame = v.applied.beatFrames ? std::nullopt : v.applied.firstFrame;
    if (!frame && v.waveform && v.waveform->beatFrames.empty())
        frame = v.waveform->pulseAtTempo(v.applied.bpm100);
    live.gridTempo(id, value ? std::optional{value->bpm100 / 100.0} : std::nullopt,
                   frame && v.rate ? std::optional{static_cast<double>(*frame) / v.rate}
                                   : std::nullopt);
}

void GridStudio::sync(std::size_t index, const TrackInfo &info)
{
    auto &entry = slots[index];
    auto &v = entry.view;
    const auto &match = catalog.match(index);
    const auto &receipt = catalog.receipts[index];
    if (catalog.identifying)
    {
        v.available = false;
        return;
    }
    const bool completed = v.saving && receipt.request == entry.request;
    if (v.saving && (completed || !catalog.ready))
    {
        v.saving = false;
        const bool saved = catalog.ready && receipt.saved;
        v.dirty = !saved;
        v.notice = saved ? tr("Rejilla guardada en la biblioteca.")
                         : tr("No se guardó. Revisa el archivo y el espacio, y reintenta.");
    }
    // A failed catalog cannot demote a pending library edit to an in-memory success.
    if (!catalog.ready && !entry.source)
        return;
    const bool same = match && match->path == info.source->path &&
                      library::sameSource(*match, *info.source) && match->rate == info.sampleRate;
    entry.blocked =
        !catalog.ready || (match && (!same || match->status != library::Status::available)) ||
        (entry.source &&
         (!match || match->id != entry.source->id || match->revision != entry.source->revision));
    if (entry.blocked)
    {
        v.notice = tr("Biblioteca o archivo modificado. Revisa la pista y vuelve a cargarla.");
        return;
    }
    if (!match)
        return;
    v.catalogued = true;
    if (!completed && entry.source && entry.source->grid == match->grid)
        return;
    if (match->grid && match->grid->firstFrame.value_or(0) >= v.frames)
    {
        entry.blocked = true;
        v.notice = tr("La marca está fuera de la pista. Vuelve a importar el archivo.");
        return;
    }
    const bool justAdded = !entry.source;
    const bool changed = justAdded ? match->grid.has_value() : entry.source->grid != match->grid;
    entry.source = match;
    // Import can promote two different live corrections at once. A save on the
    // other deck changes the next compare-and-set, not this unsaved performance.
    if ((justAdded || v.temporary) && v.corrected && match->grid != v.applied &&
        !(completed && receipt.saved))
    {
        v.temporary = true;
        if (changed && !completed)
            v.notice = tr("Cambió la rejilla guardada. Se conserva el ajuste temporal.");
        return;
    }
    if (changed || (completed && receipt.saved))
        accept(static_cast<Deck>(index), match->grid);
}

auto GridStudio::editable() -> bool
{
    const auto &v = current();
    return v.available && !v.saving && v.generation == session.loadGeneration(selected) &&
           session.snapshot().decks[static_cast<std::size_t>(selected)].loadGeneration ==
               v.generation;
}

void GridStudio::preview(grid::BeatGrid next)
{
    auto &v = slot().view;
    v.taps = 0;
    v.draft = next;
    v.resetting = next == v.estimated();
    v.dirty = next != v.applied || (v.corrected && v.resetting);
    v.notice.clear();
}

void GridStudio::setBpm(int bpm)
{
    if (editable() && valid(bpm))
    {
        const auto &draft = current().draft;
        preview({bpm, draft.beatFrames ? std::nullopt : draft.firstFrame});
    }
}

void GridStudio::mark()
{
    if (!editable() || !valid(current().draft.bpm100))
        return;
    auto &v = slot().view;
    const auto state = session.snapshot().decks[static_cast<std::size_t>(selected)];
    const auto frame = atFrame(state.positionSeconds, v.rate);
    if (state.commandPending || frame < 0 || frame >= v.frames)
    {
        v.notice = tr("Espera a que se confirme la posición o retrocede desde el final.");
        return;
    }
    preview({v.draft.bpm100, frame});
    v.notice = tr("Primer tiempo marcado en la posición actual.");
}

void GridStudio::clearMark()
{
    if (editable())
        preview({current().draft.bpm100});
}

void GridStudio::nudge(int milliseconds)
{
    const auto &v = current();
    if (!editable() || !v.draft.firstFrame)
        return;
    const auto frame = *v.draft.firstFrame + std::llround(milliseconds * 0.001 * v.rate);
    if (frame >= 0 && frame < v.frames)
        preview({v.draft.bpm100, frame});
}

void GridStudio::tap()
{
    if (!editable())
        return;
    auto &v = slot().view;
    auto &times = slot().tapTimes;
    const double now = tapClock();
    if (v.taps)
    {
        const double delta = now - times[static_cast<std::size_t>(v.taps - 1)];
        if (delta < 200 || delta > 2000)
            v.taps = 0;
    }
    if (v.taps == static_cast<int>(times.size()))
    {
        std::shift_left(times.begin(), times.end(), 1);
        --v.taps;
    }
    times[static_cast<std::size_t>(v.taps++)] = now;
    if (v.taps < 4)
    {
        v.notice = tr("Tap · ") + juce::String(v.taps) + "/4";
        return;
    }
    const int count = v.taps;
    setBpm(static_cast<int>(std::lround(6000000.0 * (count - 1) / (now - times.front()))));
    v.taps = count;
    v.notice = tr("Tempo de Tap en vista previa.");
}

void GridStudio::seek(std::int64_t frame)
{
    if (editable() && frame >= 0 && frame <= current().frames)
        session.seek(selected, static_cast<double>(frame) / current().rate);
}

void GridStudio::discard()
{
    if (!editable())
        return;
    auto &v = slot().view;
    preview(v.applied);
    v.dirty = v.resetting = false;
    v.notice = tr("Borrador descartado.");
}

void GridStudio::reset()
{
    if (editable())
    {
        preview(current().estimated());
        slot().view.notice = tr("Análisis original en vista previa. Aplica o descarta el cambio.");
    }
}

void GridStudio::apply()
{
    auto &entry = slot();
    auto &v = entry.view;
    if (!editable() || (!v.dirty && !v.temporary) || (!v.resetting && !valid(v.draft.bpm100)))
        return;
    if (entry.blocked)
    {
        v.notice = tr("Revisa la biblioteca y vuelve a cargar la pista.");
        return;
    }
    const auto value = v.resetting ? std::nullopt : std::optional{v.draft};
    if (!entry.source)
    {
        v.dirty = false;
        accept(selected, value);
        v.notice = tr("Aplicado solo hasta sustituir esta pista.");
        return;
    }
    entry.request = catalog.saveGrid(static_cast<std::size_t>(selected), *entry.source, value);
    v.saving = entry.request != 0;
    if (v.saving && v.draft != v.applied)
        session.invalidateCaptureGrid(selected);
    v.notice = v.saving ? tr("Guardando…") : tr("Biblioteca ocupada. Vuelve a intentarlo.");
}
} // namespace dj::app
