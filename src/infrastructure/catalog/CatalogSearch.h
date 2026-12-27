#pragma once

#include <optional>
#include <sqlite3.h>
#include <string>
#include <string_view>

namespace dj::library::search
{
auto key(std::string_view) -> std::string;
void registerNaturalOrder(sqlite3 *);
// No value selects all rows; an empty expression matches none.
auto expression(sqlite3 *, std::string_view) -> std::optional<std::string>;
} // namespace dj::library::search
