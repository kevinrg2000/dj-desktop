#include "LiveControls.h"
#include "Text.h"
#include "infrastructure/MediaInfo.h"

#include <algorithm>
#include <cmath>

namespace dj::app
{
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
    d.namedLoopRequest = other.markSource && library::sameSource(*info.source, *other.markSource)
                             ? other.namedLoopRequest
                             : 0;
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
    if (!d.markSource)
        return inform(tr("Marcas temporales. Esta pista no tiene almacenamiento disponible."));
    d.dirtyMarks |= 1U << field;
    try
    {
        d.markRequest = session.trackMemory().submit(d.markSource, d.markDuration,
                                                     {d.marks, d.savedLoop}, d.dirtyMarks);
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

void LiveControls::pollMarks()
{
    auto *queue = session.pendingMarks();
    if (!queue)
        return;
    while (const auto result = queue->poll())
    {
        if (!result->success)
            inform(tr("No se pudo acceder a las marcas. Revisa espacio y permisos."));
        for (auto &d : decks)
        {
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
            d.savedLoop = result->marks.loop;
            d.namedLoops = result->marks.named;
            d.marksReady = true;
            d.unconfirmedLoop = false;
            d.dirtyMarks = 0;
        }
    }
}
} // namespace dj::app
