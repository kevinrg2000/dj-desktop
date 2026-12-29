#include "ClipJobs.h"
#include "GridStudio.h"
#include "Text.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace dj::app
{
// The first four marks include the next downbeat. Keep both end points
// on the same grid, including the last frame boundary at exact EOF.
auto GridEdit::nextBars(double cursor, int bars) const -> std::optional<grid::FrameWindow>
{
    if (!applied.firstFrame || bars < 1 || bars > clips::kMaxBars ||
        frames == std::numeric_limits<std::int64_t>::max())
        return {};
    if (!std::isfinite(cursor) || cursor < 0. || cursor >= static_cast<double>(frames))
        return {};
    const auto nearest = std::round(cursor);
    if (std::abs(cursor - nearest) <=
        4 * std::numeric_limits<double>::epsilon() * std::max(1., cursor))
        cursor = nearest;
    std::array<grid::BeatMark, 4 * (clips::kMaxBars + 1)> marks{};
    const auto from = static_cast<std::int64_t>(cursor) + 1;
    const auto count = grid::marksIn(applied, static_cast<int>(rate), {from, frames + 1}, marks);
    const auto span = static_cast<std::size_t>(bars) * 4;
    for (std::size_t i = 0; i < count; ++i)
    {
        if (marks[i].frame < from || marks[i].frame > frames ||
            (i && marks[i].frame <= marks[i - 1].frame))
            return {};
        if (i >= span && marks[i].beatInBar() == 1 && marks[i - span].beatInBar() == 1)
            return grid::FrameWindow{marks[i - span].frame, marks[i].frame};
    }
    return {};
}

namespace
{
auto blocked(const char *message) -> GridTake { return {.reason = tr(message)}; }

auto checkDeck(const GridEdit &edit, const DeckControls &d, const audio::DeckSnapshot &deck)
    -> const char *
{
    if (!edit.available || !d.trackReady || !edit.generation ||
        deck.loadGeneration != edit.generation || d.generation != edit.generation ||
        deck.sourceRate != edit.rate)
        return "Carga una pista";
    if (edit.saving || edit.dirty)
        return "Aplica o descarta la rejilla";
    if (d.tappedTempo || !edit.applied.firstFrame || !std::isfinite(d.tempo) ||
        std::abs(d.tempo * 100. - edit.applied.bpm100) > .5)
        return "Sin 1 confirmado. Usa Manual o corrige la rejilla.";
    if (deck.state != audio::State::playing || !deck.playRequested || d.audition)
        return "Reproduce el deck";
    if (deck.confirmedLoop || deck.rollSlot || d.sound.loop || d.heldRolls)
        return "Desactiva Loop o Roll";
    if (deck.reversing || deck.spinning || d.touch || d.reverseHeld || d.vinylHeld)
        return "Suelta el plato o la reversa";
    if (deck.commandPending || !(deck.stableSpeed > 0.) || !std::isfinite(deck.stableSpeed) ||
        d.bend != 0.F || d.jogBend != 0.F)
        return "Espera un tempo estable";
    return nullptr;
}
} // namespace

void ClipStudio::bindGrid(const GridStudio &grid, const LiveControls &controls)
{
    impl->grid = &grid;
    impl->controls = &controls;
}

auto ClipStudio::gridTake(int source, int bars) const -> GridTake
{
    if (!impl->grid || !impl->controls || source < 0 || source > 1)
        return blocked("Elige el deck A o B");
    if (bars != 1 && bars != 2 && bars != 4 && bars != 8)
        return blocked("Revisa la duración");
    if (project().clips.size() >= clips::kMaxBankSize)
        return blocked("Banco lleno. Crea otro proyecto.");
    const auto route = status();
    const auto snapshot = impl->session.snapshot();
    if (!snapshot.connected || (route.rate != 44100 && route.rate != 48000))
        return blocked("Usa una salida a 44,1 o 48 kHz");
    const auto index = static_cast<std::size_t>(source);
    const auto id = static_cast<audio::Deck>(source);
    const auto &edit = impl->grid->edit(id);
    const auto &deck = snapshot.decks[index];
    const auto &controls = impl->controls->decks[index];
    if (controls.following || controls.followPending)
        return blocked(source == 0 ? "Deja de seguir a B para grabar por rejilla"
                                   : "Deja de seguir a A para grabar por rejilla");
    if (const auto *error = checkDeck(edit, impl->controls->decks[index], deck))
        return blocked(error);
    if (impl->session.loadGeneration(id) != edit.generation)
        return blocked("Espera a que cargue la pista");
    const auto window = edit.nextBars(deck.sourceFrame, bars);
    if (!window)
        return blocked("Falta audio o rejilla. Elige menos compases.");
    const auto seconds =
        static_cast<double>(window->end - window->begin) / (deck.sourceRate * deck.stableSpeed);
    if (seconds > clips::kMaxCaptureSeconds + 1.e-10)
        return blocked("Supera 32 s. Elige menos compases.");
    return {seconds,
            bars * 240. / seconds,
            {},
            {static_cast<audio::CaptureSource>(source), edit.generation, deck.transportRevision,
             route.epoch, static_cast<double>(window->begin), static_cast<double>(window->end)}};
}

void ClipStudio::armGrid(int source, int bars)
{
    if (!ready() || busy())
        return;
    const auto take = gridTake(source, bars);
    if (take.reason.isNotEmpty())
    {
        impl->say(take.reason);
        return;
    }
    auto name =
        (tr("Toma ") + juce::String(static_cast<int>(project().clips.size()) + 1)).toStdString();
    if (!impl->session.armGridCapture(take.request))
    {
        impl->say(tr("No se pudo armar. Espera al siguiente compás y reintenta."));
        return;
    }
    impl->recording = Impl::Recording{source, bars, std::move(name), true};
    impl->cancelling = false;
    impl->say(tr("Rejilla activa. Mantén la pista y el tempo hasta terminar la toma."));
}
} // namespace dj::app
