#include "infrastructure/catalog/Catalog.h"

#include <algorithm>
#include <utility>

namespace dj::library
{
namespace
{
constexpr std::size_t kAlternativeCount = 3;

template <typename Better, typename Available>
void offer(std::vector<Suggestion> &ranked, const Track &track, const SuggestionReason &score,
           std::size_t limit, Better better, Available available)
{
    const auto duplicate = limit == 1
                               ? ranked.end()
                               : std::ranges::find_if(ranked, [&](const Suggestion &prior)
                                                      { return sameTrack(prior.track, track); });
    if (duplicate != ranked.end() && !better(score, duplicate->reason))
        return;

    const auto precedes = [&](const Suggestion &prior) { return better(score, prior.reason); };
    if (duplicate == ranked.end() && ranked.size() == limit && !precedes(ranked.back()))
        return;
    if (!available(track))
        return;

    if (duplicate != ranked.end())
        ranked.erase(duplicate);
    else if (ranked.size() == limit)
        ranked.pop_back();
    const auto position = std::ranges::find_if(ranked, precedes);
    ranked.insert(position, Suggestion{track, score});
}

[[nodiscard]] auto tied(const SuggestionReason &a, const SuggestionReason &b) -> bool
{
    return !betterSuggestion(a, b) && !betterSuggestion(b, a);
}

class CompatibilityTies
{
  public:
    void consider(const Track &track, const SuggestionReason &reason, std::size_t limit,
                  const SuggestionReference &reference,
                  const std::function<bool(const Track &)> &available)
    {
        std::optional<bool> checked;
        const auto usable = [&](const Track &value)
        {
            if (!checked)
                checked = !available || available(value);
            return *checked;
        };
        offer(ranked, track, reason, limit, betterSuggestion, usable);
        if (!reference.energy || !validEnergy(*reference.energy) || !relevant(reason))
            return;

        auto &group = groupFor(reason);
        if (group.incomplete)
            return;
        if (!reason.energy)
        {
            group.incomplete = usable(track);
            return;
        }
        const auto closer =
            [target = *reference.energy](const SuggestionReason &a, const SuggestionReason &b)
        {
            return std::abs(a.energy.value() - target) + 1e-12 <
                   std::abs(b.energy.value() - target);
        };
        offer(group.byEnergy, track, reason, limit, closer, usable);
    }

    auto result() -> std::vector<Suggestion>
    {
        for (auto &item : ranked)
        {
            auto group = find(item.reason);
            if (group != groups.end() && !group->incomplete && group->next < group->byEnergy.size())
                item = std::move(group->byEnergy[group->next++]);
        }
        return std::move(ranked);
    }

  private:
    struct Group
    {
        SuggestionReason compatibility;
        std::vector<Suggestion> byEnergy;
        std::size_t next{};
        bool incomplete{};
    };

    auto relevant(const SuggestionReason &reason) const -> bool
    {
        return std::ranges::any_of(ranked, [&](const Suggestion &candidate)
                                   { return tied(candidate.reason, reason); });
    }

    // A compatibility group that drops below the top three cannot re-enter.
    // Retain the original order until the last page confirms a complete tie.
    auto groupFor(const SuggestionReason &reason) -> Group &
    {
        const auto known = find(reason);
        if (known != groups.end())
            return *known;
        std::erase_if(groups, [&](const Group &prior) { return !relevant(prior.compatibility); });
        return groups.emplace_back(Group{reason, {}});
    }

    std::vector<Suggestion> ranked;
    auto find(const SuggestionReason &reason) -> std::vector<Group>::iterator
    {
        return std::ranges::find_if(groups,
                                    [&](const Group &g) { return tied(g.compatibility, reason); });
    }

    std::vector<Group> groups;
};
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
    if (!std::isfinite(reference.bpm) || reference.bpm <= 0.)
        return std::vector<Suggestion>{};

    CompatibilityTies ties;
    auto selection = query;
    selection.offset = 0;
    selection.anchor = 0;
    selection.continuous = false;
    for (;;)
    {
        if (cancelled && cancelled())
            return {};
        const auto batch = page(selection);
        for (const auto &track : batch.rows)
        {
            if (cancelled && cancelled())
                return {};
            if (const auto score = scoreSuggestion(reference, track))
                ties.consider(track, *score, limit, reference, available);
        }
        const auto count = static_cast<int>(batch.rows.size());
        if (count == 0 || count >= batch.total - selection.offset)
            break;
        selection.offset += count;
    }
    if (cancelled && cancelled())
        return {};
    return ties.result();
}
} // namespace dj::library
