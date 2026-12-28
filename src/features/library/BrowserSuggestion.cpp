#include "features/library/TrackBrowser.h"

#include "app/Text.h"

#include <algorithm>

namespace dj::ui
{
namespace
{
auto label(audio::Deck deck) -> juce::String { return deck == audio::Deck::a ? "A" : "B"; }

auto relationship(library::HarmonicRelation value) -> juce::String
{
    using library::HarmonicRelation;
    switch (value)
    {
    case HarmonicRelation::same:
        return tr("Mismo tono");
    case HarmonicRelation::relative:
        return tr("Relativa");
    case HarmonicRelation::fourthOrFifth:
        return tr("Cuarta o quinta");
    case HarmonicRelation::unknown:
    case HarmonicRelation::other:
        return tr("Solo tempo");
    }
    return {};
}

auto rowKey(const library::Track &track) -> library::Id
{
    return track.item ? track.item : track.id;
}
} // namespace

auto TrackBrowser::canSuggest(audio::Deck deck) const -> bool
{
    return source.kind != Origin::temporary && !sourceCursor && libraryModel.ready &&
           !libraryModel.searching && !libraryModel.suggesting && !movingItem && pendingRow < 0 &&
           query.text == search.getText().trim().toRawUTF8() && libraryModel.canSuggest(deck);
}

void TrackBrowser::suggestNext(audio::Deck deck)
{
    if (!canSuggest(deck))
        return;
    cancelLoadConfirmation();
    libraryModel.suggest(deck);
    updateFooter();
}

void TrackBrowser::applySuggestion()
{
    const auto &result = libraryModel.suggestion;
    if (!result.ticket || !result.match)
    {
        table.setSuggestion(0, {});
        return;
    }
    if (result.ticket == displayedSuggestion)
        return;
    const auto key = rowKey(result.match->track);
    const auto &rows = libraryModel.page.rows;
    const auto row =
        std::ranges::find_if(rows, [key](const auto &track) { return rowKey(track) == key; });
    if (row == rows.end())
        return;
    const juce::ScopedValueSetter updating{updatingRows, true};
    cancelLoadConfirmation();
    displayedSuggestion = result.ticket;
    const auto fraction = juce::String(result.index + 1) + "/" + juce::String(result.count);
    table.setSuggestion(key, tr("Con ") + label(result.deck) + tr(" · ") + fraction);
    table.select(static_cast<int>(row - rows.begin()));
    table.focusSelection();
}

void TrackBrowser::clearSuggestion()
{
    if (libraryModel.suggesting || libraryModel.suggestion.ticket)
        libraryModel.clearSuggestion();
    displayedSuggestion = 0;
    table.setSuggestion(0, {});
}

auto TrackBrowser::suggestionNotice(bool compact) const -> juce::String
{
    if (libraryModel.suggesting)
        return tr("Buscando siguiente pista…");
    const auto &result = libraryModel.suggestion;
    if (!result.ticket)
        return {};
    if (result.failed)
        return tr("No se pudo buscar. Reintenta en Acciones");
    if (!result.match)
        return tr("Sin sugerencias en esta vista");
    const auto &reason = result.match->reason;
    const auto delta = reason.bpm - result.referenceBpm;
    const auto formatted = gainText(delta);
    const auto fraction = juce::String(result.index + 1) + "/" + juce::String(result.count);
    const auto detail = relationship(reason.harmony);
    const auto concise = fraction + tr(" · ") + formatted;
    const auto wide = label(result.deck) + tr(" · ") + concise + tr(" BPM · ") + detail;
    const auto width = std::clamp(getWidth() * 17 / 100, 168, 310) - 16;
    if (!compact || !docked ||
        juce::GlyphArrangement::getStringWidthInt(style::font(12.0F), wide) <= width)
        return wide;
    const auto withUnit = concise + tr(" BPM · ") + detail;
    return juce::GlyphArrangement::getStringWidthInt(style::font(12.0F), withUnit) <= width
               ? withUnit
               : concise + tr(" · ") + detail;
}
} // namespace dj::ui
