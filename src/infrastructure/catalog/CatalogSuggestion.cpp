#include "infrastructure/catalog/Catalog.h"

#include <utility>

namespace dj::library
{
auto Catalog::suggest(const Query &query, const SuggestionReference &reference,
                      const std::function<bool()> &cancelled,
                      const std::function<bool(const Track &)> &available)
    -> std::optional<Suggestion>
{
    if (!std::isfinite(reference.bpm) || reference.bpm <= 0.)
        return {};
    auto selection = query;
    selection.offset = 0;
    selection.anchor = 0;
    std::optional<Suggestion> best;
    for (;;)
    {
        if (cancelled && cancelled())
            return {};
        auto batch = page(selection);
        for (auto &track : batch.rows)
        {
            if (cancelled && cancelled())
                return {};
            const auto score = scoreSuggestion(reference, track);
            if (score && (!best || betterSuggestion(*score, best->reason)) &&
                (!available || available(track)))
                best = Suggestion{std::move(track), *score};
        }
        const auto count = static_cast<int>(batch.rows.size());
        if (count == 0 || count >= batch.total - selection.offset)
            break;
        selection.offset += count;
    }
    return cancelled && cancelled() ? std::nullopt : best;
}
} // namespace dj::library
