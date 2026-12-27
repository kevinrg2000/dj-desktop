#include "domain/Suggestion.h"
#include "infrastructure/catalog/Catalog.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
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
    query.text = "Unmatched";
    CHECK(!catalog.suggest(query, fromDecks));

    query.text = "Filtered";
    query.favorites = false;
    int checks{};
    CHECK(!catalog.suggest(query, fromDecks, [&] { return ++checks >= 120; }));
    CHECK(checks == 120);
}
} // namespace
} // namespace dj::library
