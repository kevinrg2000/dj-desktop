#include "domain/Suggestion.h"
#include "infrastructure/catalog/Catalog.h"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>

namespace dj::library
{
namespace
{
namespace fs = std::filesystem;

auto row(std::string path, double bpm, int key, Status status = Status::available) -> Track
{
    Track result;
    result.path = std::move(path);
    result.rate = 48000.;
    result.seconds = 4.;
    result.status = status;
    result.analysis =
        Analysis{192000, 48000, static_cast<int>(std::round(bpm * 100.)), {}, {}, key, 0., 0., 0.};
    return result;
}

TEST_CASE("Suggestion reference pitch preserves mode and measures tuning error", "[suggestion]")
{
    const auto speed = [](double semitones) { return std::exp2(semitones / 12.); };
    CHECK(pitchedKey(11, speed(1.), false) == 0);
    CHECK(pitchedKey(12, speed(-1.), false) == 23);
    CHECK(pitchedKey(12, speed(1.25), false) == 13);
    CHECK(pitchedKey(12, speed(-1.251), false) == -1);
    CHECK(pitchedKey(12, speed(.5), true) == 12);
    CHECK(pitchedKey(24, 1., true) == -1);
    CHECK(pitchedKey(0, 0., false) == -1);
    CHECK(pitchedKey(0, std::numeric_limits<double>::infinity(), false) == -1);
    CHECK(pitchedKey(0, std::numeric_limits<double>::quiet_NaN(), true) == -1);
    CHECK(pitchedKey(0, -1., true) == -1);

    CHECK((fifthsPosition(pitchedKey(0, speed(7.), false)) == FifthsPosition{1, false}));
    CHECK((fifthsPosition(pitchedKey(21, speed(7.), false)) == FifthsPosition{1, true}));
    CHECK((fifthsPosition(pitchedKey(21, speed(7.), true)) == FifthsPosition{0, true}));
    CHECK(!fifthsPosition(pitchedKey(21, speed(.5), false)));
}

TEST_CASE("Circle of fifths maps all catalog keys to two reversible rings", "[suggestion][fifths]")
{
    // C, G, D, A, E, B, F#, C#, Ab, Eb, Bb, F and their relative minors.
    constexpr std::array kMajorKeys{0, 7, 2, 9, 4, 11, 6, 1, 8, 3, 10, 5};
    constexpr std::array kMinorKeys{21, 16, 23, 18, 13, 20, 15, 22, 17, 12, 19, 14};
    for (std::size_t index = 0; index < kMajorKeys.size(); ++index)
    {
        CAPTURE(index);
        const FifthsPosition major{static_cast<int>(index), false};
        const FifthsPosition minor{static_cast<int>(index), true};
        CHECK(fifthsPosition(kMajorKeys[index]) == major);
        CHECK(fifthsPosition(kMinorKeys[index]) == minor);
        CHECK(keyAtFifthsPosition(major) == kMajorKeys[index]);
        CHECK(keyAtFifthsPosition(minor) == kMinorKeys[index]);
    }
}

TEST_CASE("Circle of fifths preserves all previous harmonic classifications",
          "[suggestion][fifths]")
{
    for (int reference = 0; reference < 24; ++reference)
    {
        for (int candidate = 0; candidate < 24; ++candidate)
        {
            CAPTURE(reference, candidate);
            // Compare against chromatic intervals, independent of the sector mapping.
            const auto interval = (candidate % 12 - reference % 12 + 12) % 12;
            auto expected = HarmonicRelation::other;
            if (reference == candidate)
                expected = HarmonicRelation::same;
            else if (reference / 12 == candidate / 12 && (interval == 5 || interval == 7))
                expected = HarmonicRelation::fourthOrFifth;
            else if (reference / 12 != candidate / 12 && interval == (reference < 12 ? 9 : 3))
                expected = HarmonicRelation::relative;
            CHECK(harmonicRelation(reference, candidate) == expected);
        }
    }
}

TEST_CASE("Circle of fifths leaves invalid keys and sectors unassigned", "[suggestion][fifths]")
{
    for (const int key : {-1, 24, std::numeric_limits<int>::min(), std::numeric_limits<int>::max()})
    {
        CAPTURE(key);
        CHECK(!fifthsPosition(key));
        CHECK(harmonicRelation(key, 0) == HarmonicRelation::unknown);
        CHECK(harmonicRelation(12, key) == HarmonicRelation::unknown);
        CHECK(harmonicRelation(key, key) == HarmonicRelation::unknown);
    }
    for (const int sector :
         {-1, 12, std::numeric_limits<int>::min(), std::numeric_limits<int>::max()})
    {
        CAPTURE(sector);
        CHECK(!keyAtFifthsPosition({sector, false}));
        CHECK(!keyAtFifthsPosition({sector, true}));
    }
}

TEST_CASE("Suggestion scores tempo bands, grid priority and harmonic modes", "[suggestion]")
{
    const SuggestionReference reference{100., 0};
    const auto score = [&](double bpm, int key)
    {
        const auto result = scoreSuggestion(reference, row("candidate", bpm, key));
        REQUIRE(result);
        return *result;
    };
    CHECK(score(104., 0).group == SuggestionGroup::closeHarmonic);
    CHECK(score(96., 21).harmony == HarmonicRelation::relative);
    CHECK(score(96., 21).group == SuggestionGroup::closeHarmonic);
    CHECK(score(102., 5).harmony == HarmonicRelation::fourthOrFifth);
    CHECK(score(102., 7).harmony == HarmonicRelation::fourthOrFifth);
    CHECK(score(100., 19).group == SuggestionGroup::closeTempo);
    CHECK(score(100., -1).harmony == HarmonicRelation::unknown);
    CHECK(score(104.01, 0).group == SuggestionGroup::withinEight);
    CHECK(score(108., 0).group == SuggestionGroup::withinEight);
    CHECK(score(108.01, 0).group == SuggestionGroup::farther);
    CHECK(betterSuggestion(score(104., 21), score(100., 1)));
    CHECK(harmonicRelation(21, 0) == HarmonicRelation::relative);
    CHECK(harmonicRelation(21, 14) == HarmonicRelation::fourthOrFifth);

    auto manual = row("grid", 0., 0);
    CHECK(!scoreSuggestion(reference, manual));
    manual.grid = grid::BeatGrid{10200, {}};
    const auto result = scoreSuggestion({100., -1}, manual);
    REQUIRE(result);
    CHECK(result->manualGrid);
    CHECK(result->bpm == 102.);
    CHECK(result->percent == 2.);
    CHECK(result->group == SuggestionGroup::closeTempo);
    CHECK(!scoreSuggestion({}, manual));

    auto referenceWithDecks = reference;
    referenceWithDecks.excluded[0] = manual;
    CHECK(!scoreSuggestion(referenceWithDecks, manual));
    auto duplicate = row("alias", 100., 0);
    duplicate.identity = "same-physical-source";
    referenceWithDecks.excluded[1] = row("different-path", 100., 0);
    referenceWithDecks.excluded[1]->identity = duplicate.identity;
    CHECK(!scoreSuggestion(referenceWithDecks, duplicate));
    CHECK(!scoreSuggestion(reference, row("missing", 100., 0, Status::missing)));
}

struct LocalSuggestions
{
    const fs::path folder =
        fs::current_path() /
        ("suggestion-test-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

    LocalSuggestions() { REQUIRE(fs::create_directory(folder)); }
    ~LocalSuggestions()
    {
        std::error_code ignored;
        fs::remove_all(folder, ignored);
    }

    auto child(const std::string &name) const -> std::string
    {
        const auto bytes = (folder / name).u8string();
        return {bytes.begin(), bytes.end()};
    }
};

TEST_CASE("Suggestion keeps decimal tempo ties and skips candidates rejected by verification",
          "[suggestion]")
{
    LocalSuggestions local;
    Catalog catalog(local.folder / "catalog.sqlite");
    const std::array inputs{
        row(local.child("1.wav"), 100., 0), row(local.child("2.wav"), 100.02, 0),
        row(local.child("3.wav"), 100.01, 1), row(local.child("4.wav"), 102., 1)};
    std::array<Id, inputs.size()> ids{};
    for (std::size_t i = 0; i < inputs.size(); ++i)
    {
        auto input = inputs[i];
        input.identity = "synthetic-" + std::to_string(i);
        REQUIRE(catalog.add({input}) == 1);
        const auto stored = catalog.find(input.path);
        REQUIRE(stored);
        catalog.saveAnalysis(*stored, *input.analysis);
        ids[i] = stored->id;
    }
    Query query;
    query.sort = Sort::title;
    const SuggestionReference reference{100.01, 0};
    const auto tied = catalog.suggest(query, reference);
    REQUIRE(tied);
    CHECK(tied->track.id == ids[0]);

    std::vector<Id> checked;
    const auto candidate = catalog.suggest(query, reference, {},
                                           [&](const Track &track)
                                           {
                                               checked.push_back(track.id);
                                               // The first stored source changed and the second
                                               // vanished.
                                               return track.id != ids[0] && track.id != ids[1];
                                           });
    REQUIRE(candidate);
    CHECK(candidate->track.id == ids[2]);
    CHECK((checked == std::vector{ids[0], ids[1], ids[2]}));
}

TEST_CASE("Suggestion searches every page and retains the first eligible playlist occurrence",
          "[suggestion]")
{
    LocalSuggestions local;
    Catalog catalog(local.folder / "catalog.sqlite");
    std::vector<Track> inputs;
    for (int i = 0; i < 205; ++i)
    {
        auto track = row(local.child("Filtered " + std::to_string(i) + ".wav"), 100., 1);
        track.identity = "synthetic-" + std::to_string(i);
        track.genre = i == 204 ? "excluded genre" : "included genre";
        inputs.push_back(std::move(track));
    }
    inputs[0].analysis->key = 0;
    inputs[0].identity = "deck-a-alias";
    inputs[1].analysis->key = 0;
    inputs[202].analysis->key = 21;
    inputs[202].analysis->bpm100 = 10300;
    inputs[203].analysis->key = 0;
    inputs[204].analysis->key = 0;
    REQUIRE(catalog.add(inputs) == static_cast<int>(inputs.size()));

    const auto list = catalog.create("Set");
    for (const auto &input : inputs)
    {
        auto stored = catalog.find(input.path);
        REQUIRE(stored);
        catalog.saveAnalysis(*stored, *input.analysis);
        catalog.append(list, stored->id);
    }
    const auto winner = catalog.find(inputs[202].path);
    REQUIRE(winner);
    catalog.append(list, winner->id);
    catalog.favorite(winner->id, true);
    const auto bestButMissing = catalog.find(inputs[203].path);
    REQUIRE(bestButMissing);
    catalog.status(bestButMissing->id, bestButMissing->revision, Status::missing);

    SuggestionReference fromDecks{100., 0, {row("alias", 100., 0), inputs[1]}};
    fromDecks.excluded[0]->identity = inputs[0].identity;
    Query query;
    query.text = "Filtered";
    query.genre = "included genre";
    query.sort = Sort::title;
    query.offset = 100;
    query.anchor = winner->id;
    const auto before = catalog.page(query);
    CHECK(before.offset == 200);
    const auto next = catalog.suggest(query, fromDecks);
    REQUIRE(next);
    CHECK(next->track.id == winner->id);
    CHECK(next->reason.harmony == HarmonicRelation::relative);
    CHECK(catalog.page(query).offset == before.offset);

    query.playlist = list;
    query.anchor = 0;
    query.offset = 200;
    const auto playlistBefore = catalog.page(query);
    const auto first = std::ranges::find(playlistBefore.rows, winner->id, &Track::id);
    REQUIRE(first != playlistBefore.rows.end());
    const auto inList = catalog.suggest(query, fromDecks);
    REQUIRE(inList);
    CHECK(inList->track.item == first->item);
    CHECK(inList->track.id == winner->id);
    const auto alternatives = catalog.suggestions(query, fromDecks);
    REQUIRE(alternatives);
    REQUIRE(alternatives->size() == 3);
    CHECK(alternatives->front().track.item == inList->track.item);
    CHECK(!sameTrack(alternatives->at(0).track, alternatives->at(1).track));
    CHECK(!sameTrack(alternatives->at(0).track, alternatives->at(2).track));
    CHECK(!sameTrack(alternatives->at(1).track, alternatives->at(2).track));

    int paginatedChecks{};
    REQUIRE(catalog.suggestions(query, fromDecks,
                                [&]
                                {
                                    ++paginatedChecks;
                                    return false;
                                }));
    query.continuous = true;
    int continuousRequestChecks{};
    const auto continuous = catalog.suggestions(query, fromDecks,
                                                [&]
                                                {
                                                    ++continuousRequestChecks;
                                                    return false;
                                                });
    CHECK(continuousRequestChecks == paginatedChecks);
    REQUIRE(continuous);
    REQUIRE(continuous->size() == alternatives->size());
    for (std::size_t index = 0; index < continuous->size(); ++index)
        CHECK(continuous->at(index).track.item == alternatives->at(index).track.item);

    query.descending = true;
    const auto reversed = catalog.suggest(query, fromDecks);
    REQUIRE(reversed);
    CHECK(reversed->track.id == winner->id);
    CHECK(reversed->track.item != inList->track.item);
    query.favorites = true;
    CHECK(catalog.page(query).total == 2);
    const auto favorite = catalog.suggest(query, fromDecks);
    REQUIRE(favorite);
    CHECK(favorite->track.item == reversed->track.item);
    const auto reversedAlternatives = catalog.suggestions(query, fromDecks);
    REQUIRE(reversedAlternatives);
    REQUIRE(reversedAlternatives->size() == 1);
    CHECK(reversedAlternatives->front().track.item == reversed->track.item);
    query.text = "Unmatched";
    CHECK(!catalog.suggest(query, fromDecks));

    query.text = "Filtered";
    query.favorites = false;
    int checks{};
    CHECK(!catalog.suggest(query, fromDecks, [&] { return ++checks >= 120; }));
    CHECK(checks == 120);
}
TEST_CASE("Alternatives validate only competitive candidates and discard partial results",
          "[suggestion]")
{
    LocalSuggestions local;
    Catalog catalog(local.folder / "catalog.sqlite");
    std::vector<Track> rows;
    const std::array tempos{102., 101., 101.5, 103., 100., 100.5, 99.};
    for (std::size_t index = 0; index < tempos.size(); ++index)
    {
        auto track = row(local.child(std::to_string(index) + ".wav"), tempos[index], 0);
        track.identity = "identity-" + std::to_string(index);
        rows.push_back(std::move(track));
    }
    REQUIRE(catalog.add(rows) == static_cast<int>(rows.size()));
    std::vector<Id> ids;
    for (const auto &track : rows)
    {
        const auto saved = catalog.find(track.path);
        REQUIRE(saved);
        catalog.saveAnalysis(*saved, *track.analysis);
        ids.push_back(saved->id);
    }
    std::vector<Id> checked;
    Query query;
    query.sort = Sort::title;
    const auto result = catalog.suggestions(query, {100., 0}, {},
                                            [&](const Track &track)
                                            {
                                                checked.push_back(track.id);
                                                return track.id != ids[5];
                                            });
    REQUIRE(result);
    REQUIRE(result->size() == 3);
    CHECK(result->at(0).track.id == ids[4]);
    CHECK(result->at(1).track.id == ids[1]);
    CHECK(result->at(2).track.id == ids[6]);
    CHECK((checked == std::vector{ids[0], ids[1], ids[2], ids[4], ids[5], ids[6]}));

    bool cancel{};
    const auto interrupted = catalog.suggestions(
        query, {100., 0}, [&] { return cancel; },
        [&](const Track &track)
        {
            cancel = track.id == ids[4];
            return true;
        });
    CHECK(!interrupted.has_value());

    query.text = "unmatched";
    const auto empty = catalog.suggestions(query, {100., 0});
    REQUIRE(empty);
    CHECK(empty->empty());
}

TEST_CASE("Energy reorders a complete tempo tie across pages", "[suggestion]")
{
    LocalSuggestions local;
    Catalog catalog(local.folder / "catalog.sqlite");
    std::vector<Track> inputs;
    constexpr int kCount = 205;
    for (int index = 0; index < kCount; ++index)
    {
        const auto isTie = index < 3 || index >= kCount - 2;
        auto candidate = row(local.child(std::to_string(index) + ".wav"), isTie ? 100. : 101., 0);
        candidate.identity = "synthetic-" + std::to_string(index);
        candidate.analysis->energy = index == kCount - 2 || !isTie ? 0.5 : 0.1;
        inputs.push_back(std::move(candidate));
    }
    REQUIRE(catalog.add(inputs) == kCount);
    for (const auto &input : inputs)
        catalog.saveAnalysis(catalog.find(input.path).value(), *input.analysis);

    Query query;
    query.sort = Sort::title;
    SuggestionReference reference{100., 0, {}, 0.5};
    const auto result = catalog.suggestions(query, reference);
    REQUIRE(result);
    REQUIRE(result->size() == 3);
    CHECK(result->front().track.path == inputs[kCount - 2].path);
    CHECK(result->front().reason.energy == 0.5);
    CHECK(result->at(1).track.path == inputs[0].path);
    CHECK(result->at(2).track.path == inputs[1].path);
    REQUIRE(catalog.suggest(query, reference));
    CHECK(catalog.suggest(query, reference)->track.path == inputs[kCount - 2].path);

    bool cancelled{};
    CHECK(!catalog.suggestions(
        query, reference, [&] { return cancelled; },
        [&](const Track &track)
        {
            if (track.path == inputs[kCount - 2].path)
                cancelled = true;
            return true;
        }));
    CHECK(cancelled);

    auto unmeasured = *inputs.back().analysis;
    unmeasured.energy.reset();
    catalog.saveAnalysis(catalog.find(inputs.back().path).value(), unmeasured);
    const auto fallback = catalog.suggestions(query, reference);
    REQUIRE(fallback);
    REQUIRE(fallback->size() == 3);
    for (std::size_t index = 0; index < 3; ++index)
        CHECK(fallback->at(index).track.path == inputs[index].path);

    const auto absent = catalog.find(inputs.back().path)->id;
    const auto localOnly = catalog.suggest(query, reference, {}, [absent](const Track &track)
                                           { return track.id != absent; });
    REQUIRE(localOnly);
    CHECK(localOnly->track.path == inputs[kCount - 2].path);

    reference.energy.reset();
    REQUIRE(catalog.suggest(query, reference));
    CHECK(catalog.suggest(query, reference)->track.path == inputs[0].path);
}

TEST_CASE("Alternatives distinguish an invalid catalog from an empty catalog", "[suggestion]")
{
    LocalSuggestions local;
    const auto database = local.folder / "catalog.sqlite";
    {
        std::ofstream corrupted(database, std::ios::binary);
        REQUIRE(corrupted.is_open());
        corrupted << "not a catalog";
    }
    CHECK_THROWS(Catalog(database));
}

TEST_CASE("Rank alternatives over 10000 synthetic references", "[.suggestion-scale]")
{
    LocalSuggestions local;
    Catalog catalog(":memory:");
    constexpr int kCount = 10000, kBatch = 1000;
    for (int offset = 0; offset < kCount; offset += kBatch)
    {
        std::vector<Track> items;
        items.reserve(kBatch);
        for (int index = offset; index < offset + kBatch; ++index)
        {
            auto candidate = row(local.child(std::to_string(index) + ".wav"),
                                 index >= kCount - 3 ? 100. : 120., 0);
            candidate.identity = "track-" + std::to_string(index);
            candidate.analysis->energy = index == kCount - 1 ? 0.5 : 0.125;
            items.push_back(std::move(candidate));
        }
        REQUIRE(catalog.add(items) == kBatch);
        for (const auto &track : items)
        {
            const auto saved = catalog.find(track.path);
            REQUIRE(saved);
            catalog.saveAnalysis(*saved, *track.analysis);
        }
    }
    int validations{};
    Query query;
    query.sort = Sort::title;
    const auto start = std::chrono::steady_clock::now();
    const auto result = catalog.suggestions(query, {100., 0}, {},
                                            [&](const Track &)
                                            {
                                                ++validations;
                                                return true;
                                            });
    const auto elapsed = std::chrono::steady_clock::now() - start;
    std::cout << "suggestions,10000," << validations << ","
              << std::chrono::duration<double, std::milli>(elapsed).count() << " ms\n";
    REQUIRE(result);
    REQUIRE(result->size() == 3);
    CHECK(result->at(0).track.path == local.child("9997.wav"));
    CHECK(result->at(1).track.path == local.child("9998.wav"));
    CHECK(result->at(2).track.path == local.child("9999.wav"));
    CHECK(validations == 6);
    validations = 0;
    const auto measuredStart = std::chrono::steady_clock::now();
    const auto measured = catalog.suggestions(query, {100., 0, {}, 0.5}, {},
                                              [&](const Track &)
                                              {
                                                  ++validations;
                                                  return true;
                                              });
    const auto measuredElapsed = std::chrono::steady_clock::now() - measuredStart;
    std::cout << "suggestions-with-energy,10000,"
              << std::chrono::duration<double, std::milli>(measuredElapsed).count() << " ms\n";
    CHECK(validations == 6);
    REQUIRE(measured);
    REQUIRE(measured->size() == 3);
    CHECK(measured->at(0).track.path == local.child("9999.wav"));
    CHECK(measured->at(1).track.path == local.child("9997.wav"));
    CHECK(measured->at(2).track.path == local.child("9998.wav"));
}
} // namespace
} // namespace dj::library
