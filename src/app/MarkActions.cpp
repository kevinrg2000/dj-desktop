#include "LiveControls.h"
#include "Text.h"
#include "infrastructure/MediaInfo.h"

#include <algorithm>
#include <cmath>

namespace dj::app
{
auto transitionTime(double seconds) -> juce::String
{
    const auto cents = static_cast<juce::int64>(
        std::round((std::isfinite(seconds) ? std::clamp(seconds, 0., 36000.) : 0.) * 100.));
    return juce::String(cents / 6000).paddedLeft('0', 2) + ":" +
           juce::String(cents / 100 % 60).paddedLeft('0', 2) + "," +
           juce::String(cents % 100).paddedLeft('0', 2);
}

auto DeckControls::importedCue(std::size_t slot) const -> const library::FileCue *
{
    if (slot >= marks.size() || !marks[slot] || !(importedCues & (1U << slot)) || !markSource ||
        !markSource->fileTags)
        return nullptr;
    const auto &cue = markSource->fileTags->cues[slot];
    return cue ? &*cue : nullptr;
}

auto Session::trackMemory() -> io::MarkQueue &
{
    if (!memory)
    {
        const auto path = memoryFile == juce::File{} ? std::string(":memory:")
                                                     : memoryFile.getFullPathName().toStdString();
        memory = std::make_unique<io::MarkQueue>(std::u8string(path.begin(), path.end()));
    }
    return *memory;
}

void LiveControls::restoreMarks(Deck id, const TrackInfo &info, double duration)
{
    auto &d = state(id);
    if (!info.source || info.source->identity.empty())
        return;
    d.markSource = info.source;
    const auto &other = state(id == Deck::a ? Deck::b : Deck::a);
    const auto mirrored = other.markSource && library::sameSource(*info.source, *other.markSource);
    d.namedLoopRequest = mirrored ? other.namedLoopRequest : 0;
    d.transitionRequest = mirrored ? other.transitionRequest : 0;
    d.markDuration = duration;
    try
    {
        d.markRequest = session.trackMemory().submit(info.source, duration);
        if (!d.markRequest)
            inform(tr("Cola de marcas llena. Vuelve a cargar la pista."));
    }
    catch (const std::exception &)
    {
        inform(tr("No se pudieron leer las marcas. Los cambios serán temporales."));
    }
}

void LiveControls::saveMarks(Deck id, std::size_t field)
{
    auto &d = state(id);
    if (field == io::TrackMarks::kCueCount)
        d.unconfirmedLoop = true;
    else
        d.importedCues &= ~(1U << field);
    if (!d.markSource)
        return inform(tr("Marcas temporales. Esta pista no tiene almacenamiento disponible."));
    d.dirtyMarks |= 1U << field;
    try
    {
        d.markRequest = session.trackMemory().submit(
            d.markSource, d.markDuration,
            {.cues = d.marks, .loop = d.savedLoop, .importedCues = d.importedCues}, d.dirtyMarks);
        if (!d.markRequest)
            inform(tr("Cola llena. Las marcas nuevas son temporales."));
    }
    catch (const std::exception &)
    {
        d.markRequest = 0;
        inform(tr("No se guardaron las marcas. Revisa espacio y permisos."));
    }
    auto &other = state(id == Deck::a ? Deck::b : Deck::a);
    if (other.markSource && library::sameSource(*d.markSource, *other.markSource))
    {
        other.marks = d.marks;
        other.importedCues = d.importedCues;
        other.savedLoop = d.savedLoop;
        other.unconfirmedLoop = d.unconfirmedLoop;
        other.dirtyMarks = d.dirtyMarks;
        other.markRequest = d.markRequest;
        other.marksReady = d.marksReady;
    }
}

auto LiveControls::namedLoopTrack(Deck id, std::uint64_t generation) const -> bool
{
    const auto &d = decks[static_cast<std::size_t>(id)];
    return generation != 0 && d.generation == generation &&
           generation == session.loadGeneration(id) && d.trackReady;
}

auto LiveControls::currentNamedLoop(Deck id, std::uint64_t generation) const
    -> std::optional<audio::LoopBounds>
{
    const auto &d = decks[static_cast<std::size_t>(id)];
    const auto deck = transport(id);
    if (!namedLoopTrack(id, generation) || !d.markSource || !deck.confirmedLoop || deck.rollSlot ||
        deck.commandPending || deck.loadGeneration != generation || !d.sound.loop ||
        std::abs(d.sound.loopStart - deck.confirmedLoop->start) > 1.e-8 ||
        std::abs(d.sound.loopEnd - deck.confirmedLoop->end) > 1.e-8)
        return {};
    return deck.confirmedLoop;
}

namespace
{
auto validName(const std::string &name) -> bool
{
    return !name.empty() && name.size() <= 120 &&
           name.find_first_not_of(' ') != std::string::npos &&
           std::ranges::none_of(name,
                                [](unsigned char value) { return value < 32 || value == 127; });
}
} // namespace

auto LiveControls::editNamedLoop(Deck id, std::uint64_t generation, const NamedLoopEdit &edit)
    -> bool
{
    auto &d = state(id);
    const auto mask = io::TrackMarks::namedLoopBit(edit.slot);
    if (!mask || !namedLoopTrack(id, generation) || !d.markSource || !d.marksReady ||
        d.namedLoopRequest || d.namedLoops[edit.slot] != edit.previous)
        return false;
    if (edit.replacement && !validName(edit.replacement->name))
    {
        d.namedLoopError = tr("Usa un nombre de hasta 120 bytes, sin saltos de línea.");
        return false;
    }
    const auto current = library::inspect(d.markSource->path, false);
    if (current.status != library::Status::available ||
        !library::sameSource(current, *d.markSource))
    {
        d.namedLoopError = tr("El archivo cambió o no está disponible. Vuelve a cargarlo.");
        return false;
    }

    io::TrackMarks edits;
    edits.named[edit.slot] = edit.replacement;
    try
    {
        d.namedLoopRequest =
            session.trackMemory().submit(d.markSource, d.markDuration, std::move(edits), mask);
    }
    catch (const std::exception &)
    {
        d.namedLoopRequest = 0;
    }
    if (!d.namedLoopRequest)
    {
        d.namedLoopError = tr("No se guardó el cambio. Revisa el espacio y vuelve a intentarlo.");
        return false;
    }
    d.namedLoopError.clear();
    auto &other = state(id == Deck::a ? Deck::b : Deck::a);
    if (other.markSource && library::sameSource(*d.markSource, *other.markSource))
    {
        other.namedLoopRequest = d.namedLoopRequest;
        other.namedLoopError.clear();
    }
    return true;
}

namespace
{
auto transitionMessage(TransitionMark mark, audio::Deck id, std::optional<double> position)
    -> juce::String
{
    const auto label = mark == TransitionMark::entry ? tr("Entrada") : tr("Salida");
    const auto name = label + (id == audio::Deck::a ? " A" : " B");
    return position ? name + tr(" guardada · ") + transitionTime(*position)
                    : name + tr(" eliminada");
}

auto transitionsChanged() -> juce::String
{
    return tr("No se guardó la marca. Vuelve a abrir el menú para reintentar.");
}
} // namespace

auto LiveControls::editTransitionMark(Deck id, std::uint64_t generation, const TransitionEdit &edit)
    -> bool
{
    auto &d = state(id);
    if (!namedLoopTrack(id, generation) || !d.markSource || !d.marksReady || d.transitionRequest ||
        edit.previousEntry != d.entry || edit.previousExit != d.exit)
        return false;
    if (edit.position &&
        (!std::isfinite(*edit.position) || *edit.position < 0. || *edit.position > d.markDuration))
        return false;

    io::TrackMarks updated;
    updated.entry = edit.mark == TransitionMark::entry ? edit.position : d.entry;
    updated.exit = edit.mark == TransitionMark::exit ? edit.position : d.exit;
    if (updated.entry && updated.exit && *updated.entry >= *updated.exit)
        return false;
    const auto current = library::inspect(d.markSource->path, false);
    if (current.status != library::Status::available ||
        !library::sameSource(current, *d.markSource))
    {
        inform(tr("El archivo cambió o no está disponible. Vuelve a cargarlo."));
        return false;
    }

    try
    {
        d.transitionRequest = session.trackMemory().submit(
            d.markSource, d.markDuration, std::move(updated), io::TrackMarks::kTransitionMask);
    }
    catch (const std::exception &)
    {
        d.transitionRequest = 0;
    }
    if (!d.transitionRequest)
    {
        inform(transitionsChanged());
        return false;
    }
    d.transitionNotice = transitionMessage(edit.mark, id, edit.position);
    auto &other = state(id == Deck::a ? Deck::b : Deck::a);
    if (other.markSource && library::sameSource(*d.markSource, *other.markSource))
        other.transitionRequest = d.transitionRequest;
    return true;
}

void LiveControls::applyTransitionResult(Deck id, const io::MarkQueue::Result &result)
{
    auto &d = state(id);
    if (d.transitionRequest != result.ticket)
        return;
    d.transitionRequest = 0;
    if (result.success)
    {
        d.entry = result.marks.entry;
        d.exit = result.marks.exit;
    }
    if (namedLoopTrack(id, d.generation) && d.transitionNotice.isNotEmpty())
        inform(result.success ? d.transitionNotice : transitionsChanged());
    d.transitionNotice.clear();
}

void LiveControls::pollMarks()
{
    auto *queue = session.pendingMarks();
    if (!queue)
        return;
    while (const auto result = queue->poll())
    {
        const auto transition = std::ranges::any_of(
            decks, [&result](const auto &d) { return d.transitionRequest == result->ticket; });
        if (!result->success && !transition)
            inform(tr("No se pudo acceder a las marcas. Revisa espacio y permisos."));
        for (std::size_t index = 0; index < decks.size(); ++index)
        {
            auto &d = decks[index];
            applyTransitionResult(static_cast<Deck>(index), *result);
            if (d.namedLoopRequest == result->ticket)
            {
                d.namedLoopRequest = 0;
                if (result->success)
                    d.namedLoops = result->marks.named;
                else
                    d.namedLoopError = tr("No se guardó el cambio. Revisa espacio y permisos.");
            }
            if (d.markRequest != result->ticket)
                continue;
            d.markRequest = 0;
            if (!result->success)
                continue;
            for (std::size_t i = 0; i < d.marks.size(); ++i)
                if ((d.dirtyMarks & (1U << i)) && d.marks[i] && d.marks[i] != result->marks.cues[i])
                    inform(tr("Hot Cue existente recuperado. Pulsa de nuevo para ir a la marca."));
            d.marks = result->marks.cues;
            d.importedCues = result->marks.importedCues;
            d.savedLoop = result->marks.loop;
            d.namedLoops = result->marks.named;
            d.entry = result->marks.entry;
            d.exit = result->marks.exit;
            d.marksReady = true;
            d.unconfirmedLoop = false;
            d.dirtyMarks = 0;
        }
    }
}
} // namespace dj::app
