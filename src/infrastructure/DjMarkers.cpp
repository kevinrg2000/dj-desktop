#include "infrastructure/DjMarkers.h"

#include <algorithm>
#include <bit>
#include <utility>

namespace dj::io::tags
{
namespace
{
constexpr std::string_view kBase64Alphabet =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

auto base64Part(std::string_view text, bool serato) -> std::optional<std::string>
{
    if (serato)
    {
        const auto padding = text.find('\0');
        if (padding != std::string_view::npos &&
            text.find_first_not_of('\0', padding) != std::string_view::npos)
            return {};
        text = text.substr(0, padding);
    }
    std::string encoded;
    encoded.reserve(text.size() + 1);
    for (const auto c : text)
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r')
            encoded += c;
    return encoded;
}

auto base64Digits(std::string_view text) -> std::optional<std::string>
{
    std::string output;
    output.reserve(text.size() * 3 / 4);
    std::uint32_t buffer = 0;
    unsigned bits = 0;
    for (auto c : text)
    {
        const auto digit = kBase64Alphabet.find(c);
        if (digit == std::string_view::npos)
            return {};
        buffer = (buffer << 6U) | static_cast<std::uint32_t>(digit);
        bits += 6;
        if (bits >= 8)
        {
            bits -= 8;
            output += static_cast<char>((buffer >> bits) & 0xffU);
        }
    }
    if ((buffer & ((1U << bits) - 1U)) != 0)
        return {};
    return output;
}

auto readBe32(Bytes data) -> std::uint32_t
{
    std::uint32_t result = 0;
    for (const auto byte : data.first(4))
        result = (result << 8U) | byte;
    return result;
}

auto markerSeconds(Bytes data) -> double
{
    return static_cast<double>(std::bit_cast<float>(readBe32(data)));
}

using CueSlots = decltype(library::FileAnalysis{}.cues);

void readCue(Bytes cue, CueSlots &cues)
{
    constexpr std::size_t kNameOffset = 12;
    if (cue.size() <= kNameOffset || cue[1] >= cues.size())
        return;
    const auto name = view(cue.subspan(kNameOffset));
    if (name.find('\0') != name.size() - 1)
        return;
    const auto positionMs = readBe32(cue.subspan(2));
    const auto colour = readBe32(cue.subspan(6)) & 0xffffffU;
    cues[cue[1]] =
        library::FileCue{positionMs / 1000., cueName(name.substr(0, name.size() - 1)), colour};
}

auto readCueSlots(Bytes remaining) -> std::optional<CueSlots>
{
    CueSlots cues{};
    while (!remaining.empty() && remaining.front() != 0)
    {
        const auto typeEnd = view(remaining).find('\0');
        if (typeEnd == std::string_view::npos || remaining.size() - typeEnd <= 4)
            return {};
        const auto type = view(remaining.first(typeEnd));
        remaining = remaining.subspan(typeEnd + 1);
        const auto length = readBe32(remaining);
        remaining = remaining.subspan(4);
        if (length > remaining.size())
            return {};
        if (type == "CUE")
            readCue(remaining.first(length), cues);
        remaining = remaining.subspan(length);
    }
    if (remaining.empty() || !std::ranges::all_of(remaining, [](auto byte) { return byte == 0; }))
        return {};
    return cues;
}

auto firstVersion(Bytes data, std::uint8_t minor) -> bool
{
    return data.size() >= 2 && data[0] == 1 && data[1] == minor;
}

auto expandBeatMarkers(Bytes markers) -> std::optional<std::vector<double>>
{
    constexpr std::size_t kMarkerSize = 8;
    std::vector<double> beats;
    auto previous = markerSeconds(markers);
    while (markers.size() > kMarkerSize)
    {
        const auto count = readBe32(markers.subspan(4));
        markers = markers.subspan(kMarkerSize);
        const auto next = markerSeconds(markers);
        if (!validSeconds(next) || next <= previous || count == 0 ||
            count >= kMaxBeats - beats.size() || tempo100(60. * count / (next - previous)) == 0)
            return {};
        const auto interval = (next - previous) / count;
        for (std::uint32_t beat = 0; beat < count; ++beat)
            beats.push_back(previous + interval * beat);
        previous = next;
    }
    if (!beats.empty())
        beats.push_back(previous);
    return beats;
}
} // namespace

auto bytes(std::string_view text) -> Bytes
{
    const auto *data = static_cast<const void *>(text.data());
    return {static_cast<const std::uint8_t *>(data), text.size()};
}

auto view(Bytes payload) -> std::string_view
{
    if (payload.empty())
        return {};
    const auto *data = static_cast<const void *>(payload.data());
    return {static_cast<const char *>(data), payload.size()};
}

auto decodeBase64(std::string_view text, bool serato) -> std::optional<std::string>
{
    if (text.empty() || text.size() > kMaxPayload)
        return {};
    auto encoded = base64Part(text, serato);
    if (!encoded || encoded->empty())
        return {};
    const auto firstPadding = encoded->find('=');
    if (firstPadding != std::string::npos)
    {
        const auto padding = encoded->size() - firstPadding;
        if (padding > 2 || encoded->size() % 4 != 0 ||
            encoded->find_first_not_of('=', firstPadding) != std::string::npos)
            return {};
        encoded->resize(firstPadding);
    }
    if (encoded->size() % 4 == 1)
    {
        if (!serato)
            return {};
        // Some Serato encoders omit the last zero sextet.
        *encoded += 'A';
    }
    return base64Digits(*encoded);
}

void seratoMarkers(Bytes payload, library::FileAnalysis &analysis)
{
    if (!firstVersion(payload, 1))
        return;
    const auto decoded = decodeBase64(view(payload.subspan(2)), true);
    if (!decoded || !firstVersion(bytes(*decoded), 1))
        return;
    auto cues = readCueSlots(bytes(*decoded).subspan(2));
    if (cues)
        for (std::size_t i = 0; i < cues->size(); ++i)
            if ((*cues)[i])
                analysis.cues[i] = std::move((*cues)[i]);
}

void seratoBeatGrid(Bytes payload, library::FileAnalysis &analysis)
{
    constexpr std::size_t kHeaderSize = 6, kMarkerSize = 8, kFooterSize = 1;
    if (payload.size() < kHeaderSize || !firstVersion(payload, 0))
        return;
    const auto count = readBe32(payload.subspan(2));
    if (count == 0 || count > kMaxBeats ||
        payload.size() != kHeaderSize + kMarkerSize * count + kFooterSize)
        return;
    const auto bpm = tempo100(markerSeconds(payload.last(kMarkerSize - 4 + kFooterSize)));
    if (bpm == 0)
        return;
    const auto markers = payload.subspan(kHeaderSize, count * kMarkerSize);
    auto first = markerSeconds(markers);
    const auto period = 6000. / bpm;
    if (count == 1 && first < 0. && first > -period)
        first += period;
    if (!validSeconds(first))
        return;
    auto beats = expandBeatMarkers(markers);
    if (!beats)
        return;
    analysis.pulseSeconds = first;
    analysis.gridBpm100 = bpm;
    analysis.beats = std::move(*beats);
    analysis.extendTail = count > 1;
}
} // namespace dj::io::tags
