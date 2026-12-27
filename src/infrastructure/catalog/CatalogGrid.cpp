#include "infrastructure/catalog/Catalog.h"

#include <cmath>
#include <limits>
#include <stdexcept>

namespace dj::library
{
namespace
{
auto validGrid(const Track &track, const grid::BeatGrid &value) -> bool
{
    if (value.beatFrames || value.bpm100 < grid::kMinBpm100 || value.bpm100 > grid::kMaxBpm100)
        return false;
    if (!value.firstFrame)
        return true;
    const auto frames = std::round(track.seconds * track.rate);
    const auto frameLimit = std::ldexp(1.0, std::numeric_limits<std::int64_t>::digits);
    return frames > 0 && frames < frameLimit && *value.firstFrame >= 0 &&
           *value.firstFrame < static_cast<std::int64_t>(frames);
}
} // namespace

auto Catalog::find(const std::string &path) -> std::optional<Track>
{
    sql::Statement select(db.get(), std::string("SELECT ") + kTrackColumns + R"SQL(
        ,g.bpm100,g.first_frame
        FROM tracks t LEFT JOIN beat_grid g
        ON g.track=t.id AND g.revision=t.revision AND g.rate=t.rate
    )SQL" + analysisJoin() + " WHERE t.path=?");
    select.bind(1, path);
    if (!select.step())
        return std::nullopt;
    auto track = readTrack(select);
    readGrid(select, track, kTrackColumnCount);
    return track;
}

void Catalog::readGrid(sql::Statement &select, Track &track, int offset)
{
    if (!select.isNull(offset))
    {
        grid::BeatGrid value{static_cast<int>(select.integer(offset)), std::nullopt};
        if (!select.isNull(offset + 1))
            value.firstFrame = select.integer(offset + 1);
        if (validGrid(track, value))
            track.grid = value;
    }
}

void Catalog::saveGrid(const Track &expected, std::optional<grid::BeatGrid> value)
{
    sql::Transaction write(db.get());
    const auto current = find(expected.path);
    if (!current || current->id != expected.id || current->revision != expected.revision ||
        !sameSource(*current, expected) || current->status != Status::available ||
        !std::isfinite(current->rate) || current->rate <= 0 || current->rate != expected.rate ||
        current->grid != expected.grid)
        throw std::runtime_error("La pista o su rejilla cambió. Vuelve a seleccionarla.");
    if (value && !validGrid(*current, *value))
        throw std::runtime_error("El BPM o el primer tiempo está fuera del rango de la pista.");
    if (value)
    {
        sql::Statement update(db.get(), R"SQL(
            INSERT INTO beat_grid(track,revision,rate,bpm100,first_frame) VALUES(?,?,?,?,?)
            ON CONFLICT(track) DO UPDATE SET revision=excluded.revision,rate=excluded.rate,
                bpm100=excluded.bpm100,first_frame=excluded.first_frame
        )SQL");
        update.bind(1, current->id);
        update.bind(2, current->revision);
        update.bind(3, current->rate);
        update.bind(4, static_cast<std::int64_t>(value->bpm100));
        if (value->firstFrame)
            update.bind(5, *value->firstFrame);
        else
            update.bind(5, nullptr);
        update.finish();
    }
    else
    {
        sql::Statement reset(db.get(), "DELETE FROM beat_grid WHERE track=?");
        reset.bind(1, current->id);
        reset.finish();
    }
    write.commit();
}

void Catalog::discardObsoleteGrid(Id id)
{
    sql::Statement remove(db.get(), R"SQL(
        DELETE FROM beat_grid WHERE track=?1 AND NOT EXISTS (
            SELECT 1 FROM tracks WHERE id=?1 AND revision=beat_grid.revision AND rate=beat_grid.rate
        )
    )SQL");
    remove.bind(1, id);
    remove.finish();
}
} // namespace dj::library
