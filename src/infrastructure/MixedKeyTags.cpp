#include "infrastructure/DjMarkers.h"

#include "infrastructure/catalog/Sqlite.h"

#include <cmath>
#include <stdexcept>
#include <utility>

namespace dj::io::tags
{
namespace
{
namespace sql = library::sql;

auto supportedObject(std::string_view description) -> bool
{
    return description == "Key" || description == "Energy" || description == "CuePoints" ||
           description == "BeatGrid";
}

auto validObject(sqlite3 *db, std::string_view json) -> bool
{
    sql::Statement valid{db, "SELECT json_valid(?1)"};
    valid.bind(1, json);
    if (!valid.step() || valid.integer(0) != 1)
        return false;
    sql::Statement source{db, "SELECT json_type(?1), json_extract(?1,'$.source')"};
    source.bind(1, json);
    return source.step() && source.text(0) == "object" && source.text(1) == "mixedinkey";
}

void readKey(sqlite3 *db, std::string_view json, library::FileAnalysis &result)
{
    sql::Statement key{db, "SELECT json_extract(?1,'$.key') WHERE json_type(?1,'$.key')='text'"};
    key.bind(1, json);
    if (result.key < 0 && key.step())
        result.key = parseKey(key.text(0));
}

void readEnergy(sqlite3 *db, std::string_view json, library::FileAnalysis &result)
{
    sql::Statement energy{db, "SELECT json_extract(?1,'$.energyLevel') "
                              "WHERE json_type(?1,'$.energyLevel') IN ('integer','real')"};
    energy.bind(1, json);
    if (energy.step())
    {
        const auto value = energy.real(0);
        if (value >= 1. && value <= 10. && value == std::floor(value))
            result.energy = static_cast<int>(value);
    }
}

void readCues(sqlite3 *db, std::string_view json, library::FileAnalysis &result)
{
    // json_each returns SQL strings for scalar text and JSON strings for objects.
    sql::Statement cues{db, "SELECT key, json_extract(cue,'$.time'), json_extract(cue,'$.name') "
                            "FROM (SELECT key, CASE WHEN type='object' THEN value END AS cue "
                            "      FROM json_each(?1,'$.cues') "
                            "      WHERE json_type(?1,'$.cues')='array' AND key BETWEEN 0 AND ?2) "
                            "WHERE json_type(cue,'$.time') IN ('integer','real') ORDER BY key"};
    cues.bind(1, json);
    cues.bind(2, static_cast<std::int64_t>(result.cues.size() - 1));
    while (cues.step())
    {
        const auto seconds = cues.real(1) / 1000.;
        auto &slot = result.cues[static_cast<std::size_t>(cues.integer(0))];
        if (!slot && validSeconds(seconds))
            slot = library::FileCue{seconds, cueName(cues.text(2))};
    }
}

auto readBeats(sqlite3 *db, std::string_view json, std::size_t count)
    -> std::optional<std::vector<double>>
{
    sql::Statement list{db, "SELECT value, type FROM json_each(?1,'$.beats') ORDER BY key"};
    list.bind(1, json);
    std::vector<double> beats;
    beats.reserve(count);
    while (list.step())
    {
        const auto value = list.real(0);
        const auto type = list.text(1);
        if ((type != "integer" && type != "real") || !validSeconds(value) ||
            (!beats.empty() && value <= beats.back()))
            return {};
        beats.push_back(value);
    }
    return beats;
}

void readGrid(sqlite3 *db, std::string_view json, library::FileAnalysis &result)
{
    sql::Statement grid{db, "SELECT json_extract(?1,'$.tempo'), json_array_length(?1,'$.beats') "
                            "WHERE json_type(?1,'$.beats')='array' "
                            "AND json_type(?1,'$.tempo') IN ('integer','real')"};
    grid.bind(1, json);
    if (!grid.step())
        return;
    const auto count = grid.integer(1);
    const auto bpm = tempo100(grid.real(0));
    if (bpm == 0 || count <= 0 || count > static_cast<std::int64_t>(kMaxBeats))
        return;
    auto beats = readBeats(db, json, static_cast<std::size_t>(count));
    if (!beats || beats->empty())
        return;
    result.pulseSeconds = beats->front();
    result.gridBpm100 = bpm;
    if (beats->size() == 1)
        beats->clear(); // A single position establishes the phase of a fixed grid.
    result.beats = std::move(*beats);
    result.extendTail = false;
}
} // namespace

void mixedKeyObject(std::string_view description, std::string_view payload,
                    library::FileAnalysis &result)
{
    constexpr std::string_view kPrefix = "Mixed In Key ";
    if (description.starts_with(kPrefix))
        description.remove_prefix(kPrefix.size());
    if (!supportedObject(description))
        return;
    const auto json = decodeBase64(payload);
    if (!json || json->find('\0') != std::string::npos)
        return;
    try
    {
        const auto db = sql::open(":memory:");
        sqlite3_limit(db.get(), SQLITE_LIMIT_LENGTH, static_cast<int>(kMaxPayload));
        if (!validObject(db.get(), *json))
            return;
        if (description == "Key")
            readKey(db.get(), *json, result);
        else if (description == "Energy")
            readEnergy(db.get(), *json, result);
        else if (description == "CuePoints")
            readCues(db.get(), *json, result);
        else
            readGrid(db.get(), *json, result);
    }
    catch (const std::runtime_error &)
    {
        // Oversized or unreadable JSON is optional. Keep all other fields.
        return;
    }
}
} // namespace dj::io::tags
