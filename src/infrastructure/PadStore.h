#pragma once

#include "audio/engine/Engine.h"
#include "infrastructure/catalog/Sqlite.h"

namespace dj::io
{
struct StoredPad
{
    std::string name;
    std::unique_ptr<audio::Track> track;
    double seconds{};
    unsigned level{100};
};

// Exclusive to one worker. A missing row returns an empty StoredPad.
class PadStore final
{
  public:
    explicit PadStore(const std::filesystem::path &directory);
    [[nodiscard]] auto load(audio::Deck deck, unsigned pad, unsigned bank = 0,
                            bool withAudio = true) -> StoredPad;
    void save(audio::Deck deck, unsigned pad, const std::string &name, const audio::Track &track,
              unsigned bank = 0);
    void remove(audio::Deck deck, unsigned pad, unsigned bank = 0);
    void rename(audio::Deck deck, unsigned pad, unsigned bank, std::string_view name);
    [[nodiscard]] static auto validRename(std::string_view name) -> bool;
    void level(audio::Deck deck, unsigned pad, unsigned bank, unsigned percent);
    [[nodiscard]] auto selected(audio::Deck deck) -> unsigned;
    void select(audio::Deck deck, unsigned bank);

  private:
    library::sql::Connection db;
};
} // namespace dj::io
