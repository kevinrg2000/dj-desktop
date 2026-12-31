#include "app/Library.h"
#include "app/LiveControls.h"

#include <cmath>
#include <utility>

namespace dj::library
{
namespace
{
auto measuredActivity(const std::shared_ptr<const Track> &track) -> std::optional<double>
{
    return track && track->analysis ? track->analysis->energy : std::nullopt;
}
} // namespace

auto Library::loadedCues(const Track &track) const -> std::optional<LoadedCues>
{
    if (!live)
        return {};
    for (const auto &side : live->decks)
        if (side.marksReady && side.markSource && side.markSource->path == track.path &&
            sameSource(*side.markSource, track))
            return LoadedCues{side.marks, side.importedCues};
    return {};
}

void Library::search(Query query)
{
    suggestionTicket = 0;
    suggesting = false;
    suggestion = {};
    searching = true;
    worker().query(std::move(query));
}

auto Library::canSuggest(audio::Deck deck) const -> bool
{
    const auto i = static_cast<std::size_t>(deck);
    if (!live || i >= loaded.size() || !ready || importing || searching || suggesting ||
        !page.total)
        return false;
    const auto &side = live->decks[i];
    return side.trackReady && side.effectiveTempo() > 0. && std::isfinite(side.effectiveTempo());
}

auto Library::referenceKey(std::size_t i) const -> int
{
    const auto &side = live->decks[i];
    return loaded[i] && loaded[i]->analysis
               ? pitchedKey(loaded[i]->analysis->key, side.speed(), side.sound.keyLock)
               : -1;
}

auto Library::deckTone(const app::ViewState &view, std::size_t index) const -> DeckTone
{
    const auto &track = view.tracks[index];
    if (!live || !track.source || !track.source->analysis || track.loading ||
        track.generation == 0 || track.generation != view.engine.decks[index].loadGeneration)
        return {};
    const auto &side = live->decks[index];
    if (side.generation != track.generation || !side.trackReady)
        return {};
    const auto key = track.source->analysis->key;
    const auto speed = side.speed();
    if (!validKey(key) || !std::isfinite(speed) || speed <= 0.F)
        return {};
    const auto pitched = pitchedKey(key, speed, side.sound.keyLock);
    return {pitched, pitched < 0};
}

void Library::validateSuggestion()
{
    if (!suggestionTicket)
        return;
    const auto i = static_cast<std::size_t>(suggestionDeck);
    if (!live || !live->decks[i].trackReady || live->decks[i].effectiveTempo() != suggestionBpm ||
        referenceKey(i) != suggestionKey || measuredActivity(loaded[i]) != suggestionEnergy)
        clearSuggestion();
}

auto Library::suggest(audio::Deck deck) -> bool
{
    if (!canSuggest(deck))
        return false;
    const auto i = static_cast<std::size_t>(deck);
    const auto &side = live->decks[i];
    SuggestionReference ref;
    ref.bpm = side.effectiveTempo();
    ref.key = referenceKey(i);
    ref.energy = measuredActivity(loaded[i]);
    const auto advance = suggestion.match && suggestionDeck == deck && suggestionBpm == ref.bpm &&
                         suggestionKey == ref.key && suggestionEnergy == ref.energy;
    suggestionDeck = deck;
    suggestionBpm = ref.bpm;
    suggestionKey = ref.key;
    suggestionEnergy = ref.energy;
    for (std::size_t j = 0; j < loaded.size(); ++j)
        if (loaded[j])
            ref.excluded[j] = *loaded[j];
    suggestionTicket = worker().suggest(deck, std::move(ref), advance);
    suggesting = suggestionTicket != 0;
    suggestion = {};
    return suggesting;
}

void Library::clearSuggestion()
{
    if (!suggestionTicket)
        return;
    if (suggesting)
        worker().cancelSuggestion(page.offset);
    suggestionTicket = 0;
    suggesting = false;
    suggestion = {};
}
} // namespace dj::library
