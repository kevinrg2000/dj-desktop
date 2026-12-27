#include "LiveControls.h"
#include "Text.h"
#include "infrastructure/TrackMemory.h"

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
    }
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
            d.unconfirmedLoop = false;
            d.dirtyMarks = 0;
        }
    }
}
} // namespace dj::app
