#include "PadShelf.h"
#include "Text.h"
#include "infrastructure/PadStore.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <utility>

namespace dj::app
{
namespace
{
auto indexOf(audio::Deck deck) -> std::size_t { return static_cast<std::size_t>(deck); }
auto metadata(const io::StoredPad &pad) -> PadInfo
{
    if (pad.name.empty())
        return {};
    return {juce::String::fromUTF8(pad.name.c_str()), pad.seconds, 1, {}, pad.level};
}
void readRow(io::PadStore &store, auto &result, auto &row, unsigned bank)
{
    const auto deck = row.deck;
    for (unsigned slot = 0; slot < audio::kSampleSlotCount; ++slot)
    {
        auto &info = result.index[indexOf(deck)][bank][slot];
        try
        {
            auto pad = store.load(deck, slot, bank, bank == row.bank);
            info = metadata(pad);
            if (bank == row.bank)
            {
                row.pcm[slot] = std::move(pad.track);
                row.levels[slot] = pad.level;
            }
        }
        catch (const std::runtime_error &)
        {
            info.unavailable = true;
            result.error = tr("Muestra no disponible. Usa Reintentar en el pad.");
        }
    }
}
} // namespace

PadShelf::PadShelf(audio::Engine &target, const juce::File &preferences) : engine(target)
{
    if (preferences == juce::File{})
        return;
    const auto path = preferences.getParentDirectory().getFullPathName().toStdString();
    folder = std::u8string(path.begin(), path.end());
    beginRestore();
}

PadShelf::~PadShelf()
{
    // Closing the window stops polling. If the worker already wrote its
    // preference but audio never acknowledged it, keep the last visible bank.
    if (!switching)
        return;
    const auto [deck, requested] = *switching;
    try
    {
        if (worker.valid())
            pending = worker.get();
        if (!pending.banks.empty())
        {
            io::PadStore store(folder);
            if (store.selected(deck) == requested)
                store.select(deck, selected(deck));
        }
    }
    catch (const std::exception &)
    {
        juce::Logger::writeToLog(tr("No se pudo confirmar el banco de Sampler al cerrar."));
    }
}

auto PadShelf::beginRestore() -> bool
{
    restoring = true;
    try
    {
        worker = std::async(std::launch::async, restore, folder);
        problem.clear();
        return true;
    }
    catch (const std::system_error &)
    {
        fail();
        restoring = false;
        return false;
    }
}

auto PadShelf::restore(const Path &path) -> Batch
{
    Batch result;
    if (!std::filesystem::exists(path / "sampler-v1.sqlite3"))
        return result;
    io::PadStore store(path);
    for (const auto deck : {Deck::a, Deck::b})
    {
        auto &row = result.banks.emplace_back();
        row.deck = deck;
        row.levels.fill(100);
        try
        {
            row.bank = store.selected(deck);
        }
        catch (const std::runtime_error &)
        {
            result.error = tr("Banco de Sampler inválido. Se recuperó el banco 1.");
        }
        for (unsigned bank = 0; bank < kBanks; ++bank)
            readRow(store, result, row, bank);
    }
    return result;
}

auto PadShelf::prepare(const Path &path, Deck deck, unsigned bank) -> Batch
{
    Batch result;
    io::PadStore store(path);
    auto &row = result.banks.emplace_back();
    row.deck = deck;
    row.bank = bank;
    row.levels.fill(100);
    readRow(store, result, row, bank);
    store.select(deck, bank);
    return result;
}

auto PadShelf::selected(Deck deck) const -> unsigned
{
    return indexOf(deck) < current.size() ? current[indexOf(deck)] : 0;
}
auto PadShelf::state(Deck deck, unsigned slot) const -> const PadInfo &
{
    return state(deck, slot, selected(deck));
}
auto PadShelf::state(Deck deck, unsigned slot, unsigned bank) const -> const PadInfo &
{
    static const PadInfo empty;
    return indexOf(deck) < catalog.size() && bank < kBanks && slot < audio::kSampleSlotCount
               ? catalog[indexOf(deck)][bank][slot]
               : empty;
}

auto PadShelf::loadingBank(Deck deck) const -> std::optional<unsigned>
{
    if (switching && switching->first == deck)
        return switching->second;
    return {};
}
auto PadShelf::blocked(Deck deck) const -> bool
{
    return restoring || loadingBank(deck).has_value();
}
auto PadShelf::busy() const -> bool
{
    return restoring || switching || writing || editing || renaming;
}

auto PadShelf::select(Deck deck, unsigned bank) -> bool
{
    if (busy() || offline || indexOf(deck) >= current.size() || bank >= kBanks)
        return false;
    if (bank == selected(deck))
        return true;
    for (unsigned slot = 0; slot < audio::kSampleSlotCount; ++slot)
        if (active(deck, slot))
            return false;
    if (folder.empty())
    {
        current[indexOf(deck)] = bank;
        return true;
    }
    try
    {
        worker = std::async(std::launch::async, prepare, folder, deck, bank);
        switching.emplace(deck, bank);
        problem.clear();
        return true;
    }
    catch (const std::system_error &)
    {
        return false;
    }
}

auto PadShelf::retry(Deck deck, unsigned slot) -> bool
{
    if (busy() || !state(deck, slot).unavailable)
        return false;
    if (offline)
        return beginRestore();
    try
    {
        const Key key{deck, slot, selected(deck)};
        worker = std::async(std::launch::async,
                            [path = folder, key, rev = state(deck, slot).revision]
                            {
                                auto pad = io::PadStore(path).load(key.deck, key.slot, key.bank);
                                Batch result;
                                result.item.emplace(Item{key, metadata(pad), std::move(pad.track)});
                                result.item->info.revision = rev + 1;
                                return result;
                            });
        writing = key;
        problem.clear();
        return true;
    }
    catch (const std::system_error &)
    {
        return false;
    }
}

auto PadShelf::publish() -> bool
{
    while (!pending.banks.empty())
    {
        auto &row = pending.banks.back();
        if (!row.submitted)
            row.submitted = engine.installPadBank(row.deck, row.pcm, row.levels);
        if (!row.submitted || !engine.padBankReady(row.deck))
            return false;
        const auto index = indexOf(row.deck);
        current[index] = row.bank;
        if (switching)
        {
            auto &destination = catalog[index][row.bank];
            for (unsigned slot = 0; slot < destination.size(); ++slot)
            {
                auto &old = destination[slot];
                auto &next = pending.index[index][row.bank][slot];
                if (old.position && !next.used())
                    continue;
                next.revision =
                    old.revision + (old.unavailable != next.unavailable || old.name != next.name ||
                                            old.level != next.level || old.seconds != next.seconds
                                        ? 1U
                                        : 0U);
                old = std::move(next);
            }
        }
        pending.banks.pop_back();
    }
    if (restoring)
    {
        catalog = std::move(pending.index);
        offline = false;
    }
    return !pending.item || install(*pending.item);
}

void PadShelf::fail()
{
    if (restoring)
    {
        offline = true;
        for (auto &side : catalog)
            for (auto &row : side)
                for (auto &slot : row)
                    slot.unavailable = true;
    }
    if (editing)
    {
        const auto key = *editing;
        engine.setPadLevel(key.deck, key.slot, state(key.deck, key.slot).level);
        problem = tr("No se guardó el nivel. Inténtalo de nuevo.");
    }
    else if (renaming)
        problem = tr("No se guardó el nombre de la muestra. Inténtalo de nuevo.");
    else if (switching)
        problem = tr("No se pudo abrir el banco") + " " + juce::String(switching->second + 1) +
                  tr(". Se mantiene el anterior.");
    else
        problem = tr("No se pudo abrir o guardar el Sampler. Revisa el espacio y los permisos.");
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
            pending = worker.get();
            problem = std::move(pending.error);
        }
        catch (const std::exception &)
        {
            fail();
            restoring = false;
            pending = {};
        }
    }
    if (!publish())
        return;
    pending = {};
    restoring = false;
    switching.reset();
    writing.reset();
    editing.reset();
    renaming = false;
}
} // namespace dj::app
