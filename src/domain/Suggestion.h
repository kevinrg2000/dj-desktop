#pragma once

#include "domain/Catalog.h"

#include <cmath>

namespace dj::library
{
enum class SuggestionGroup
{
    closeHarmonic,
    closeTempo,
    withinEight,
    farther
};
enum class HarmonicRelation
{
    unknown,
    same,
    relative,
    fourthOrFifth,
    other
};

struct SuggestionReference
{
    double bpm{};
    int key{-1};
    std::array<std::optional<Track>, 2> excluded{};
    std::optional<double> energy{};
};

struct SuggestionReason
{
    SuggestionGroup group{};
    HarmonicRelation harmony{};
    double bpm{}, percent{};
    bool manualGrid{};
    std::optional<double> energy{};
};

struct Suggestion
{
    Track track;
    SuggestionReason reason;
};

inline constexpr int kFifthsSectors = 12;
inline constexpr int kFifthSemitones = 7;
inline constexpr int kRelativeMinorSemitones = 9;

struct FifthsPosition
{
    int sector{}; // Clockwise from C major and A minor at the top.
    bool minor{};
    auto operator==(const FifthsPosition &) const -> bool = default;
};

[[nodiscard]] inline auto validKey(int key) -> bool { return key >= 0 && key < 24; }

[[nodiscard]] inline auto fifthsPosition(int key) -> std::optional<FifthsPosition>
{
    if (!validKey(key))
        return {};
    const bool minor = key >= kFifthsSectors;
    const auto majorOffset = minor ? key - kRelativeMinorSemitones : key;
    // Multiplication by seven is its own inverse modulo twelve.
    return FifthsPosition{majorOffset * kFifthSemitones % kFifthsSectors, minor};
}

[[nodiscard]] inline auto keyAtFifthsPosition(FifthsPosition position) -> std::optional<int>
{
    if (position.sector < 0 || position.sector >= kFifthsSectors)
        return {};
    const auto majorTonic = position.sector * kFifthSemitones % kFifthsSectors;
    if (!position.minor)
        return majorTonic;
    return (majorTonic + kRelativeMinorSemitones) % kFifthsSectors + kFifthsSectors;
}

[[nodiscard]] inline auto pitchedKey(int sourceKey, double speed, bool keyLock) -> int
{
    if (!validKey(sourceKey) || !std::isfinite(speed) || speed <= 0.)
        return -1;
    if (keyLock)
        return sourceKey;
    const auto semitones = 12. * std::log2(speed);
    const auto nearest = std::round(semitones);
    constexpr double kTolerance = .25 + 1e-12; // Include the exact quarter-tone boundary.
    if (std::abs(semitones - nearest) > kTolerance)
        return -1;
    const int shifted = (sourceKey % 12 + static_cast<int>(nearest)) % 12;
    return sourceKey / 12 * 12 + (shifted + 12) % 12;
}

[[nodiscard]] inline auto trackTempo(const Track &track) -> double
{
    const auto bpm100 = track.grid       ? track.grid->bpm100
                        : track.analysis ? track.analysis->bpm100
                                         : 0;
    return bpm100 >= grid::kMinBpm100 && bpm100 <= grid::kMaxBpm100 ? bpm100 / 100. : 0.;
}

[[nodiscard]] inline auto harmonicRelation(int reference, int candidate) -> HarmonicRelation
{
    const auto from = fifthsPosition(reference);
    const auto to = fifthsPosition(candidate);
    if (!from || !to)
        return HarmonicRelation::unknown;
    if (from->sector == to->sector)
        return from->minor == to->minor ? HarmonicRelation::same : HarmonicRelation::relative;
    const auto distance = std::abs(from->sector - to->sector);
    if (from->minor == to->minor && (distance == 1 || distance == kFifthsSectors - 1))
        return HarmonicRelation::fourthOrFifth;
    return HarmonicRelation::other;
}

[[nodiscard]] inline auto sameTrack(const Track &a, const Track &b) -> bool
{
    return (a.id != 0 && a.id == b.id) || (!a.path.empty() && a.path == b.path) ||
           (!a.identity.empty() && a.identity == b.identity);
}

[[nodiscard]] inline auto scoreSuggestion(const SuggestionReference &reference, const Track &track)
    -> std::optional<SuggestionReason>
{
    if (!std::isfinite(reference.bpm) || reference.bpm <= 0. || track.status != Status::available)
        return {};
    for (const auto &loaded : reference.excluded)
        if (loaded && sameTrack(*loaded, track))
            return {};
    const auto bpm = trackTempo(track);
    if (bpm == 0.)
        return {};
    const auto percent = 100. * (std::abs(bpm - reference.bpm) / reference.bpm);
    if (!std::isfinite(percent))
        return {};
    const auto harmony = harmonicRelation(reference.key, track.analysis ? track.analysis->key : -1);
    const bool compatible = harmony == HarmonicRelation::same ||
                            harmony == HarmonicRelation::relative ||
                            harmony == HarmonicRelation::fourthOrFifth;
    constexpr double kRoundoff = 1e-12;
    auto group = SuggestionGroup::farther;
    if (percent <= 4. + kRoundoff)
        group = compatible ? SuggestionGroup::closeHarmonic : SuggestionGroup::closeTempo;
    else if (percent <= 8. + kRoundoff)
        group = SuggestionGroup::withinEight;
    const auto energy = track.analysis ? track.analysis->energy : std::nullopt;
    return SuggestionReason{group,
                            harmony,
                            bpm,
                            percent,
                            track.grid.has_value(),
                            energy && validEnergy(*energy) ? energy : std::nullopt};
}

[[nodiscard]] inline auto betterSuggestion(const SuggestionReason &a, const SuggestionReason &b)
    -> bool
{
    // The caller keeps the first occurrence when only floating-point rounding differs.
    constexpr double kRoundoff = 1e-12;
    if (a.group != b.group)
        return a.group < b.group;
    return b.percent - a.percent > kRoundoff;
}
} // namespace dj::library
