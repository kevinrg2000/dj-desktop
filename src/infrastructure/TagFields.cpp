#include "infrastructure/TagFields.h"

#include "domain/Arrangement.h"
#include "domain/Suggestion.h"
#include "infrastructure/DjMarkers.h"

#include <charconv>
#include <cmath>

namespace dj::io
{
namespace
{
constexpr std::string_view kWhitespace = " \t\r\n";

auto trim(std::string_view value) -> std::string_view
{
    const auto first = value.find_first_not_of(kWhitespace);
    if (first == std::string_view::npos)
        return {};
    return value.substr(first, value.find_last_not_of(kWhitespace) - first + 1);
}

auto asciiLower(char value) -> char
{
    return value >= 'A' && value <= 'Z' ? static_cast<char>(value + ('a' - 'A')) : value;
}

auto wheelKey(std::string_view value) -> int
{
    int number = 0;
    const auto *last = value.data() + value.size() - 1;
    const auto [end, error] = std::from_chars(value.data(), last, number);
    if (error != std::errc{} || end != last || number < 1 || number > 12)
        return -1;
    const auto mode = asciiLower(*last);
    if (mode != 'a' && mode != 'b' && mode != 'm' && mode != 'd')
        return -1;
    // Camelot 8B and Open Key 1d correspond to C major.
    const int sector = (number + (mode == 'a' || mode == 'b' ? 4 : 11)) % 12;
    return library::keyAtFifthsPosition({sector, mode == 'a' || mode == 'm'}).value_or(-1);
}

auto noteMode(std::string_view value) -> int
{
    value = trim(value);
    if (value.empty() || value == "M")
        return 0;
    std::string mode;
    for (const auto c : value)
        mode += asciiLower(c);
    if (mode == "maj" || mode == "major")
        return 0;
    return mode == "m" || mode == "min" || mode == "minor" ? 12 : -1;
}

auto noteKey(std::string_view value) -> int
{
    constexpr std::array kPitchClasses{9, 11, 0, 2, 4, 5, 7};
    const auto letter = asciiLower(value.front());
    if (letter < 'a' || letter > 'g')
        return -1;
    auto note = kPitchClasses[static_cast<std::size_t>(letter - 'a')];
    value.remove_prefix(1);
    if (value.starts_with('#') || value.starts_with("♯"))
    {
        value.remove_prefix(value.front() == '#' ? 1 : std::string_view{"♯"}.size());
        ++note;
    }
    else if (value.starts_with('b') || value.starts_with("♭"))
    {
        value.remove_prefix(value.front() == 'b' ? 1 : std::string_view{"♭"}.size());
        --note;
    }
    const auto mode = noteMode(value);
    return mode < 0 ? -1 : (note + 12) % 12 + mode;
}

auto textTempo(std::string_view value) -> int
{
    value = trim(value);
    if (value.empty() || value.size() > 24)
        return 0;
    constexpr int kScale = 100;
    const auto *last = value.data() + value.size();
    int whole = 0;
    const auto [end, error] = std::from_chars(value.data(), last, whole);
    if (error != std::errc{} || whole < grid::kMinBpm100 / kScale ||
        whole > grid::kMaxBpm100 / kScale)
        return 0;
    int hundredths = whole * kScale;
    if (end == last)
        return hundredths;
    if (*end != '.' || end + 1 == last)
        return 0;
    int multiplier = 10;
    for (auto digit = end + 1; digit != last; ++digit)
    {
        if (*digit < '0' || *digit > '9' || (whole * kScale == grid::kMaxBpm100 && *digit != '0'))
            return 0;
        hundredths += multiplier * (*digit - '0');
        if (digit - end == 3 && *digit >= '5')
            ++hundredths;
        multiplier /= 10;
    }
    return hundredths;
}

auto takeField(std::string_view &value) -> std::optional<std::string_view>
{
    const auto end = value.find('\0');
    if (end == std::string_view::npos)
        return {};
    const auto field = value.substr(0, end);
    value.remove_prefix(end + 1);
    return field;
}

void seratoComment(TagFields &fields, std::string_view description, std::string_view encoded)
{
    const auto decoded = tags::decodeBase64(encoded, true);
    if (!decoded)
        return;
    std::string_view payload = *decoded;
    const auto mime = takeField(payload);
    const auto filename = takeField(payload);
    if (mime == "application/octet-stream" && filename && takeField(payload) == description)
        fields.object(description, tags::bytes(payload));
}
} // namespace

auto tags::parseKey(std::string_view value) -> int
{
    value = trim(value);
    if (value.empty() || value.size() > 24)
        return -1;
    return value.front() >= '0' && value.front() <= '9' ? wheelKey(value) : noteKey(value);
}

auto tags::tempo100(double bpm) -> int
{
    if (!std::isfinite(bpm) || bpm < grid::kMinBpm100 / 100. || bpm > grid::kMaxBpm100 / 100.)
        return 0;
    return static_cast<int>(std::lround(bpm * 100.));
}

auto tags::validSeconds(double seconds) -> bool { return std::isfinite(seconds) && seconds >= 0.; }

auto tags::cueName(std::string_view name) -> std::string
{
    return clips::validSoundName(name) ? std::string{name} : std::string{};
}

void TagFields::text(std::string_view key, std::string_view value)
{
    if (key == "TBPM" || key == "BPM")
    {
        if (const auto tempo = textTempo(value))
            data.bpm100 = tempo;
        return;
    }
    if (key == "TKEY" || key == "INITIAL_KEY" || key == "INITIALKEY" || key == "KEY")
    {
        if (const auto tone = tags::parseKey(value); tone >= 0)
            data.key = tone;
        return;
    }
    if (key == "SERATO_MARKERS_V2")
        return seratoComment(*this, "Serato Markers2", value);
    if (key == "SERATO_BEATGRID")
        return seratoComment(*this, "Serato BeatGrid", value);
    if (key == "SERATO_AUTOTAGS")
        seratoComment(*this, "Serato Autotags", value);
}

void TagFields::object(std::string_view description, tags::Bytes payload)
{
    if (payload.empty() || payload.size() > tags::kMaxPayload)
        return;
    if (description == "Serato Markers2")
        return tags::seratoMarkers(payload, data);
    if (description == "Serato BeatGrid")
        return tags::seratoBeatGrid(payload, data);
    if (description == "Serato Autotags")
    {
        if (payload.size() < 4 || payload[0] != 1 || payload[1] != 1)
            return;
        auto value = tags::view(payload.subspan(2));
        if (const auto bpm = takeField(value); data.bpm100 == 0 && bpm)
            data.bpm100 = textTempo(*bpm);
        return;
    }
    tags::mixedKeyObject(description, tags::view(payload), data);
}
} // namespace dj::io
