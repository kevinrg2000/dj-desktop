#include "infrastructure/TagFields.h"

#include <bit>
#include <catch2/catch_test_macros.hpp>
#include <limits>
#include <string>
#include <utility>

namespace dj::io
{
namespace
{
using Bytes = std::vector<std::uint8_t>;

void append(Bytes &target, std::string_view source)
{
    for (const auto c : source)
        target.push_back(static_cast<std::uint8_t>(c));
}

void appendWord(Bytes &target, std::uint32_t word)
{
    for (const unsigned shift : {24U, 16U, 8U, 0U})
        target.push_back(static_cast<std::uint8_t>(word >> shift));
}

void appendFloat(Bytes &target, float value)
{
    appendWord(target, std::bit_cast<std::uint32_t>(value));
}

auto base64(std::span<const std::uint8_t> bytes) -> std::string
{
    constexpr std::string_view kAlphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string text;
    for (std::size_t i = 0; i < bytes.size(); i += 3)
    {
        const auto count = bytes.size() - i;
        const auto first = static_cast<unsigned>(bytes[i]);
        const auto second = count > 1 ? static_cast<unsigned>(bytes[i + 1]) : 0U;
        const auto third = count > 2 ? static_cast<unsigned>(bytes[i + 2]) : 0U;
        text += kAlphabet[first >> 2];
        text += kAlphabet[(first & 3U) * 16U + (second >> 4)];
        text += count > 1 ? kAlphabet[(second & 15U) * 4U + (third >> 6)] : '=';
        text += count > 2 ? kAlphabet[third & 63U] : '=';
    }
    return text;
}

auto cue(std::uint8_t slot, std::uint32_t position, std::string_view name) -> Bytes
{
    Bytes bytes{0, slot};
    appendWord(bytes, position);
    bytes.insert(bytes.end(), {0, 0x18, 0x35, 0x78, 0, 0});
    append(bytes, name);
    bytes.push_back(0);
    return bytes;
}

void appendMarker(Bytes &target, std::string_view type, const Bytes &payload)
{
    append(target, type);
    target.push_back(0);
    appendWord(target, static_cast<std::uint32_t>(payload.size()));
    target.insert(target.end(), payload.begin(), payload.end());
}

auto markers(const Bytes &body, bool shorten = false) -> Bytes
{
    auto encoded = base64(body);
    if (shorten)
    {
        REQUIRE(encoded.ends_with("A=="));
        encoded.resize(encoded.size() - 3);
    }
    encoded.insert(4, "\n");
    Bytes payload{1, 1};
    append(payload, encoded);
    payload.resize(470);
    return payload;
}

auto grid(bool multisegment = false, float first = 1.25F) -> Bytes
{
    Bytes payload{1, 0};
    appendWord(payload, multisegment ? 2U : 1U);
    appendFloat(payload, first);
    if (multisegment)
    {
        appendWord(payload, 4);
        appendFloat(payload, 3.25F);
    }
    appendFloat(payload, 125.F);
    payload.push_back(0x37);
    return payload;
}

auto envelope(std::string_view description, const Bytes &payload) -> std::string
{
    Bytes data;
    append(data, "application/octet-stream");
    data.insert(data.end(), {0, 0});
    append(data, description);
    data.push_back(0);
    data.insert(data.end(), payload.begin(), payload.end());
    return base64(data);
}

void mixed(TagFields &fields, std::string_view description, std::string_view json)
{
    Bytes data;
    append(data, json);
    const auto encoded = base64(data);
    Bytes payload;
    append(payload, encoded);
    fields.object(description, payload);
}
} // namespace

TEST_CASE("DJ text tags parse BPM and equivalent harmonic key forms", "[preanalysis]")
{
    TagFields fields;
    fields.text("TBPM", " 128.375 ");
    CHECK(fields.data.bpm100 == 12838);
    for (const auto bad : {"NaN", "29.999", "300.01", "128 beats", "100,5", "128."})
        fields.text("BPM", bad);
    CHECK(fields.data.bpm100 == 12838);
    const std::pair<std::string_view, int> keys[]{
        {"8B", 0},   {"1d", 0},  {"C major", 0}, {"C♯m", 13},    {"Db minor", 13},
        {"12A", 13}, {"5m", 13}, {"4A", 17},     {"9B", 7},      {"2d", 7},
        {"B#", 0},   {"Cb", 11}, {"F♭", 4},      {"A minor", 21}};
    for (const auto &[tag, key] : keys)
    {
        CAPTURE(std::string{tag});
        fields.text("TKEY", tag);
        CHECK(fields.data.key == key);
    }
    for (const auto bad : {"0A", "13d", "Am?", "9q", "J#", "C#B"})
        fields.text("INITIAL_KEY", bad);
    CHECK(fields.data.key == 21);
}

TEST_CASE("Serato Markers2 preserves sparse hot cue slots, milliseconds, colours and names",
          "[preanalysis]")
{
    Bytes body{1, 1};
    appendMarker(body, "CUE", cue(0, 1250, "Début"));
    appendMarker(body, "LOOP", {0, 1});
    appendMarker(body, "CUE", cue(7, 44, "Fin"));
    appendMarker(body, "CUE", cue(8, 99, "Outside"));
    body.push_back(0);
    while (body.size() % 3 != 1)
        body.push_back(0);
    auto payload = markers(body, true);
    TagFields fields;
    fields.object("Serato Markers2", payload);
    REQUIRE(fields.data.cues[0]);
    CHECK(*fields.data.cues[0] == library::FileCue{1.25, "Début", 0x183578});
    CHECK(fields.data.cues[1] == std::nullopt);
    REQUIRE(fields.data.cues[7]);
    CHECK(*fields.data.cues[7] == library::FileCue{.044, "Fin", 0x183578});

    TagFields wrapped;
    wrapped.text("SERATO_MARKERS_V2", envelope("Serato Markers2", payload));
    CHECK(wrapped.data == fields.data);
    auto broken = fields;
    payload.back() = 'x';
    broken.object("Serato Markers2", payload);
    CHECK(broken.data == fields.data);

    TagFields invalid;
    body[9] = 0xff; // Declared entry length extends beyond the block.
    invalid.object("Serato Markers2", markers(body));
    CHECK(invalid.data == library::FileAnalysis{});
}

TEST_CASE("Serato BeatGrid reads fixed and multisegment grids and rejects broken positions",
          "[preanalysis]")
{
    TagFields fields;
    fields.object("Serato BeatGrid", grid());
    CHECK(fields.data.gridBpm100 == 12500);
    CHECK(fields.data.pulseSeconds == 1.25);
    CHECK(fields.data.beats.empty());
    CHECK(!fields.data.extendTail);
    fields.object("Serato BeatGrid", grid(false, -0.125F));
    CHECK(fields.data.pulseSeconds == .355);
    fields.text("SERATO_BEATGRID", envelope("Serato BeatGrid", grid(true)));
    CHECK(fields.data.pulseSeconds == 1.25);
    CHECK(fields.data.beats == std::vector<double>{1.25, 1.75, 2.25, 2.75, 3.25});
    CHECK(fields.data.extendTail);

    TagFields invalid;
    auto truncated = grid(true);
    truncated.pop_back();
    invalid.object("Serato BeatGrid", truncated);
    invalid.object("Serato BeatGrid", grid(true, std::numeric_limits<float>::quiet_NaN()));
    invalid.object("Serato BeatGrid", grid(true, 7.F));
    invalid.object("Serato BeatGrid", grid(false, -0.5F));
    invalid.text("SERATO_BEATGRID", envelope("Serato Markers2", grid()));
    CHECK(invalid.data == library::FileAnalysis{});
}

TEST_CASE("Serato Autotags supplies only fallback BPM", "[preanalysis]")
{
    const Bytes payload{1, 1, '1', '1', '5', '.', '0', '0', 0, '-', '2', 0};
    TagFields fields;
    fields.object("Serato Autotags", payload);
    CHECK(fields.data.bpm100 == 11500);
    fields.text("TBPM", "130");
    fields.object("Serato Autotags", payload);
    CHECK(fields.data.bpm100 == 13000);
}

TEST_CASE("Mixed In Key objects read typed values without conflating timing units", "[preanalysis]")
{
    TagFields fields;
    fields.object("Serato BeatGrid", grid(true));
    REQUIRE(fields.data.extendTail);
    mixed(fields, "Key", R"({"source":"mixedinkey","key":"4A"})");
    mixed(fields, "Mixed In Key Energy", R"({"source":"mixedinkey","energyLevel":5})");
    mixed(fields, "CuePoints",
          R"({"source":"mixedinkey","cues":["broken",{"time":25.0,"name":"Cue Ñ"},
             {"time":-0.1},{"time":"5000"},{"time":200,"name":"with\nnewline"}]})");
    mixed(fields, "BeatGrid",
          R"({"source":"mixedinkey","tempo":100.001,"beats":[3.118,3.718,4.318]})");
    CHECK(fields.data.key == 17);
    CHECK(fields.data.energy == 5);
    CHECK(fields.data.cues[0] == std::nullopt);
    REQUIRE(fields.data.cues[1]);
    CHECK(*fields.data.cues[1] == library::FileCue{.025, "Cue Ñ"});
    CHECK(fields.data.cues[2] == std::nullopt);
    CHECK(fields.data.cues[3] == std::nullopt);
    REQUIRE(fields.data.cues[4]);
    CHECK(*fields.data.cues[4] == library::FileCue{.2, ""});
    CHECK(fields.data.gridBpm100 == 10000);
    CHECK(fields.data.pulseSeconds == 3.118);
    CHECK(fields.data.beats == std::vector<double>{3.118, 3.718, 4.318});
    CHECK(!fields.data.extendTail);

    const auto valid = fields.data;
    mixed(fields, "BeatGrid", R"({"source":"mixedinkey","tempo":110,"beats":[1,1,3]})");
    mixed(fields, "BeatGrid", R"({"source":"mixedinkey","tempo":110,"beats":[1,"2",3]})");
    mixed(fields, "BeatGrid", R"({"source":"mixedinkey","tempo":9999,"beats":[1,2,3]})");
    mixed(fields, "BeatGrid", R"({"source":"mixedinkey","tempo":110,"beats":[1,2,3)");
    mixed(fields, "Energy", R"({"source":"other","energyLevel":1})");
    mixed(fields, "Energy", R"({"source":"mixedinkey","energyLevel":"7"})");
    mixed(fields, "Energy", R"({"source":"mixedinkey","energyLevel":11})");
    fields.object("BeatGrid", Bytes(256U * 1024U + 1U, 'A'));
    CHECK(fields.data == valid);
}
} // namespace dj::io
