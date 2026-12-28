#include "infrastructure/catalog/Catalog.h"

#include <algorithm>
#include <utility>

namespace dj::library
{
namespace
{
constexpr std::size_t kAlternativeCount = 3;

void offer(std::vector<Suggestion> &ranked, Track &track, const SuggestionReason &score,
           std::size_t limit, const std::function<bool(const Track &)> &available)
{
    const auto duplicate = limit == 1
                               ? ranked.end()
                               : std::ranges::find_if(ranked, [&](const Suggestion &prior)
                                                      { return sameTrack(prior.track, track); });
    if (duplicate != ranked.end() && !betterSuggestion(score, duplicate->reason))
        return;

    const auto better = [&](const Suggestion &prior)
    { return betterSuggestion(score, prior.reason); };
    if (duplicate == ranked.end() && ranked.size() == limit && !better(ranked.back()))
        return;
    if (available && !available(track))
        return;

    if (duplicate != ranked.end())
        ranked.erase(duplicate);
    else if (ranked.size() == limit)
        ranked.pop_back();
    const auto position = std::ranges::find_if(ranked, better);
    ranked.insert(position, Suggestion{std::move(track), score});
}
} // namespace

auto Catalog::suggest(const Query &query, const SuggestionReference &reference,
                      const std::function<bool()> &cancelled,
                      const std::function<bool(const Track &)> &available)
    -> std::optional<Suggestion>
{
    auto result = rankSuggestions(query, reference, cancelled, available, 1);
    if (!result || result->empty())
        return {};
    return std::move(result->front());
}

auto Catalog::suggestions(const Query &query, const SuggestionReference &reference,
                          const std::function<bool()> &cancelled,
                          const std::function<bool(const Track &)> &available)
    -> std::optional<std::vector<Suggestion>>
{
    return rankSuggestions(query, reference, cancelled, available, kAlternativeCount);
}

auto Catalog::rankSuggestions(const Query &query, const SuggestionReference &reference,
                              const std::function<bool()> &cancelled,
                              const std::function<bool(const Track &)> &available,
                              std::size_t limit) -> std::optional<std::vector<Suggestion>>
{
    std::vector<Suggestion> ranked;
    if (!std::isfinite(reference.bpm) || reference.bpm <= 0.)
        return ranked;
    ranked.reserve(limit);
    auto selection = query;
    selection.offset = 0;
    selection.anchor = 0;
    for (;;)
    {
        if (cancelled && cancelled())
            return {};
        auto batch = page(selection);
        for (auto &track : batch.rows)
        {
            if (cancelled && cancelled())
                return {};
            if (const auto score = scoreSuggestion(reference, track))
                offer(ranked, track, *score, limit, available);
        }
        const auto count = static_cast<int>(batch.rows.size());
        if (count == 0 || count >= batch.total - selection.offset)
            break;
        selection.offset += count;
    }
    if (cancelled && cancelled())
        return {};
    return ranked;
}
} // namespace dj::library
