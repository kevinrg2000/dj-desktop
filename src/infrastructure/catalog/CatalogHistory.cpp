#include "infrastructure/catalog/Catalog.h"

namespace dj::library
{
auto Catalog::startHistory(Id startedAt) -> Id
{
    if (startedAt <= 0)
        throw std::runtime_error("La fecha de la sesión no es válida.");
    sql::Statement start(db.get(), "INSERT INTO history_sessions(started_at) VALUES(?1)");
    start.bind(1, startedAt);
    start.finish();
    return sqlite3_last_insert_rowid(db.get());
}

void Catalog::appendHistory(Id session, TrackRef track, int deck, Id playedAt)
{
    if (session <= 0 || track.id <= 0 || track.revision <= 0 || deck < 0 || deck > 1 ||
        playedAt <= 0)
        throw std::runtime_error("La aparición del historial no es válida.");
    sql::Statement add(db.get(), R"SQL(
        INSERT INTO history_items(session,track,deck,played_at)
        SELECT s.id,t.id,?1,?2 FROM history_sessions s JOIN tracks t ON t.id=?3 AND t.revision=?4
        WHERE s.id=?5 AND ?2>=s.started_at AND t.protected_content=0
    )SQL");
    add.bind(1, static_cast<Id>(deck));
    add.bind(2, playedAt);
    add.bind(3, track.id);
    add.bind(4, track.revision);
    add.bind(5, session);
    add.finish();
    if (sqlite3_changes(db.get()) != 1)
        throw std::runtime_error("La pista o la sesión ya no está disponible.");
}

void Catalog::eraseHistory(Id session)
{
    sql::Statement erase(db.get(), "DELETE FROM history_sessions WHERE id=?1");
    erase.bind(1, session);
    erase.finish();
    if (sqlite3_changes(db.get()) != 1)
        throw std::runtime_error("La sesión ya no está disponible.");
}

auto Catalog::historySessions() -> std::vector<HistorySession>
{
    sql::Statement rows(db.get(), R"SQL(
        SELECT s.id,s.started_at,count(h.id) FROM history_sessions s
        LEFT JOIN history_items h ON h.session=s.id GROUP BY s.id
        ORDER BY s.started_at DESC,s.id DESC
    )SQL");
    std::vector<HistorySession> sessions;
    while (rows.step())
        sessions.push_back({rows.integer(0), rows.integer(1), static_cast<int>(rows.integer(2))});
    return sessions;
}
} // namespace dj::library
