#include "features/midi/MidiBindings.h"

#include "app/Text.h"

#include <algorithm>
#include <array>
#include <sstream>

namespace dj::midi
{
namespace
{
using enum Control;
struct Definition
{
    const char *id;
    const char *label;
    Control type;
    Address source{};
};

// Preliminary interoperability data. Unverified controls without addresses require Learn.
constexpr Definition kGlobals[]{{"cross", "Crossfader", absolute, {16, 8}},
                                {"master", "Volumen máster", absolute, {15, 35}},
                                {"cueMix", "Mezcla de auriculares", absolute, {15, 39}},
                                {"cueGain", "Volumen de auriculares", absolute, {15, 47}},
                                {"browse", "Navegar por pistas", relative, {16, 0}},
                                {"browsePress", "Pulsar Browse", button, {16, 7, true}},
                                {"beats", "División de FX", relative, {9, 5}},
                                {"wet", "Mezcla de FX", absolute, {9, 4}},
                                {"hpf", "FX · Paso alto", button, {9, 0, true}},
                                {"lpf", "FX · Paso bajo", button, {9, 1, true}},
                                {"flanger", "FX · Flanger", button, {9, 2, true}},
                                {"echo", "FX · Eco", button, {10, 3, true}},
                                {"reverb", "FX · Reverberación", button, {10, 4, true}},
                                {"phaser", "FX · Phaser", button, {10, 5, true}},
                                {"clipsView", "Compases · Abrir o cerrar", button},
                                {"clipsMark", "Compases · Marcar 1", button},
                                {"clipsRecord", "Compases · Grabar o cancelar", button}};
constexpr Definition kDeck[]{{"load", "Cargar", button, {16, 2, true}},
                             {"play", "Reproducir / pausa", button, {1, 0, true}},
                             {"cue", "Cue", button, {1, 1, true}},
                             {"sync", "Sincronizar", button, {1, 2, true}},
                             {"shift", "Shift", button, {1, 32, true}},
                             {"pfl", "Preescucha", button, {1, 27, true}},
                             {"touch", "Tocar jog", button, {1, 6, true}},
                             {"jog", "Girar jog", relative, {1, 6}},
                             {"scratch", "Scratch", button, {1, 7, true}},
                             {"pitch", "Tempo", absolute, {1, 9}},
                             {"bendMinus", "Frenar tempo", button, {1, 12, true}},
                             {"bendPlus", "Acelerar tempo", button, {1, 11, true}},
                             {"level", "Nivel", absolute, {1, 28}},
                             {"gain", "Ganancia", absolute, {1, 22}},
                             {"high", "Agudos", absolute, {1, 23}},
                             {"mid", "Medios", absolute, {1, 24}},
                             {"low", "Graves", absolute, {1, 25}},
                             {"filter", "Filtro", absolute, {1, 26}},
                             {"tap", "Marcar tempo", button, {9, 9, true}},
                             {"loop", "Bucle", button, {5, 64, true}},
                             {"half", "Mitad de bucle", button, {5, 52, true}},
                             {"double", "Doble de bucle", button, {5, 53, true}},
                             {"hot", "Modo Hot Cue", button, {5, 0, true}},
                             {"auto", "Modo de bucle automático", button, {5, 13, true}},
                             {"cuts", "Modo de cortes", button, {5, 7, true}},
                             {"sampler", "Modo de muestras", button, {5, 11, true}},
                             {"fxHold", "Mantener FX", button, {9, 3}},
                             {"fxLock", "Fijar FX", button},
                             {"brake", "Frenado", button, {1, 4, true}}};
constexpr auto kHeader = "DJ-MIDI-1";
constexpr int kFileLimit = 8192;

auto readRow(std::istringstream &rows, MidiBindings &result, const juce::String &id) -> bool
{
    Mapping map;
    auto &source = map.address;
    int encoding = 0;
    if (!(rows >> source.channel >> source.number >> source.note >> encoding >> map.invert) ||
        encoding < 0 || encoding > static_cast<int>(Encoding::pulse))
        return false;
    map.encoding = static_cast<Encoding>(encoding);
    const auto *action = result.byId(id);
    return action && !action->mapping && !result.find(source) && result.assign(id, map);
}
} // namespace

auto Address::text() const -> juce::String
{
    return tr("Canal ") + juce::String(channel) + (note ? tr(" · Nota ") : tr(" · CC ")) +
           juce::String(number);
}

auto Packet::text() const -> juce::String
{
    const auto kind = !address.note ? tr(" · Valor ")
                      : noteOff     ? tr(" · Soltar ")
                                    : tr(" · Pulsar ");
    const std::array<juce::uint8, 3> bytes{static_cast<juce::uint8>(statusByte),
                                           static_cast<juce::uint8>(address.number),
                                           static_cast<juce::uint8>(value)};
    return address.text() + kind + juce::String(value) + tr(" · ") +
           juce::String::toHexString(bytes.data(), static_cast<int>(bytes.size()), 1).toUpperCase();
}

auto Action::accepts(const Mapping &candidate) const -> bool
{
    const auto &source = candidate.address;
    return source.channel >= 1 && source.channel <= 16 && source.number >= 0 &&
           source.number <= 127 && (!source.note || type == button) &&
           (candidate.encoding == Encoding::standard ||
            (type == relative && candidate.encoding == Encoding::centred) ||
            (type == button && !source.note && candidate.encoding == Encoding::pulse)) &&
           (type != button || !candidate.invert);
}

auto Action::paddle() const -> bool
{
    return mapping && mapping->encoding == Encoding::standard &&
           ((id == "a.fxHold" && mapping->address == Address{9, 3}) ||
            (id == "b.fxHold" && mapping->address == Address{10, 3}));
}

auto Action::apply(const Packet &packet) -> std::optional<float>
{
    if (!mapping || packet.address != mapping->address)
        return {};
    const auto raw = packet.value;
    if (paddle())
    {
        if (raw < 0 || raw > 2)
            return {};
        held = raw != 0;
        return static_cast<float>(raw);
    }
    if (type == button)
    {
        if (mapping->encoding == Encoding::pulse)
            return 1.0F;
        const bool down = !packet.noteOff && raw != 0;
        if (held == down)
            return {};
        held = down;
        return down ? 1.0F : 0.0F;
    }
    if (type == absolute)
        return static_cast<float>(mapping->invert ? 127 - raw : raw) / 127.0F;
    const auto delta =
        mapping->encoding == Encoding::centred ? raw - 64 : (raw < 64 ? raw : raw - 128);
    if (delta == 0)
        return {};
    return static_cast<float>(mapping->invert ? -delta : delta);
}

MidiBindings::MidiBindings()
{
    const auto add = [this](const Definition &def, int deck)
    {
        const juce::String prefix = deck < 0 ? "" : deck == 0 ? "a." : "b.";
        const juce::String label = deck < 0 ? "" : deck == 0 ? tr("A · ") : tr("B · ");
        Action action{prefix + def.id, label + tr(def.label), def.type, {}};
        if (def.source.channel > 0)
        {
            auto address = def.source;
            if (action.id == "b.load")
                ++address.number;
            else
                address.channel += std::max(deck, 0);
            action.mapping = Mapping{address};
        }
        entries.push_back(std::move(action));
    };
    for (const auto &def : kGlobals)
        add(def, -1);
    for (int deck = 0; deck < 2; ++deck)
    {
        for (const auto &def : kDeck)
            add(def, deck);
        for (int pad = 0; pad < 8; ++pad)
        {
            const auto number = juce::String(pad + 1);
            entries.push_back({(deck == 0 ? "a.pad" : "b.pad") + number,
                               (deck == 0 ? tr("A · Pad ") : tr("B · Pad ")) + number, button,
                               Mapping{{5 + deck, 20 + pad, true}}});
        }
    }
}

auto MidiBindings::find(Address source) -> Action *
{
    for (auto &entry : entries)
        if (entry.mapping && entry.mapping->address == source)
            return &entry;
    return nullptr;
}

auto MidiBindings::byId(const juce::String &id) -> Action *
{
    for (auto &entry : entries)
        if (entry.id == id)
            return &entry;
    return nullptr;
}

auto MidiBindings::assign(const juce::String &id, Mapping map) -> bool
{
    auto *target = byId(id);
    if (!target || !target->accepts(map))
        return false;
    if (auto *previous = find(map.address))
        previous->mapping.reset();
    target->mapping = map;
    release();
    return true;
}

void MidiBindings::release()
{
    for (auto &entry : entries)
        entry.held = false;
}

auto MidiBindings::save(const juce::File &file) const -> bool
{
    if (!file.hasFileExtension("djmap"))
        return false;
    juce::String rows;
    rows << kHeader << "\n";
    for (const auto &entry : entries)
    {
        if (!entry.mapping)
            continue;
        const auto &map = *entry.mapping;
        rows << entry.id << " " << map.address.channel << " " << map.address.number << " "
             << static_cast<int>(map.address.note) << " " << static_cast<int>(map.encoding) << " "
             << static_cast<int>(map.invert) << "\n";
    }
    rows << "END\n";
    return file.replaceWithData(rows.toRawUTF8(), rows.getNumBytesAsUTF8());
}

auto MidiBindings::load(const juce::File &file) -> bool
{
    if (!file.hasFileExtension("djmap") || !file.existsAsFile())
        return false;
    std::array<char, kFileLimit + 1> bytes{};
    juce::FileInputStream stream(file);
    if (!stream.openedOk())
        return false;
    const int count = stream.read(bytes.data(), kFileLimit + 1);
    if (count <= 0 || count > kFileLimit || stream.getStatus().failed() || !stream.isExhausted())
        return false;
    std::istringstream rows(std::string(bytes.data(), static_cast<size_t>(count)));
    rows.imbue(std::locale::classic());
    std::string id;
    if (!(rows >> id) || id != kHeader)
        return false;
    MidiBindings result;
    for (auto &entry : result.entries)
        entry.mapping.reset();
    int mapped = 0;
    while (rows >> id && id != "END")
    {
        if (id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.12345678") !=
                std::string::npos ||
            !readRow(rows, result, juce::String(id)))
            return false;
        ++mapped;
    }
    if (mapped == 0 || id != "END" || (rows >> id))
        return false;
    // Older partial Mixtrack maps may include the stock browser but omit one or both loads.
    MidiBindings preset;
    const auto dial = preset.byId("browse")->mapping;
    if (dial && result.find(dial->address) == result.byId("browse"))
    {
        for (const auto *name : {"a.load", "b.load"})
        {
            const auto buttonMap = preset.byId(name)->mapping;
            auto &target = result.byId(name)->mapping;
            if (!target && buttonMap && !result.find(buttonMap->address))
                target = buttonMap;
        }
    }
    entries.swap(result.entries);
    return true;
}

namespace
{
constexpr std::array kNavigationIds{"browse", "browsePress", "a.load", "b.load"};
constexpr std::array kNavigationLabels{"Giro", "Pulsar", "Load A", "Load B"};
} // namespace

void BrowseSetup::turn(const Packet &packet)
{
    const auto value = packet.value;
    if (packet.address.note || (value != 1 && value != 127 && value != 65 && value != 63))
    {
        warning = tr("Se necesita un giro de una muesca (CC 1/127 o 65/63).");
        return;
    }
    if (right == 0)
    {
        right = value;
        pending.front() = {packet.address,
                           (value == 65 || value == 63) ? Encoding::centred : Encoding::standard,
                           value == 127 || value == 63};
    }
    else if (packet.address != pending.front().address || value != 128 - right)
        warning = tr("Usa el mismo dial en sentido contrario o pulsa Reiniciar.");
    else
        ++count;
}

void BrowseSetup::receive(const Packet &packet)
{
    if (ready() || packet.noteOff || packet.value == 0)
        return;
    warning.clear();
    if (count == 0)
    {
        turn(packet);
        return;
    }
    for (size_t i = 0; i < count; ++i)
    {
        if (pending[i].address == packet.address)
        {
            warning = tr("Control repetido. Pulsa el botón indicado o reinicia.");
            return;
        }
    }
    pending[count++] = Mapping{packet.address};
}

auto BrowseSetup::instruction() const -> juce::String
{
    if (count == 0)
        return right == 0 ? tr("1 de 5 · Gira Browse una muesca a la derecha.")
                          : tr("2 de 5 · Gira Browse una muesca a la izquierda.");
    if (count == 1)
        return tr("3 de 5 · Pulsa y suelta Browse.");
    if (count == 2)
        return tr("4 de 5 · Pulsa y suelta Load del deck A.");
    if (count == 3)
        return tr("5 de 5 · Pulsa y suelta Load del deck B.");
    return tr("Revisa las cuatro asignaciones antes de confirmar.");
}

auto BrowseSetup::review(const MidiBindings &bindings) const -> juce::String
{
    auto text =
        ready() ? tr("Confirmar mapa aplicará los cuatro cambios.") : tr("Acciones MIDI en pausa.");
    if (right != 0)
    {
        text += pending.front().encoding == Encoding::centred ? tr(" Relativo 65/63")
                                                              : tr(" Relativo 1/127");
        text += pending.front().invert ? tr(" invertido.") : tr(" directo.");
    }
    for (size_t i = 0; i < count; ++i)
    {
        const auto address = pending[i].address;
        text += "\n" + tr(kNavigationLabels[i]) + tr(" · ") + address.text();
        for (const auto &action : bindings.actions())
            if (action.mapping && action.mapping->address == address &&
                action.id != kNavigationIds[i])
                text += tr(" · Reemplaza ") + action.label;
    }
    if (warning.isNotEmpty())
        text += "\n" + warning;
    return text;
}

auto BrowseSetup::commit(MidiBindings &bindings) const -> bool
{
    if (!ready())
        return false;
    auto result = bindings;
    for (size_t i = 0; i < count; ++i)
        if (!result.assign(kNavigationIds[i], pending[i]))
            return false;
    bindings = std::move(result);
    return true;
}
} // namespace dj::midi
