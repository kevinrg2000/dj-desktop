#include "PluginLoader.h"

#include "app/Text.h"

#include <AudioToolbox/AudioToolbox.h>

#include <array>
#include <cmath>

namespace dj::plugins
{
namespace
{
const auto *const kAudioUnitEffect = "AudioUnit:Effects/aufx,";

auto fourCC(OSType type) -> juce::String
{
    const std::array<char, 4> bytes{
        static_cast<char>((type >> 24U) & 0xffU), static_cast<char>((type >> 16U) & 0xffU),
        static_cast<char>((type >> 8U) & 0xffU), static_cast<char>(type & 0xffU)};
    return juce::String::fromUTF8(bytes.data(), static_cast<int>(bytes.size()));
}

auto vst3Bundle(const juce::File &file) -> bool
{
    return file.isDirectory() && file.hasFileExtension(".vst3");
}

auto configureStereo(juce::AudioPluginInstance &instance) -> bool
{
    auto layout = instance.getBusesLayout();
    if (layout.inputBuses.isEmpty() || layout.outputBuses.isEmpty())
        return false;

    for (auto *buses : {&layout.inputBuses, &layout.outputBuses})
    {
        buses->set(0, juce::AudioChannelSet::stereo());
        for (int i = 1; i < buses->size(); ++i)
            buses->set(i, juce::AudioChannelSet::disabled());
    }

    return instance.setBusesLayout(layout) && instance.getBusesLayout() == layout;
}

auto create(const juce::PluginDescription &description, double rate, int block, juce::String &error)
    -> std::unique_ptr<juce::AudioPluginInstance>
{
    if (description.pluginFormatName == juce::AudioUnitPluginFormat::getFormatName() &&
        description.fileOrIdentifier.startsWith(kAudioUnitEffect))
    {
        juce::AudioUnitPluginFormat format;
        return format.createInstanceFromDescription(description, rate, block, error);
    }

    if (description.pluginFormatName == juce::VST3PluginFormat::getFormatName() &&
        juce::File::isAbsolutePath(description.fileOrIdentifier) &&
        vst3Bundle(juce::File(description.fileOrIdentifier)))
    {
        juce::VST3PluginFormat format;
        return format.createInstanceFromDescription(description, rate, block, error);
    }

    error = tr("Elige un Audio Unit instalado o un paquete .vst3 disponible.");
    return {};
}
} // namespace

auto PluginLoader::audioUnits() -> juce::Array<juce::PluginDescription>
{
    juce::Array<juce::PluginDescription> results;
    const AudioComponentDescription filter{kAudioUnitType_Effect, 0, 0, 0, 0};
    juce::AudioUnitPluginFormat format;
    AudioComponent component{};
    while ((component = AudioComponentFindNext(component, &filter)) != nullptr)
    {
        AudioComponentDescription info{};
        if (AudioComponentGetDescription(component, &info) != noErr ||
            (info.componentFlags & kAudioComponentFlag_IsV3AudioUnit) != 0)
            continue;

        // The system registry exposes names and identifiers without opening the effect.
        juce::PluginDescription description;
        description.pluginFormatName = juce::AudioUnitPluginFormat::getFormatName();
        description.fileOrIdentifier = kAudioUnitEffect + fourCC(info.componentSubType) + "," +
                                       fourCC(info.componentManufacturer);
        description.name = format.getNameOfPluginFromIdentifier(description.fileOrIdentifier);
        description.descriptiveName = description.name;
        results.add(std::move(description));
    }
    return results;
}

auto PluginLoader::vst3(const juce::File &file) -> juce::Array<juce::PluginDescription>
{
    if (!vst3Bundle(file))
        return {};

    juce::VST3PluginFormat format;
    juce::OwnedArray<juce::PluginDescription> found;
    format.findAllTypesForFile(found, file.getFullPathName());
    juce::Array<juce::PluginDescription> effects;
    // The VST3 manifest may omit bus counts. Inspect the actual layout after loading.
    for (const auto *description : found)
        if (!description->isInstrument)
            effects.add(*description);
    return effects;
}

auto PluginLoader::load(const juce::PluginDescription &description, double rate, int block,
                        juce::String &error) -> std::unique_ptr<juce::AudioPluginInstance>
{
    error.clear();
    if (!std::isfinite(rate) || rate <= 0 || block <= 0)
    {
        error = tr("La salida de audio aún no está configurada.");
        return {};
    }
    if (description.isInstrument)
    {
        error = tr("Elige un plugin de efecto estéreo.");
        return {};
    }

    auto instance = create(description, rate, block, error);
    if (!instance)
    {
        if (error.isEmpty())
            error = tr("No se pudo abrir el plugin.");
        return {};
    }

    if (instance->getPluginDescription().isInstrument || instance->isMidiEffect() ||
        !configureStereo(*instance))
    {
        error = tr("El plugin necesita una entrada y una salida principales estéreo.");
        return {};
    }
    return instance;
}
} // namespace dj::plugins
