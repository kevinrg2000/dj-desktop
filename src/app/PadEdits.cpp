#include "PadShelf.h"
#include "Text.h"
#include "infrastructure/PadStore.h"

#include <cmath>
#include <utility>

namespace dj::app
{
namespace
{
auto valid(audio::Deck deck, unsigned slot, unsigned bank) -> bool
{
    return static_cast<std::size_t>(deck) < audio::kDeckCount && slot < audio::kSampleSlotCount &&
           bank < PadShelf::kBanks;
}
} // namespace

auto PadShelf::mark(Deck deck, unsigned slot, std::optional<double> position) -> bool
{
    const auto bank = selected(deck);
    if (!valid(deck, slot, bank) || blocked(deck) || writing == Key{deck, slot, bank} ||
        (position && (!std::isfinite(*position) || *position < 0)))
        return false;
    auto &pad = catalog[static_cast<std::size_t>(deck)][bank][slot];
    if (pad.unavailable || pad.name.isNotEmpty())
        return false;
    if (std::exchange(pad.position, position) != position)
        ++pad.revision;
    return true;
}

void PadShelf::forgetTrack(Deck deck)
{
    if (static_cast<std::size_t>(deck) >= catalog.size())
        return;
    for (auto &row : catalog[static_cast<std::size_t>(deck)])
        for (auto &pad : row)
            if (pad.position)
            {
                pad.position.reset();
                ++pad.revision;
            }
}

auto PadShelf::play(Deck deck, unsigned slot, bool down) -> bool
{
    if (down && (blocked(deck) || writing == Key{deck, slot, selected(deck)} ||
                 state(deck, slot).name.isEmpty()))
        return false;
    return engine.triggerPad(deck, slot, down);
}

auto PadShelf::clear(Deck deck, unsigned slot) -> bool
{
    const auto &info = state(deck, slot);
    if (info.name.isEmpty() || info.unavailable)
        return false;
    return write({{deck, slot, selected(deck)}, {{}, 0, info.revision + 1}, {}});
}

auto PadShelf::rename(Deck deck, unsigned slot, unsigned bank, std::uint64_t revision,
                      juce::String name) -> bool
{
    const auto &previous = state(deck, slot, bank);
    if (!valid(deck, slot, bank) || bank != selected(deck) || busy() || folder.empty() ||
        previous.unavailable || previous.name.isEmpty() || revision != previous.revision)
        return false;
    name = name.trimCharactersAtStart(" ").trimCharactersAtEnd(" ");
    if (!io::PadStore::validRename(name.toStdString()))
    {
        problem = tr("Usa un nombre de 1 a 120 bytes, sin caracteres de control.");
        return false;
    }
    if (name == previous.name)
        return true;
    auto next = previous;
    next.name = std::move(name);
    ++next.revision;
    renaming = true;
    try
    {
        worker = std::async(std::launch::async,
                            [path = folder, key = Key{deck, slot, bank}, next]
                            {
                                Batch result;
                                result.item.emplace(Item{key, next, {}});
                                io::PadStore(path).rename(key.deck, key.slot, key.bank,
                                                          next.name.toStdString());
                                return result;
                            });
        problem.clear();
        return true;
    }
    catch (const std::system_error &)
    {
        fail();
        renaming = false;
        return false;
    }
}

auto PadShelf::save(Deck deck, unsigned slot, std::uint64_t revision, juce::String name,
                    std::unique_ptr<audio::Track> track) -> bool
{
    return save(deck, slot, revision, std::move(name), std::move(track), selected(deck));
}

auto PadShelf::save(Deck deck, unsigned slot, std::uint64_t revision, juce::String name,
                    std::unique_ptr<audio::Track> track, unsigned bank) -> bool
{
    const auto &previous = state(deck, slot, bank);
    if (!valid(deck, slot, bank) || !track || track->sampleRateHz <= 0 || name.trim().isEmpty() ||
        previous.unavailable || revision != previous.revision)
        return false;
    const auto seconds = static_cast<double>(track->left.size()) / track->sampleRateHz;
    return write({{deck, slot, bank}, {name.trim(), seconds, revision + 1}, std::move(track)});
}

auto PadShelf::active(Deck deck, unsigned slot, unsigned bank) const -> bool
{
    return bank == selected(deck) && active(deck, slot);
}

auto PadShelf::active(Deck deck, unsigned slot) const -> bool
{
    // A subsequent snapshot covers a press acknowledged between reads.
    return valid(deck, slot, 0) &&
           (engine.padPending(deck, slot) ||
            engine.snapshot().decks[static_cast<std::size_t>(deck)].sampleActive[slot]);
}

auto PadShelf::write(Item item) -> bool
{
    const auto key = item.key;
    if (busy() || folder.empty() || active(key.deck, key.slot, key.bank))
        return false;
    try
    {
        worker = std::async(std::launch::async,
                            [path = folder, edit = std::move(item)]() mutable
                            {
                                Batch result;
                                io::PadStore store(path);
                                const auto &[deck, slot, bank] = edit.key;
                                if (edit.pcm)
                                    store.save(deck, slot, edit.info.name.toStdString(), *edit.pcm,
                                               bank);
                                else
                                    store.remove(deck, slot, bank);
                                result.item.emplace(std::move(edit));
                                return result;
                            });
        writing = key;
        problem.clear();
        return true;
    }
    catch (const std::system_error &)
    {
        problem = tr("No se pudo iniciar el guardado de la muestra.");
        return false;
    }
}

auto PadShelf::install(Item &edit) -> bool
{
    const auto [deck, slot, bank] = edit.key;
    if (bank == selected(deck) && !editing && !renaming)
    {
        if (!edit.submitted)
            edit.submitted = engine.installPad(deck, slot, edit.pcm);
        if (!edit.submitted || engine.padPending(deck, slot))
            return false;
        if (edit.info.level != 100)
            engine.setPadLevel(deck, slot, edit.info.level);
    }
    catalog[static_cast<std::size_t>(deck)][bank][slot] = std::move(edit.info);
    return true;
}

auto PadShelf::preview(Deck deck, unsigned slot, unsigned bank, std::uint64_t revision,
                       unsigned percent) -> bool
{
    const Key key{deck, slot, bank};
    const auto &pad = state(deck, slot, bank);
    return selected(deck) == bank && editing != key &&
           ((!blocked(deck) && writing != key) || percent == pad.level) && pad.name.isNotEmpty() &&
           pad.revision == revision && engine.setPadLevel(deck, slot, percent);
}

auto PadShelf::commit(Deck deck, unsigned slot, unsigned bank, std::uint64_t revision,
                      unsigned percent) -> bool
{
    if (!preview(deck, slot, bank, revision, percent))
        return false;
    const Key key{deck, slot, bank};
    auto info = state(deck, slot, bank);
    if (info.level == percent)
        return true;
    if (busy())
    {
        engine.setPadLevel(deck, slot, info.level);
        return false;
    }
    editing = key;
    info.level = percent;
    try
    {
        worker = std::async(std::launch::async,
                            [path = folder, key, info]
                            {
                                Batch result;
                                result.item.emplace(Item{key, info, {}});
                                io::PadStore(path).level(key.deck, key.slot, key.bank, info.level);
                                return result;
                            });
        problem.clear();
        return true;
    }
    catch (const std::system_error &)
    {
        fail();
        editing.reset();
        return false;
    }
}
} // namespace dj::app
