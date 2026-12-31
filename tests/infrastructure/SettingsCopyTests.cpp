#include "domain/DeckColours.h"
#include "domain/FileAnalysis.h"
#include "infrastructure/SettingsCopy.h"
#include "infrastructure/TrackMemory.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <array>
#include <chrono>
#include <exception>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>

#ifndef _WIN32
#include <csignal>
#include <cstdlib>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace dj::io
{
namespace
{
namespace fs = std::filesystem;
namespace sql = library::sql;

constexpr auto kMarks = "marks.sqlite3";
constexpr auto kLayout = "deck-layout-v1.txt";
constexpr auto kColours = "deck-colours-v1.txt";
constexpr auto kEq = "eq-v1.txt";
constexpr auto kCrossfader = "crossfader-v1.txt";
constexpr auto kAnalysisSource = "analysis-source-v1.txt";
constexpr auto kWave = "wave-v1.txt";
constexpr double kDuration = 60.;

auto names(const fs::path &folder) -> std::set<fs::path>
{
    std::set<fs::path> result;
    for (const auto &entry : fs::directory_iterator(folder))
        result.insert(entry.path().filename());
    return result;
}

class CopyFixture
{
  public:
    CopyFixture()
    {
        const auto unique = std::chrono::steady_clock::now().time_since_epoch().count();
        root = fs::canonical(fs::temp_directory_path()) /
               ("dj-settings-copy-" + std::to_string(unique));
        REQUIRE(fs::create_directory(root));
        REQUIRE(fs::create_directory(source()));
    }

    ~CopyFixture()
    {
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }

    auto source() const -> fs::path { return root / fs::path{u8"Origen Ñ"}; }
    auto backup() const -> fs::path { return root / fs::path{u8"Copia á"}; }
    auto recovery() const -> fs::path { return root / fs::path{u8"Recuperación"}; }

    void checkRejected() const { checkRejected(source(), backup()); }

    void checkRejected(const fs::path &origin, const fs::path &target) const
    {
        const auto before = names(root);
        CHECK_THROWS_AS(copySettings(origin, target), std::exception);
        CHECK(names(root) == before);
    }

  private:
    fs::path root;
};

void write(const fs::path &file, std::string_view content)
{
    std::ofstream stream(file, std::ios::binary);
    stream << content;
    stream.close();
    REQUIRE(stream.good());
}

auto read(const fs::path &file) -> std::string
{
    std::ifstream stream(file, std::ios::binary);
    REQUIRE(stream.good());
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

auto track(std::string_view identity = "synthetic:original") -> library::Track
{
    library::Track result;
    result.identity = identity;
    result.size = 12345;
    result.modified = -12;
    result.rate = 48000.;
    return result;
}

auto exampleMarks() -> TrackMarks
{
    TrackMarks result{{0., 2., {}, 4., {}, 15., 33., 54.}, {{12., 14.}}};
    result.named[0] = NamedLoop{"Entrada", 2., 4.};
    result.named[1] = NamedLoop{"Vuelta", 5., 9.};
    result.named[2] = NamedLoop{"Puente", 20., 22.};
    result.named[3] = NamedLoop{"Final", 45., 52.};
    result.entry = 3.;
    result.exit = 55.;
    return result;
}

void checkPreferences(const fs::path &folder, std::string_view layout, std::string_view eq,
                      std::string_view curve)
{
    CHECK(read(folder / kLayout) == std::string(layout));
    CHECK(read(folder / kEq) == std::string(eq));
    CHECK(read(folder / kCrossfader) == std::string(curve));
}

void writePreferences(const fs::path &folder, std::string_view layout, std::string_view eq,
                      std::string_view curve)
{
    write(folder / kLayout, layout);
    write(folder / kEq, eq);
    write(folder / kCrossfader, curve);
}

#ifndef _WIN32
void requireLinkSupport(const std::error_code &error)
{
    if (error == std::errc::permission_denied || error == std::errc::operation_not_permitted ||
        error == std::errc::operation_not_supported)
        SKIP("The fixture volume does not permit this link.");
    REQUIRE(!error);
}
#endif
} // namespace

TEST_CASE("Settings backup recovers preferences and marks into independent folders",
          "[settings-copy]")
{
    CopyFixture files;
    writePreferences(files.source(), "pads", "adaptive", "power");
    write(files.source() / kWave, "11");
    write(files.source() / kAnalysisSource, "desktop");
    write(files.source() / kColours, "E0");
    for (const auto *name : {"output-v1.json", "midi-v1.json", "catalog.sqlite3",
                             "marks.sqlite3.before-v3", "audio.wav"})
        write(files.source() / name, "excluded fixture");
    REQUIRE(fs::create_directory(files.source() / "Compases"));
    write(files.source() / "Compases" / "project.json", "excluded fixture");

    const auto original = track();
    const auto another = track("synthetic:loop-only");
    const auto expected = exampleMarks();
    TrackMarks loopOnly;
    loopOnly.named[2] = NamedLoop{"Café", 15., 19.};
    const auto marks = files.source() / kMarks;
    {
        TrackMemory memory(marks);
        memory.save(original, kDuration, expected);
        memory.save(another, kDuration, loopOnly);
    }
    const auto sourceBytes = read(marks);
    copySettings(files.source(), files.backup());
    copySettings(files.backup(), files.recovery());
    for (const auto &folder : {files.backup(), files.recovery()})
    {
        CHECK(names(folder) == std::set<fs::path>{kMarks, kLayout, kColours, kEq, kCrossfader,
                                                  kWave, kAnalysisSource});
        CHECK(read(folder / kWave) == "11");
        CHECK(read(folder / kAnalysisSource) == "desktop");
        CHECK(read(folder / kColours) == "E0");
        checkPreferences(folder, "pads", "adaptive", "power");
        TrackMemory memory(folder / kMarks);
        CHECK(memory.read(original, kDuration) == expected);
        CHECK(memory.read(another, kDuration) == loopOnly);
    }
    TrackMemory recovered(files.recovery() / kMarks);
    recovered.save(original, kDuration, {});
    CHECK(recovered.read(original, kDuration) == TrackMarks{});
    CHECK(TrackMemory(files.backup() / kMarks).read(original, kDuration) == expected);
    CHECK(read(marks) == sourceBytes);
    checkPreferences(files.source(), "pads", "adaptive", "power");
}

TEST_CASE("Deck colours preserve every distinct palette pair", "[settings-copy]")
{
    constexpr std::string_view kCodes = "0123456789ABCDE";
    STATIC_REQUIRE(appearance::kDeckColourCount == static_cast<int>(kCodes.size()));
    for (std::size_t a = 0; a < kCodes.size(); ++a)
        for (std::size_t b = 0; b < kCodes.size(); ++b)
        {
            CAPTURE(a, b);
            const appearance::DeckColours colours{static_cast<int>(a), static_cast<int>(b)};
            const std::string pair{kCodes[a], kCodes[b]};
            const auto bytes = appearance::encodeDeckColours(colours);
            CopyFixture files;
            write(files.source() / kColours, pair);
            if (a == b)
            {
                CHECK(bytes == std::nullopt);
                CHECK(appearance::decodeDeckColours(pair) == std::nullopt);
                files.checkRejected();
                continue;
            }
            REQUIRE(bytes);
            CHECK(std::string{bytes->data(), bytes->size()} == pair);
            CHECK(appearance::decodeDeckColours(pair) == colours);
            copySettings(files.source(), files.backup());
            CHECK(names(files.backup()) == std::set<fs::path>{kColours});
            CHECK(read(files.backup() / kColours) == pair);
        }
}

TEST_CASE("Settings backup rejects malformed deck colours without modifying either folder",
          "[settings-copy]")
{
    CopyFixture files;
    write(files.source() / kLayout, "basic");
    const auto colours = files.source() / kColours;
    constexpr std::array<std::string_view, 9> kMalformed{
        "", "0", "01\n", "011", "0e", "F0", "*0", {"0\0", 2}, "00112233445566"};
    for (const auto pair : kMalformed)
    {
        const std::string malformed(pair);
        CAPTURE(malformed);
        write(colours, pair);
        files.checkRejected();
        CHECK(read(colours) == malformed);
        CHECK(read(files.source() / kLayout) == "basic");
    }
    CHECK(appearance::encodeDeckColours({-1, 0}) == std::nullopt);
    CHECK(appearance::encodeDeckColours({0, -1}) == std::nullopt);
    CHECK(appearance::encodeDeckColours({15, 0}) == std::nullopt);
    CHECK(appearance::encodeDeckColours({0, 15}) == std::nullopt);
}

TEST_CASE("Settings backup sees confirmed WAL data and excludes uncommitted marks",
          "[settings-copy]")
{
    CopyFixture files;
    const auto marks = files.source() / kMarks;
    TrackMemory memory(marks);
    const auto writer = sql::open(marks);
    sql::execute(writer.get(), "PRAGMA journal_mode=WAL; PRAGMA wal_autocheckpoint=0;");
    const auto expected = exampleMarks();
    memory.save(track(), kDuration, expected);

    auto wal = marks;
    wal += "-wal";
    REQUIRE(fs::file_size(wal) > 0);
    const sql::Transaction pending(writer.get());
    sql::execute(writer.get(), "UPDATE track_marks SET cue0=45");
    const auto mainBytes = read(marks);
    const auto walBytes = read(wal);
    copySettings(files.source(), files.backup());
    CHECK(names(files.backup()) == std::set<fs::path>{kMarks});
    CHECK(TrackMemory(files.backup() / kMarks).read(track(), kDuration) == expected);
    CHECK(read(marks) == mainBytes);
    CHECK(read(wal) == walBytes);
}

TEST_CASE("Settings backup reads previous marks schema into the current format", "[settings-copy]")
{
    const auto version = GENERATE(3, 4);
    CopyFixture files;
    const auto marks = files.source() / kMarks;
    auto expected = exampleMarks();
    if (version == 3)
    {
        expected.entry.reset();
        expected.exit.reset();
    }
    {
        TrackMemory memory(marks);
        memory.save(track(), kDuration, expected);
    }
    {
        const auto legacy = sql::open(marks);
        sql::execute(legacy.get(), "ALTER TABLE track_marks DROP COLUMN suppressed_cues;");
        if (version == 3)
            sql::execute(legacy.get(), "ALTER TABLE track_marks DROP COLUMN transition_exit;"
                                       "ALTER TABLE track_marks DROP COLUMN transition_entry;"
                                       "PRAGMA user_version=3");
        else
            sql::execute(legacy.get(), "PRAGMA user_version=4");
    }
    const auto before = read(marks);
    copySettings(files.source(), files.backup());
    CHECK(read(marks) == before);
    CHECK(names(files.backup()) == std::set<fs::path>{kMarks});
    CHECK(TrackMemory(files.backup() / kMarks).read(track(), kDuration) == expected);
}

TEST_CASE("Settings backup preserves a deleted file cue without storing external cues",
          "[settings-copy]")
{
    CopyFixture files;
    auto source = track();
    auto tags = std::make_shared<library::FileAnalysis>();
    tags->cues[0] = library::FileCue{5., "Intro", 0x77AA88U};
    tags->cues[1] = library::FileCue{10., "Break", {}};
    source.fileTags = tags;
    const auto marks = files.source() / kMarks;
    {
        MarkQueue queue(marks);
        REQUIRE(queue.submit(std::make_shared<const library::Track>(source), kDuration, {}, 1U));
    }
    const auto before = read(marks);
    copySettings(files.source(), files.backup());
    CHECK(read(marks) == before);
    TrackMemory recovered(files.backup() / kMarks);
    const auto restored = recovered.read(source, kDuration);
    CHECK_FALSE(restored.cues[0]);
    CHECK(restored.cues[1] == 10.);
    CHECK(restored.importedCues == (1U << 1U));
    source.fileTags.reset();
    CHECK(recovered.read(source, kDuration) == TrackMarks{});
}

TEST_CASE("Settings backup leaves a closed WAL database and its folder untouched",
          "[settings-copy]")
{
    CopyFixture files;
    const auto marks = files.source() / kMarks;
    const auto expected = exampleMarks();
    {
        TrackMemory memory(marks);
        const auto connection = sql::open(marks);
        sql::Statement journal(connection.get(), "PRAGMA journal_mode=WAL");
        REQUIRE(journal.step());
        REQUIRE(journal.text(0) == "wal");
        journal.finish();
        memory.save(track(), kDuration, expected);
    }
    REQUIRE(names(files.source()) == std::set<fs::path>{kMarks});
    const auto before = read(marks);
    copySettings(files.source(), files.backup());
    CHECK(names(files.source()) == std::set<fs::path>{kMarks});
    CHECK(read(marks) == before);
    CHECK(names(files.backup()) == std::set<fs::path>{kMarks});
    CHECK(TrackMemory(files.backup() / kMarks).read(track(), kDuration) == expected);
}

TEST_CASE("Settings backup accepts a single preference and validates every present file",
          "[settings-copy]")
{
    CopyFixture files;
    const auto layout = files.source() / kLayout;
    write(layout, "basic");
    SECTION("valid preference only")
    {
        copySettings(files.source(), files.backup());
        CHECK(names(files.backup()) == std::set<fs::path>{kLayout});
        CHECK(read(files.backup() / kLayout) == "basic");
    }
    SECTION("an orphaned WAL indicates a missing marks database")
    {
        const auto orphan = files.source() / "marks.sqlite3-wal";
        write(orphan, "orphaned WAL fixture");
        files.checkRejected();
        CHECK(read(orphan) == "orphaned WAL fixture");
        CHECK(read(layout) == "basic");
    }
    SECTION("malformed data alongside valid preferences")
    {
        write(files.source() / kEq, "classic");
        for (const std::string_view invalid :
             std::array<std::string_view, 5>{"", "unknown", "pads\n", {"pads\0", 5}, "PADS"})
        {
            write(layout, invalid);
            files.checkRejected();
            CHECK(read(layout) == std::string(invalid));
        }
    }
    SECTION("invalid EQ or crossfader")
    {
        write(files.source() / kEq, "wrong");
        files.checkRejected();
        write(files.source() / kEq, "classic");
        write(files.source() / kCrossfader, "wrong");
        files.checkRejected();
    }
    SECTION("invalid wave preferences")
    {
        write(files.source() / kWave, "20");
        files.checkRejected();
        CHECK(read(files.source() / kWave) == "20");
    }
    SECTION("a recognized filename names a directory")
    {
        REQUIRE(fs::create_directory(files.source() / kEq));
        files.checkRejected();
    }
#ifndef _WIN32
    SECTION("a recognized filename names a symbolic link")
    {
        const auto actual = files.source() / "unexpected";
        write(actual, "adaptive");
        std::error_code error;
        fs::create_symlink(actual, files.source() / kEq, error);
        requireLinkSupport(error);
        files.checkRejected();
        CHECK(read(actual) == "adaptive");
    }
#endif
}

TEST_CASE("Settings backup rejects corrupt, foreign and unexpected marks data", "[settings-copy]")
{
    CopyFixture files;
    const auto marks = files.source() / kMarks;
    write(files.source() / kLayout, "full");
    SECTION("unreadable database") { write(marks, "not SQLite"); }
    SECTION("SQLite file with unrelated application data")
    {
        const auto db = sql::open(marks);
        sql::execute(db.get(), "CREATE TABLE other(data TEXT);");
    }
    SECTION("recognized format with unexpected schema or data")
    {
        {
            TrackMemory memory(marks);
            memory.save(track(), kDuration, exampleMarks());
        }
        const auto db = sql::open(marks);
        const auto *mutation = GENERATE("PRAGMA user_version=6;", "CREATE TABLE leaked(data TEXT);",
                                        "CREATE VIEW unexpected AS SELECT * FROM named_loops;",
                                        "ALTER TABLE track_marks RENAME TO invalid;",
                                        "UPDATE track_marks SET cue0=-1;",
                                        "UPDATE track_marks SET transition_exit=1e999;",
                                        "PRAGMA ignore_check_constraints=ON;"
                                        "UPDATE track_marks SET transition_exit=1;",
                                        "PRAGMA ignore_check_constraints=ON;"
                                        "UPDATE track_marks SET suppressed_cues=256;",
                                        "UPDATE named_loops SET end=1e999 WHERE slot=0;",
                                        "UPDATE named_loops SET name=CAST(X'FFFE' AS TEXT);",
                                        "UPDATE named_loops SET identity=CAST(X'FFFE' AS TEXT);",
                                        "UPDATE track_marks SET identity=CAST(X'FFFE' AS TEXT);");
        sql::execute(db.get(), mutation);
    }
    const auto before = read(marks);
    files.checkRejected();
    CHECK(read(marks) == before);
    CHECK(read(files.source() / kLayout) == "full");
}

TEST_CASE("Settings backup rejects unusable locations and preserves existing files",
          "[settings-copy]")
{
    CopyFixture files;
    SECTION("empty source") { files.checkRejected(); }
    SECTION("valid source and unavailable destination")
    {
        const auto layout = files.source() / kLayout;
        write(layout, "full");
        REQUIRE(fs::create_directory(files.backup()));
        write(files.backup() / kLayout, "pads");
        CHECK_THROWS(copySettings(files.source(), files.backup()));
        CHECK(read(files.backup() / kLayout) == "pads");
        const auto nested = files.source() / "nested";
        CHECK_THROWS(copySettings(files.source(), nested));
        CHECK_FALSE(fs::exists(nested));
        CHECK_THROWS(copySettings(files.source(), files.recovery() / "missing-parent"));
        CHECK_FALSE(fs::exists(files.recovery()));
#ifndef _WIN32
        const auto alias = files.recovery();
        std::error_code error;
        fs::create_directory_symlink(files.source(), alias, error);
        requireLinkSupport(error);
        CHECK_THROWS(copySettings(files.source(), alias / "second-nested"));
        CHECK_FALSE(fs::exists(files.source() / "second-nested"));
#endif
        CHECK(read(layout) == "full");
    }
}

#ifndef _WIN32
TEST_CASE("Settings backup rejects aliases in source, destination and preferences",
          "[settings-copy]")
{
    CopyFixture files;
    SECTION("source directory symlink in the final or an intermediate component")
    {
        const auto nested = files.source() / "nested";
        REQUIRE(fs::create_directory(nested));
        write(files.source() / kLayout, "full");
        write(nested / kLayout, "basic");
        const auto alias = files.recovery();
        std::error_code error;
        fs::create_directory_symlink(files.source(), alias, error);
        requireLinkSupport(error);
        for (const auto &origin : {alias, alias / "", alias / ".", alias / "nested"})
            files.checkRejected(origin, files.backup());
        CHECK(read(files.source() / kLayout) == "full");
        CHECK(read(nested / kLayout) == "basic");
    }
    SECTION("destination uses an alias to an otherwise valid parent")
    {
        write(files.source() / kLayout, "full");
        const auto actual = files.recovery() / "subfolder";
        REQUIRE(fs::create_directories(actual));
        const auto alias = files.backup();
        std::error_code error;
        fs::create_directory_symlink(files.recovery(), alias, error);
        requireLinkSupport(error);
        files.checkRejected(files.source(), alias / "subfolder" / "copy");
        CHECK(names(actual).empty());
    }
    SECTION("preference hard-linked to an external file")
    {
        const auto other = files.recovery();
        write(other, "pads");
        const auto linked = files.source() / kLayout;
        std::error_code error;
        fs::create_hard_link(other, linked, error);
        requireLinkSupport(error);
        files.checkRejected();
        CHECK(fs::equivalent(linked, other));
        CHECK(read(other) == "pads");
    }
}
#endif

TEST_CASE("Concurrent settings backups publish one complete result", "[settings-copy]")
{
    CopyFixture files;
    const auto secondSource = files.recovery();
    REQUIRE(fs::create_directory(secondSource));
    writePreferences(files.source(), "basic", "classic", "linear");
    writePreferences(secondSource, "pads", "adaptive", "cut");

    std::promise<void> release;
    const auto start = release.get_future().share();
    std::array<bool, 2> success{};
    const auto attempt = [&](std::size_t index, const fs::path &source)
    {
        start.wait();
        try
        {
            copySettings(source, files.backup());
            success[index] = true;
        }
        catch (const std::exception &)
        {
        }
    };
    std::jthread one(attempt, 0U, files.source());
    release.set_value();
    attempt(1U, secondSource);
    one.join();

    REQUIRE(success[0] != success[1]);
    CHECK(names(files.backup()) == std::set<fs::path>{kLayout, kEq, kCrossfader});
    if (success[0])
        checkPreferences(files.backup(), "basic", "classic", "linear");
    else
        checkPreferences(files.backup(), "pads", "adaptive", "cut");
    CHECK(names(files.source().parent_path()) == std::set<fs::path>{files.source().filename(),
                                                                    secondSource.filename(),
                                                                    files.backup().filename()});
}

#ifndef _WIN32
TEST_CASE("Settings backup rolls back an incomplete destination and can retry", "[settings-copy]")
{
    CopyFixture files;
    write(files.source() / kLayout, "full");
    const auto marks = files.source() / kMarks;
    {
        TrackMemory memory(marks);
        memory.save(track(), kDuration, exampleMarks());
    }
    const auto baseline = names(files.source().parent_path());
    const auto before = read(marks);
    const auto child = fork();
    REQUIRE(child >= 0);
    if (child == 0)
    {
        constexpr rlim_t kLimit = 4096;
        rlimit limits{};
        if (getrlimit(RLIMIT_FSIZE, &limits) != 0 || limits.rlim_max < kLimit)
            std::_Exit(2);
        limits.rlim_cur = kLimit;
        if (setrlimit(RLIMIT_FSIZE, &limits) != 0 || std::signal(SIGXFSZ, SIG_IGN) == SIG_ERR)
            std::_Exit(3);
        try
        {
            copySettings(files.source(), files.backup());
        }
        catch (const std::exception &)
        {
            std::_Exit(0);
        }
        std::_Exit(4);
    }
    int status{};
    REQUIRE(waitpid(child, &status, 0) == child);
    REQUIRE(WIFEXITED(status));
    REQUIRE(WEXITSTATUS(status) == 0);
    CHECK(names(files.source().parent_path()) == baseline);
    CHECK(read(marks) == before);
    copySettings(files.source(), files.backup());
    CHECK(TrackMemory(files.backup() / kMarks).read(track(), kDuration) == exampleMarks());
}
#endif

} // namespace dj::io
