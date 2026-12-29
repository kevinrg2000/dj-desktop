#include "EffectMemories.h"

#include "app/Text.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace dj::app
{
namespace
{
namespace fs = std::filesystem;
struct EffectId
{
    audio::Effect effect;
    std::string_view key;
};
constexpr std::array kEffects{
    EffectId{audio::Effect::highPass, "high-pass"}, EffectId{audio::Effect::lowPass, "low-pass"},
    EffectId{audio::Effect::flanger, "flanger"},    EffectId{audio::Effect::echo, "echo"},
    EffectId{audio::Effect::reverb, "reverb"},      EffectId{audio::Effect::phaser, "phaser"}};
constexpr auto kVersion = "dj-fx-v1";
constexpr int kMaxBytes = 128;

auto valid(EffectMemory value) -> bool
{
    return std::ranges::find(kEffects, value.effect, &EffectId::effect) != kEffects.end() &&
           value.beats >= .0625F && value.beats <= 8.F && value.wet >= 0.F && value.wet <= 1.F;
}

auto encode(EffectMemory value) -> std::string
{
    std::ostringstream text;
    text.imbue(std::locale::classic());
    const auto effect = std::ranges::find(kEffects, value.effect, &EffectId::effect);
    text << kVersion << ' ' << effect->key << ' '
         << std::setprecision(std::numeric_limits<float>::max_digits10) << value.beats << ' '
         << value.wet << '\n';
    return text.str();
}

auto decode(const std::string &text) -> EffectMemory
{
    std::istringstream input(text);
    input.imbue(std::locale::classic());
    std::string version, key;
    EffectMemory value;
    if (!(input >> version >> key >> value.beats >> value.wet) || version != kVersion)
        throw std::runtime_error("Invalid FX memory");
    const auto effect = std::ranges::find(kEffects, key, &EffectId::key);
    if (effect == kEffects.end())
        throw std::runtime_error("Unknown effect");
    value.effect = effect->effect;
    if (!valid(value) || encode(value) != text)
        throw std::runtime_error("Invalid FX memory values");
    return value;
}

auto nativePath(const juce::File &file) -> fs::path
{
    const auto name = file.getFullPathName().toStdString();
    return std::u8string(name.begin(), name.end());
}

auto slotFile(const juce::File &directory, unsigned index) -> juce::File
{
    return directory.getChildFile("fx-memory-" + juce::String(index + 1) + "-v1.txt");
}

auto regularOrMissing(const juce::File &file) -> bool
{
    const auto status = fs::symlink_status(nativePath(file));
    if (fs::is_regular_file(status))
        return true;
    if (status.type() != fs::file_type::not_found)
        throw std::runtime_error("Invalid FX memory path");
    return false;
}

auto readMemory(const juce::File &file) -> std::optional<EffectMemory>
{
    if (!regularOrMissing(file))
        return {};
    juce::FileInputStream stream(file);
    std::array<char, kMaxBytes + 1> bytes{};
    if (!stream.openedOk())
        throw std::runtime_error("Cannot open FX memory");
    const auto length = stream.read(bytes.data(), static_cast<int>(bytes.size()));
    if (length <= 0 || length > kMaxBytes || !stream.isExhausted() || stream.getStatus().failed())
        throw std::runtime_error("Cannot read FX memory");
    return decode(std::string(bytes.data(), static_cast<std::size_t>(length)));
}

void storeMemory(const juce::File &file, EffectMemory value)
{
    const auto parent = file.getParentDirectory();
    if (parent.isSymbolicLink() || parent.createDirectory().failed() ||
        !fs::is_directory(fs::symlink_status(nativePath(parent))))
        throw std::runtime_error("Invalid FX memory directory");
    regularOrMissing(file);
    const auto text = encode(value);
    const juce::TemporaryFile temporary(file);
    const auto &staging = temporary.getFile();
    {
        juce::FileOutputStream stream(staging);
        if (!stream.openedOk() || !stream.write(text.data(), text.size()))
            throw std::runtime_error("Cannot write FX memory");
        stream.flush();
        if (stream.getStatus().failed())
            throw std::runtime_error("Cannot flush FX memory");
    }
    if (staging.getSize() != static_cast<juce::int64>(text.size()))
        throw std::runtime_error("Incomplete FX memory write");
    regularOrMissing(file);
    fs::rename(nativePath(staging), nativePath(file));
}

void eraseMemory(const juce::File &file)
{
    if (file.getParentDirectory().isSymbolicLink())
        throw std::runtime_error("Invalid FX memory directory");
    if (regularOrMissing(file) && !fs::remove(nativePath(file)))
        throw std::runtime_error("Cannot delete FX memory");
}
} // namespace

EffectMemories::EffectMemories(const juce::File &preferences)
{
    if (preferences != juce::File{})
    {
        directory = preferences.getParentDirectory();
        launch(Operation::recover);
    }
}

auto EffectMemories::unavailable(unsigned slot) const -> bool
{
    return slot < slots.size() && slots[slot].unavailable;
}

auto EffectMemories::get(unsigned slot) const -> std::optional<EffectMemory>
{
    return slot < slots.size() ? slots[slot].memory : std::nullopt;
}

auto EffectMemories::save(unsigned slot, EffectMemory value) -> bool
{
    return valid(value) && launch(Operation::save, slot, value);
}

auto EffectMemories::erase(unsigned slot) -> bool
{
    return get(slot).has_value() && launch(Operation::erase, slot);
}

auto EffectMemories::retry(unsigned slot) -> bool
{
    return unavailable(slot) && launch(Operation::retry, slot);
}

auto EffectMemories::launch(Operation next, unsigned slot, std::optional<EffectMemory> value)
    -> bool
{
    if (slot >= slots.size() || busy() || (next == Operation::save && unavailable(slot)))
        return false;
    operation = next;
    pendingSlot = slot;
    message.clear();
    if (directory == juce::File{})
    {
        slots[slot] = {value, false};
        return true;
    }
    try
    {
        worker = std::async(std::launch::async, execute, directory, next, slot, value, slots);
    }
    catch (const std::system_error &)
    {
        failure();
        return false;
    }
    const auto number = juce::String(slot + 1);
    if (next == Operation::save)
        message = tr("Guardando memoria ") + number + tr("…");
    else if (next == Operation::erase)
        message = tr("Borrando memoria ") + number + tr("…");
    else
        message = tr("Recuperando memorias…");
    return true;
}

auto EffectMemories::execute(const juce::File &parent, Operation op, unsigned slot,
                             std::optional<EffectMemory> value, Slots current) -> Slots
{
    if (op == Operation::save)
    {
        storeMemory(slotFile(parent, slot), *value);
        current[slot] = {value, false};
    }
    else if (op == Operation::erase)
    {
        eraseMemory(slotFile(parent, slot));
        current[slot] = {};
    }
    else
    {
        for (unsigned i = 0; i < current.size(); ++i)
        {
            if (op == Operation::retry && i != slot)
                continue;
            try
            {
                if (parent.isSymbolicLink())
                    throw std::runtime_error("Invalid FX memory directory");
                current[i] = {readMemory(slotFile(parent, i)), false};
            }
            catch (const std::exception &)
            {
                current[i] = {{}, true};
            }
        }
    }
    return current;
}

void EffectMemories::poll()
{
    if (!busy() || worker.wait_for(std::chrono::seconds{0}) != std::future_status::ready)
        return;
    try
    {
        slots = worker.get();
    }
    catch (const std::exception &)
    {
        failure();
        return;
    }
    message.clear();
    const auto number = juce::String(pendingSlot + 1);
    if (operation == Operation::save)
        message = tr("Memoria ") + number + tr(" guardada.");
    else if (operation == Operation::erase)
        message = tr("Memoria ") + number + tr(" borrada.");
    else if (operation == Operation::retry && unavailable(pendingSlot))
        message = tr("No se pudo recuperar la memoria ") + number + ".";
}

void EffectMemories::failure()
{
    const auto number = juce::String(pendingSlot + 1);
    if (operation == Operation::save)
        message = tr("No se guardó la memoria ") + number +
                  tr(". Comprueba el espacio y vuelve a intentarlo.");
    else if (operation == Operation::erase)
        message = tr("No se borró la memoria ") + number +
                  tr(". Comprueba el acceso y vuelve a intentarlo.");
    else
    {
        message = tr("No se pudieron recuperar las memorias.");
        if (operation == Operation::recover)
            for (auto &slot : slots)
                slot = {{}, true};
    }
}
} // namespace dj::app
