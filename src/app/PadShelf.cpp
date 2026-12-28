#include "PadShelf.h"
#include "Text.h"
#include "infrastructure/PadStore.h"

#include <chrono>
#include <exception>
#include <utility>

namespace dj::app
{
namespace
{
auto validSlot(audio::Deck deck, unsigned slot) -> bool
{
    return static_cast<std::size_t>(deck) < audio::kDeckCount && slot < audio::kSampleSlotCount;
}
auto duration(const audio::Track &pcm) -> double
{
    return static_cast<double>(pcm.left.size()) / pcm.sampleRateHz;
}
} // namespace
PadShelf::PadShelf(audio::Engine &target, const juce::File &preferences) : engine(target)
{
    if (preferences == juce::File{})
        return;
    const auto path = preferences.getParentDirectory().getFullPathName().toStdString();
    folder = std::u8string(path.begin(), path.end());
    try
    {
        worker = std::async(std::launch::async, restore, folder);
        restoring = true;
    }
    catch (const std::system_error &)
    {
        problem = tr("No se pudo iniciar el Sampler.");
    }
}

auto PadShelf::restore(const std::filesystem::path &path) -> Batch
{
    Batch restored;
    if (!std::filesystem::exists(path / "sampler-v1.sqlite3"))
        return restored;
    io::PadStore store(path);
    for (const auto id : {audio::Deck::a, audio::Deck::b})
        for (unsigned slot = 0; slot < audio::kSampleSlotCount; ++slot)
        {
            try
            {
                auto pad = store.load(id, slot);
                if (pad.track)
                    restored.items.push_back(
                        {id,
                         slot,
                         {juce::String::fromUTF8(pad.name.c_str()), duration(*pad.track), 1},
                         std::move(pad.track)});
            }
            catch (const std::runtime_error &)
            {
                restored.error = tr("No se pudo restaurar una muestra. Revisa el Sampler.");
            }
        }
    return restored;
}

auto PadShelf::state(audio::Deck deck, unsigned slot) const -> const PadInfo &
{
    static const PadInfo empty;
    return validSlot(deck, slot) ? bank[static_cast<std::size_t>(deck)][slot] : empty;
}

auto PadShelf::busy() const -> bool { return worker.valid() || !pending.empty(); }

auto PadShelf::reserved(audio::Deck deck, unsigned slot) const -> bool
{
    return restoring || (writing && *writing == std::pair{deck, slot});
}

void PadShelf::mark(audio::Deck deck, unsigned slot, bool occupied)
{
    if (!validSlot(deck, slot) || reserved(deck, slot))
        return;
    auto &pad = bank[static_cast<std::size_t>(deck)][slot];
    if (pad.name.isEmpty() && std::exchange(pad.temporary, occupied) != occupied)
        ++pad.revision;
}

auto PadShelf::play(audio::Deck deck, unsigned slot, bool down) -> bool
{
    return (!down || !reserved(deck, slot)) && engine.triggerPad(deck, slot, down);
}

auto PadShelf::clear(audio::Deck deck, unsigned slot) -> bool
{
    const auto &info = state(deck, slot);
    if (info.name.isEmpty())
        return false;
    return write({deck, slot, {{}, 0, info.revision + 1}, {}});
}

auto PadShelf::save(audio::Deck deck, unsigned slot, std::uint64_t expectedRevision,
                    juce::String name, std::unique_ptr<audio::Track> track) -> bool
{
    if (!validSlot(deck, slot) || !track || name.trim().isEmpty() ||
        expectedRevision != state(deck, slot).revision)
        return false;
    return write(
        {deck, slot, {name.trim(), duration(*track), expectedRevision + 1}, std::move(track)});
}

auto PadShelf::active(audio::Deck deck, unsigned slot) const -> bool
{
    // Observe pending presses first. A subsequent snapshot covers a press that was
    // acknowledged in between the two reads.
    return validSlot(deck, slot) &&
           (engine.padPending(deck, slot) ||
            engine.snapshot().decks[static_cast<std::size_t>(deck)].sampleActive[slot]);
}

auto PadShelf::write(Item item) -> bool
{
    if (busy() || folder.empty() || active(item.deck, item.slot))
        return false;
    try
    {
        const auto key = std::pair{item.deck, item.slot};
        worker = std::async(std::launch::async,
                            [path = folder, edit = std::move(item)]() mutable
                            {
                                Batch result;
                                result.items.reserve(1);
                                io::PadStore store(path);
                                if (edit.pcm)
                                    store.save(edit.deck, edit.slot, edit.info.name.toStdString(),
                                               *edit.pcm);
                                else
                                    store.remove(edit.deck, edit.slot);
                                result.items.push_back(std::move(edit));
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

void PadShelf::poll()
{
    if (!busy())
        return;
    if (worker.valid())
    {
        if (worker.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        try
        {
            auto result = worker.get();
            pending = std::move(result.items);
            problem = std::move(result.error);
        }
        catch (const std::exception &)
        {
            problem =
                tr("No se pudo abrir o guardar el Sampler. Revisa el espacio y los permisos.");
        }
    }
    while (!pending.empty())
    {
        auto &item = pending.back();
        if (!item.submitted)
            item.submitted = engine.installPad(item.deck, item.slot, item.pcm);
        if (!item.submitted || engine.padPending(item.deck, item.slot))
            return;
        bank[static_cast<std::size_t>(item.deck)][item.slot] = std::move(item.info);
        pending.pop_back();
    }
    restoring = false;
    writing.reset();
}
} // namespace dj::app
