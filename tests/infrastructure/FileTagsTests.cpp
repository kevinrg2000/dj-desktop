#include "features/waveform/Waveform.h"
#include "infrastructure/AnalysisChoice.h"
#include "infrastructure/DeckLoader.h"
#include "infrastructure/FileTags.h"
#include "infrastructure/MediaInfo.h"
#include "infrastructure/catalog/Catalog.h"

#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <fstream>
#include <iterator>

namespace dj::io
{
namespace
{
class TagFixture
{
  public:
    TagFixture()
    {
        const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
        for (unsigned attempt = 0; attempt < 32; ++attempt)
        {
            auto next = std::filesystem::temp_directory_path() /
                        ("dj-tags-" + std::to_string(id) + "-" + std::to_string(attempt));
            if (std::filesystem::create_directory(next))
            {
                directory = std::move(next);
                return;
            }
        }
        throw std::runtime_error("Cannot create tag fixture directory");
    }

    ~TagFixture()
    {
        std::error_code ignored;
        std::filesystem::remove_all(directory, ignored);
    }

    TagFixture(const TagFixture &) = delete;
    auto operator=(const TagFixture &) -> TagFixture & = delete;

    auto track() const -> std::filesystem::path { return directory / "tagged.wav"; }

    auto read(std::string_view bytes, const std::filesystem::path &name = "track.MP3") const
        -> library::FileAnalysis
    {
        const auto path = directory / name;
        {
            std::ofstream stream(path, std::ios::binary);
            REQUIRE(stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size())));
        }
        const auto modified = std::filesystem::last_write_time(path);
        auto tags = readFileTags(path);
        std::ifstream stream(path, std::ios::binary);
        const std::string after{std::istreambuf_iterator<char>{stream}, {}};
        CHECK((after == bytes));
        CHECK((std::filesystem::last_write_time(path) == modified));
        CHECK(std::distance(std::filesystem::directory_iterator(directory),
                            std::filesystem::directory_iterator{}) == 1);
        return tags;
    }

  private:
    std::filesystem::path directory;
};

auto encodedSize(std::size_t size, unsigned width = 4, unsigned bits = 8) -> std::string
{
    std::string bytes(width, '\0');
    for (auto byte = bytes.rbegin(); byte != bytes.rend(); ++byte)
    {
        *byte = static_cast<char>(size & ((1U << bits) - 1U));
        size >>= bits;
    }
    return bytes;
}

auto littleSize(std::size_t size) -> std::string
{
    const auto bytes = encodedSize(size);
    return std::string(bytes.rbegin(), bytes.rend());
}

auto id3(unsigned version, const std::string &body, unsigned flags = 0) -> std::string
{
    return "ID3" + std::string{static_cast<char>(version), 0, static_cast<char>(flags)} +
           encodedSize(body.size(), 4, 7) + body;
}

auto frame(std::string_view name, const std::string &value, unsigned version, unsigned flags = 0)
    -> std::string
{
    return std::string(name) + encodedSize(value.size(), 4, version == 4 ? 7U : 8U) +
           std::string{0, static_cast<char>(flags)} + value;
}

auto text(std::string_view value, char encoding = 0) -> std::string
{
    return encoding + std::string(value);
}

auto wavChunk(std::string_view name, std::string bytes) -> std::string
{
    const auto size = littleSize(bytes.size());
    if (bytes.size() % 2 != 0)
        bytes += '\0';
    return std::string(name) + size + bytes;
}

auto wave(const std::string &chunks) -> std::string
{
    return "RIFF" + littleSize(chunks.size() + 4) + "WAVE" + chunks;
}

auto vorbisComment(std::string_view comment) -> std::string
{
    return littleSize(comment.size()) + std::string(comment);
}

auto flac(const std::string &comments) -> std::string
{
    return "fLaC" + std::string("\0\0\0\x22", 4) + std::string(34, '\0') + std::string(1, '\x84') +
           encodedSize(comments.size(), 3) + comments;
}

auto utf16le(std::string_view value) -> std::string
{
    std::string bytes = "\xff\xfe";
    for (const auto byte : value)
    {
        bytes += byte;
        bytes += '\0';
    }
    return bytes;
}

auto autotagsObject(std::string description) -> std::string
{
    const std::string mime("application/octet-stream\0", 25);
    const std::string data("\x01\x01"
                           "124.8\0\0\0",
                           10);
    return '\x01' + mime + std::string(2, '\0') + std::move(description) + std::string(2, '\0') +
           data;
}
} // namespace

TEST_CASE("ID3v2.3 reads uncompressed frames and decodes UTF-16 GEOB descriptions", "[preanalysis]")
{
    const TagFixture fixture;
    const auto body = frame("APIC", std::string(32768, 'A'), 3) +
                      frame("TKEY", '\x01' + utf16le("8B"), 3) +
                      frame("GEOB", autotagsObject(utf16le("Serato Autotags")), 3);
    const auto tags = fixture.read(id3(3, body), u8"Etiquéta.MP3");
    CHECK(tags.bpm100 == 12480);
    CHECK(tags.key == 0);
}

TEST_CASE("ID3 keeps small frames across an artwork frame larger than its payload budget",
          "[preanalysis]")
{
    const TagFixture fixture;
    const auto body = frame("TBPM", text("122.25"), 4) +
                      frame("APIC", std::string(4 * 1024 * 1024, 'A'), 4) +
                      frame("TKEY", text("8B"), 4);
    const auto tags = fixture.read(id3(4, body));
    CHECK(tags.bpm100 == 12225);
    CHECK(tags.key == 0);
}

TEST_CASE("ID3v2.3 reverses tag unsynchronisation and skips its extended header", "[preanalysis]")
{
    const TagFixture fixture;
    const auto extension = encodedSize(6) + std::string(6, '\0');
    const auto body =
        extension + frame("APIC", std::string("\xff\xe3", 2), 3) + frame("TBPM", text("122.25"), 3);
    auto stuffed = body;
    stuffed.insert(stuffed.find('\xff') + 1, 1, '\0');
    const auto tags = fixture.read(id3(3, stuffed, 0xc0));
    CHECK(tags.bpm100 == 12225);
}

TEST_CASE("WAV finds a padded ID3v2.4 chunk after data without processing sample bytes",
          "[preanalysis]")
{
    const TagFixture fixture;
    const std::string custom("INITIAL_KEY\0C♯m", 17);
    const auto frames = frame("APIC", std::string(255, 'A'), 4) +
                        frame("TXXX", text(custom, 3), 4) + frame("TBPM", text("133.4"), 4);
    const auto chunks = wavChunk("JUNK", "odd") + wavChunk("data", std::string(32, '\0')) +
                        wavChunk("ID3 ", id3(4, frames));
    const auto tags = fixture.read(wave(chunks), "Fixture.WAV");
    CHECK(tags.bpm100 == 13340);
    CHECK(tags.key == 13);
}

TEST_CASE("FLAC reads case-insensitive Vorbis comments after the optional leading ID3 tag",
          "[preanalysis]")
{
    const TagFixture fixture;
    const auto leading = id3(4, frame("TBPM", text("121"), 4));
    const auto comments = vorbisComment("synthetic") + littleSize(2) +
                          vorbisComment("iNiTiAl_KeY=1d") + vorbisComment("irrelevant=ignored");
    const auto tags = fixture.read(leading + flac(comments), "track.FLAC");
    CHECK(tags.bpm100 == 12100);
    CHECK(tags.key == 0);
}

TEST_CASE("Vorbis passes Serato comments through and prefers explicit BPM over Autotags",
          "[preanalysis]")
{
    const TagFixture fixture;
    const auto wrapped = vorbisComment(
        "seRATO_AUTOTAGS=YXBwbGljYXRpb24vb2N0ZXQtc3RyZWFtAABTZXJhdG8gQXV0b3RhZ3MAAQExMjguNzUAAAA=");
    const auto vendor = vorbisComment("synthetic");
    const auto fromAutotags = fixture.read(flac(vendor + littleSize(1) + wrapped), "track.FLAC");
    CHECK(fromAutotags.bpm100 == 12875);
    const auto fromBpm = fixture.read(
        flac(vendor + littleSize(2) + wrapped + vorbisComment("bPm=127.25")), "track.FLAC");
    CHECK(fromBpm.bpm100 == 12725);
}

TEST_CASE("Readers ignore malformed lengths, unsupported formats and overlarge metadata",
          "[preanalysis]")
{
    const TagFixture fixture;
    const auto invalidFrame =
        std::string("TBPM") + encodedSize(900) + std::string(2, '\0') + text("145");
    const auto oversized = id3(4, frame("TBPM", text("145") + std::string(2 * 1024 * 1024, 0), 4));
    const auto overrun = vorbisComment("synthetic") + littleSize(2) + vorbisComment("BPM=170") +
                         littleSize(450) + "INITIAL_KEY=8B";
    for (const auto &damaged : {id3(3, invalidFrame), oversized, flac(overrun),
                                wave(wavChunk("data", id3(3, frame("TBPM", text("145"), 3)))),
                                std::string{"ID3\x04\x00\x00\xff\xff\xff\xff", 10}})
        CHECK(fixture.read(damaged) == library::FileAnalysis{});
}

TEST_CASE("File preference, grid overrides and local measurement stay separate", "[preanalysis]")
{
    const TagFixture fixture;
    const auto frames = frame("TBPM", text("125"), 4) + frame("TKEY", text("8A"), 4);
    const std::string format{"\x01\0\x01\0\x80\xbb\0\0\0\x77\x01\0\x02\0\x10\0", 16};
    const auto bytes = wave(wavChunk("fmt ", format) + wavChunk("data", std::string(384000, '\0')) +
                            wavChunk("id3 ", id3(4, frames)));
    REQUIRE(fixture.read(bytes, "tagged.wav").key == 21);
    const auto path = fixture.track();
    const auto stamp = std::filesystem::last_write_time(path);
    const auto info = library::inspect(path.string(), true);
    const auto keep = [] { return false; };
    const auto first = prepareFile(path, info, keep, false);
    REQUIRE(first.source);
    REQUIRE(first.source->analysis);
    const auto &analysis = *first.source->analysis;
    REQUIRE(analysis.sources);
    CHECK(analysis.bpm100 == 12500);
    CHECK(analysis.key == 21);
    CHECK_FALSE(analysis.pulseFrame);
    REQUIRE(first.waveform);
    CHECK(first.waveform->bpm == 125.);
    library::Catalog db(":memory:");
    db.add({info});
    auto record = db.find(info.path).value();
    db.saveGrid(record, grid::BeatGrid{13000, 240});
    db.saveAnalysis(record, analysis);
    record = db.find(info.path).value();
    REQUIRE(record.analysis == analysis);
    REQUIRE(record.grid);
    CHECK(record.grid->bpm100 == 13000);
    const auto own = prepareFile(path, record, keep, false, false);
    REQUIRE(own.source);
    REQUIRE(own.source->analysis);
    CHECK(own.source->analysis->bpm100 == 0);
    CHECK(own.source->analysis->key == -1);
    CHECK(own.source->analysis->gainDb == analysis.gainDb);
    auto bad = analysis;
    bad.sources->preferFile = false;
    CHECK_THROWS(db.saveAnalysis(record, bad));
    db.status(record.id, record.revision, library::Status::missing);
    CHECK_FALSE(db.find(info.path)->analysis);
    CHECK(db.page({}).offlineDetails.at(record.id) == analysis);
    std::ifstream input(path, std::ios::binary);
    CHECK((std::string{std::istreambuf_iterator<char>{input}, {}} == bytes));
    CHECK((std::filesystem::last_write_time(path) == stamp));
}

TEST_CASE("Short variable grids keep real pulses and inconsistent grids fall back", "[preanalysis]")
{
    library::Analysis measured{192000, 48000, 11200, 0, 0};
    library::FileAnalysis tags{.gridBpm100 = 12000,
                               .pulseSeconds = .125,
                               .beats = {.125, .75, 1.375, 2., 2.625},
                               .extendTail = true};
    tags.cues[7] = library::FileCue{1.12345, "\"Puente\" Ñ", 0x00ff00U};
    tags.cues[1] = library::FileCue{4., "End"};
    validateFileTags(tags, measured);
    applyFileTags(measured, tags, true);
    REQUIRE(measured.beatFrames.size() == 7);
    CHECK(measured.beatFrames[4] == 126000);
    REQUIRE(measured.sources);
    CHECK(measured.sources->cueCount == 1);
    CHECK_FALSE(measured.firstBeatFrame);
    library::Analysis fallback{192000, 48000, 11200, 0, 0};
    tags.beats = {.125, 1.125, 2.125, 3.125};
    tags.extendTail = false;
    validateFileTags(tags, fallback);
    applyFileTags(fallback, tags, true);
    REQUIRE(fallback.sources);
    CHECK(fallback.sources->rejectedGrid);
    CHECK(fallback.bpm100 == 11200);
    CHECK(fallback.firstBeatFrame == 0);
}
} // namespace dj::io
