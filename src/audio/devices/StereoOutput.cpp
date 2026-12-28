#include "StereoOutput.h"
#include "app/Text.h"
#include "domain/OutputConfiguration.h"

#include <chrono>

namespace dj::audio
{
namespace
{
auto uniqueOutput(const juce::StringArray &names, const juce::String &name) -> bool
{
    const auto first = names.indexOf(name);
    return first >= 0 && names.indexOf(name, false, first + 1) < 0;
}
} // namespace

static_assert(std::atomic<bool>::is_always_lock_free && std::atomic<unsigned>::is_always_lock_free);

auto StereoOutput::nativeBackend() -> std::unique_ptr<juce::AudioIODeviceType>
{
    std::unique_ptr<juce::AudioIODeviceType> type;
#if JUCE_MAC
    type.reset(juce::AudioIODeviceType::createAudioIODeviceType_CoreAudio());
#elif JUCE_WINDOWS
    type.reset(
        juce::AudioIODeviceType::createAudioIODeviceType_WASAPI(juce::WASAPIDeviceMode::shared));
#endif
    return type;
}

StereoOutput::StereoOutput(Engine &target) : StereoOutput(target, nativeBackend()) { open({}); }

StereoOutput::StereoOutput(Engine &target, std::unique_ptr<juce::AudioIODeviceType> backend)
    : engine(target), type(std::move(backend))
{
    if (type)
        type->addListener(this);
}
StereoOutput::~StereoOutput()
{
    if (type)
        type->removeListener(this);
    close();
}

auto StereoOutput::devices() -> juce::StringArray
{
    if (!type)
        return {};
    type->scanForDevices();
    return type->getDeviceNames(false);
}
auto StereoOutput::capabilities(const juce::String &name) -> OutputCapabilities
{
    if (!type || name.isEmpty())
        return {};
    std::unique_ptr<juce::AudioIODevice> probe;
    auto *selected = device.get();
    if (!selected || name != active.name)
    {
        probe.reset(type->createDevice(name, {}));
        selected = probe.get();
    }
    if (!selected)
        return {};
    return {selected->getOutputChannelNames(), selected->getAvailableSampleRates(),
            selected->getAvailableBufferSizes()};
}

auto StereoOutput::validate(OutputSettings &requested) -> juce::String
{
    const auto names = devices();
    if (!names.isEmpty() && requested.name.isEmpty())
        requested.name = names[type->getDefaultDeviceIndex(false)];
    if (requested.name.isEmpty() || !names.contains(requested.name))
        return tr("Salida no disponible. Actualiza la lista y elige un dispositivo.");
    const auto first = requested.headphoneFirstChannel;
    if (first < 0 || first % 2 != 0 || (requested.headphones.isEmpty() && first != 0))
        return tr("Elige otra salida estéreo disponible para los audífonos.");
    if (requested.headphones.isNotEmpty())
    {
        const auto &name = requested.headphones;
        if (requested.monitor || name == requested.name || !uniqueOutput(names, name) ||
            first > capabilities(name).channels.size() - 2)
            return tr("Elige otra salida estéreo disponible para los audífonos.");
    }
    const auto options = capabilities(requested.name);
    if (requested.monitor && (requested.firstChannel != 0 || options.channels.size() < 4))
        return tr("La preescucha necesita máster 1–2 y audífonos 3–4 en el mismo dispositivo.");
    if (requested.firstChannel < 0 || requested.firstChannel % 2 != 0 ||
        requested.firstChannel > options.channels.size() - 2)
        return tr("Ese par estéreo no está disponible. Selecciona otros canales.");
    if ((requested.rate != 0 && !options.rates.contains(requested.rate)) ||
        (requested.frames != 0 && !options.buffers.contains(requested.frames)))
        return tr("Ajustes no disponibles. Revisa la frecuencia y el búfer.");
    return {};
}

auto StereoOutput::open(OutputSettings requested) -> juce::String
{
    if (const auto error = validate(requested); error.isNotEmpty())
    {
        if (!device)
            message = error;
        return error;
    }
    if (device && !failed.load() &&
        (requested.sameMaster(selection()) || requested.sameMaster(active)))
    {
        selectedRate = requested.rate;
        selectedFrames = requested.frames;
        if (requested.headphones != active.headphones ||
            requested.headphoneFirstChannel != active.headphoneFirstChannel ||
            (active.headphones.isNotEmpty() && !phones.healthy()))
            return changeHeadphones(requested);
        message.clear();
        return {};
    }
    close();
    juce::BigInteger stereo;
    stereo.setRange(requested.firstChannel, requested.monitor ? 4 : 2, true);
    if (!start(requested, stereo))
    {
        close();
        message = tr("No se pudo abrir la salida estéreo. Revisa la conexión y los canales.");
        return message;
    }
    selectedRate = requested.rate;
    selectedFrames = requested.frames;
    message.clear();
    armed.store(true, std::memory_order_release);
    return changeHeadphones(requested);
}

auto StereoOutput::openMasterOnly(OutputSettings requested) -> juce::String
{
    if (requested.name.isEmpty())
        return tr("Selecciona el máster en Salida.");
    requested.monitor = false;
    requested.headphones.clear();
    requested.headphoneFirstChannel = 0;
    if (const auto error = open(requested); error.isNotEmpty())
        return error;
    message = tr("Máster activo sin preescucha. Revisa los audífonos en Salida.");
    return message;
}

auto StereoOutput::changeHeadphones(const OutputSettings &requested) -> juce::String
{
    engine.invalidateClipPreview();
    const auto &name = requested.headphones;
    if (name.isEmpty())
        phones.close();
    else if (!phones.open(*type, name, requested.headphoneFirstChannel, active.rate, active.frames))
    {
        if (!phones.healthy())
        {
            phones.close();
            active.headphones.clear();
            active.headphoneFirstChannel = 0;
        }
        message = tr("No se pudo abrir la preescucha. El máster sigue disponible. Revisa Salida.");
        return message;
    }
    active.headphones = name;
    active.headphoneFirstChannel = requested.headphoneFirstChannel;
    message.clear();
    return {};
}

auto StereoOutput::start(const OutputSettings &requested, const juce::BigInteger &stereo) -> bool
{
    device.reset(type->createDevice(requested.name, {}));
    if (!device || device->getName() != requested.name ||
        device->open({}, stereo, requested.rate, requested.frames).isNotEmpty())
        return false;
    active = {device->getName(), device->getCurrentSampleRate(),
              device->getCurrentBufferSizeSamples(), requested.firstChannel, requested.monitor};
    const domain::OutputConfiguration config{
        active.rate, active.frames, device->getActiveOutputChannels().countNumberOfSetBits()};
    const auto channels = device->getOutputChannelNames();
    if (channels.size() < requested.firstChannel + (requested.monitor ? 4 : 2) ||
        device->getActiveOutputChannels() != stereo ||
        domain::validateOutputConfiguration(config) != domain::OutputConfigurationError::none ||
        !engine.prepare(active.rate))
        return false;
    for (int i = 0; i < (active.monitor ? 4 : 2); ++i)
        activePair[static_cast<std::size_t>(i)] = channels[active.firstChannel + i];
    timing.reset();
    failed.store(false);
    device->start(this);
    return device->isPlaying() && !failed.load();
}
void StereoOutput::close()
{
    armed.store(false, std::memory_order_release);
    phones.close();
    if (device)
    {
        device->stop();
        device->close();
        device.reset();
    }
    engine.disconnect();
    active = {};
    selectedRate = 0;
    selectedFrames = 0;
    activePair = {};
    if (message.isEmpty())
        message = tr("Sin salida. Pulsa Salida para elegir un dispositivo.");
    stats.clear();
}
void StereoOutput::audioDeviceAboutToStart(juce::AudioIODevice *)
{
    // A backend restart requires a fresh user action, even at the same rate.
    if (armed.exchange(false))
        audioDeviceStopped();
}
void StereoOutput::audioDeviceStopped() noexcept
{
    armed.store(false);
    phones.silence();
    failed.store(true);
}
void StereoOutput::audioDeviceError(const juce::String &) noexcept { audioDeviceStopped(); }

void StereoOutput::audioDeviceIOCallbackWithContext(
    const float *const *, int, float *const *out, int channels, int frames,
    const juce::AudioIODeviceCallbackContext &) noexcept
{
    const auto start = std::chrono::steady_clock::now();
    if (frames <= 0)
        return;
    if (!out)
    {
        if (armed.load(std::memory_order_acquire))
            audioDeviceStopped();
        return;
    }
    const bool live = armed.load(std::memory_order_acquire) && !failed.load();
    const bool layout = live && channels == (active.monitor ? 4 : 2) && out[0] && out[1] &&
                        (!active.monitor || (out[2] && out[3]));
    if (!layout)
    {
        for (int i = 0; i < channels; ++i)
            if (out[i])
                std::fill_n(out[i], frames, 0.0F);
        if (live)
            audioDeviceStopped();
        return;
    }
    if (active.monitor)
        engine.render(out[0], out[1], frames, out[2], out[3]);
    else
        phones.render(engine, out[0], out[1], frames);
    timing.record(std::chrono::steady_clock::now() - start);
}

void StereoOutput::poll()
{
    if (!device)
        return;
    const auto current = revision();
    const auto changed = current != seenRevision;
    if (changed)
    {
        seenRevision = current;
        juce::BigInteger expected;
        const auto count = active.monitor ? 4 : 2;
        expected.setRange(active.firstChannel, count, true);
        const auto available = devices().contains(active.name);
        const auto channels = available ? device->getOutputChannelNames() : juce::StringArray{};
        if (channels.size() < active.firstChannel + count ||
            device->getActiveOutputChannels() != expected)
            failed.store(true);
        else
            for (int i = 0; i < count; ++i)
                if (activePair[static_cast<std::size_t>(i)] != channels[active.firstChannel + i])
                    failed.store(true);
    }
    if (failed.load() || !device->isOpen() || !device->isPlaying())
    {
        close();
        message =
            tr("Salida desconectada. Ambos decks están detenidos. Usa Salida para reconectar.");
        return;
    }
    if (active.headphones.isNotEmpty() &&
        (!phones.healthy() ||
         (changed && !uniqueOutput(type->getDeviceNames(false), active.headphones))))
    {
        engine.invalidateClipPreview();
        phones.close();
        active.headphones.clear();
        active.headphoneFirstChannel = 0;
        message = tr("Preescucha desconectada. El máster sigue activo. Revisa Salida.");
    }
    const auto now = juce::Time::getMillisecondCounter();
    if (now - lastUpdate >= 1000U)
    {
        lastUpdate = now;
        report();
    }
}
void StereoOutput::report()
{
    const auto result = callbackTiming();
    if (!result.count)
        return;
    const auto display = [](unsigned micros)
    {
        return (micros == CallbackTiming::kOverflowUs ? tr("≥") : juce::String{}) +
               juce::String(micros);
    };
    const auto errors = xruns();
    stats = type->getTypeName() + "   /   " + tr("Callback") + "  p95 " + display(result.p95Us) +
            tr(" µs   p99 ") + display(result.p99Us) + tr(" µs   /   XRuns ") +
            (errors < 0 ? tr("sin dato") : juce::String(errors));
}
} // namespace dj::audio
