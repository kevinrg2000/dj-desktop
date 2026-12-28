#include "infrastructure/PadStore.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace dj::io
{
namespace
{
namespace sql = library::sql;
namespace fs = std::filesystem;
constexpr int kApplicationId = 0x444a5044, kVersion = 1, kMaxSeconds = 32;
constexpr int kMaxRowBytes = 2 * kMaxSeconds * 48000 * 4 + 1024;
constexpr std::size_t kMaxNameBytes = 120;
static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
static_assert(std::endian::native == std::endian::little ||
              std::endian::native == std::endian::big);
static_assert(audio::kDeckCount == 2 && audio::kSampleSlotCount == 8);

auto scalar(sqlite3 *db, const char *query) -> std::int64_t
{
    sql::Statement statement(db, query);
    if (!statement.step())
        throw std::runtime_error("No se pudo validar el banco del Sampler.");
    return statement.integer(0);
}

void ensureSchema(sqlite3 *db)
{
    sql::Transaction transaction(db);
    const auto id = scalar(db, "PRAGMA application_id");
    const auto version = scalar(db, "PRAGMA user_version");
    if (id == 0 && version == 0 && scalar(db, "SELECT count(*) FROM sqlite_schema") == 0)
        sql::execute(db, R"SQL(
            PRAGMA application_id=1145720900;
            PRAGMA user_version=1;
            CREATE TABLE pads(
                deck INTEGER NOT NULL CHECK(deck BETWEEN 0 AND 1),
                pad INTEGER NOT NULL CHECK(pad BETWEEN 0 AND 7),
                name TEXT NOT NULL CHECK(length(CAST(name AS BLOB)) BETWEEN 1 AND 120),
                rate INTEGER NOT NULL CHECK(rate IN(44100,48000)),
                frames INTEGER NOT NULL CHECK(frames BETWEEN 1 AND rate*32),
                left BLOB NOT NULL CHECK(length(left)=frames*4),
                right BLOB NOT NULL CHECK(length(right)=frames*4),
                PRIMARY KEY(deck,pad)
            ) STRICT;
        )SQL");
    else if (id != kApplicationId || version != kVersion)
        throw std::runtime_error("La base del Sampler no es compatible.");
    transaction.commit();
}

auto openStore(const fs::path &directory) -> sql::Connection
{
    const auto created = fs::create_directories(directory);
    if (!fs::is_directory(fs::symlink_status(directory)))
        throw std::runtime_error("Elige una carpeta local sin enlaces para el Sampler.");
    const auto path = directory / "sampler-v1.sqlite3";
    const auto newFile = !fs::exists(fs::symlink_status(path));
    if (!newFile && !fs::is_regular_file(fs::symlink_status(path)))
        throw std::runtime_error("El Sampler requiere un archivo local sin enlaces.");
#ifndef _WIN32
    if (created)
        fs::permissions(directory, fs::perms::owner_all);
#else
    static_cast<void>(created);
#endif
    auto db = sql::open(path);
#ifndef _WIN32
    if (newFile)
        fs::permissions(path, fs::perms::owner_read | fs::perms::owner_write);
#endif
    sqlite3_limit(db.get(), SQLITE_LIMIT_LENGTH, kMaxRowBytes);
    sql::execute(db.get(), "PRAGMA secure_delete=ON; PRAGMA synchronous=FULL;");
    ensureSchema(db.get());
    return db;
}

void bindLocation(sql::Statement &row, audio::Deck deck, unsigned pad)
{
    if (static_cast<std::size_t>(deck) >= audio::kDeckCount || pad >= audio::kSampleSlotCount)
        throw std::runtime_error("El pad del Sampler no existe.");
    row.bind(1, static_cast<std::int64_t>(deck));
    row.bind(2, static_cast<std::int64_t>(pad));
}

auto validName(std::string_view name) -> bool
{
    return !name.empty() && name.size() <= kMaxNameBytes &&
           name.find_first_not_of(' ') != std::string_view::npos &&
           std::ranges::none_of(name, [](unsigned char c) { return c < 32U || c == 127U; });
}

auto validLength(std::int64_t rate, std::int64_t frames) -> bool
{
    return (rate == 44100 || rate == 48000) && frames > 0 && frames <= kMaxSeconds * rate;
}

auto finite(float sample) noexcept -> bool { return std::isfinite(sample); }

auto decode(std::span<const std::byte> bytes) -> std::vector<float>
{
    std::vector<float> result(bytes.size() / sizeof(float));
    if constexpr (std::endian::native == std::endian::little)
        std::memcpy(result.data(), bytes.data(), bytes.size());
    else
        for (std::size_t i = 0; i < result.size(); ++i)
        {
            std::uint32_t bits{};
            for (unsigned shift = 0; shift < 4; ++shift)
                bits |= std::to_integer<std::uint32_t>(bytes[i * 4 + shift]) << (8U * shift);
            result[i] = std::bit_cast<float>(bits);
        }
    if (!std::ranges::all_of(result, finite))
        throw std::runtime_error("El pad guardado contiene muestras inválidas.");
    return result;
}

void bindSamples(sql::Statement &row, int column, std::span<const float> plane)
{
    if constexpr (std::endian::native == std::endian::little)
        row.bindBlob(column, std::as_bytes(plane));
    else
    {
        std::vector<std::byte> bytes(plane.size_bytes());
        for (std::size_t i = 0; i < plane.size(); ++i)
        {
            const auto bits = std::bit_cast<std::uint32_t>(plane[i]);
            for (unsigned shift = 0; shift < 4; ++shift)
                bytes[i * 4 + shift] = static_cast<std::byte>((bits >> (8U * shift)) & 0xffU);
        }
        row.bindBlob(column, bytes);
    }
}
} // namespace

PadStore::PadStore(const fs::path &directory)
try : db(openStore(directory)) {}
catch (const fs::filesystem_error &)
{
    throw std::runtime_error("Comprueba el acceso y el espacio de almacenamiento del Sampler.");
}

auto PadStore::load(audio::Deck deck, unsigned pad) -> StoredPad
{
    sql::Statement row(db.get(),
                       "SELECT name,rate,frames,left,right FROM pads WHERE deck=?1 AND pad=?2");
    bindLocation(row, deck, pad);
    if (!row.step())
        return {};
    const auto rate = row.integer(1);
    const auto frames = row.integer(2);
    const auto name = row.text(0);
    if (!validName(name) || !validLength(rate, frames))
        throw std::runtime_error("El pad guardado tiene datos inválidos.");
    const auto left = row.blob(3);
    const auto right = row.blob(4);
    const auto size = static_cast<std::size_t>(frames) * sizeof(float);
    if (left.size() != size || right.size() != size)
        throw std::runtime_error("El audio guardado del pad está incompleto.");
    auto track = std::make_unique<audio::Track>(
        audio::Track{static_cast<double>(rate), decode(left), decode(right)});
    return {name, std::move(track)};
}

void PadStore::save(audio::Deck deck, unsigned pad, const std::string &name,
                    const audio::Track &track)
{
    if (!validName(name) || (track.sampleRateHz != 44100. && track.sampleRateHz != 48000.) ||
        track.left.size() > static_cast<std::size_t>(kMaxSeconds * 48000) ||
        !validLength(static_cast<std::int64_t>(track.sampleRateHz),
                     static_cast<std::int64_t>(track.left.size())) ||
        track.left.size() != track.right.size() || !std::ranges::all_of(track.left, finite) ||
        !std::ranges::all_of(track.right, finite))
        throw std::runtime_error("Revisa el nombre, duración y audio del pad.");

    sql::Statement row(db.get(), R"SQL(
        INSERT INTO pads(deck,pad,name,rate,frames,left,right) VALUES(?1,?2,?3,?4,?5,?6,?7)
        ON CONFLICT(deck,pad) DO UPDATE SET name=excluded.name,rate=excluded.rate,
            frames=excluded.frames,left=excluded.left,right=excluded.right
    )SQL");
    bindLocation(row, deck, pad);
    row.bind(3, name);
    row.bind(4, static_cast<std::int64_t>(track.sampleRateHz));
    row.bind(5, static_cast<std::int64_t>(track.left.size()));
    bindSamples(row, 6, track.left);
    bindSamples(row, 7, track.right);
    row.finish();
}

void PadStore::remove(audio::Deck deck, unsigned pad)
{
    sql::Statement row(db.get(), "DELETE FROM pads WHERE deck=?1 AND pad=?2");
    bindLocation(row, deck, pad);
    row.finish();
}
} // namespace dj::io
