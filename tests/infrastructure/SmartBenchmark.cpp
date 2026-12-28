#include "infrastructure/catalog/Catalog.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <iomanip>
#include <iostream>

namespace
{
using namespace dj::library;
using Clock = std::chrono::steady_clock;

void require(bool valid, const char *failure)
{
    if (!valid)
        throw std::runtime_error(failure);
}

auto makeTrack(int index) -> Track
{
    Track track;
    static const auto folder = std::filesystem::temp_directory_path() / "dj-smart-benchmark";
    const auto path = (folder / ("Track-" + std::to_string(index) + ".wav")).u8string();
    track.path.assign(path.begin(), path.end());
    track.identity = "reference-" + std::to_string(index);
    track.genre = "Genre " + std::to_string(index % 13);
    track.seconds = 60.;
    track.rate = 48000.;
    track.favorite = index % 7 == 0;
    track.status = index % 17 == 0   ? Status::missing
                   : index % 23 == 0 ? Status::protectedContent
                                     : Status::available;
    return track;
}

auto makeAnalysis(int index) -> Analysis
{
    return {.frames = 2880000,
            .rate = 48000,
            .bpm100 = index % 19 == 0 ? 0 : 7500 + index * 59 % 8301,
            .key = index % 25 - 1};
}

void seed(Catalog &catalog, int size)
{
    constexpr int kBatch = 1000;
    for (int first = 0; first < size; first += kBatch)
    {
        const auto limit = std::min(size, first + kBatch);
        std::vector<Track> tracks;
        for (auto index = first; index < limit; ++index)
            tracks.push_back(makeTrack(index));
        require(catalog.add(tracks) == limit - first, "synthetic import count");
        for (auto index = first; index < limit; ++index)
        {
            const auto &track = tracks[static_cast<std::size_t>(index - first)];
            if (track.status != Status::available || index % 11 == 0)
                continue;
            const auto saved = catalog.find(track.path).value();
            catalog.saveAnalysis(saved, makeAnalysis(index));
            if (index % 3 == 0)
                catalog.saveGrid(saved, dj::grid::BeatGrid{12000, 2880});
        }
    }
}

auto rule(int index) -> SmartRule
{
    if (index % 9 == 0)
        return {.favorites = true, .available = true};
    return {.minBpm100 = 8600 + index * 97,
            .maxBpm100 = 13500 + index * 73,
            .key = index % 4 == 0 ? std::optional{index % 24} : std::nullopt,
            .genre = index % 5 == 0 ? "Genre " + std::to_string(index % 13) : "",
            .favorites = index % 8 == 0,
            .available = index % 2 == 0};
}

void verify(Catalog &catalog, const Sources &sources, int tracks, int rules)
{
    require(sources.total == tracks && static_cast<int>(sources.smartLists.size()) == rules,
            "synthetic source dimensions");
    for (const auto &list : sources.smartLists)
    {
        require(list.count == catalog.countSmart(list.rule), "counts disagree with draft");
        require(list.count == catalog.page(Query{.smartList = list.id}).total,
                "counts disagree with saved list");
    }
}

template <typename Run> auto medianMilliseconds(Run run) -> double
{
    std::array<double, 7> trials{};
    for (auto &sample : trials)
    {
        const auto start = Clock::now();
        run();
        sample = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    }
    std::ranges::sort(trials);
    return trials[trials.size() / 2];
}

void measure(Catalog &catalog, int tracks, int rules)
{
    verify(catalog, catalog.sources(), tracks, rules);
    auto sources = catalog.sources();
    const auto before = medianMilliseconds([&] { sources = catalog.sources(); });
    const auto target = catalog.find(makeTrack(1).path).value();
    int variation = 1;
    const auto after = medianMilliseconds(
        [&]
        {
            catalog.saveAnalysis(target, makeAnalysis(++variation));
            sources = catalog.sources();
        });
    verify(catalog, sources, tracks, rules);
    std::cout << tracks << ',' << rules << ',' << std::fixed << std::setprecision(3) << before
              << ',' << after << '\n';
}

void benchmark(int tracks)
{
    Catalog catalog(":memory:");
    seed(catalog, tracks);
    int created = 0;
    for (const auto rules : {0, 10, 50})
    {
        for (; created < rules; ++created)
            catalog.saveSmart(0, "List " + std::to_string(created), rule(created));
        measure(catalog, tracks, rules);
    }
}
} // namespace

int main()
{
    try
    {
        std::cout << "tracks,rules,sources_median_ms,analysis_write_and_sources_median_ms\n";
        for (const auto tracks : {10000, 50000})
            benchmark(tracks);
    }
    catch (const std::exception &failure)
    {
        std::cerr << failure.what() << '\n';
        return 1;
    }
}
