#include "infrastructure/ClipStore.h"

#include "infrastructure/ClipSchema.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace dj::clips
{
namespace
{
namespace sql = library::sql;
namespace fs = std::filesystem;
constexpr std::size_t kMaxProjects = 256;
constexpr std::size_t kMaxClips = 256;

auto integer(sql::Statement &statement, int column) -> int
{
    const auto value = statement.integer(column);
    if (!std::in_range<int>(value))
        throw std::runtime_error("El almacén de Compases contiene datos fuera de rango.");
    return static_cast<int>(value);
}

void readClips(sqlite3 *db, Project &project)
{
    sql::Statement rows(
        db, "SELECT ordinal,id,name,source,bars,rate,frames,steps,synced,preserve_pitch,root_note "
            "FROM recordings "
            "WHERE project=? ORDER BY ordinal");
    rows.bind(1, project.id);
    while (rows.step())
    {
        const auto synced = integer(rows, 8);
        const auto preservePitch = integer(rows, 9);
        if (project.clips.size() >= kMaxClips || (synced != 0 && synced != 1) ||
            (preservePitch != 0 && preservePitch != 1) ||
            rows.integer(0) != static_cast<std::int64_t>(project.clips.size()))
            throw std::runtime_error("No se pudo reconstruir el banco de clips.");
        project.clips.push_back({rows.text(1), rows.text(2), integer(rows, 3), integer(rows, 4),
                                 integer(rows, 5), static_cast<std::uint64_t>(rows.integer(6)),
                                 integer(rows, 7), synced == 1, preservePitch == 1,
                                 integer(rows, 10)});
    }
}

void readParts(sqlite3 *db, std::string_view project, Pattern &pattern)
{
    sql::Statement rows(db, "SELECT ordinal,clip,lane,position,offset,duration,gain,semitones "
                            "FROM parts WHERE project=? AND pattern=? ORDER BY ordinal");
    rows.bind(1, project);
    rows.bind(2, static_cast<std::int64_t>(pattern.id));
    while (rows.step())
    {
        if (pattern.parts.size() >= kLanes * kEnd ||
            rows.integer(0) != static_cast<std::int64_t>(pattern.parts.size()))
            throw std::runtime_error("No se pudo reconstruir el montaje de Compases.");
        pattern.parts.push_back({integer(rows, 1), integer(rows, 2), integer(rows, 3),
                                 integer(rows, 4), integer(rows, 5), integer(rows, 6),
                                 integer(rows, 7)});
    }
}

auto readPattern(sql::Statement &rows) -> Pattern
{
    Pattern pattern{.id = integer(rows, 1), .title = rows.text(2), .bars = integer(rows, 3)};
    const auto muted = integer(rows, 8);
    if (muted < 0 || muted >= (1 << kLanes))
        throw std::runtime_error("No se pudo reconstruir el nivel de los carriles.");
    for (int lane = 0; lane < kLanes; ++lane)
    {
        const auto index = static_cast<std::size_t>(lane);
        pattern.levels[index] = integer(rows, 4 + lane);
        pattern.muted[index] = (muted & (1 << lane)) != 0;
    }
    return pattern;
}

void readPatterns(sqlite3 *db, Project &project)
{
    sql::Statement rows(db, "SELECT ordinal,id,title,bars,level_a,level_b,level_c,level_d,muted "
                            "FROM patterns WHERE project=? ORDER BY ordinal");
    rows.bind(1, project.id);
    if (!rows.step() || rows.integer(0) != -1)
        throw std::runtime_error("El proyecto no tiene un patrón activo.");
    auto active = readPattern(rows);
    readParts(db, project.id, active);
    project.patternId = active.id;
    project.title = std::move(active.title);
    project.bars = active.bars;
    project.levels = active.levels;
    project.muted = active.muted;
    project.parts = std::move(active.parts);

    while (rows.step())
    {
        if (project.others.size() >= kMaxPatterns - 1 ||
            rows.integer(0) != static_cast<std::int64_t>(project.others.size()))
            throw std::runtime_error("No se pudo reconstruir la lista de patrones.");
        auto other = readPattern(rows);
        readParts(db, project.id, other);
        project.others.push_back(std::move(other));
    }
}

void readSequence(sqlite3 *db, Project &project)
{
    sql::Statement rows(db,
                        "SELECT ordinal,pattern FROM sequences WHERE project=? ORDER BY ordinal");
    rows.bind(1, project.id);
    project.sequence.clear();
    while (rows.step())
    {
        if (project.sequence.size() >= kMaxBlocks ||
            rows.integer(0) != static_cast<std::int64_t>(project.sequence.size()))
            throw std::runtime_error("No se pudo reconstruir la secuencia de Compases.");
        project.sequence.push_back(integer(rows, 1));
    }
}

auto readProjects(sqlite3 *db) -> std::vector<Project>
{
    sql::Statement rows(db, "SELECT id,name,bpm,lane_a,lane_b,lane_c,lane_d FROM projects "
                            "ORDER BY revision DESC");
    std::vector<Project> result;
    while (rows.step())
    {
        if (result.size() >= kMaxProjects)
            throw std::runtime_error("El almacén supera el límite de proyectos de Compases.");
        Project project{rows.text(0), rows.text(1), integer(rows, 2), {}, {}};
        for (int lane = 0; lane < kLanes; ++lane)
            project.laneNames[static_cast<std::size_t>(lane)] = rows.text(3 + lane);
        readClips(db, project);
        readPatterns(db, project);
        readSequence(db, project);
        if (!valid(project))
            throw std::runtime_error("El almacén contiene un proyecto de Compases dañado.");
        result.push_back(std::move(project));
    }
    return result;
}

void validateProjects(sqlite3 *db) { static_cast<void>(readProjects(db)); }

void saveHeader(sqlite3 *db, const Project &project)
{
    sql::Statement limit(
        db, "SELECT count(*),coalesce(max(revision),0),count(*) FILTER(WHERE id=?) FROM projects");
    limit.bind(1, project.id);
    if (!limit.step() ||
        (limit.integer(0) >= static_cast<std::int64_t>(kMaxProjects) && limit.integer(2) == 0))
        throw std::runtime_error("Compases admite hasta 256 proyectos por equipo.");
    const auto nextRevision = limit.integer(1);
    if (nextRevision == std::numeric_limits<std::int64_t>::max())
        throw std::runtime_error("El contador de proyectos de Compases está lleno.");
    limit.finish();

    sql::Statement insert(db,
                          "INSERT INTO projects(id,name,bpm,revision,lane_a,lane_b,lane_c,lane_d) "
                          "VALUES(?,?,?,?,?,?,?,?) ON CONFLICT(id) DO UPDATE SET "
                          "name=excluded.name,bpm=excluded.bpm,revision=excluded.revision,"
                          "lane_a=excluded.lane_a,lane_b=excluded.lane_b,"
                          "lane_c=excluded.lane_c,lane_d=excluded.lane_d");
    insert.bind(1, project.id);
    insert.bind(2, project.name);
    insert.bind(3, static_cast<std::int64_t>(project.bpm100));
    insert.bind(4, nextRevision + 1);
    for (int lane = 0; lane < kLanes; ++lane)
        insert.bind(5 + lane, project.laneNames[static_cast<std::size_t>(lane)]);
    insert.finish();
}

void saveClips(sqlite3 *db, const Project &project)
{
    sql::Statement add(
        db, "INSERT INTO recordings(project,ordinal,id,name,source,bars,rate,frames,steps,synced,"
            "preserve_pitch,root_note) VALUES(?,?,?,?,?,?,?,?,?,?,?,?)");
    std::int64_t ordinal{};
    for (const auto &clip : project.clips)
    {
        add.bind(1, project.id);
        add.bind(2, ordinal++);
        add.bind(3, clip.id);
        add.bind(4, clip.name);
        add.bind(5, static_cast<std::int64_t>(clip.source));
        add.bind(6, static_cast<std::int64_t>(clip.bars));
        add.bind(7, static_cast<std::int64_t>(clip.rate));
        add.bind(8, static_cast<std::int64_t>(clip.frames));
        add.bind(9, static_cast<std::int64_t>(clip.steps));
        add.bind(10, static_cast<std::int64_t>(clip.synced));
        add.bind(11, static_cast<std::int64_t>(clip.preservePitch));
        add.bind(12, static_cast<std::int64_t>(clip.rootNote));
        add.finish();
        add.reset();
    }
}

void removeRows(sqlite3 *db, const Project &project)
{
    sql::Statement removePatterns(db, "DELETE FROM patterns WHERE project=?");
    removePatterns.bind(1, project.id);
    removePatterns.finish();
    sql::Statement removeClips(db, "DELETE FROM recordings WHERE project=?");
    removeClips.bind(1, project.id);
    removeClips.finish();
}

void saveParts(sqlite3 *db, const Project &project, const Pattern &pattern)
{
    sql::Statement add(db, "INSERT INTO parts(project,pattern,ordinal,clip,lane,position,offset,"
                           "duration,gain,semitones) VALUES(?,?,?,?,?,?,?,?,?,?)");
    std::int64_t ordinal{};
    const auto id = static_cast<std::int64_t>(pattern.id);
    for (const auto &part : pattern.parts)
    {
        add.bind(1, project.id);
        add.bind(2, id);
        add.bind(3, ordinal++);
        add.bind(4, static_cast<std::int64_t>(part.clip));
        add.bind(5, static_cast<std::int64_t>(part.lane));
        add.bind(6, static_cast<std::int64_t>(part.start));
        add.bind(7, static_cast<std::int64_t>(part.offset));
        add.bind(8, static_cast<std::int64_t>(part.length));
        add.bind(9, static_cast<std::int64_t>(part.gain));
        add.bind(10, static_cast<std::int64_t>(part.semitones));
        add.finish();
        add.reset();
    }
}

void savePattern(sqlite3 *db, const Project &project, const Pattern &pattern, std::int64_t ordinal)
{
    sql::Statement add(db, "INSERT INTO patterns(project,id,ordinal,title,bars,level_a,level_b,"
                           "level_c,level_d,muted) VALUES(?,?,?,?,?,?,?,?,?,?)");
    add.bind(1, project.id);
    add.bind(2, static_cast<std::int64_t>(pattern.id));
    add.bind(3, ordinal);
    add.bind(4, pattern.title);
    add.bind(5, static_cast<std::int64_t>(pattern.bars));
    std::int64_t muted = 0;
    for (int lane = 0; lane < kLanes; ++lane)
    {
        const auto index = static_cast<std::size_t>(lane);
        add.bind(6 + lane, static_cast<std::int64_t>(pattern.levels[index]));
        if (pattern.muted[index])
            muted |= std::int64_t{1} << lane;
    }
    add.bind(10, muted);
    add.finish();
    saveParts(db, project, pattern);
}

void saveSequence(sqlite3 *db, const Project &project)
{
    sql::Statement add(db, "INSERT INTO sequences(project,ordinal,pattern) VALUES(?,?,?)");
    std::int64_t ordinal{};
    for (const auto id : project.sequence)
    {
        add.bind(1, project.id);
        add.bind(2, ordinal++);
        add.bind(3, static_cast<std::int64_t>(id));
        add.finish();
        add.reset();
    }
}
} // namespace

ClipStore::ClipStore(fs::path directory)
    : folder(std::move(directory)), db(openClipDatabase(folder, validateProjects))
{
}

auto ClipStore::projects() -> std::vector<Project>
{
    sql::Transaction transaction(db.get(), false);
    auto result = readProjects(db.get());
    transaction.commit();
    return result;
}

void ClipStore::save(const Project &project)
{
    if (!valid(project) || project.clips.size() > kMaxClips)
    {
        if (project.clips.size() <= kMaxClips &&
            std::ranges::any_of(project.clips,
                                [&](const Clip &clip)
                                {
                                    return clip.preservePitch && clip.synced &&
                                           !canPreservePitch(clip, project.bpm100);
                                }))
            throw std::runtime_error("No se puede conservar el tono con esta duración. "
                                     "Desmarca Conservar tono para ajustar por velocidad.");
        throw std::runtime_error("Revisa los clips, los tiempos y el nombre del proyecto.");
    }
    sql::Transaction transaction(db.get());
    saveHeader(db.get(), project);
    removeRows(db.get(), project);
    saveClips(db.get(), project);
    savePattern(db.get(), project, pattern(project, project.patternId), -1);
    std::int64_t ordinal{};
    for (const auto &other : project.others)
        savePattern(db.get(), project, other, ordinal++);
    saveSequence(db.get(), project);
    transaction.commit();
}
} // namespace dj::clips
