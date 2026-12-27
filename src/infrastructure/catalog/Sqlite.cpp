#include "infrastructure/catalog/Sqlite.h"

#include <stdexcept>
#include <utility>

namespace dj::library::sql
{
void Close::operator()(sqlite3 *db) const noexcept { sqlite3_close_v2(db); }

void check(int code)
{
    switch (code & 0xff)
    {
    case SQLITE_OK:
        return;
    case SQLITE_BUSY:
    case SQLITE_LOCKED:
        throw std::runtime_error("La biblioteca está ocupada. Intenta de nuevo.");
    case SQLITE_CORRUPT:
    case SQLITE_NOTADB:
        throw std::runtime_error("La base de la biblioteca está dañada.");
    case SQLITE_FULL:
        throw std::runtime_error("No hay espacio para guardar la biblioteca.");
    case SQLITE_CANTOPEN:
    case SQLITE_READONLY:
    case SQLITE_PERM:
        throw std::runtime_error("Comprueba el acceso al almacenamiento de la biblioteca.");
    default:
        throw std::runtime_error("No se pudo acceder a la biblioteca.");
    }
}

namespace
{
auto connect(const std::filesystem::path &path, int mode) -> Connection
{
    const auto encoded = path.u8string();
    const std::string utf8(encoded.begin(), encoded.end());
    sqlite3 *raw = nullptr;
    constexpr auto kFlags = SQLITE_OPEN_PRIVATECACHE | SQLITE_OPEN_NOFOLLOW;
    const auto result = sqlite3_open_v2(utf8.c_str(), &raw, mode | kFlags, nullptr);
    Connection db(raw);
    check(result);
    check(sqlite3_busy_timeout(db.get(), 200));
    check(sqlite3_db_config(db.get(), SQLITE_DBCONFIG_DEFENSIVE, 1, nullptr));
    check(sqlite3_db_config(db.get(), SQLITE_DBCONFIG_TRUSTED_SCHEMA, 0, nullptr));
    return db;
}

} // namespace

auto open(const std::filesystem::path &path) -> Connection
{
    return connect(path, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE);
}

auto openReadOnly(const std::filesystem::path &path) -> Connection
{
    return connect(path, SQLITE_OPEN_READONLY);
}

void execute(sqlite3 *db, const char *sql)
{
    check(sqlite3_exec(db, sql, nullptr, nullptr, nullptr));
}

Statement::Statement(sqlite3 *db, std::string_view sql)
{
    if (!std::in_range<int>(sql.size()))
        throw std::runtime_error("Consulta de biblioteca demasiado larga.");
    check(sqlite3_prepare_v2(db, sql.data(), static_cast<int>(sql.size()), &statement, nullptr));
}

Statement::~Statement() { sqlite3_finalize(statement); }

void Statement::bind(int parameter, std::string_view value)
{
    check(sqlite3_bind_text64(statement, parameter, value.empty() ? "" : value.data(), value.size(),
                              SQLITE_TRANSIENT, SQLITE_UTF8));
}

void Statement::bind(int parameter, std::int64_t value)
{
    check(sqlite3_bind_int64(statement, parameter, value));
}

void Statement::bind(int parameter, double value)
{
    check(sqlite3_bind_double(statement, parameter, value));
}

void Statement::bind(int parameter, std::nullptr_t)
{
    check(sqlite3_bind_null(statement, parameter));
}

void Statement::bindBlob(int parameter, std::span<const std::byte> value)
{
    check(sqlite3_bind_blob64(statement, parameter, value.data(), value.size(), SQLITE_TRANSIENT));
}

auto Statement::step() -> bool
{
    const auto code = sqlite3_step(statement);
    if (code == SQLITE_ROW)
        return true;
    if (code != SQLITE_DONE)
        check(code);
    return false;
}

void Statement::finish()
{
    while (step())
    {
    }
}

void Statement::reset()
{
    check(sqlite3_reset(statement));
    check(sqlite3_clear_bindings(statement));
}

auto Statement::text(int column) const -> std::string
{
    const void *value = sqlite3_column_text(statement, column);
    return value ? std::string(static_cast<const char *>(value),
                               static_cast<std::size_t>(sqlite3_column_bytes(statement, column)))
                 : std::string{};
}

auto Statement::integer(int column) const -> std::int64_t
{
    return sqlite3_column_int64(statement, column);
}

auto Statement::real(int column) const -> double
{
    return sqlite3_column_double(statement, column);
}

auto Statement::isNull(int column) const -> bool
{
    return sqlite3_column_type(statement, column) == SQLITE_NULL;
}

auto Statement::blob(int column) const -> std::span<const std::byte>
{
    if (sqlite3_column_type(statement, column) != SQLITE_BLOB)
        return {};
    const auto *value = static_cast<const std::byte *>(sqlite3_column_blob(statement, column));
    if (value == nullptr)
        return {};
    return {value, static_cast<std::size_t>(sqlite3_column_bytes(statement, column))};
}

Transaction::Transaction(sqlite3 *connection, bool write) : db(connection)
{
    execute(db, write ? "BEGIN IMMEDIATE" : "BEGIN");
}

Transaction::~Transaction()
{
    if (!committed)
        sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr);
}

void Transaction::commit()
{
    execute(db, "COMMIT");
    committed = true;
}
} // namespace dj::library::sql
