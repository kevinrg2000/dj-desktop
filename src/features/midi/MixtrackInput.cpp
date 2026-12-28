#include "features/midi/MixtrackInput.h"

#include "app/Text.h"

namespace dj::midi
{
MixtrackInput::MixtrackInput(bool enableHardware)
    : profileName(tr("Mixtrack Pro FX · Mapa preliminar")), hardware(enableHardware)
{
    if (hardware)
    {
        devices = juce::MidiDeviceListConnection::make([this] { refreshNeeded = true; });
        refreshNeeded = true;
    }
}

MixtrackInput::~MixtrackInput()
{
    lights.detach();
    panel.reset();
    devices.reset();
    if (input)
        input->stop();
    input.reset();
}

auto MixtrackInput::matches(const juce::String &name) -> bool
{
    auto product = name.toLowerCase().retainCharacters("abcdefghijklmnopqrstuvwxyz0123456789");
    if (product.startsWith("numark"))
        product = product.substring(6);
    return product == "mixtrackprofx" || product == "mixtrackprofxmidi" ||
           product == "mixtrackprofxmidi1" || product == "mixtrackprofxport1" ||
           product == "mixtrackprofxusbmidi" || product == "mixtrackprofxmidiin" ||
           product == "mixtrackprofxmidiout";
}

auto MixtrackInput::uniquePort(const juce::Array<juce::MidiDeviceInfo> &ports)
    -> std::optional<juce::MidiDeviceInfo>
{
    std::optional<juce::MidiDeviceInfo> found;
    for (const auto &port : ports)
    {
        if (!matches(port.name))
            continue;
        if (found)
            return {};
        found = port;
    }
    return found;
}

void MixtrackInput::refresh()
{
    refreshNeeded = false;
    retryAt = juce::Time::getMillisecondCounterHiRes() + 2000.0;
    const auto source = uniquePort(juce::MidiInput::getAvailableDevices());
    if (input && source != input->getDeviceInfo())
        disconnect();
    if (!source)
        return;
    if (!input)
    {
        input = juce::MidiInput::openDevice(source->identifier, this);
        if (!input)
        {
            monitor = tr("Puerto ocupado o no disponible. Reintentando…");
            return;
        }
        portName = source->name;
        monitor.clear();
        input->start();
    }
    const auto destination = uniquePort(juce::MidiOutput::getAvailableDevices());
    if (output && destination == output->getDeviceInfo())
        return;
    lights.attach({});
    output.reset();
    if (destination)
        output = juce::MidiOutput::openDevice(destination->identifier);
    if (output)
        lights.attach([this](const auto &message) { output->sendMessageNow(message); });
}

void MixtrackInput::feedback(const app::LiveControls &live, const audio::Snapshot &engine)
{
    if (hardware && input && output && !learning())
        lights.update(live, engine, bindings);
}

void MixtrackInput::disconnect()
{
    lights.attach({});
    output.reset();
    if (input)
        input->stop();
    input.reset();
    portName.clear();
    reset();
}

void MixtrackInput::reset()
{
    fifo.read(kCapacity);
    overflow.store(false);
    cancel();
    monitor.clear();
    bindings.release();
    if (onReset)
        onReset();
}

void MixtrackInput::handleIncomingMidiMessage(juce::MidiInput *, const juce::MidiMessage &message)
{
    if (message.getRawDataSize() != 3)
        return;
    const auto *data = message.getRawData();
    const int kind = data[0] & 0xf0;
    if ((kind != 0x80 && kind != 0x90 && kind != 0xb0) || data[1] > 127 || data[2] > 127)
        return;
    const auto slot = fifo.write(1);
    if (slot.blockSize1 == 0)
    {
        overflow.store(true);
        return;
    }
    const Address address{(data[0] & 15) + 1, data[1], kind != 0xb0};
    const bool released = kind == 0x80 || (kind == 0x90 && data[2] == 0);
    queue[static_cast<size_t>(slot.startIndex1)] = {{address, data[2], released, data[0]},
                                                    juce::Time::getMillisecondCounterHiRes()};
}

void MixtrackInput::poll()
{
    if (hardware && (refreshNeeded ||
                     ((!input || !output) && juce::Time::getMillisecondCounterHiRes() >= retryAt)))
        refresh();
    if (overflow.load())
    {
        reset();
        monitor = tr("Cola MIDI llena. Vuelve a mover el control.");
        return;
    }
    const auto batch = fifo.read(kCapacity);
    batch.forEach(
        [this](int index)
        {
            const auto &arrival = queue[static_cast<size_t>(index)];
            dispatchTimeMs = arrival.timeMs;
            dispatch(arrival.packet);
        });
}

namespace
{
// The shifted layer uses distinct notes. An explicit Learn assignment always wins.
auto unshifted(Address source) -> Address
{
    auto &n = source.number;
    if (source.note && (source.channel == 5 || source.channel == 6))
    {
        if (n == 54 || n == 55)
            n -= 2;
        else if (n == 65)
            n = 64;
        else if (n >= 28 && n <= 35)
            n -= 8;
    }
    else if (source.note && source.channel <= 2 && (n == 43 || n == 44))
        n -= 32;
    else if (source.channel == 16 && !source.note && n == 1)
        n = 0;
    else if (source.channel == 16 && source.note && n == 6)
        n = 7;
    return source;
}
} // namespace

void MixtrackInput::dispatch(const Packet &packet)
{
    monitor = packet.text();
    if (setup)
    {
        setup->receive(packet);
        return;
    }
    if (target)
    {
        if (!capture && !packet.noteOff)
        {
            proposed.address = packet.address;
            if (target->accepts(proposed))
                capture = packet;
            else
                monitor += tr(" · Se necesita un CC");
        }
        return;
    }
    auto normalized = packet;
    auto *action = bindings.find(packet.address);
    if (!action)
    {
        normalized.address = unshifted(packet.address);
        static MidiBindings preset;
        auto *candidate = bindings.find(normalized.address);
        const auto *original = preset.find(normalized.address);
        if (original && candidate && original->id == candidate->id)
            action = candidate;
    }
    if (!action)
    {
        monitor += tr(" · Sin asignar");
        return;
    }
    monitor += tr(" · ") + action->label;
    if (const auto value = action->apply(normalized); value && onAction)
    {
        onAction(*action, *value);
        if (action->mapping && action->mapping->encoding == Encoding::pulse)
            onAction(*action, 0.0F);
    }
}

auto MixtrackInput::status() const -> juce::String
{
    if (monitor.isNotEmpty())
        return tr("MIDI · ") + monitor;
    return connected()
               ? tr("MIDI · ") + portName + (output ? tr(" · LED") : tr(" · Sin salida LED"))
               : tr("MIDI · Sin conexión");
}

void MixtrackInput::learn(const juce::String &id, Encoding encoding, bool invert)
{
    if (!connected())
        return;
    reset();
    target = bindings.byId(id);
    proposed = {{}, encoding, invert};
}

void MixtrackInput::configureBrowse()
{
    if (!connected())
        return;
    reset();
    setup.emplace();
}

auto MixtrackInput::instruction() const -> juce::String
{
    return setup ? setup->instruction() : tr("Destino y tipo de control");
}

auto MixtrackInput::preview() const -> juce::String
{
    if (setup)
        return setup->review(bindings);
    if (!capture)
        return {};
    auto description = capture->text();
    for (const auto &action : actions())
        if (action.mapping && action.mapping->address == proposed.address && &action != target)
            description += tr("\nReemplazará la asignación de ") + action.label;
    return description;
}

void MixtrackInput::cancel()
{
    if (learning())
        fifo.read(kCapacity);
    target = nullptr;
    capture.reset();
    setup.reset();
}

auto MixtrackInput::confirm() -> bool
{
    if (!canAssign() || !connected() || overflow.load() || refreshNeeded)
        return false;
    const bool assigned =
        setup ? setup->commit(bindings) : target && bindings.assign(target->id, proposed);
    cancel();
    if (assigned && !profileName.endsWith(" *"))
        profileName += " *";
    return assigned;
}

auto MixtrackInput::load(const juce::File &file) -> bool
{
    if (learning() || !bindings.load(file))
        return false;
    reset();
    profileName = file.getFileNameWithoutExtension();
    return true;
}

auto MixtrackInput::save(const juce::File &file) -> bool
{
    if (learning() || !bindings.save(file))
        return false;
    profileName = file.getFileNameWithoutExtension();
    return true;
}
} // namespace dj::midi
