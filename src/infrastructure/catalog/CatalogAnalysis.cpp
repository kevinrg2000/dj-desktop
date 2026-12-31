#include "domain/Arrangement.h"
#include "infrastructure/catalog/Catalog.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace dj::library
{
namespace
{
constexpr std::int64_t kMaxAnalysisFrames = 24'000'000;
constexpr int kBeatFramesVersion = 9;
constexpr std::size_t kMinBeatCount = 4, kMaxBeatCount = 2048;
constexpr std::size_t kBeatBytes = 4;

auto validBeatCount(std::size_t count) -> bool
{
    return count >= kMinBeatCount && count <= kMaxBeatCount;
}

auto validBeatFrames(const Analysis &value) -> bool
{
    const auto &beats = value.beatFrames;
    if (beats.empty())
        return true;
    if ((beats.size() < 24 && (!value.sources || !value.sources->fileGrid)) ||
        !validBeatCount(beats.size()) || value.pulseFrame != beats.front() || beats.front() < 0 ||
        beats.front() >= value.frames)
        return false;
    // Use integer comparisons for [0.22, 1.25] seconds at either source rate.
    const auto validAfter = [&](std::int64_t current, std::int64_t previous)
    {
        if (current <= previous || current >= value.frames)
            return false;
        const auto elapsed = (current - previous) * 100;
        return elapsed >= value.rate * 22 && elapsed <= value.rate * 125;
    };
    for (std::size_t i = 1; i < beats.size(); ++i)
        if (!validAfter(beats[i], beats[i - 1]))
            return false;
    const auto opening = std::span(beats).first(4);
    return !value.firstBeatFrame ||
           std::ranges::find(opening, *value.firstBeatFrame) != opening.end();
}

void bindBeatFrames(sql::Statement &statement, int index, const Analysis &value)
{
    if (value.beatFrames.empty())
        return statement.bind(index, nullptr);
    // Store each frame as an unsigned little-endian 32-bit value.
    std::vector<std::byte> encoded;
    encoded.reserve(value.beatFrames.size() * kBeatBytes);
    for (const auto frame : value.beatFrames)
    {
        auto remaining = static_cast<std::uint32_t>(frame);
        for (std::size_t i = 0; i < kBeatBytes; ++i, remaining >>= 8)
            encoded.push_back(static_cast<std::byte>(remaining & 0xffU));
    }
    statement.bindBlob(index, encoded);
}

auto decodeBeatFrames(std::span<const std::byte> encoded) -> std::vector<std::int64_t>
{
    const auto count = encoded.size() / kBeatBytes;
    if (!validBeatCount(count) || encoded.size() % kBeatBytes)
        return {};
    std::vector<std::int64_t> result;
    result.reserve(count);
    for (std::size_t i = 0; i < encoded.size(); i += kBeatBytes)
    {
        std::uint32_t frame{};
        for (std::size_t j = 0; j < kBeatBytes; ++j)
            frame |= std::to_integer<std::uint32_t>(encoded[i + j]) << (8 * j);
        result.push_back(frame);
    }
    return result;
}

auto validEq(const std::array<double, 3> &eq) -> bool
{
    return std::ranges::all_of(eq, [](double cut)
                               { return std::isfinite(cut) && cut >= -2 && cut <= 0; });
}

auto consistentSources(const Analysis &value) -> bool
{
    if (!value.sources)
        return true;
    const auto &s = *value.sources;
    const auto tempo = s.gridBpm ? s.gridBpm : s.fileBpm;
    if (value.bpm100 != (s.preferFile && tempo ? tempo : s.ownBpm) ||
        value.key != (s.preferFile && s.fileKey >= 0 ? s.fileKey : s.ownKey) ||
        s.fileGrid != (s.preferFile && s.gridBpm != 0) || (s.fileGrid && !value.pulseFrame) ||
        (s.rejectedGrid && s.gridBpm))
        return false;
    return std::ranges::all_of(s.cues,
                               [&](const auto &cue)
                               {
                                   return !cue || (cue->seconds >= 0 &&
                                                   cue->seconds * value.rate <
                                                       static_cast<double>(value.frames));
                               });
}

auto valid(const Analysis &value) -> bool
{
    const auto validPosition = [&](const std::optional<std::int64_t> &frame)
    { return !frame || (value.bpm100 != 0 && *frame >= 0 && *frame < value.frames); };
    const bool validTempo = value.bpm100 == 0 || (value.bpm100 >= 6000 && value.bpm100 <= 20000);
    return consistentSources(value) && (value.rate == 44100 || value.rate == 48000) &&
           value.frames > 0 && value.frames <= kMaxAnalysisFrames && validTempo &&
           validPosition(value.pulseFrame) && validPosition(value.firstBeatFrame) &&
           value.key >= -1 && value.key < 24 && value.gainDb >= -120 && value.gainDb <= 6 &&
           std::isfinite(value.peak) && value.peak >= 0 && std::isfinite(value.rms) &&
           value.rms >= 0 && (!value.eqDb || validEq(*value.eqDb)) &&
           (!value.energy || validEnergy(*value.energy));
}

void bindFrame(sql::Statement &statement, int index, const std::optional<std::int64_t> &frame)
{
    if (frame)
        statement.bind(index, *frame);
    else
        statement.bind(index, nullptr);
}

auto encodeSources(const AnalysisSources &s) -> std::string
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << s.ownBpm << ' ' << s.ownKey << ' ' << s.fileBpm << ' ' << s.gridBpm << ' ' << s.fileKey
        << ' ' << s.fileEnergy << ' ' << s.cueCount << ' ' << s.preferFile << ' ' << s.fileGrid
        << ' ' << s.rejectedGrid;
    out << std::setprecision(std::numeric_limits<double>::max_digits10);
    for (std::size_t i = 0; i < s.cues.size(); ++i)
        if (const auto &cue = s.cues[i])
            out << ' ' << i << ' ' << cue->seconds << ' ' << cue->colour.value_or(0x1000000U) << ' '
                << std::quoted(cue->name);
    return out.str();
}

auto decodeSources(const std::string &text) -> std::optional<AnalysisSources>
{
    if (text.size() > 8192)
        return {};
    std::istringstream input(text);
    input.imbue(std::locale::classic());
    AnalysisSources s;
    const auto tempo = [](int bpm) { return !bpm || (bpm >= 6000 && bpm <= 20000); };
    const auto key = [](int tone) { return tone >= -1 && tone < 24; };
    if (!(input >> s.ownBpm >> s.ownKey >> s.fileBpm >> s.gridBpm >> s.fileKey >> s.fileEnergy >>
          s.cueCount >> s.preferFile >> s.fileGrid >> s.rejectedGrid) ||
        !tempo(s.ownBpm) || !tempo(s.fileBpm) || !tempo(s.gridBpm) || !key(s.ownKey) ||
        !key(s.fileKey) || s.cueCount < 0 || s.cueCount > 8 || s.fileEnergy < 0 ||
        s.fileEnergy > 10 || (s.fileGrid && (!s.preferFile || !s.gridBpm)))
        return {};
    if (s.cueCount)
        s.cues.resize(8);
    for (int i = 0; i < s.cueCount; ++i)
    {
        std::size_t pad{};
        std::uint32_t colour{};
        FileCue cue;
        if (!(input >> pad >> cue.seconds >> colour >> std::quoted(cue.name)) || pad >= 8 ||
            s.cues[pad] || colour > 0x1000000U || !std::isfinite(cue.seconds) || cue.seconds < 0. ||
            cue.seconds > 600. || (!cue.name.empty() && !clips::validSoundName(cue.name)))
            return {};
        if (colour < 0x1000000U)
            cue.colour = colour;
        s.cues[pad] = std::move(cue);
    }
    if (input.peek() != std::char_traits<char>::eof())
        return {};
    return s;
}

void bindAnalysis(sql::Statement &statement, const Analysis &value)
{
    statement.bind(1, static_cast<Id>(kAnalysisVersion));
    statement.bind(2, static_cast<Id>(value.rate));
    statement.bind(3, value.frames);
    statement.bind(4, static_cast<Id>(value.bpm100));
    bindFrame(statement, 5, value.pulseFrame);
    bindFrame(statement, 6, value.firstBeatFrame);
    statement.bind(7, static_cast<Id>(value.key));
    statement.bind(8, value.gainDb);
    statement.bind(9, value.peak);
    statement.bind(10, value.rms);
    for (int band = 0; band < 3; ++band)
    {
        if (value.eqDb)
            statement.bind(11 + band, (*value.eqDb)[static_cast<std::size_t>(band)]);
        else
            statement.bind(11 + band, nullptr);
    }
    bindBeatFrames(statement, 14, value);
    if (value.energy)
        statement.bind(15, *value.energy);
    else
        statement.bind(15, nullptr);
}
} // namespace

auto Catalog::analysisJoin() -> const std::string &
{
    static const std::string join =
        " LEFT JOIN track_analysis a ON a.track=t.id AND a.revision=t.revision "
        "AND a.rate=t.rate AND t.status=1 AND a.version BETWEEN 1 AND " +
        std::to_string(kAnalysisVersion);
    return join;
}

auto Catalog::readAnalysis(sql::Statement &row) -> std::optional<Analysis>
{
    constexpr int c = kAnalysisColumn;
    if (row.isNull(c))
        return {};
    const auto rate = row.integer(c + 1), tempo = row.integer(c + 2), key = row.integer(c + 5);
    if (!std::in_range<int>(rate) || !std::in_range<int>(tempo) || !std::in_range<int>(key))
        return {};
    Analysis value{row.integer(c),  static_cast<int>(rate), static_cast<int>(tempo),
                   std::nullopt,    std::nullopt,           static_cast<int>(key),
                   row.real(c + 6), row.real(c + 7),        row.real(c + 8)};
    if (!row.isNull(c + 3))
        value.pulseFrame = row.integer(c + 3);
    if (!row.isNull(c + 4))
        value.firstBeatFrame = row.integer(c + 4);
    if (row.integer(kAnalysisVersionColumn) >= kEqAnalysisVersion && !row.isNull(kEqColumn) &&
        !row.isNull(kEqColumn + 1) && !row.isNull(kEqColumn + 2))
    {
        const std::array eq{row.real(kEqColumn), row.real(kEqColumn + 1), row.real(kEqColumn + 2)};
        if (validEq(eq))
            value.eqDb = eq;
    }
    if (!row.isNull(kSourceColumn))
    {
        value.sources = decodeSources(row.text(kSourceColumn));
        if (!value.sources)
            return {};
    }
    if (!row.isNull(kBeatFramesColumn))
    {
        if (row.integer(kAnalysisVersionColumn) >= kBeatFramesVersion && valid(value))
            value.beatFrames = decodeBeatFrames(row.blob(kBeatFramesColumn));
        if (value.beatFrames.empty() || !validBeatFrames(value))
        {
            // A failed variable grid must not become an apparently uniform grid.
            value.beatFrames.clear();
            value.pulseFrame.reset();
            value.firstBeatFrame.reset();
        }
    }
    if (!row.isNull(kEnergyColumn))
    {
        const auto activity = row.real(kEnergyColumn);
        if (validEnergy(activity))
            value.energy = activity;
    }
    return valid(value) ? std::optional{std::move(value)} : std::nullopt;
}

void Catalog::saveAnalysis(const Track &expected, const Analysis &value)
{
    if (!valid(value) || !validBeatFrames(value) || value.rate != expected.rate ||
        (value.sources && decodeSources(encodeSources(*value.sources)) != value.sources))
        throw std::runtime_error("Los datos del análisis no son válidos para esta pista.");
    sql::Transaction write(db.get());
    sql::Statement update(db.get(), R"SQL(
        INSERT INTO track_analysis(track,revision,version,rate,frames,bpm100,pulse,first_frame,
                                   key_index,gain_db,peak,rms,eq_low,eq_mid,eq_high,beat_frames,energy,source_info)
        SELECT id,revision,?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15,?22 FROM tracks
        WHERE id=?16 AND revision=?17 AND path=?18 AND identity=?19 AND identity<>''
          AND size=?20 AND modified=?21 AND status=1 AND rate=?2
        ON CONFLICT(track) DO UPDATE SET revision=excluded.revision,version=excluded.version,
            rate=excluded.rate,frames=excluded.frames,bpm100=excluded.bpm100,pulse=excluded.pulse,
            first_frame=excluded.first_frame,key_index=excluded.key_index,gain_db=excluded.gain_db,
            peak=excluded.peak,rms=excluded.rms,
            eq_low=excluded.eq_low,eq_mid=excluded.eq_mid,eq_high=excluded.eq_high,
            beat_frames=excluded.beat_frames,energy=excluded.energy,source_info=excluded.source_info
        WHERE track_analysis.version<=excluded.version
    )SQL");
    bindAnalysis(update, value);
    update.bind(16, expected.id);
    update.bind(17, expected.revision);
    update.bind(18, expected.path);
    update.bind(19, expected.identity);
    update.bind(20, expected.size);
    update.bind(21, expected.modified);
    if (value.sources)
        update.bind(22, encodeSources(*value.sources));
    else
        update.bind(22, nullptr);
    update.finish();
    if (sqlite3_changes(db.get()) != 1)
        throw AnalysisConflict("La pista o la versión del análisis cambió.");
    write.commit();
}

auto Catalog::analysisCount() -> int
{
    sql::Statement count(db.get(), "SELECT count(*) FROM tracks WHERE protected_content=0");
    return count.step() ? static_cast<int>(count.integer(0)) : 0;
}

void Catalog::discardObsoleteAnalysis(Id id)
{
    sql::Statement remove(db.get(), R"SQL(
        DELETE FROM track_analysis WHERE track=?1 AND NOT EXISTS (
            SELECT 1 FROM tracks WHERE id=?1
                AND revision=track_analysis.revision AND rate=track_analysis.rate
        )
    )SQL");
    remove.bind(1, id);
    remove.finish();
}
} // namespace dj::library
