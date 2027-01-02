#include "app/Library.h"

#include "app/CatalogWorker.h"
#include "app/OutputPreferences.h"
#include "app/SessionText.h"
#include "app/Text.h"
#include "infrastructure/MediaInfo.h"
#include "infrastructure/catalog/Catalog.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace dj::library
{
namespace
{
auto location(const std::filesystem::path &selected) -> std::filesystem::path
{
#if DJ_ISOLATED_TESTS
    return selected.empty() ? ":memory:" : selected;
#else
    if (!selected.empty())
        return selected;
    auto root = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
#if JUCE_MAC
    root = root.getChildFile("Application Support");
#endif
    const auto path =
        root.getChildFile("DJ Desktop/Library/catalog.sqlite3").getFullPathName().toStdString();
    return std::u8string(path.begin(), path.end());
#endif
}

auto marksLocation(const std::filesystem::path &selected) -> std::filesystem::path
{
    if (!selected.empty())
        return {};
    const auto file = app::OutputPreferences::location();
    if (file == juce::File{})
        return {};
    const auto path = file.getSiblingFile("marks.sqlite3").getFullPathName().toStdString();
    return std::u8string(path.begin(), path.end());
}

auto eligible(const std::optional<Saved> &saved) -> bool
{
    return saved && saved->track.status == Status::available &&
           saved->revision == saved->track.revision && saved->frame >= 0 &&
           (saved->rate == 44100 || saved->rate == 48000);
}

} // namespace

struct Library::Impl
{
    Impl(app::Session &owner, const std::filesystem::path &database)
        : session(owner),
          worker(location(database), owner.preferFileAnalysis(), marksLocation(database))
    {
    }

    void edit(Library &model, CatalogWorker::Change change)
    {
        if (!model.ready || !worker.submit(std::move(change)))
            model.notice = tr("Biblioteca ocupada. Intenta de nuevo.");
        dirty = true;
    }

    void acknowledge(Library &model, const app::ViewState &view, std::size_t i)
    {
        if (!restoring[i])
            return;
        const auto &track = view.tracks[i];
        const auto &deck = view.engine.decks[i];
        const bool same = track.generation == restoring[i];
        if (same && (track.loading || deck.commandPending))
            return;
        outcome[i] = same && track.source && deck.loadGeneration == restoring[i] &&
                             deck.state == audio::State::paused && !deck.playRequested
                         ? 2
                         : 3;
        restoring[i] = 0;
        model.notice = app::detail::restorationMessage(outcome);
        if (outcome[i] == 3)
            worker.refresh();
        dirty = true;
    }

    void sync(Library &model, const app::ViewState &view, std::size_t i)
    {
        const auto deck = static_cast<audio::Deck>(i);
        const auto &info = view.tracks[i];
        const auto &match = matches[i];
        const auto &state = view.engine.decks[i];
        const bool save = model.ready && match && info.source &&
                          match->status == Status::available && match->path == info.source->path &&
                          sameSource(*match, *info.source) &&
                          info.generation == state.loadGeneration && !state.commandPending &&
                          session.canSave(deck);
        const bool restore =
            model.ready && eligible(model.sources.saved[i]) && session.canRestore(deck);
        dirty |= save != model.canSave[i] || restore != model.canRestore[i] ||
                 model.names[i] != info.name;
        model.canSave[i] = save;
        model.canRestore[i] = restore;
        model.positions[i] = state.positionSeconds;
        model.names[i] = info.name;
        model.paths[i] = info.file.getFullPathName();
        generations[i] = info.generation;
        rates[i] = info.sampleRate;
        frames[i] = info.frames;
        acknowledge(model, view, i);
    }

    app::Session &session;
    CatalogWorker worker;
    ActivePaths current;
    std::array<std::optional<Track>, 2> matches;
    std::array<std::uint64_t, 2> generations{}, frames{}, restoring{}, reviewed{};
    std::array<double, 2> rates{};
    std::array<int, 2> outcome{};
    Memory reviewedMemory;
    std::uint64_t retryCompleted{};
    bool dirty{}, reviewing{};
};

Library::Library(app::Session &session, std::filesystem::path database)
    : impl(std::make_unique<Impl>(session, database))
{
}
Library::~Library() { stopHistory(); }

auto Library::worker() -> CatalogWorker & { return impl->worker; }
auto Library::sessionForHistory() -> app::Session & { return impl->session; }

auto Library::update(const app::ViewState &view) -> bool
{
    ActivePaths current;
    for (std::size_t i = 0; i < current.size(); ++i)
    {
        const auto &info = view.tracks[i];
        if (info.generation != impl->generations[i] || loaded[i] != info.source)
            clearSuggestion();
        loaded[i] = info.source;
        if (info.source)
            current[i] = info.source->path;
    }
    validateSuggestion();
    if (current != impl->current)
    {
        impl->current = current;
        identifying = impl->worker.identify(std::move(current));
        impl->dirty = true;
    }
    if (auto result = impl->worker.take())
    {
        identifying = false;
        receipts = result->receipts;
        ready = result->ready;
        importing = result->importing;
        const bool wasAnalyzing = analyzing;
        analyzing = result->analyzing;
        analyzed = result->analyzed;
        analysisTotal = result->analysisTotal;
        analysisErrors = result->analysisErrors;
        reused = result->reused;
        reanalysis = std::move(result->reanalysis);
        if (suggestionTicket && (!ready || result->suggestion.ticket == suggestionTicket))
        {
            suggesting = false;
            suggestion = std::move(result->suggestion);
            if (suggestion.invalidated)
                clearSuggestion();
        }
        searching = false;
        sources = std::move(result->sources);
        actions = result->actions;
        page = std::move(result->page);
        impl->matches = std::move(result->matches);
        const bool retried =
            std::exchange(impl->retryCompleted, result->retryCompleted) != result->retryCompleted;
        if (!result->message.empty())
            notice = tr(result->message.c_str());
        else if (analyzing)
            notice = tr("Análisis ") + juce::String(analyzed) + "/" + juce::String(analysisTotal);
        else if (retried)
            notice = app::detail::retrySummary(result->incomplete, analysisErrors);
        else if (wasAnalyzing && analyzed == analysisTotal)
            notice = juce::String(analyzed - analysisErrors) + tr(" listas · ") +
                     juce::String(analysisErrors) + tr(" errores");
        if (queueEditing() && (!ready || result->queue.ticket == queueTicket))
            receiveQueue(ready ? result->queue : QueueReceipt{.ticket = queueTicket});
        impl->dirty = true;
    }
    updateHistory(view);
    for (std::size_t i = 0; i < names.size(); ++i)
        impl->sync(*this, view, i);
    return std::exchange(impl->dirty, false);
}

auto Library::match(std::size_t i) const -> const std::optional<Track> &
{
    return impl->matches.at(i);
}

auto Library::saveGrid(std::size_t i, const Track &track, std::optional<grid::BeatGrid> value)
    -> std::uint64_t
{
    return ready && !identifying ? impl->worker.saveGrid(i, track, value) : 0;
}

void Library::add(std::vector<juce::File> files)
{
    std::vector<std::string> selected;
    std::ranges::transform(files, std::back_inserter(selected),
                           [](const auto &file) { return file.getFullPathName().toStdString(); });
    onImport(ready && impl->worker.add(std::move(selected)));
}

void Library::addSelection(ImportSelection items)
{
    onImport(ready && impl->worker.addSelection(std::move(items)));
}

void Library::onImport(bool accepted)
{
    importing |= accepted;
    notice = accepted ? tr("Preparando la importación…")
                      : tr("Revisa la selección y espera a que termine la importación anterior.");
    impl->dirty = true;
}

void Library::cancel() { impl->worker.cancel(); }
void Library::refresh() { impl->worker.refresh(); }
void Library::retryIncomplete() { impl->worker.retryIncomplete(); }
void Library::reanalyzeAll() { impl->worker.reanalyzeAll(); }
auto Library::reanalyzeSelection(std::vector<Track> tracks) -> std::uint64_t
{
    return impl->worker.reanalyzeSelection(std::move(tracks));
}
void Library::clear()
{
    stopHistory();
    cancel();
    impl->edit(*this,
               [](Catalog &db)
               {
                   db.clear();
                   return "Biblioteca vaciada. Los archivos se conservan.";
               });
}
void Library::favorite(Id id, bool enabled)
{
    impl->edit(*this,
               [=](Catalog &db)
               {
                   db.favorite(id, enabled);
                   return enabled ? "Añadida a favoritas." : "Retirada de favoritas.";
               });
}
void Library::remove(Id id)
{
    impl->edit(*this,
               [=](Catalog &db)
               {
                   db.remove(id);
                   return "Pista retirada. El archivo se conserva.";
               });
}
void Library::relink(const Track &track, const juce::File &file)
{
    impl->edit(
        *this,
        [track, path = file.getFullPathName().toStdString(), worker = &impl->worker](Catalog &db)
        {
            auto replacement = inspect(path, true);
            if (replacement.status != Status::available)
                return "Archivo no disponible o incompatible. Comprueba el original.";
            if (!sameSource(track, replacement) &&
                (replacement.size != track.size || replacement.rate != track.rate ||
                 std::abs(replacement.seconds - track.seconds) > 0.1))
                return "El archivo no coincide. Revisa el tamaño y la duración.";
            db.relink(track.id, track.revision, replacement);
            worker->resumeAnalysis();
            return "Referencia actualizada. Se conservan las listas.";
        });
}
void Library::create(juce::String name)
{
    impl->edit(*this,
               [text = name.trim().toStdString()](Catalog &db)
               {
                   db.create(text);
                   return "Lista creada.";
               });
}
void Library::rename(Id id, juce::String name)
{
    impl->edit(*this,
               [id, text = name.trim().toStdString()](Catalog &db)
               {
                   db.rename(id, text);
                   return "Nombre actualizado.";
               });
}
void Library::erase(Id list)
{
    impl->edit(*this,
               [=](Catalog &db)
               {
                   db.erase(list);
                   return "Lista eliminada. Las pistas se conservan.";
               });
}
void Library::append(Id list, Id id)
{
    impl->edit(*this,
               [=](Catalog &db)
               {
                   db.append(list, id);
                   return "Pista añadida a la lista.";
               });
}
void Library::move(Id item, int delta)
{
    impl->edit(*this,
               [=](Catalog &db)
               {
                   db.move(item, delta);
                   return "Orden actualizado.";
               });
}
void Library::drop(Id item)
{
    impl->edit(*this,
               [=](Catalog &db)
               {
                   db.drop(item);
                   return "Pista retirada solo de esta lista.";
               });
}
void Library::forget()
{
    impl->edit(*this,
               [](Catalog &db)
               {
                   db.save({});
                   return "Sesión eliminada. Los decks se conservan.";
               });
}

void Library::beginSessionReview()
{
    impl->reviewing = true;
    impl->reviewedMemory = sources.saved;
    for (const auto deck : {audio::Deck::a, audio::Deck::b})
        impl->reviewed[static_cast<std::size_t>(deck)] = impl->session.activity(deck);
}

void Library::save(bool a, bool b)
{
    if (!a && !b)
        return;
    const auto snapshot = impl->session.snapshot();
    Memory selection;
    const std::array chosen{a, b};
    for (const auto deck : {audio::Deck::a, audio::Deck::b})
    {
        const auto i = static_cast<std::size_t>(deck);
        if (!chosen[i])
            continue;
        const auto &state = snapshot.decks[i];
        const double position = state.positionSeconds * impl->rates[i];
        if (!canSave[i] || !impl->session.canSave(deck) || state.commandPending ||
            impl->generations[i] != state.loadGeneration || !std::isfinite(position) ||
            position < 0 || position > static_cast<double>(impl->frames[i]) + 0.5 ||
            (impl->reviewing && impl->reviewed[i] != impl->session.activity(deck)))
        {
            notice = tr("El deck cambió. Revisa la selección antes de guardar.");
            impl->dirty = true;
            return;
        }
        const auto &row = *impl->matches[i];
        selection[i] = Saved{row, std::llround(position), impl->rates[i], row.revision};
    }
    impl->edit(*this,
               [selection](Catalog &db)
               {
                   for (const auto &saved : selection)
                       if (saved && !sameSource(saved->track, inspect(saved->track.path, false)))
                           return "Pista ausente o modificada. Se conserva la sesión anterior.";
                   db.save(selection);
                   return "Sesión guardada en este equipo.";
               });
}

void Library::restore(bool a, bool b)
{
    const std::array chosen{a, b};
    impl->outcome = {};
    for (const auto deck : {audio::Deck::a, audio::Deck::b})
    {
        const auto i = static_cast<std::size_t>(deck);
        if (!chosen[i])
            continue;
        const auto &saved = sources.saved[i];
        const auto &prior = impl->reviewedMemory[i];
        const bool unchanged =
            !impl->reviewing ||
            (prior && saved && prior->track.id == saved->track.id &&
             prior->revision == saved->revision && prior->frame == saved->frame &&
             impl->reviewed[i] == impl->session.activity(deck));
        if (canRestore[i] && unchanged && eligible(saved) && !impl->restoring[i])
            impl->restoring[i] = impl->session.restore(
                deck, juce::File(juce::String::fromUTF8(saved->track.path.c_str())),
                static_cast<std::uint64_t>(saved->frame), saved->rate, saved->track);
        impl->outcome[i] = impl->restoring[i] ? 1 : 3;
    }
    notice = app::detail::restorationMessage(impl->outcome);
    impl->dirty = true;
}
} // namespace dj::library
