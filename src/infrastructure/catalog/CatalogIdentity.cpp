#include "Catalog.h"

#include <algorithm>
#include <charconv>
#include <limits>
#include <string_view>

namespace dj::library
{
namespace
{
auto decimal(std::string_view text,
             std::uint64_t maximum = std::numeric_limits<std::uint64_t>::max()) -> bool
{
    if (text.empty() || text.front() == '0')
        return false;
    std::uint64_t number{};
    const auto *last = text.data() + text.size();
    const auto result = std::from_chars(text.data(), last, number);
    return result.ec == std::errc{} && result.ptr == last && number <= maximum;
}

auto volumeId(std::string_view value) -> bool
{
    if (value.size() != 36 || value == "00000000-0000-0000-0000-000000000000")
        return false;
    for (std::size_t i = 0; i < value.size(); ++i)
    {
        const bool dash = i == 8 || i == 13 || i == 18 || i == 23;
        const auto c = value[i];
        const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        if (dash ? c != '-' : !hex)
            return false;
    }
    return true;
}

// Only cross the format boundary once. Never match two UUIDs by inode alone.
auto legacyMatch(std::string_view previous, std::string_view stable) -> bool
{
    constexpr std::string_view prefix = "mac1:";
    if (!stable.starts_with(prefix))
        return false;
    stable.remove_prefix(prefix.size());
    const auto volume = stable.find(':');
    const auto device = previous.find(':');
    if (volume == stable.npos || device == previous.npos || !volumeId(stable.substr(0, volume)) ||
        !decimal(previous.substr(0, device), std::numeric_limits<std::int32_t>::max()))
        return false;
    const auto suffix = previous.substr(device + 1);
    const auto separator = suffix.find(':');
    return suffix == stable.substr(volume + 1) && separator != suffix.npos &&
           decimal(suffix.substr(0, separator)) &&
           decimal(suffix.substr(separator + 1), std::numeric_limits<std::int64_t>::max());
}
} // namespace

auto Catalog::legacyBatch(Id after, int limit) -> std::vector<Track>
{
    sql::Statement rows(db.get(), R"SQL(
        SELECT id, revision, path, identity, size, modified, rate,
               CASE WHEN protected_content=1 THEN 6 ELSE status END
        FROM tracks WHERE id>?1 AND identity GLOB '[1-9]*:*:*' ORDER BY id LIMIT ?2
    )SQL");
    rows.bind(1, after);
    rows.bind(2, static_cast<Id>(std::clamp(limit, 0, 100)));
    std::vector<Track> tracks;
    while (rows.step())
    {
        auto &track = tracks.emplace_back();
        track.id = rows.integer(0);
        track.revision = rows.integer(1);
        track.path = rows.text(2);
        track.identity = rows.text(3);
        track.size = rows.integer(4);
        track.modified = rows.integer(5);
        track.rate = rows.real(6);
        track.status = static_cast<Status>(rows.integer(7));
    }
    return tracks;
}

auto Catalog::upgradeIdentity(const Track &old, const Track &current,
                              const std::function<bool()> &moveMarks) -> bool
{
    if (current.status != Status::available || old.path != current.path ||
        old.size != current.size || old.modified != current.modified ||
        !legacyMatch(old.identity, current.identity))
        return false;

    sql::Transaction write(db.get());
    sql::Statement update(db.get(), R"SQL(
        UPDATE OR IGNORE tracks SET identity=?1
        WHERE id=?2 AND revision=?3 AND path=?4 AND identity=?5 AND size=?6 AND modified=?7
    )SQL");
    update.bind(1, current.identity);
    update.bind(2, old.id);
    update.bind(3, old.revision);
    update.bind(4, old.path);
    update.bind(5, old.identity);
    update.bind(6, old.size);
    update.bind(7, old.modified);
    update.finish();
    // A collision or stale revision must not move any marks. The marks commit first.
    // If interrupted before the catalog commits, retrying the move is idempotent.
    if (sqlite3_changes(db.get()) != 1 || !moveMarks())
        return false;
    write.commit();
    return true;
}
} // namespace dj::library
