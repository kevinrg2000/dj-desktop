#include "OutputPreferences.h"
#include "Text.h"
#include "audio/devices/StereoOutput.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <optional>
#include <string_view>

namespace dj::app
{
namespace
{
constexpr int kMaxBytes = 16 * 1024;
constexpr int kLegacyVersion = 1;
constexpr int kCurrentVersion = 2;
struct Route
{
    audio::OutputSettings choice;
    juce::StringArray master, cue;
};

auto uniqueDevice(const juce::StringArray &names, const juce::String &name) -> bool
{
    if (std::ranges::count(names, name) != 1)
        return false;
    // CoreAudio's JUCE backend numbers otherwise identical names by scan order.
    const auto base = name.upToLastOccurrenceOf(" (", false, false);
    if (base.isEmpty() || !name.endsWithChar(')'))
        return true;
    const auto suffix = name.substring(base.length() + 2).dropLastCharacters(1);
    return suffix.isEmpty() || !suffix.containsOnly("0123456789") ||
           !names.contains(base + (suffix == "1" ? " (2)" : " (1)"));
}

auto pair(const juce::StringArray &channels, int start) -> juce::StringArray
{
    if (start < 0 || start > channels.size() - 2 || start % 2 != 0)
        return {};
    return {channels[start], channels[start + 1]};
}

auto cuePair(audio::StereoOutput &output, const audio::OutputSettings &choice,
             const juce::StringArray &names, const juce::StringArray &channels) -> juce::StringArray
{
    if (choice.monitor)
        return pair(channels, 2);
    if (choice.headphones.isEmpty() || !uniqueDevice(names, choice.headphones))
        return {};
    return pair(output.capabilities(choice.headphones).channels, choice.headphoneFirstChannel);
}

auto encode(const Route &route, int version = kCurrentVersion) -> juce::String
{
    const auto &choice = route.choice;
    auto data = std::make_unique<juce::DynamicObject>();
    data->setProperty("version", version);
    data->setProperty("enabled", choice.name.isNotEmpty());
    if (choice.name.isNotEmpty())
    {
        data->setProperty("name", choice.name);
        data->setProperty("rate", choice.rate);
        data->setProperty("frames", choice.frames);
        data->setProperty("firstChannel", choice.firstChannel);
        data->setProperty("monitor", choice.monitor);
        data->setProperty("headphones", choice.headphones);
        if (version == kCurrentVersion)
            data->setProperty("headphoneFirstChannel", choice.headphoneFirstChannel);
        data->setProperty("master", route.master);
        data->setProperty("cue", route.cue);
    }
    return juce::JSON::toString(juce::var(data.release()), true);
}

auto readPair(const juce::var &value) -> juce::StringArray
{
    const auto *array = value.getArray();
    if (!array || array->size() != 2)
        return {};
    return {(*array)[0].toString(), (*array)[1].toString()};
}

// The schema is one object with two short arrays. Bound recursion and integer
// tokens before passing untrusted local bytes to JUCE's recursive JSON parser.
auto boundedTokens(const juce::String &text) -> bool
{
    auto cursor = text.getCharPointer();
    int containers = 0;
    int digits = 0;
    while (!cursor.isEmpty())
    {
        const auto c = cursor.getAndAdvance();
        if (c == '"')
        {
            while (!cursor.isEmpty())
            {
                const auto next = cursor.getAndAdvance();
                if (next == '"')
                    break;
                if (next == '\\' && !cursor.isEmpty())
                    ++cursor;
            }
        }
        if ((c == '{' || c == '[') && ++containers > 3)
            return false;
        digits = c >= '0' && c <= '9' ? digits + 1 : 0;
        if (digits > 18)
            return false;
    }
    return true;
}

auto decode(const juce::String &text) -> std::optional<Route>
{
    if (!boundedTokens(text))
        return {};
    const auto data = juce::JSON::parse(text);
    if (!data.isObject() || !data["enabled"].isBool() || !data["version"].isInt())
        return {};
    const auto version = static_cast<int>(data["version"]);
    if (version != kLegacyVersion && version != kCurrentVersion)
        return {};
    Route route;
    if (static_cast<bool>(data["enabled"]))
    {
        if (!data["frames"].isInt() || !data["firstChannel"].isInt() ||
            !(data["rate"].isDouble() || data["rate"].isInt()) || !data["monitor"].isBool() ||
            !data["name"].isString() || !data["headphones"].isString() ||
            (version == kCurrentVersion && !data["headphoneFirstChannel"].isInt()))
            return {};
        auto &choice = route.choice;
        choice = {data["name"].toString(),
                  static_cast<double>(data["rate"]),
                  static_cast<int>(data["frames"]),
                  static_cast<int>(data["firstChannel"]),
                  static_cast<bool>(data["monitor"]),
                  data["headphones"].toString(),
                  version == kCurrentVersion ? static_cast<int>(data["headphoneFirstChannel"]) : 0};
        route.master = readPair(data["master"]);
        route.cue = readPair(data["cue"]);
        if (choice.name.trim().isEmpty() || choice.firstChannel < 0 ||
            choice.firstChannel % 2 != 0 || !std::isfinite(choice.rate) || choice.rate < 0 ||
            choice.frames < 0 || choice.name == choice.headphones || route.master.size() != 2 ||
            route.cue.size() != (choice.hasMonitor() ? 2 : 0) || choice.headphoneFirstChannel < 0 ||
            choice.headphoneFirstChannel % 2 != 0 ||
            (choice.headphones.isEmpty() && choice.headphoneFirstChannel != 0) ||
            (choice.monitor && (choice.firstChannel != 0 || choice.headphones.isNotEmpty())))
            return {};
    }
    // Only accept this version's exact schema, including types and end of input.
    if (encode(route, version) != text)
        return {};
    return route;
}

auto load(const juce::File &file) -> std::optional<Route>
{
    if (!file.existsAsFile() || file.getSize() <= 0 || file.getSize() > kMaxBytes)
        return {};
    juce::FileInputStream stream(file);
    juce::MemoryBlock bytes;
    const auto size = stream.readIntoMemoryBlock(bytes, kMaxBytes + 1);
    const auto *raw = static_cast<const char *>(bytes.getData());
    if (size == 0 || size > kMaxBytes || !stream.getStatus().wasOk() ||
        !juce::CharPointer_UTF8::isValidString(raw, static_cast<int>(size)))
        return {};
    const auto text = juce::String::fromUTF8(raw, static_cast<int>(size));
    if (text.getNumBytesAsUTF8() != size)
        return {};
    return decode(text);
}

auto store(const juce::File &file, const juce::String &text) -> bool
{
    const auto length = text.getNumBytesAsUTF8();
    if (length > kMaxBytes || file.isSymbolicLink() || file.isDirectory() ||
        !file.getParentDirectory().createDirectory().wasOk())
        return false;
    const juce::TemporaryFile temporary(file);
    const auto &staging = temporary.getFile();
    {
        juce::FileOutputStream stream(staging);
        if (!stream.openedOk() || !stream.write(text.toRawUTF8(), length))
            return false;
        stream.flush();
        if (stream.getStatus().failed())
            return false;
    }
    return staging.getSize() == static_cast<juce::int64>(length) && staging.replaceFileIn(file);
}
} // namespace

auto OutputPreferences::location() -> juce::File
{
#if DJ_ISOLATED_TESTS
    return {};
#else
    auto root = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
#if JUCE_MAC
    root = root.getChildFile("Application Support");
#endif
    // Keep the established path so old and new builds inspect the same versioned settings.
    return root.getChildFile("DJ Desktop/Settings/output-v1.json");
#endif
}

auto OutputPreferences::waveOptions() const -> WaveOptions
{
    if (file == juce::File{})
        return {};
    const auto input = file.getSiblingFile("wave-v1.txt");
    if (input.isSymbolicLink() || !input.existsAsFile() || input.getSize() != 2)
        return {};
    juce::FileInputStream stream(input);
    std::array<char, 2> bytes{};
    if (stream.read(bytes.data(), 2) != 2 || !stream.isExhausted() ||
        !std::ranges::all_of(bytes, [](char c) { return c == '0' || c == '1'; }))
        return {};
    return {bytes[0] == '1', bytes[1] == '1'};
}

auto OutputPreferences::saveWaveOptions(WaveOptions options) const -> bool
{
    const auto text =
        options.bands ? (options.savedLoops ? "11" : "10") : (options.savedLoops ? "01" : "00");
    return file == juce::File{} || store(file.getSiblingFile("wave-v1.txt"), text);
}

auto OutputPreferences::deckLayout() const -> DeckLayout
{
    if (file == juce::File{})
        return DeckLayout::full;
    const auto input = file.getSiblingFile("deck-layout-v1.txt");
    if (input.isSymbolicLink() || !input.existsAsFile() || input.getSize() > 5)
        return DeckLayout::full;
    juce::FileInputStream stream(input);
    std::array<char, 6> bytes{};
    const auto count = stream.read(bytes.data(), static_cast<int>(bytes.size()));
    if (stream.getStatus().failed() || count < 4 || !stream.isExhausted())
        return DeckLayout::full;
    const std::string_view value(bytes.data(), static_cast<std::size_t>(count));
    if (value == "basic")
        return DeckLayout::basic;
    return value == "pads" ? DeckLayout::pads : DeckLayout::full;
}

auto OutputPreferences::saveDeckLayout(DeckLayout value) const -> bool
{
    const auto text = value == DeckLayout::basic  ? "basic"
                      : value == DeckLayout::pads ? "pads"
                                                  : "full";
    return file == juce::File{} || store(file.getSiblingFile("deck-layout-v1.txt"), text);
}

auto OutputPreferences::deckColours() const -> DeckColours
{
    if (file == juce::File{})
        return {};
    const auto input = file.getSiblingFile(appearance::kDeckColoursFilename);
    if (input.isSymbolicLink() || !input.existsAsFile() || input.getSize() != 2)
        return {};
    juce::FileInputStream stream(input);
    std::array<char, 2> bytes{};
    if (!stream.openedOk() || stream.read(bytes.data(), static_cast<int>(bytes.size())) != 2 ||
        stream.getStatus().failed() || !stream.isExhausted())
        return {};
    return appearance::decodeDeckColours({bytes.data(), bytes.size()}).value_or(DeckColours{});
}

auto OutputPreferences::saveDeckColours(DeckColours colours) const -> bool
{
    const auto bytes = appearance::encodeDeckColours(colours);
    if (!bytes)
        return false;
    return file == juce::File{} ||
           store(file.getSiblingFile(appearance::kDeckColoursFilename),
                 juce::String::fromUTF8(bytes->data(), static_cast<int>(bytes->size())));
}

auto OutputPreferences::curve() const -> audio::CrossfaderCurve
{
    using Curve = audio::CrossfaderCurve;
    if (file != juce::File{})
    {
        const auto input = file.getSiblingFile("crossfader-v1.txt");
        if (!input.isSymbolicLink() && input.existsAsFile() && input.getSize() <= 6)
        {
            const auto text = input.loadFileAsString();
            if (text == "power")
                return Curve::power;
            if (text == "cut")
                return Curve::cut;
        }
    }
    return Curve::linear;
}

auto OutputPreferences::saveCurve(audio::CrossfaderCurve value) const -> bool
{
    using Curve = audio::CrossfaderCurve;
    const auto text = value == Curve::power ? "power" : value == Curve::cut ? "cut" : "linear";
    return file == juce::File{} || store(file.getSiblingFile("crossfader-v1.txt"), text);
}

auto OutputPreferences::preferFileAnalysis() const -> bool
{
    if (file == juce::File{})
        return true;
    const auto pref = file.getSiblingFile("analysis-source-v1.txt");
    return pref.isSymbolicLink() || !pref.existsAsFile() || pref.getSize() != 7 ||
           pref.loadFileAsString() != "desktop";
}

auto OutputPreferences::saveAnalysisSource(bool enabled) const -> bool
{
    return file == juce::File{} ||
           store(file.getSiblingFile("analysis-source-v1.txt"), enabled ? "file" : "desktop");
}

auto OutputPreferences::adaptiveEq() const -> bool
{
    if (file == juce::File{})
        return false;
    const auto pref = file.getSiblingFile("eq-v1.txt");
    return !pref.isSymbolicLink() && pref.existsAsFile() && pref.getSize() == 8 &&
           pref.loadFileAsString() == "adaptive";
}

auto OutputPreferences::saveEq(bool enabled) const -> bool
{
    return file == juce::File{} ||
           store(file.getSiblingFile("eq-v1.txt"), enabled ? "adaptive" : "classic");
}

auto OutputPreferences::save(audio::StereoOutput &output, const audio::OutputSettings &choice) const
    -> juce::String
{
    if (file == juce::File{})
        return {};
    const auto failure =
        tr("Salida aplicada. No se pudo guardar. Revisa el espacio y los permisos.");
    const auto active = output.settings();
    auto expected = choice;
    if (expected.rate == 0)
        expected.rate = active.rate;
    if (expected.frames == 0)
        expected.frames = active.frames;
    if (expected != active)
        return tr("La salida cambió. Vuelve a elegirla para guardarla.");
    Route route{choice, {}, {}};
    if (choice.name.isNotEmpty())
    {
        const auto names = output.devices();
        const auto channels = output.capabilities(choice.name).channels;
        route.master = pair(channels, choice.firstChannel);
        route.cue = cuePair(output, choice, names, channels);
        if (!uniqueDevice(names, choice.name) || route.master.isEmpty() ||
            (choice.hasMonitor() && route.cue.isEmpty()))
            return tr("No se pudo guardar la ruta. Comprueba los dispositivos y sus canales.");
    }
    return store(file, encode(route)) ? juce::String{} : failure;
}

auto OutputPreferences::restore(audio::StereoOutput &output) const -> juce::String
{
    if (file != juce::File{} && file.isSymbolicLink())
        return tr("No se pudo leer la configuración. Selecciona una ruta en Salida.");
    if (file == juce::File{} || !file.exists())
        return output.open({});
    const auto route = load(file);
    if (!route)
        return tr("No se pudo leer la configuración. Selecciona una ruta en Salida.");
    auto choice = route->choice;
    if (choice.name.isEmpty())
    {
        output.close();
        return {};
    }
    const auto names = output.devices();
    const auto unavailable = tr("Máster guardado no disponible. Revisa Salida.");
    if (!uniqueDevice(names, choice.name))
        return unavailable;
    const auto channels = output.capabilities(choice.name).channels;
    if (pair(channels, choice.firstChannel) != route->master)
        return unavailable;
    if (cuePair(output, choice, names, channels) != route->cue)
        return output.openMasterOnly(choice);
    const auto result = output.open(choice);
    if (result.isEmpty() || !choice.hasMonitor() || output.settings().name.isNotEmpty())
        return result;
    // Some drivers advertise four channels but only activate the first pair.
    // Revalidate the same master after the failed open, never the default device.
    if (!uniqueDevice(output.devices(), choice.name) ||
        pair(output.capabilities(choice.name).channels, choice.firstChannel) != route->master)
        return result;
    return output.openMasterOnly(choice);
}
} // namespace dj::app
