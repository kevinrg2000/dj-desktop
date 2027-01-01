#include "infrastructure/TrackMemory.h"

#include "domain/FileAnalysis.h"
#include "infrastructure/MediaInfo.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace dj::io
{
namespace
{
namespace sql = library::sql;

constexpr auto kLoopBit = 1U << TrackMarks::kCueCount;
static_assert(TrackMarks::kNamedLoopCount == 4);
static_assert(TrackMarks::kTransitionMask ==
              (TrackMarks::namedLoopBit(TrackMarks::kNamedLoopCount - 1) << 1U));

auto validSource(const library::Track &track, double duration) -> bool
{
    return !track.identity.empty() && track.size >= 0 && std::isfinite(track.rate) &&
           track.rate > 0. && std::isfinite(duration) && duration > 0. &&
           std::isfinite(duration * track.rate);
}

auto inRange(double value, double duration) -> bool
{
    return std::isfinite(value) && value >= 0. && value <= duration;
}

void overlayFileCues(TrackMarks &marks, const library::Track &track, double duration,
                     unsigned suppressedCues)
{
    if (!track.fileTags)
        return;
    static_assert(TrackMarks::kCueCount ==
                  std::tuple_size_v<decltype(library::FileAnalysis::cues)>);
    for (std::size_t slot = 0; slot < marks.cues.size(); ++slot)
    {
        const auto bit = 1U << slot;
        const auto &cue = track.fileTags->cues[slot];
        if (!marks.cues[slot] && !(suppressedCues & bit) && cue && inRange(cue->seconds, duration))
        {
            marks.cues[slot] = cue->seconds;
            marks.importedCues |= bit;
        }
    }
}

auto validTransition(const TrackMarks &marks, double duration) -> bool
{
    return (!marks.entry || inRange(*marks.entry, duration)) &&
           (!marks.exit || inRange(*marks.exit, duration)) &&
           (!marks.entry || !marks.exit || *marks.entry < *marks.exit);
}

auto validNamed(const NamedLoop &loop, double rate, double duration) -> bool
{
    const auto start = loop.start * rate;
    const auto end = loop.end * rate;
    return !loop.name.empty() && loop.name.size() <= 120 &&
           loop.name.find_first_not_of(' ') != std::string::npos &&
           std::ranges::none_of(loop.name, [](unsigned char c) { return c < 32U || c == 127U; }) &&
           inRange(loop.start, duration) && inRange(loop.end, duration) &&
           std::ceil(end) > std::ceil(start) && std::round(end) > std::round(start);
}

auto validMarks(const TrackMarks &marks, double rate, double duration) -> bool
{
    if (!validTransition(marks, duration) ||
        !std::ranges::all_of(marks.cues, [duration](const auto &cue)
                             { return !cue || inRange(*cue, duration); }))
        return false;
    if (marks.loop)
    {
        const auto [start, end] = *marks.loop;
        if (!inRange(start, duration) || !inRange(end, duration) ||
            std::round(end * rate) <= std::round(start * rate))
            return false;
    }
    return std::ranges::all_of(marks.named, [rate, duration](const auto &loop)
                               { return !loop || validNamed(*loop, rate, duration); });
}

void mergeTransition(TrackMarks &marks, const TrackMarks &edits, unsigned dirty)
{
    if (dirty & TrackMarks::kTransitionMask)
    {
        marks.entry = edits.entry;
        marks.exit = edits.exit;
    }
}

void bindSource(sql::Statement &statement, const library::Track &track)
{
    statement.bind(1, track.identity);
    statement.bind(2, track.size);
    statement.bind(3, track.modified);
}

auto hasStoredMarks(sqlite3 *db, const library::Track &track) -> bool
{
    sql::Statement row(db, R"SQL(
        SELECT 1 FROM track_marks WHERE identity=?1 AND size=?2 AND modified=?3
        UNION ALL
        SELECT 1 FROM named_loops WHERE identity=?1 AND size=?2 AND modified=?3
        LIMIT 1
    )SQL");
    bindSource(row, track);
    return row.step();
}

void bindPosition(sql::Statement &statement, int index, std::optional<double> value)
{
    if (value)
        statement.bind(index, *value);
    else
        statement.bind(index, nullptr);
}

auto position(const sql::Statement &statement, int index) -> std::optional<double>
{
    const auto type = sqlite3_column_type(statement.native(), index);
    if (type == SQLITE_NULL)
        return {};
    if (type != SQLITE_FLOAT && type != SQLITE_INTEGER)
        throw std::runtime_error("Una posición guardada no es numérica.");
    return statement.real(index);
}
void readNamed(sqlite3 *db, const library::Track &track, TrackMarks &marks)
{
    sql::Statement rows(db, "SELECT slot,name,start,end FROM named_loops "
                            "WHERE identity=?1 AND size=?2 AND modified=?3");
    bindSource(rows, track);
    while (rows.step())
    {
        const auto slot = rows.integer(0);
        if (slot < 0 || slot >= static_cast<std::int64_t>(marks.named.size()))
            throw std::runtime_error("Una ranura de loop no es válida.");
        marks.named[static_cast<std::size_t>(slot)] =
            NamedLoop{rows.text(1), rows.real(2), rows.real(3)};
    }
}

void writeNamed(sqlite3 *db, const library::Track &track, const TrackMarks &marks)
{
    sql::Statement remove(db,
                          "DELETE FROM named_loops WHERE identity=?1 AND size=?2 AND modified=?3");
    bindSource(remove, track);
    remove.finish();
    sql::Statement row(db, "INSERT INTO named_loops(identity,size,modified,slot,name,start,end) "
                           "VALUES(?1,?2,?3,?4,?5,?6,?7)");
    for (std::size_t slot = 0; slot < marks.named.size(); ++slot)
    {
        if (!marks.named[slot])
            continue;
        const auto &loop = *marks.named[slot];
        bindSource(row, track);
        row.bind(4, static_cast<std::int64_t>(slot));
        row.bind(5, loop.name);
        row.bind(6, loop.start);
        row.bind(7, loop.end);
        row.finish();
        row.reset();
    }
}

void mergeCues(TrackMarks &marks, const TrackMarks &edits, unsigned dirty, unsigned &suppressedCues)
{
    for (std::size_t i = 0; i < marks.cues.size(); ++i)
    {
        const auto bit = 1U << i;
        if (!(dirty & bit))
            continue;
        if (!edits.cues[i])
        {
            marks.cues[i].reset();
            marks.importedCues &= ~bit;
            suppressedCues |= bit;
        }
        // A press before the first read finishes must not overwrite a visible cue.
        else if (!marks.cues[i] && !(edits.importedCues & bit))
            marks.cues[i] = edits.cues[i];
    }
}

void mergeMarks(TrackMarks &marks, TrackMarks edits, unsigned dirty)
{
    if (dirty & kLoopBit)
        marks.loop = edits.loop;
    for (std::size_t i = 0; i < marks.named.size(); ++i)
        if (dirty & TrackMarks::namedLoopBit(i))
            marks.named[i] = std::move(edits.named[i]);
    mergeTransition(marks, edits, dirty);
}
} // namespace

TrackMemory::TrackMemory(const std::filesystem::path &database) : db(openMemory(database)) {}

auto TrackMemory::read(const library::Track &track, double duration) -> TrackMarks
{
    if (!validSource(track, duration))
        return {};
#if defined(__APPLE__)
    if (!hasStoredMarks(db.get(), track))
    {
        const auto legacy = library::media::previousMountKey(track);
        if (legacy && hasStoredMarks(db.get(), *legacy) && !rekey(*legacy, track))
        {
            // A concurrent migration may have supplied this exact destination.
            if (!hasStoredMarks(db.get(), track))
                throw std::runtime_error("No se pudieron recuperar las marcas.");
        }
    }
#endif
    sql::Transaction snapshot(db.get(), false);
    auto marks = readMarks(track, duration);
    overlayFileCues(marks, track, duration, readSuppressedCues(track));
    snapshot.commit();
    return marks;
}

auto TrackMemory::readSuppressedCues(const library::Track &track) -> unsigned
{
    sql::Statement row(db.get(), "SELECT suppressed_cues FROM track_marks "
                                 "WHERE identity=?1 AND size=?2 AND modified=?3");
    bindSource(row, track);
    if (!row.step())
        return 0U;
    const auto mask = row.integer(0);
    if (sqlite3_column_type(row.native(), 0) != SQLITE_INTEGER || mask < 0 ||
        mask > TrackMarks::kCueMask)
        throw std::runtime_error("El filtro de Hot Cues guardado no es válido.");
    return static_cast<unsigned>(mask);
}

auto TrackMemory::readMarks(const library::Track &track, double duration) -> TrackMarks
{
    TrackMarks marks;
    sql::Statement row(db.get(),
                       "SELECT cue0,cue1,cue2,cue3,cue4,cue5,cue6,cue7,loop_start,loop_end,"
                       "transition_entry,transition_exit "
                       "FROM track_marks WHERE identity=?1 AND size=?2 AND modified=?3");
    bindSource(row, track);
    if (row.step())
    {
        for (std::size_t i = 0; i < marks.cues.size(); ++i)
            marks.cues[i] = position(row, static_cast<int>(i));
        constexpr auto kLoopColumn = static_cast<int>(TrackMarks::kCueCount);
        const auto start = position(row, kLoopColumn);
        const auto end = position(row, kLoopColumn + 1);
        if (start.has_value() != end.has_value())
            throw std::runtime_error("Las marcas guardadas no coinciden con la pista.");
        if (start)
            marks.loop.emplace(*start, *end);
        marks.entry = position(row, kLoopColumn + 2);
        marks.exit = position(row, kLoopColumn + 3);
        if (marks.entry && !inRange(*marks.entry, duration))
            marks.entry.reset();
        if (marks.exit && !inRange(*marks.exit, duration))
            marks.exit.reset();
        if (!validTransition(marks, duration))
        {
            marks.entry.reset();
            marks.exit.reset();
        }
    }
    readNamed(db.get(), track, marks);
    if (!validMarks(marks, track.rate, duration))
        throw std::runtime_error("Las marcas guardadas no coinciden con la pista.");
    return marks;
}

void TrackMemory::save(const library::Track &track, double duration, const TrackMarks &marks)
{
    if (!validSource(track, duration) || !validMarks(marks, track.rate, duration))
        throw std::invalid_argument("Comprueba la pista y las posiciones de las marcas.");
    sql::Transaction write(db.get());
    writeMarks(track, marks, readSuppressedCues(track));
    write.commit();
}

auto TrackMemory::rekey(const library::Track &legacy, const library::Track &current) -> bool
{
    if (legacy.path != current.path || legacy.size != current.size ||
        legacy.modified != current.modified || legacy.identity.empty() ||
        current.identity.empty() || legacy.identity == current.identity)
        return false;

    sql::Transaction write(db.get());
    if (!hasStoredMarks(db.get(), legacy))
        return true;
    if (hasStoredMarks(db.get(), current))
        return false;

    for (const auto *query :
         {"UPDATE track_marks SET identity=?4 WHERE identity=?1 AND size=?2 AND modified=?3",
          "UPDATE named_loops SET identity=?4 WHERE identity=?1 AND size=?2 AND modified=?3"})
    {
        sql::Statement update(db.get(), query);
        bindSource(update, legacy);
        update.bind(4, current.identity);
        update.finish();
    }
    write.commit();
    return true;
}

auto TrackMemory::edit(const library::Track &track, double duration, const TrackMarks &edits,
                       unsigned dirty) -> TrackMarks
{
    if (!dirty)
        return read(track, duration);
    if (!validSource(track, duration))
        throw std::invalid_argument("Comprueba la pista y las posiciones de las marcas.");
    sql::Transaction write(db.get());
    auto marks = readMarks(track, duration);
    auto suppressedCues = readSuppressedCues(track);
    overlayFileCues(marks, track, duration, suppressedCues);
    mergeCues(marks, edits, dirty, suppressedCues);
    mergeMarks(marks, edits, dirty);
    if (!validMarks(marks, track.rate, duration))
        throw std::invalid_argument("Comprueba la pista y las posiciones de las marcas.");
    writeMarks(track, marks, suppressedCues);
    write.commit();
    return marks;
}

void TrackMemory::writeMarks(const library::Track &track, const TrackMarks &marks,
                             unsigned suppressedCues)
{
    writeNamed(db.get(), track, marks);
    auto localCues = marks.cues;
    for (std::size_t slot = 0; slot < localCues.size(); ++slot)
        if (marks.importedCues & (1U << slot))
            localCues[slot].reset();
    if (suppressedCues == 0 && !marks.loop && !marks.entry && !marks.exit &&
        std::ranges::none_of(localCues, [](const auto &cue) { return cue.has_value(); }))
    {
        sql::Statement remove(
            db.get(), "DELETE FROM track_marks WHERE identity=?1 AND size=?2 AND modified=?3");
        bindSource(remove, track);
        remove.finish();
        return;
    }

    sql::Statement update(db.get(), R"SQL(
        INSERT INTO track_marks(identity,size,modified,cue0,cue1,cue2,cue3,
                                cue4,cue5,cue6,cue7,loop_start,loop_end,
                                transition_entry,transition_exit,suppressed_cues)
        VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15,?16)
        ON CONFLICT(identity,size,modified) DO UPDATE SET
            cue0=excluded.cue0,cue1=excluded.cue1,cue2=excluded.cue2,cue3=excluded.cue3,
            cue4=excluded.cue4,cue5=excluded.cue5,cue6=excluded.cue6,cue7=excluded.cue7,
            loop_start=excluded.loop_start,loop_end=excluded.loop_end,
            transition_entry=excluded.transition_entry,transition_exit=excluded.transition_exit,
            suppressed_cues=excluded.suppressed_cues
    )SQL");
    bindSource(update, track);
    constexpr auto kFirstCueParameter = 4;
    constexpr auto kLoopParameter = kFirstCueParameter + static_cast<int>(TrackMarks::kCueCount);
    for (std::size_t i = 0; i < localCues.size(); ++i)
        bindPosition(update, static_cast<int>(i) + kFirstCueParameter, localCues[i]);
    bindPosition(update, kLoopParameter,
                 marks.loop ? std::optional{marks.loop->first} : std::nullopt);
    bindPosition(update, kLoopParameter + 1,
                 marks.loop ? std::optional{marks.loop->second} : std::nullopt);
    bindPosition(update, kLoopParameter + 2, marks.entry);
    bindPosition(update, kLoopParameter + 3, marks.exit);
    update.bind(kLoopParameter + 4, static_cast<std::int64_t>(suppressedCues));
    update.finish();
}

} // namespace dj::io
