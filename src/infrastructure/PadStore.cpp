#include "infrastructure/PadStore.h"
#include "domain/Arrangement.h"
#include "infrastructure/PrivateDirectory.h"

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
constexpr int kApplicationId = 0x444a5044, kVersion = 2, kMaxSeconds = 32;
constexpr unsigned kBankCount = 4, kMaximumLevel = 100;
constexpr int kMaxRowBytes = 2 * kMaxSeconds * 48000 * 4 + 1024;
constexpr std::size_t kMaxNameBytes = 120;
constexpr auto kSchema = R"SQL(
    CREATE TABLE pads(
        deck INTEGER NOT NULL CHECK(deck BETWEEN 0 AND 1),
        bank INTEGER NOT NULL CHECK(bank BETWEEN 0 AND 3),
        pad INTEGER NOT NULL CHECK(pad BETWEEN 0 AND 7),
        name TEXT NOT NULL CHECK(length(CAST(name AS BLOB)) BETWEEN 1 AND 120),
        rate INTEGER NOT NULL CHECK(rate IN(44100,48000)),
        frames INTEGER NOT NULL CHECK(frames BETWEEN 1 AND rate*32),
        left BLOB NOT NULL CHECK(length(left)=frames*4),
        right BLOB NOT NULL CHECK(length(right)=frames*4),
        PRIMARY KEY(deck,bank,pad)
    ) STRICT;
    CREATE TABLE pad_levels(
        deck INTEGER NOT NULL, bank INTEGER NOT NULL, pad INTEGER NOT NULL,
        percent INTEGER NOT NULL CHECK(percent BETWEEN 0 AND 100),
        PRIMARY KEY(deck,bank,pad),
        FOREIGN KEY(deck,bank,pad) REFERENCES pads(deck,bank,pad) ON DELETE CASCADE
    ) STRICT;
    CREATE TABLE selected_banks(
        deck INTEGER PRIMARY KEY CHECK(deck BETWEEN 0 AND 1),
        bank INTEGER NOT NULL CHECK(bank BETWEEN 0 AND 3)
    ) STRICT;
    PRAGMA user_version=2;
)SQL";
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

auto reserveBackup(const fs::path &path) -> fs::path
{
    for (unsigned attempt = 0; attempt < 256; ++attempt)
    {
        auto directory = path;
        directory += ".before-v2." + std::to_string(attempt);
        if (privateDirectory(directory))
            return directory;
    }
    throw std::runtime_error("No hay una ubicación libre para respaldar el Sampler.");
}

void backupLegacyStore(const fs::path &path)
{
    const auto directory = reserveBackup(path);
    try
    {
        // The caller holds the write reservation. Read its previous durable state
        // via a separate connection so SQLite includes any committed WAL pages.
        const auto source = sql::openReadOnly(path);
        const auto destination = sql::open(directory / path.filename());
        sql::execute(destination.get(), "PRAGMA synchronous=FULL");
        auto *job = sqlite3_backup_init(destination.get(), "main", source.get(), "main");
        if (!job)
            throw std::runtime_error("No se pudo iniciar el respaldo del Sampler.");
        const auto copied = sqlite3_backup_step(job, -1);
        const auto finished = sqlite3_backup_finish(job);
        if (copied != SQLITE_DONE || finished != SQLITE_OK)
            throw std::runtime_error("Comprueba el espacio para respaldar el Sampler.");
        sql::Statement check(destination.get(), "PRAGMA quick_check");
        if (!check.step() || check.text(0) != "ok")
            throw std::runtime_error("No se pudo verificar el respaldo del Sampler.");
    }
    catch (...)
    {
        std::error_code ignored;
        fs::remove_all(directory, ignored);
        throw;
    }
}

void ensureSchema(sqlite3 *db, const fs::path &path)
{
    sql::Transaction transaction(db);
    const auto id = scalar(db, "PRAGMA application_id");
    const auto version = scalar(db, "PRAGMA user_version");
    if (id == 0 && version == 0 && scalar(db, "SELECT count(*) FROM sqlite_schema") == 0)
    {
        sql::execute(db, "PRAGMA application_id=1145720900");
        sql::execute(db, kSchema);
    }
    else if (id == kApplicationId && version == 1)
    {
        if (sqlite3_db_readonly(db, "main") != 0)
            throw std::runtime_error("Activa la escritura para actualizar el Sampler.");
        backupLegacyStore(path);
        sql::execute(db, "ALTER TABLE pads RENAME TO pads_legacy");
        sql::execute(db, kSchema);
        sql::execute(db, R"SQL(
            INSERT INTO pads(deck,bank,pad,name,rate,frames,left,right)
                SELECT deck,0,pad,name,rate,frames,left,right FROM pads_legacy;
            DROP TABLE pads_legacy;
        )SQL");
    }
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
    sql::execute(db.get(), "PRAGMA secure_delete=ON; PRAGMA synchronous=FULL; "
                           "PRAGMA foreign_keys=ON;");
    ensureSchema(db.get(), path);
    return db;
}

void bindDeck(sql::Statement &row, audio::Deck deck)
{
    if (static_cast<std::size_t>(deck) >= audio::kDeckCount)
        throw std::runtime_error("El deck del Sampler no existe.");
    row.bind(1, static_cast<std::int64_t>(deck));
}

void bindBank(sql::Statement &row, int parameter, unsigned bank)
{
    if (bank >= kBankCount)
        throw std::runtime_error("El banco del Sampler no existe.");
    row.bind(parameter, static_cast<std::int64_t>(bank));
}

void bindLocation(sql::Statement &row, audio::Deck deck, unsigned pad, unsigned bank)
{
    if (pad >= audio::kSampleSlotCount)
        throw std::runtime_error("El pad del Sampler no existe.");
    bindDeck(row, deck);
    row.bind(2, static_cast<std::int64_t>(pad));
    bindBank(row, 3, bank);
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

auto readTrack(const sql::Statement &row, std::int64_t rate, std::int64_t frames)
    -> std::unique_ptr<audio::Track>
{
    const auto left = row.blob(5);
    const auto right = row.blob(6);
    const auto size = static_cast<std::size_t>(frames) * sizeof(float);
    if (left.size() != size || right.size() != size)
        throw std::runtime_error("El audio guardado del pad está incompleto.");
    return std::make_unique<audio::Track>(
        audio::Track{static_cast<double>(rate), decode(left), decode(right)});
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

auto PadStore::load(audio::Deck deck, unsigned pad, unsigned bank, bool withAudio) -> StoredPad
{
    sql::Statement row(db.get(), R"SQL(
        SELECT name,rate,frames,COALESCE(percent,100),
            typeof(left)='blob' AND typeof(right)='blob'
                AND length(left)=frames*4 AND length(right)=frames*4,
            CASE WHEN ?4 THEN left END,CASE WHEN ?4 THEN right END
        FROM pads LEFT JOIN pad_levels USING(deck,bank,pad)
        WHERE deck=?1 AND pad=?2 AND bank=?3
    )SQL");
    bindLocation(row, deck, pad, bank);
    row.bind(4, static_cast<std::int64_t>(withAudio));
    if (!row.step())
        return {};
    const auto rate = row.integer(1);
    const auto frames = row.integer(2);
    auto name = row.text(0);
    const auto percent = row.integer(3);
    if (!validName(name) || !validLength(rate, frames) || percent < 0 || percent > kMaximumLevel)
        throw std::runtime_error("El pad guardado tiene datos inválidos.");
    if (row.integer(4) != 1)
        throw std::runtime_error("El audio guardado del pad está incompleto.");
    StoredPad result{std::move(name),
                     {},
                     static_cast<double>(frames) / static_cast<double>(rate),
                     static_cast<unsigned>(percent)};
    if (withAudio)
        result.track = readTrack(row, rate, frames);
    return result;
}

void PadStore::save(audio::Deck deck, unsigned pad, const std::string &name,
                    const audio::Track &track, unsigned bank)
{
    if (!validName(name) || (track.sampleRateHz != 44100. && track.sampleRateHz != 48000.) ||
        track.left.size() > static_cast<std::size_t>(kMaxSeconds * 48000) ||
        !validLength(static_cast<std::int64_t>(track.sampleRateHz),
                     static_cast<std::int64_t>(track.left.size())) ||
        track.left.size() != track.right.size() || !std::ranges::all_of(track.left, finite) ||
        !std::ranges::all_of(track.right, finite))
        throw std::runtime_error("Revisa el nombre, duración y audio del pad.");

    sql::Transaction transaction(db.get());
    sql::Statement row(db.get(), R"SQL(
        INSERT INTO pads(deck,pad,bank,name,rate,frames,left,right)
        VALUES(?1,?2,?3,?4,?5,?6,?7,?8)
        ON CONFLICT(deck,bank,pad) DO UPDATE SET name=excluded.name,rate=excluded.rate,
            frames=excluded.frames,left=excluded.left,right=excluded.right
    )SQL");
    bindLocation(row, deck, pad, bank);
    row.bind(4, name);
    row.bind(5, static_cast<std::int64_t>(track.sampleRateHz));
    row.bind(6, static_cast<std::int64_t>(track.left.size()));
    bindSamples(row, 7, track.left);
    bindSamples(row, 8, track.right);
    row.finish();
    sql::Statement reset(db.get(), "DELETE FROM pad_levels WHERE deck=?1 AND pad=?2 AND bank=?3");
    bindLocation(reset, deck, pad, bank);
    reset.finish();
    transaction.commit();
}

void PadStore::remove(audio::Deck deck, unsigned pad, unsigned bank)
{
    sql::Statement row(db.get(), "DELETE FROM pads WHERE deck=?1 AND pad=?2 AND bank=?3");
    bindLocation(row, deck, pad, bank);
    row.finish();
}

auto PadStore::validRename(std::string_view name) -> bool { return clips::validSoundName(name); }

void PadStore::rename(audio::Deck deck, unsigned pad, unsigned bank, std::string_view name)
{
    if (!validRename(name))
        throw std::runtime_error("Revisa el nombre de la muestra.");
    sql::Statement row(db.get(), "UPDATE pads SET name=?4 WHERE deck=?1 AND pad=?2 AND bank=?3");
    bindLocation(row, deck, pad, bank);
    row.bind(4, name);
    row.finish();
    if (sqlite3_changes(db.get()) != 1)
        throw std::runtime_error("La muestra guardada ya no existe.");
}

void PadStore::level(audio::Deck deck, unsigned pad, unsigned bank, unsigned percent)
{
    if (percent > kMaximumLevel)
        throw std::runtime_error("El nivel de la muestra debe estar entre 0 y 100 %.");
    sql::Statement row(db.get(), R"SQL(
        INSERT INTO pad_levels(deck,pad,bank,percent) VALUES(?1,?2,?3,?4)
        ON CONFLICT(deck,bank,pad) DO UPDATE SET percent=excluded.percent
    )SQL");
    bindLocation(row, deck, pad, bank);
    row.bind(4, static_cast<std::int64_t>(percent));
    row.finish();
}

auto PadStore::selected(audio::Deck deck) -> unsigned
{
    sql::Statement row(db.get(), "SELECT bank FROM selected_banks WHERE deck=?1");
    bindDeck(row, deck);
    if (!row.step())
        return 0;
    const auto bank = row.integer(0);
    if (bank < 0 || bank >= kBankCount)
        throw std::runtime_error("El banco guardado del Sampler no es válido.");
    return static_cast<unsigned>(bank);
}

void PadStore::select(audio::Deck deck, unsigned bank)
{
    sql::Statement row(db.get(), R"SQL(
        INSERT INTO selected_banks(deck,bank) VALUES(?1,?2)
        ON CONFLICT(deck) DO UPDATE SET bank=excluded.bank
    )SQL");
    bindDeck(row, deck);
    bindBank(row, 2, bank);
    row.finish();
}
} // namespace dj::io
