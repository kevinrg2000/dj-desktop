#pragma once

#include <string>

namespace dj::library::catalogQuery
{
// Both order and saved rules use the current manual grid when its anchor is valid.
inline constexpr auto kBpm =
    "coalesce(CASE WHEN t.status=1 AND (g.first_frame IS NULL OR "
    "(g.first_frame>=0 AND g.first_frame<round(t.seconds*t.rate))) THEN g.bpm100 END,"
    "nullif(a.bpm100,0))";

inline auto smartCondition() -> const std::string &
{
    static const auto value = std::string(" AND (s.min_bpm IS NULL OR ") + kBpm +
                              ">=s.min_bpm)"
                              " AND (s.max_bpm IS NULL OR " +
                              kBpm +
                              "<=s.max_bpm)"
                              " AND (s.tone IS NULL OR a.key_index=s.tone)"
                              " AND (s.genre='' OR t.genre=s.genre)"
                              " AND (s.favorites=0 OR t.favorite=1)"
                              " AND (s.available=0 OR (t.status=1 AND t.protected_content=0))";
    return value;
}
} // namespace dj::library::catalogQuery
