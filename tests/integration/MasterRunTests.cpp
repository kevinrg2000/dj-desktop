#include "app/MasterRun.h"
#include "infrastructure/MasterWriter.h"
#include "infrastructure/WavReader.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <iostream>
#include <thread>

namespace
{
using namespace dj;
using namespace dj::audio;
using recording::Stage;
namespace fs = std::filesystem;
void require(bool condition, const char *reason)
{
    if (!condition)
        throw std::runtime_error(reason);
}
auto silent(const auto &buffer) -> bool
{
    return std::ranges::all_of(buffer, [](float x) { return x == 0; });
}
auto read(const fs::path &file, unsigned rate) -> std::size_t
{
    auto decode = io::readWav(file, [] { return false; });
    require(decode.error == io::ReadError::none && decode.track && decode.channels == 2 &&
                decode.bits == 32 && decode.format == io::TrackFormat::wavFloat &&
                decode.track->sampleRateHz == rate,
            "original decoder");
    require(silent(decode.track->left) && silent(decode.track->right), "saved silence");
    const auto n = decode.track->left.size();
    require(n == decode.track->right.size() && fs::file_size(file) == 56 + n * 8, "WAV frames");
    return n;
}
struct Rig
{
    Engine engine;
    recording::MasterRun writer{engine};
    std::array<float, 512> a{}, b{}, c{}, d{};
    void block(int size)
    {
        engine.render(a.data(), b.data(), size, c.data(), d.data());
        require(silent(a) && silent(b) && silent(c) && silent(d), "output remains silent");
        writer.poll();
    }
    void until(const auto &done)
    {
        auto end = std::chrono::steady_clock::now() + std::chrono::seconds(8);
        do
        {
            writer.poll();
            if (done())
                return;
            require(std::chrono::steady_clock::now() < end, "worker deadline");
            std::this_thread::yield();
        } while (true);
    }
    void started()
    {
        until([&] { return writer.result().stage == Stage::starting || !writer.busy(); });
        require(writer.result().stage == Stage::starting, "writer arm");
    }
    void finished(Stage stage)
    {
        until([&] { return !writer.busy(); });
        require(writer.result().stage == stage, "terminal");
        require(engine.recorder().status().state == MasterState::idle, "after release");
    }
    void prepare(unsigned rate)
    {
        require(engine.prepare(rate), "prepare");
        for (auto id : {Deck::a, Deck::b})
        {
            auto track = std::make_unique<Track>();
            const auto hz = id == Deck::a ? 44100U : 48000U;
            track->sampleRateHz = hz;
            track->left.resize(hz * 5);
            track->right.resize(hz * 5);
            Performance setup;
            setup.loop = true;
            setup.loopEnd = 4;
            setup.fx = true;
            require(engine.load(id, std::move(track), {1}) && engine.setPerformance(id, setup) &&
                        engine.play(id),
                    "source");
        }
        require(engine.setMonitor(true, true, 0, 1), "PFL");
        block(128);
    }
};
void lifecycle(const fs::path &dir)
{
    Rig s;
    auto &w = s.writer;
    require(!w.begin(dir), "offline");
    require(s.engine.prepare(96000) && !w.begin(dir), "unsupported");
    require(s.engine.prepare(44100), "prepare start");
    require(w.begin(dir / "missing"), "missing request");
    s.finished(Stage::fault);
    require(w.begin(dir), "opening");
    w.stop();
    s.finished(Stage::cancelled);
    require(w.begin(dir), "route");
    s.engine.disconnect();
    require(s.engine.prepare(44100), "restore");
    s.finished(Stage::interrupted);
    require(w.begin(dir), "start");
    s.started();
    w.stop();
    s.finished(Stage::cancelled);
    require(w.begin(dir), "armed disconnect");
    s.started();
    s.engine.disconnect();
    w.finishAfterDisconnect();
    s.finished(Stage::interrupted);
    require(fs::is_empty(dir), "no empty files");
    std::cout
        << "PASS unsupported, offline, absent, opening cancel, route epoch, cancel before callback"
        << std::endl;
}
void run(const fs::path &dir, unsigned rate, int block)
{
    Rig s;
    s.prepare(rate);
    auto &w = s.writer;
    constexpr std::uint64_t kPartFrames = 32003;
    require(w.begin(dir, 56 + 8 * kPartFrames) && !w.begin(dir), "single start");
    s.started();
    const auto anchor = s.engine.captureStatus().clock;
    require(s.engine.armCapture(CaptureSource::master, anchor, 12000, 1), "concurrent Compases");
    const auto frames = rate * 7U + 15;
    std::uint64_t total = 0;
    while (total < frames)
    {
        if (total > w.written() + 32768)
            s.until([&] { return w.written() + 16384 >= total; });
        const auto n = std::min(block, static_cast<int>(frames - total));
        s.block(n);
        total += static_cast<unsigned>(n);
        require(w.result().stage == Stage::recording && w.result().frames == total,
                "sample counter");
    }
    auto capture = s.engine.takeCapture();
    require(capture && capture->left.size() == rate * 2 && silent(capture->left) &&
                silent(capture->right),
            "Compases in parallel");
    w.stop();
    w.stop();
    if (block == 256)
    {
        s.engine.disconnect();
        w.finishAfterDisconnect();
    }
    else
        s.block(block);
    s.finished(Stage::saved);
    const auto &r = w.result();
    require(r.frames == frames && r.published.size() == (frames + kPartFrames - 1) / kPartFrames,
            "duration and parts");
    std::size_t sum = 0;
    for (const auto &path : r.published)
    {
        const auto count = read(path, rate);
        require(count == std::min(kPartFrames, total - sum), "part boundary");
        sum += count;
    }
    require(sum == frames, "sum of parts");
    std::cout << "PASS " << rate << " / " << block << " frames=" << sum
              << " parts=" << r.published.size() << " concurrent Compases, explicit stop"
              << std::endl;
}
void raceStop(const fs::path &dir)
{
    Rig s;
    s.prepare(48000);
    auto &w = s.writer;
    std::uint64_t frames = 0;
    for (unsigned trial = 0; trial < 48; ++trial)
    {
        require(w.begin(dir), "concurrent session");
        s.started();
        const int size = 128 << (trial % 3);
        const auto before = s.engine.snapshot().clockFrames;
        std::atomic<bool> stopped{};
        std::jthread producer(
            [&](const std::stop_token &token)
            {
                std::array<float, 512> left{}, right{}, a{}, b{};
                const auto block = [&]
                { s.engine.render(left.data(), right.data(), size, a.data(), b.data()); };
                for (unsigned i = 0; i < 128 && !stopped.load(); ++i)
                    block();
                while (!stopped.load() && !token.stop_requested())
                    std::this_thread::yield();
                block();
            });
        const auto threshold = static_cast<std::uint64_t>(size) * (trial % 29 + 1);
        s.until([&] { return w.result().frames >= threshold || !w.busy(); });
        w.stop();
        stopped.store(true);
        producer.join();
        s.finished(Stage::saved);
        const auto accepted = w.result().frames;
        const auto elapsed = s.engine.snapshot().clockFrames - before;
        require(accepted >= threshold && accepted % static_cast<unsigned>(size) == 0 &&
                    accepted <= elapsed && elapsed - accepted <= static_cast<unsigned>(size) * 2,
                "only whole blocks and at most one in-flight render");
        require(w.result().published.size() == 1 &&
                    read(w.result().published.front(), 48000) == accepted,
                "every accepted frame published exactly once");
        frames += accepted;
    }
    std::cout << "PASS control/engine/writer race, 48 starts and stops, exact accepted frames="
              << frames << std::endl;
}
void interrupted(const fs::path &dir)
{
    Rig s;
    s.prepare(48000);
    auto &w = s.writer;
    require(w.begin(dir), "recoverable start");
    s.started();
    for (int n = 0; n < 201; ++n)
        s.block(512);
    s.engine.disconnect();
    w.finishAfterDisconnect();
    s.finished(Stage::interrupted);
    require(w.result().published.empty(), "no false success");
    fs::path journal;
    for (const auto &it : fs::directory_iterator(dir))
        if (it.path().extension() == ".journal")
            journal = it.path();
    require(!journal.empty(), "interrupted journal");
    const auto copy = dir / "prefix.wav";
    require(io::MasterWriter::recover(journal, copy) == 201 * 512 && read(copy, 48000) == 201 * 512,
            "restore confirmed prefix");
    require(s.engine.prepare(48000), "reconnect");
    s.block(512);
    require(!w.busy() && s.engine.recorder().status().state == MasterState::idle,
            "no auto restart");
    std::cout << "PASS interrupted prefix and reconnect without restart" << std::endl;
}
} // namespace
TEST_CASE("Continuous master survives routing, concurrent stops and segment rollover", "[master]")
{
    const auto dir = fs::current_path() /
                     ("master-integration-" +
                      std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(fs::create_directory(dir));
    struct Cleanup
    {
        fs::path folder;
        ~Cleanup()
        {
            std::error_code ignored;
            fs::remove_all(folder, ignored);
        }
    } cleanup{dir};
    lifecycle(dir);
    for (unsigned rate : {44100U, 48000U})
        for (int n : {128, 256, 512})
            run(dir, rate, n);
    raceStop(dir);
    interrupted(dir);
    SUCCEED();
}
