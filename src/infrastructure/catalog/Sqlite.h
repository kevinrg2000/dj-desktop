#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <sqlite3.h>
#include <string>
#include <string_view>

namespace dj::library::sql
{
struct Close
{
    void operator()(sqlite3 *db) const noexcept;
};
using Connection = std::unique_ptr<sqlite3, Close>;

auto open(const std::filesystem::path &path) -> Connection;
void check(int code);
void execute(sqlite3 *, const char *sql);
void copyCatalog(const std::filesystem::path &source, const std::filesystem::path &newDirectory);
auto openReadOnly(const std::filesystem::path &path) -> Connection;
void migrate(sqlite3 *, const std::filesystem::path &path);

class Statement
{
  public:
    Statement(sqlite3 *, std::string_view sql);
    ~Statement();
    Statement(const Statement &) = delete;
    auto operator=(const Statement &) -> Statement & = delete;

    void bind(int parameter, std::string_view);
    void bind(int parameter, std::int64_t);
    void bind(int parameter, double);
    void bind(int parameter, std::nullptr_t);
    void bindBlob(int parameter, std::span<const std::byte>);
    auto step() -> bool;
    void finish();
    void reset();
    auto native() const noexcept -> sqlite3_stmt * { return statement; }

    auto text(int column) const -> std::string;
    auto integer(int column) const -> std::int64_t;
    auto real(int column) const -> double;
    auto isNull(int column) const -> bool;
    // The view is valid until this column is converted, or the statement advances.
    auto blob(int column) const -> std::span<const std::byte>;

  private:
    sqlite3_stmt *statement{};
};

class Transaction
{
  public:
    explicit Transaction(sqlite3 *, bool write = true);
    ~Transaction();
    Transaction(const Transaction &) = delete;
    auto operator=(const Transaction &) -> Transaction & = delete;

    void commit();

  private:
    sqlite3 *db;
    bool committed{};
};
} // namespace dj::library::sql
