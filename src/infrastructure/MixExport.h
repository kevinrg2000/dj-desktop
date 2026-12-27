#pragma once
#include <filesystem>
#include <stop_token>
namespace dj::audio
{
struct Track;
}
namespace dj::clips
{
void exportMix(const std::filesystem::path &, const audio::Track &, std::stop_token cancel = {});
}
