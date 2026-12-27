#include "infrastructure/catalog/Catalog.h"
#include "infrastructure/catalog/CatalogSearch.h"

#include <cmath>
#include <stdexcept>

namespace dj::library
{
namespace
{
auto nameKey(const std::string &name) -> std::string
{
    constexpr std::size_t kMaxNameBytes = 512;
    if (name.size() > kMaxNameBytes || name.find_first_of("\r\n") != std::string::npos ||
        name.find('\0') != std::string::npos)
        throw std::runtime_error("El nombre de la lista no es válido.");
    auto normalized = search::key(name);
    if (normalized.find_first_not_of(" \t") == std::string::npos)
        throw std::runtime_error("Escribe un nombre para la lista.");
    return normalized;
}

void requireChange(sqlite3 *db)
{
    if (sqlite3_changes(db) != 1)
        throw std::runtime_error("La lista o la pista ya no está disponible.");
}

void setPosition(sqlite3 *db, Id item, Id position)
{
    sql::Statement assign(db, "UPDATE playlist_items SET position=? WHERE id=?");
    assign.bind(1, position);
    assign.bind(2, item);
    assign.finish();
    requireChange(db);
}

auto nextPosition(sqlite3 *db, Id playlist) -> Id
{
    sql::Statement select(db,
                          "SELECT coalesce(max(position),-1) FROM playlist_items WHERE playlist=?");
    select.bind(1, playlist);
    if (!select.step() || select.integer(0) == INT64_MAX)
        throw std::runtime_error("La lista alcanzó su tamaño máximo.");
    return select.integer(0) + 1;
}

auto upNextId(sqlite3 *db) -> Id
{
    // nameKey rejects the empty key in all user-facing list operations.
    sql::Statement select(db, "SELECT id FROM playlists WHERE name_key=''");
    if (!select.step() || select.integer(0) <= 0)
        throw std::runtime_error("No se encontró la cola A continuación.");
    return select.integer(0);
}

void writeDeck(sqlite3 *db, Id deck, const Saved &saved)
{
    if (saved.frame < 0 || !std::isfinite(saved.rate) || saved.rate <= 0)
        throw std::runtime_error("La posición de la sesión no es válida.");
    sql::Statement insert(db, R"SQL(
        INSERT INTO saved_decks(deck,track,revision,frame,rate)
        SELECT ?1,id,revision,?2,?3 FROM tracks
        WHERE id=?4 AND revision=?5 AND status=1
    )SQL");
    insert.bind(1, deck);
    insert.bind(2, saved.frame);
    insert.bind(3, saved.rate);
    insert.bind(4, saved.track.id);
    insert.bind(5, saved.revision);
    insert.finish();
    if (sqlite3_changes(db) != 1)
        throw std::runtime_error("Una pista de la sesión cambió o ya no está disponible.");
}
} // namespace

auto Catalog::playlists() -> std::vector<Playlist>
{
    sql::Statement select(db.get(), "SELECT l.id,l.name,count(i.id) FROM playlists l "
                                    "LEFT JOIN playlist_items i ON i.playlist=l.id "
                                    "WHERE l.name_key<>'' GROUP BY l.id ORDER BY l.name_key,l.id");
    std::vector<Playlist> result;
    while (select.step())
        result.push_back({select.integer(0), select.text(1), static_cast<int>(select.integer(2))});
    return result;
}

auto Catalog::upNext() -> Playlist
{
    const auto id = upNextId(db.get());
    sql::Statement count(db.get(), "SELECT count(*) FROM playlist_items WHERE playlist=?");
    count.bind(1, id);
    if (!count.step())
        throw std::runtime_error("No se pudo consultar la cola A continuación.");
    return {id, {}, static_cast<int>(count.integer(0))};
}

auto Catalog::create(const std::string &name) -> Id
{
    sql::Statement insert(db.get(), "INSERT INTO playlists(name,name_key) VALUES (?,?) "
                                    "ON CONFLICT(name_key) DO NOTHING RETURNING id");
    insert.bind(1, name);
    insert.bind(2, nameKey(name));
    if (!insert.step())
        throw std::runtime_error("Ya hay una lista con ese nombre.");
    const auto id = insert.integer(0);
    insert.finish();
    return id;
}

void Catalog::rename(Id list, const std::string &name)
{
    sql::Transaction write(db.get());
    const auto key = nameKey(name);
    sql::Statement existing(db.get(), "SELECT id FROM playlists WHERE name_key=? AND id<>?");
    existing.bind(1, key);
    existing.bind(2, list);
    if (existing.step())
        throw std::runtime_error("Ya hay una lista con ese nombre.");
    sql::Statement update(db.get(),
                          "UPDATE playlists SET name=?,name_key=? WHERE id=? AND name_key<>''");
    update.bind(1, name);
    update.bind(2, key);
    update.bind(3, list);
    update.finish();
    requireChange(db.get());
    write.commit();
}

void Catalog::erase(Id list)
{
    sql::Statement remove(db.get(), "DELETE FROM playlists WHERE id=? AND name_key<>''");
    remove.bind(1, list);
    remove.finish();
    requireChange(db.get());
}

void Catalog::append(Id list, Id track)
{
    sql::Transaction write(db.get());
    sql::Statement insert(db.get(), "INSERT INTO playlist_items(playlist,track,position) "
                                    "SELECT id,?,? FROM playlists WHERE id=? AND name_key<>''");
    insert.bind(1, track);
    insert.bind(2, nextPosition(db.get(), list));
    insert.bind(3, list);
    insert.finish();
    requireChange(db.get());
    write.commit();
}

void Catalog::enqueue(std::span<const TrackRef> tracks)
{
    if (tracks.empty())
        return;
    constexpr std::size_t kMaxBatch = 4096;
    if (tracks.size() > kMaxBatch)
        throw std::runtime_error("Selecciona hasta 4096 pistas para añadir a la cola.");
    sql::Transaction write(db.get());
    const auto list = upNextId(db.get());
    const auto start = nextPosition(db.get(), list);
    if (start > INT64_MAX - static_cast<Id>(tracks.size() - 1))
        throw std::runtime_error("La cola A continuación alcanzó su tamaño máximo.");
    sql::Statement insert(db.get(), R"SQL(
        INSERT INTO playlist_items(playlist,track,position)
        SELECT ?1,id,?2 FROM tracks WHERE id=?3 AND revision=?4 AND status=?5
        AND protected_content=0
    )SQL");
    for (std::size_t index = 0; index < tracks.size(); ++index)
    {
        const auto &track = tracks[index];
        insert.bind(1, list);
        insert.bind(2, start + static_cast<Id>(index));
        insert.bind(3, track.id);
        insert.bind(4, track.revision);
        insert.bind(5, static_cast<Id>(Status::available));
        insert.finish();
        if (sqlite3_changes(db.get()) != 1)
            throw std::runtime_error(
                "Una pista cambió o ya no está disponible. Revisa la selección.");
        insert.reset();
    }
    write.commit();
}

void Catalog::move(Id item, int delta)
{
    if (delta != -1 && delta != 1)
        throw std::runtime_error("El desplazamiento en la lista no es válido.");
    sql::Transaction write(db.get());
    sql::Statement current(db.get(), "SELECT playlist,position FROM playlist_items WHERE id=?");
    current.bind(1, item);
    if (!current.step())
        throw std::runtime_error("La pista ya no está en la lista.");
    const auto list = current.integer(0);
    const auto position = current.integer(1);
    current.finish();

    sql::Statement neighbor(
        db.get(), delta > 0
                      ? "SELECT id,position FROM playlist_items WHERE playlist=? AND position>? "
                        "ORDER BY position ASC LIMIT 1"
                      : "SELECT id,position FROM playlist_items WHERE playlist=? AND position<? "
                        "ORDER BY position DESC LIMIT 1");
    neighbor.bind(1, list);
    neighbor.bind(2, position);
    if (neighbor.step())
    {
        const auto other = neighbor.integer(0);
        const auto target = neighbor.integer(1);
        neighbor.finish();
        setPosition(db.get(), item, nextPosition(db.get(), list));
        setPosition(db.get(), other, position);
        setPosition(db.get(), item, target);
    }
    write.commit();
}

void Catalog::drop(Id item)
{
    sql::Statement remove(db.get(), "DELETE FROM playlist_items WHERE id=?");
    remove.bind(1, item);
    remove.finish();
    requireChange(db.get());
}

auto Catalog::memory() -> Memory
{
    sql::Statement select(
        db.get(),
        std::string("SELECT ") + kTrackColumns +
            ",s.deck,s.revision,s.frame,s.rate FROM saved_decks s JOIN tracks t ON s.track=t.id" +
            analysisJoin());
    Memory result{};
    while (select.step())
    {
        const auto deck = static_cast<std::size_t>(select.integer(kTrackColumnCount));
        result.at(deck) =
            Saved{readTrack(select), select.integer(kTrackColumnCount + 2),
                  select.real(kTrackColumnCount + 3), select.integer(kTrackColumnCount + 1)};
    }
    return result;
}

void Catalog::save(const Memory &decks)
{
    sql::Transaction write(db.get());
    sql::execute(db.get(), "DELETE FROM saved_decks");
    for (std::size_t deck = 0; deck < decks.size(); ++deck)
        if (const auto &saved = decks.at(deck))
            writeDeck(db.get(), static_cast<Id>(deck), *saved);
    write.commit();
}
} // namespace dj::library
