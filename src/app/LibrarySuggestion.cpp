#include "app/Library.h"
#include "app/LiveControls.h"

#include <cmath>
#include <utility>

namespace dj::library
{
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

auto Library::suggest(audio::Deck deck) -> bool
{
    if (!canSuggest(deck))
        return false;
    const auto i = static_cast<std::size_t>(deck);
    const auto &side = live->decks[i];
    SuggestionReference ref;
    ref.bpm = side.effectiveTempo();
    if (loaded[i] && loaded[i]->analysis)
        ref.key = pitchedKey(loaded[i]->analysis->key, side.speed(), side.sound.keyLock);
    for (std::size_t j = 0; j < loaded.size(); ++j)
        if (loaded[j])
            ref.excluded[j] = *loaded[j];
    suggestionTicket = worker().suggest(deck, std::move(ref));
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
