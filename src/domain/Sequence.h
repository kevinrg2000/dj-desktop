#pragma once
#include "domain/Arrangement.h"

namespace dj::clips
{
struct Region
{
    Part part;
    int level{};
};
struct Sequence
{
    int bars{};
    std::vector<Region> regions;
};
auto arrange(const Project &, bool sequence) -> Sequence;
auto occupied(const Sequence &, int first = 1, int last = kMaxBlocks * kMaxBars)
    -> std::optional<BarRange>;
auto addPattern(Project &, std::string title, std::optional<BarRange> copy, int after) -> bool;
} // namespace dj::clips
