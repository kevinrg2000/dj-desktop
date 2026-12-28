#include "MasterRun.h"
#include "infrastructure/MasterWriter.h"
#include <chrono>
#include <optional>
#include <system_error>
#include <thread>

namespace dj::recording
{
namespace
{
using audio::MasterState;
using namespace std::chrono_literals;
auto terminal(MasterState s) -> bool
{
    return s == MasterState::stopped || s == MasterState::cancelled || s == MasterState::overflow ||
           s == MasterState::disconnected || s == MasterState::discontinuity;
}
void writeBlock(io::MasterWriter &sink, const audio::MasterBlock &block, std::uint64_t id,
                std::optional<std::uint64_t> &expected)
{
    if (block.session != id || block.frames == 0 || block.frames > block.left.size() ||
        (expected && block.firstFrame != *expected))
        throw std::runtime_error("Unconfirmed block");
    sink.append(std::span<const float>(block.left).first(block.frames),
                std::span<const float>(block.right).first(block.frames));
    expected = block.firstFrame + block.frames;
}
void reportWriter(io::MasterWriter &writer, Result &result)
{
    if (result.error)
        writer.abort();
    if (writer.cleanupFailed() && !result.error)
        result.error = std::make_error_code(std::errc::io_error);
    result.frames = writer.confirmedFrames();
    result.publishedCount = writer.published().size();
    try
    {
        result.published = writer.published();
    }
    catch (const std::bad_alloc &)
    {
        result.error = std::make_error_code(std::errc::not_enough_memory);
    }
}
} // namespace
auto MasterRun::drain(io::MasterWriter &sink) -> Stage
{
    audio::MasterBlock block;
    std::optional<std::uint64_t> next;
    std::uint64_t frames = 0, checkpoint = 0;
    for (;;)
    {
        // Observe terminal before pop, so the final publication cannot be lost.
        const auto status = recorder.status();
        if (recorder.pop(block))
        {
            writeBlock(sink, block, session, next);
            frames += block.frames;
            if (frames - checkpoint >= rate)
            {
                sink.checkpoint();
                checkpoint = frames;
            }
            parts.store(sink.published().size());
            submitted.store(frames);
            continue;
        }
        if (!terminal(status.state))
        {
            // Empty SPSC queue. Only the offline writer backs off, never the engine.
            std::this_thread::sleep_for(1ms);
            continue;
        }
        if (status.session != session || status.frames != frames)
            throw std::runtime_error("Frame count");
        if (status.state == MasterState::stopped || !frames)
        {
            sink.close();
            if (status.state != MasterState::stopped && status.state != MasterState::cancelled)
                return Stage::interrupted;
            return frames ? Stage::saved : Stage::cancelled;
        }
        sink.checkpoint();
        sink.abort();
        return Stage::interrupted;
    }
}
MasterRun::~MasterRun()
{
    if (busy())
    {
        stop();
        // A standalone owner must quiesce render before destruction. Session
        // explicitly closes its device and joins us before this fallback.
        if (armed && !terminal(recorder.status().state))
            engine.disconnect();
        finishAfterDisconnect();
    }
}
void MasterRun::reset()
{
    if (!busy())
    {
        value = {};
        submitted = 0;
    }
}
auto MasterRun::begin(std::filesystem::path folder, std::uint64_t maxBytes, std::string requestedId)
    -> bool
{
    if (busy() || folder.empty() || !engine.snapshot().connected)
        return false;
    const auto route = engine.captureStatus();
    if ((route.rate != 44100 && route.rate != 48000) ||
        recorder.status().state != MasterState::idle)
        return false;
    value = {};
    value.stage = Stage::opening;
    rate = static_cast<unsigned>(route.rate);
    value.rate = rate;
    value.partFrameLimit = maxBytes > kHeaderBytes ? (maxBytes - kHeaderBytes) / kFrameBytes : 0;
    epoch = route.epoch;
    ++session;
    armed = closing = false;
    failed = false;
    submitted = 0;
    parts = 0;
    gate = Gate::opening;
    try
    {
        worker = std::async(std::launch::async, &MasterRun::consume, this, std::move(folder),
                            maxBytes, std::move(requestedId));
        return true;
    }
    catch (const std::exception &)
    {
        value.error = std::make_error_code(std::errc::resource_unavailable_try_again);
        value.stage = Stage::fault;
        return false;
    }
}
void MasterRun::stop()
{
    if (!busy() || closing)
        return;
    closing = true;
    value.stage = Stage::closing;
    if (armed)
    {
        recorder.stop(session);
    }
    else
    {
        gate.store(Gate::abort);
        gate.notify_one();
    }
}
void MasterRun::updateGate()
{
    if (armed || closing)
        return;
    const auto route = engine.captureStatus();
    if (route.epoch != epoch || route.rate != rate)
    {
        value.reason = MasterState::disconnected;
        stop();
        return;
    }
    if (gate.load() != Gate::ready)
        return;
    if (!recorder.start(session, rate))
    {
        failed = true;
        value.error = std::make_error_code(std::errc::resource_unavailable_try_again);
        stop();
        return;
    }
    armed = true;
    value.id = std::move(preparedId);
    value.stage = Stage::starting;
    gate.store(Gate::active);
    gate.notify_one();
}
void MasterRun::poll()
{
    if (!busy())
        return;
    updateGate();
    if (armed)
    {
        if (failed.load())
            stop();
        value.publishedCount = parts.load();
        const auto status = recorder.status();
        value.frames = status.frames;
        if (terminal(status.state))
        {
            value.reason = status.state;
            value.stage = Stage::closing;
        }
        else if (status.state == MasterState::recording && status.frames && !closing)
            value.stage = Stage::recording;
    }
    collect();
}
void MasterRun::finishAfterDisconnect()
{
    if (!busy())
        return;
    if (!armed && !closing)
    {
        value.reason = MasterState::disconnected;
        stop();
    }
    worker.wait();
    collect();
}
void MasterRun::collect()
{
    if (worker.wait_for(0s) != std::future_status::ready)
        return;
    if (armed)
    {
        const auto status = recorder.status();
        if (!terminal(status.state))
        {
            stop();
            return;
        }
        value.reason = status.state;
        // Only on error, once the sole consumer has exited, discard the uncommitted tail.
        audio::MasterBlock discarded;
        while (recorder.pop(discarded))
            failed = true;
        if (!recorder.release(session))
            failed = true;
        armed = false;
    }
    auto result = worker.get();
    result.reason = value.reason;
    result.partFrameLimit = value.partFrameLimit;
    if (!result.error)
        result.error = value.error;
    if (failed.load())
        result.stage = Stage::fault;
    else if (result.reason == MasterState::disconnected)
        result.stage = Stage::interrupted;
    else if (result.stage == Stage::cancelled && result.reason == MasterState::idle)
        result.reason = MasterState::cancelled;
    value = std::move(result);
}
auto MasterRun::consume(const std::filesystem::path &folder, std::uint64_t maxBytes,
                        const std::string &requestedId) -> Result
{
    Result result;
    result.stage = Stage::fault;
    result.rate = rate;
    std::optional<io::MasterWriter> writer;
    try
    {
        const auto available = std::filesystem::space(folder).available;
        if (available == static_cast<std::uintmax_t>(-1))
            throw std::system_error(std::make_error_code(std::errc::io_error));
        if (available < requiredBytes(rate))
            throw std::system_error(std::make_error_code(std::errc::no_space_on_device));
        auto &sink = writer.emplace(folder, rate, maxBytes, requestedId);
        result.id = sink.id();
        preparedId = result.id; // Published to control by the ready gate.
        auto expected = Gate::opening;
        if (gate.compare_exchange_strong(expected, Gate::ready))
            gate.wait(Gate::ready);
        if (gate.load() == Gate::active)
        {
            result.stage = drain(sink);
        }
        else
        {
            sink.close();
            result.stage = Stage::cancelled;
        }
    }
    catch (const std::system_error &e)
    {
        result.error = e.code();
    }
    catch (const std::bad_alloc &)
    {
        result.error = std::make_error_code(std::errc::not_enough_memory);
    }
    catch (const std::exception &)
    {
        result.error = std::make_error_code(std::errc::io_error);
    }
    if (writer)
        reportWriter(*writer, result);
    if (result.error)
        failed = true;
    return result;
}
} // namespace dj::recording
