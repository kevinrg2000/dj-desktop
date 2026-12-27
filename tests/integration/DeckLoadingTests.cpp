#include "audio/engine/Engine.h"
#include "features/waveform/Waveform.h"
#include "infrastructure/DeckLoader.h"
#include "infrastructure/NativeReader.h"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

namespace dj::io
{
namespace
{
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

struct SilentFile
{
    const fs::path folder =
        fs::current_path() / ("dj-test-" + std::to_string(Clock::now().time_since_epoch().count()));
    fs::path path = folder / u8"pista \u00f1.wav";

    SilentFile() { REQUIRE(fs::create_directory(folder)); }
    ~SilentFile()
    {
        std::error_code error;
        fs::remove(path, error);
        fs::remove(folder, error);
    }
    void write() const
    {
        // Four silent frames of mono PCM, 16 bits per sample at 48 kHz.
        constexpr char wav[] = "RIFF\x2c\0\0\0WAVEfmt \x10\0\0\0\x01\0\x01\0"
                               "\x80\xbb\0\0\0\x77\x01\0\x02\0\x10\0"
                               "data\x08\0\0\0\0\0\0\0\0\0\0\0";
        static_assert(sizeof(wav) - 1 == 52);
        std::ofstream file(path, std::ios::binary);
        file.write(wav, sizeof(wav) - 1);
        file.close();
        REQUIRE(file.good());
    }
};

auto waitForResult(DeckLoader &loader) -> DecodeResult
{
    const auto deadline = Clock::now() + std::chrono::seconds(5);
    while (Clock::now() < deadline)
    {
        if (auto result = loader.take())
            return std::move(*result);
        std::this_thread::yield();
    }
    throw std::runtime_error("Deck loader did not finish within five seconds");
}
} // namespace

TEST_CASE("A replacement from a Unicode path becomes visible only at the audio block boundary")
{
    const SilentFile file;
    file.write();
    DeckLoader loader;
    loader.request(file.path);
    loader.cancel();
    REQUIRE_FALSE(loader.take());
    loader.request(file.folder / "missing.wav");
    loader.request(file.path);
    auto loaded = waitForResult(loader);
    REQUIRE(loaded.error == ReadError::none);
    REQUIRE(loaded.track);
    REQUIRE(loaded.waveform);
    CHECK(loaded.waveform->frameCount() == loaded.track->left.size());
    CHECK(loaded.waveform->range(0, loaded.waveform->frameCount()).leftMax == 0.0F);
    REQUIRE_FALSE(loader.take());

    audio::Engine engine;
    REQUIRE(engine.prepare(48000));
    REQUIRE(engine.load(audio::Deck::b, std::move(loaded.track)));
    const auto pending = engine.snapshot().decks[1];
    REQUIRE(pending.commandPending);
    REQUIRE(pending.state == audio::State::empty);
    std::array<float, 4> left{}, right{};
    engine.render(left.data(), right.data(), 4);
    const auto ready = engine.snapshot().decks[1];
    REQUIRE_FALSE(ready.commandPending);
    REQUIRE(ready.state == audio::State::ready);
    REQUIRE(ready.durationSeconds == 4.0 / 48000.0);
    REQUIRE(engine.play(audio::Deck::b));
    engine.render(left.data(), right.data(), 4);
    REQUIRE(engine.snapshot().decks[1].state == audio::State::ended);
    REQUIRE(engine.snapshot().decks[0].state == audio::State::empty);
}
TEST_CASE("Track selection rejects missing, unsupported and cancelled input before decoding")
{
    const SilentFile file;
    const auto proceed = [] { return false; };
    CHECK(readTrack({}, proceed).error == ReadError::unavailable);
    CHECK(readTrack(file.folder / "lost.Mp3", proceed).error == ReadError::unavailable);
    CHECK(readTrack(file.folder / "missing.M4a", proceed).error == ReadError::unavailable);
    CHECK(readTrack(file.folder / "wrong.aiff", proceed).error == ReadError::unsupported);
    CHECK(readTrack(file.folder / u8"wrong.\u00f1", proceed).error == ReadError::unsupported);
    CHECK(readTrack(file.folder / "stop.mp3", [] { return true; }).error == ReadError::cancelled);
}

TEST_CASE("The codec must match the selection and cannot accept an empty container")
{
    for (const auto *extension : {".MP3", ".m4A"})
    {
        SilentFile file;
        file.path.replace_extension(extension);
        std::ofstream(file.path, std::ios::binary).close();
        CHECK(readTrack(file.path, [] { return false; }).error == ReadError::damaged);
        file.write();
        DeckLoader loader;
        loader.request(file.path);
        const auto result = waitForResult(loader);
        CHECK(result.track == nullptr);
        CHECK((result.error == ReadError::unsupported || result.error == ReadError::damaged));
    }
}

TEST_CASE("Restore checks the source identity, size and modification time on the worker")
{
    const SilentFile file;
    file.write();
    DeckLoader loader;
    loader.request(file.path);
    auto manual = waitForResult(loader);
    REQUIRE(manual.track);
    REQUIRE(manual.source);
    const auto &stamp = *manual.source;
    CHECK_FALSE(stamp.identity.empty());
    loader.request(file.path, stamp);
    const auto confirmed = waitForResult(loader);
    REQUIRE(confirmed.track);
    REQUIRE(confirmed.source);
    CHECK(library::sameSource(stamp, *confirmed.source));

    for (int field = 0; field < 3; ++field)
    {
        auto stale = stamp;
        if (field == 0)
            stale.identity.clear();
        else if (field == 1)
            ++stale.size;
        else
            ++stale.modified;
        loader.request(file.path, stale);
        const auto result = waitForResult(loader);
        CHECK(result.error == ReadError::changed);
        CHECK_FALSE(result.track);
        CHECK_FALSE(result.source);
    }
    auto stale = stamp;
    stale.identity += "previous";
    loader.request(file.path, stale);
    loader.request(file.path);
    const auto latest = waitForResult(loader);
    CHECK(latest.error == ReadError::none);
    REQUIRE(latest.source);
    CHECK(library::sameSource(stamp, *latest.source));
}

TEST_CASE("A temporary path without a catalog identity remains playable but cannot restore")
{
    const SilentFile file;
    file.write();
    DeckLoader loader;
    // The catalog only stamps absolute paths. The decoder also accepts local relative paths.
    const auto relative = file.path.lexically_relative(fs::current_path());
    loader.request(relative);
    const auto temporary = waitForResult(loader);
    REQUIRE(temporary.track);
    CHECK_FALSE(temporary.source);
    loader.request(relative, library::Track{});
    const auto rejected = waitForResult(loader);
    CHECK(rejected.error == ReadError::changed);
    CHECK_FALSE(rejected.track);
}
} // namespace dj::io
