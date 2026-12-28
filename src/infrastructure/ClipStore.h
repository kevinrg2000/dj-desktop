#pragma once

#include "domain/Arrangement.h"
#include "infrastructure/catalog/Sqlite.h"

namespace dj::audio
{
struct Track;
}
namespace dj::clips
{
// Construct and use on one I/O worker. Publish newly referenced WAVs before saving the project.
class ClipStore final
{
  public:
    explicit ClipStore(std::filesystem::path directory);
    auto projects() -> std::vector<Project>;
    void save(const Project &);
    auto write(const std::string &id, const audio::Track &) -> std::filesystem::path;
    auto read(const Clip &) -> std::unique_ptr<audio::Track>;

  private:
    std::filesystem::path folder;
    library::sql::Connection db;
};
} // namespace dj::clips
