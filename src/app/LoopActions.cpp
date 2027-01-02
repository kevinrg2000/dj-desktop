#include "LiveControls.h"
#include "Text.h"
#include "infrastructure/MediaInfo.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace dj::app
{
auto DeckControls::performanceGrid() const -> grid::BeatGrid
{
    if (gridTempo || tappedTempo || tempo != detected || !measuredGrid.beatFrames)
        return {std::isfinite(tempo) && tempo >= 30. && tempo <= 300.
                    ? static_cast<int>(std::lround(tempo * 100.))
                    : 0};
    return measuredGrid;
}

namespace
{
constexpr double kShortestLoop = 1. / 32.;

} // namespace

auto DeckControls::loopLengthBeats() const -> double
{
    const auto fixed = (sound.loopEnd - sound.loopStart) * tempo / 60.;
    if (fixedLoopFallback)
        return fixed;
    return grid::beatsBetween(performanceGrid(), sound.loopStart * sourceRate,
                              sound.loopEnd * sourceRate)
        .value_or(fixed);
}

void DeckControls::updateLoopBeats()
{
    if (!sound.loop || !(tempo > 0.))
    {
        clippedPadBeats.reset();
        return;
    }
    const auto beats = loopLengthBeats();
    // Snap arithmetic noise while preserving fractional manual or truncated intervals.
    const auto fraction = std::round(beats * 32.) / 32.;
    const auto actual = std::abs(fraction - beats) < 1.e-8 ? fraction : beats;
    if (loopBeats != actual)
        clippedPadBeats.reset();
    loopBeats = actual;
}

namespace
{
struct LoopLength
{
    double seconds;
    bool fallback{};
};

auto automaticLength(const DeckControls &d, double anchor, double beats, bool backwards)
    -> LoopLength
{
    const auto frame = anchor * d.sourceRate;
    const auto timing = d.performanceGrid();
    const auto target = grid::shiftByBeats(timing, frame, backwards ? -beats : beats);
    if (target && d.sourceRate > 0.)
        return {std::abs(*target - frame) / d.sourceRate};
    // A nominal endpoint can still fall inside a slower measured section.
    return {60. * beats / d.tempo, timing.beatFrames != nullptr};
}

auto setLoopInterval(DeckControls &d, const audio::DeckSnapshot &t, std::optional<double> padBeats,
                     bool resize, double factor) -> bool
{
    auto &s = d.sound;
    const auto anchor = resize ? s.loopStart : t.positionSeconds;
    const bool backwards = !resize && d.reversing(t);
    const bool manual = resize && !padBeats && d.manualInterval;
    const auto requested = padBeats.value_or(d.loopBeats * (resize ? factor : 1.));
    const auto interval =
        manual ? LoopLength{(s.loopEnd - anchor) * factor}
               : automaticLength(d, anchor, std::clamp(requested, kShortestLoop, 64.), backwards);
    const auto length = interval.seconds;
    const auto start = backwards ? std::max(0., anchor - length) : anchor;
    const auto end = backwards ? anchor : std::min(t.durationSeconds, anchor + length);
    const bool truncated = backwards ? anchor < length : anchor + length > t.durationSeconds;
    const bool automatic = padBeats || !resize || !d.manualInterval;
    const bool tooShort =
        automatic && d.tempo > 0. && length <= .01 ? truncated : end <= start + .01;
    // At EOF different pad lengths can produce identical bounds. Transfer
    // ownership so the selected pad lights up and a second press exits.
    if (tooShort || (resize && !padBeats && end == s.loopEnd))
        return false;
    d.fixedLoopFallback = interval.fallback;
    s.loopStart = start;
    s.loopEnd = end;
    return true;
}
} // namespace

void LiveControls::recallHotCue(Deck id, double seconds, double duration)
{
    auto &d = state(id);
    auto &sound = d.sound;
    if (!sound.loop)
        return session.seek(id, seconds);

    std::optional<audio::LoopBounds> loop;
    bool fallback = false;
    if (!exitLoopOnHotCue)
    {
        const auto original = sound.loopEnd - sound.loopStart;
        const auto length = d.manualInterval || d.tempo <= 0.
                                ? LoopLength{original}
                                : automaticLength(d, seconds, d.loopBeats, false);
        const auto end = seconds + length.seconds;
        const auto tolerance = 8. * std::numeric_limits<double>::epsilon() * duration;
        if (!std::isfinite(end) || end <= seconds || end - duration > tolerance)
            return inform(tr("El loop no cabe desde el Hot Cue. Acórtalo o usa Salir."));
        loop = audio::LoopBounds{seconds, std::min(end, duration)};
        fallback = length.fallback;
    }
    if (!session.recallHotCue(id, d.generation, seconds, loop))
        return inform(tr("No se pudo saltar. Vuelve a intentarlo."));
    sound.loop = loop.has_value();
    if (loop)
    {
        sound.loopStart = loop->start;
        sound.loopEnd = loop->end;
        d.fixedLoopFallback = fallback;
        if (d.manualInterval && d.tempo > 0.)
            d.updateLoopBeats();
    }
    else
        d.clippedPadBeats.reset();
}

void LiveControls::manualLoop(Deck id, const String &name, double position)
{
    auto &s = state(id).sound;
    if (name == "half")
    {
        s.loopStart = position;
        s.loopEnd = 0;
        s.loop = false;
    }
    else if (name == "double")
    {
        if (position <= s.loopStart + .01)
            return inform(tr("Marca la salida del loop después de la entrada."));
        state(id).manualInterval = true;
        state(id).fixedLoopFallback = false;
        s.loopEnd = position;
        s.loop = true;
    }
    else if (s.loopEnd > s.loopStart)
        s.loop = true;
}

auto LiveControls::activateNamedLoop(Deck id, std::uint64_t generation, std::size_t slot,
                                     const io::NamedLoop &expected) -> juce::String
{
    auto &d = state(id);
    const auto track = transport(id);
    if (!namedLoopTrack(id, generation) || !d.markSource || !d.marksReady || d.namedLoopRequest ||
        slot >= d.namedLoops.size() || d.namedLoops[slot] != expected ||
        !tempoDeckReady(id, session.snapshot()) || !session.canSave(id))
        return tr("La pista o el loop cambió, o hay una orden pendiente.");
    const auto current = library::inspect(d.markSource->path, false);
    if (current.status != library::Status::available ||
        !library::sameSource(current, *d.markSource))
        return tr("El archivo cambió o no está disponible. Vuelve a cargarlo.");
    if (track.spinning || d.touch || d.audition || track.rollSlot || d.heldRolls)
        return tr("Suelta Scratch, Cue y Roll antes de activar un loop guardado.");
    d.fixedLoopFallback = false;
    d.manualInterval = true;
    d.clippedPadBeats.reset();
    d.sound.loopStart = expected.start;
    d.sound.loopEnd = expected.end;
    d.sound.loop = true;
    apply(id);
    if (!d.sound.loop)
        return tr("No se pudo activar ese intervalo.");
    session.returnToLoop(id);
    return {};
}

void LiveControls::loop(Deck id, const String &name, std::optional<double> padBeats)
{
    auto &d = state(id);
    auto &s = d.sound;
    const auto t = transport(id);
    if (!tempoDeckReady(id, session.snapshot()) || t.durationSeconds <= 0)
        return;
    const auto factor = name == "half" ? .5 : 2.;
    if (padBeats && d.tempo <= 0)
        return inform(tr("Usa Tap BPM antes de activar un loop automático."));
    const auto recall = d.shift && !padBeats && name == "loop";
    if (recall)
    {
        if (!d.savedLoop)
            return inform(tr("Esta pista todavía no tiene un loop guardado."));
        d.fixedLoopFallback = false;
        s.loopStart = d.savedLoop->first;
        s.loopEnd = d.savedLoop->second;
        s.loop = true;
        d.manualInterval = true;
    }
    else if (d.shift && !padBeats)
        manualLoop(id, name, t.positionSeconds);
    else if (name == "loop" && s.loop && (!padBeats || *padBeats == d.loopPadBeats()))
        s.loop = false;
    else if (!s.loop && name != "loop")
    {
        d.loopBeats = std::clamp(d.loopBeats * factor, kShortestLoop, 64.);
        return;
    }
    else
    {
        const bool resize = s.loop;
        if (!resize && d.tempo <= 0)
            return inform(tr("Usa Tap BPM antes de activar un loop automático."));
        if (!setLoopInterval(d, t, padBeats, resize, factor))
            return inform(tr("Límite del loop o fin de la pista."));
        if (!resize || padBeats)
            d.manualInterval = false;
        s.loop = true;
    }
    d.clippedPadBeats.reset();
    apply(id);
    if (!s.loop)
        return;
    if (padBeats && d.loopBeats != *padBeats)
        d.clippedPadBeats = padBeats;
    if (recall || t.positionSeconds < s.loopStart || t.positionSeconds >= s.loopEnd)
        session.returnToLoop(id);
    if (!recall && d.savedLoop != std::pair{s.loopStart, s.loopEnd})
    {
        d.savedLoop.emplace(s.loopStart, s.loopEnd);
        saveMarks(id, d.marks.size());
    }
}
} // namespace dj::app
