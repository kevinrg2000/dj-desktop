#include "MasterRecorder.h"
#include "MasterQueue.h"

namespace dj::audio
{
static_assert(std::atomic<MasterState>::is_always_lock_free);

MasterRecorder::MasterRecorder() = default;
MasterRecorder::~MasterRecorder() = default;

auto MasterRecorder::start(std::uint64_t session, double rate) noexcept -> bool
{
    if (phase.load() != MasterState::idle || session <= id || rate != routeRate ||
        (rate != 44100 && rate != 48000))
        return false;
    try
    {
        queue = std::make_unique<detail::MasterQueue>();
    }
    catch (const std::bad_alloc &)
    {
        return false;
    }
    id = session;
    sessionRate = rate;
    phase.store(MasterState::starting, std::memory_order_release);
    return true;
}

auto MasterRecorder::stop(std::uint64_t session) noexcept -> bool
{
    return request(session, MasterState::stopped);
}

auto MasterRecorder::cancel(std::uint64_t session) noexcept -> bool
{
    return request(session, MasterState::cancelled);
}

auto MasterRecorder::request(std::uint64_t session, MasterState result) noexcept -> bool
{
    if (session != id)
        return false;
    auto expected = MasterState::starting;
    if (phase.compare_exchange_strong(expected, result))
        return true;
    if (expected != MasterState::recording)
        return false;
    ending = result;
    return phase.compare_exchange_strong(expected, MasterState::stopping);
}

auto MasterRecorder::status() const noexcept -> MasterStatus
{
    const auto state = phase.load(std::memory_order_acquire);
    if (state == MasterState::idle)
        return {};
    return {state, id, state == MasterState::starting ? 0 : queue->frames(), sessionRate};
}

auto MasterRecorder::pop(MasterBlock &block) noexcept -> bool
{
    return phase.load(std::memory_order_acquire) != MasterState::idle && queue->pop(block);
}

auto MasterRecorder::release(std::uint64_t session) noexcept -> bool
{
    const auto state = phase.load(std::memory_order_acquire);
    if (session != id || state == MasterState::idle || state == MasterState::starting ||
        state == MasterState::recording || state == MasterState::stopping || !queue->empty())
        return false;
    queue.reset();
    phase.store(MasterState::idle, std::memory_order_release);
    return true;
}

void MasterRecorder::configure(double rate) noexcept
{
    // Called only with the callback quiescent. A prior explicit stop wins.
    interrupt();
    routeRate = rate;
}

void MasterRecorder::interrupt() noexcept
{
    auto state = phase.load(std::memory_order_acquire);
    if (state == MasterState::recording || state == MasterState::starting)
        if (phase.compare_exchange_strong(state, MasterState::disconnected))
            return;
    if (state == MasterState::stopping)
        phase.store(ending, std::memory_order_release);
}

auto MasterRecorder::beginBlock() noexcept -> bool
{
    auto state = phase.load(std::memory_order_acquire);
    if (state == MasterState::starting)
        return phase.compare_exchange_strong(state, MasterState::recording);
    if (state == MasterState::stopping)
        phase.store(ending, std::memory_order_release);
    return state == MasterState::recording;
}

void MasterRecorder::commitBlock(std::uint64_t clock, const float *left, const float *right,
                                 int frames) noexcept
{
    const auto n = static_cast<std::size_t>(frames);
    const auto result = queue->push(id, clock, {left, n}, {right, n});
    if (result != MasterState::recording)
        phase.store(result, std::memory_order_release);
    else if (phase.load(std::memory_order_acquire) == MasterState::stopping)
        phase.store(ending, std::memory_order_release);
}
} // namespace dj::audio
