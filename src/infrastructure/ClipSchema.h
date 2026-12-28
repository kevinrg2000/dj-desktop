#pragma once

#include "infrastructure/catalog/Sqlite.h"

namespace dj::clips
{
auto openClipDatabase(const std::filesystem::path &, void (*validateProjects)(sqlite3 *))
    -> library::sql::Connection;
}
