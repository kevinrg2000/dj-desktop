#pragma once

#include "audio/engine/Engine.h"
#include "infrastructure/catalog/Sqlite.h"

namespace dj::io
{
struct StoredPad
{
    std::string name;
    std::unique_ptr<audio::Track> track;
};

// Exclusive to one worker. A missing row returns an empty StoredPad.
class PadStore final
{
  public:
    explicit PadStore(const std::filesystem::path &directory);
    [[nodiscard]] auto load(audio::Deck deck, unsigned pad) -> StoredPad;
    void save(audio::Deck deck, unsigned pad, const std::string &name, const audio::Track &track);
    void remove(audio::Deck deck, unsigned pad);

  private:
    library::sql::Connection db;
};
} // namespace dj::io
