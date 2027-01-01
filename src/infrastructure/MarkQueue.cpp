#include "TrackMemory.h"

namespace dj::io
{
namespace
{
constexpr auto kEditMask = (TrackMarks::kTransitionMask << 1U) - 1U;
} // namespace

MarkQueue::MarkQueue(std::filesystem::path path) : file(std::move(path)), worker([this] { run(); })
{
}

MarkQueue::~MarkQueue()
{
    {
        const std::scoped_lock lock(mutex);
        closing = true;
    }
    ready.notify_one();
    worker.join();
}

auto MarkQueue::submit(std::shared_ptr<const library::Track> source, double duration,
                       TrackMarks marks, unsigned dirty) -> std::uint64_t
{
    const std::scoped_lock lock(mutex);
    if (!source || (dirty & ~kEditMask) != 0 || sent - taken == jobs.size() || closing)
        return 0;
    jobs[sent % jobs.size()] = {std::move(source), duration, std::move(marks), dirty};
    ready.notify_one();
    return ++sent;
}
auto MarkQueue::poll() -> std::optional<Result>
{
    const std::scoped_lock lock(mutex);
    if (taken == finished)
        return {};
    return std::move(results[taken++ % results.size()]);
}

void MarkQueue::run()
{
    std::optional<TrackMemory> db;
    for (;;)
    {
        std::unique_lock lock(mutex);
        ready.wait(lock, [this] { return closing || sent != finished; });
        if (sent == finished)
            return;
        const auto request = std::move(jobs[finished % jobs.size()]);
        Result result{finished + 1, {}, false};
        lock.unlock();
        try
        {
            if (!db)
                db.emplace(file);
            result.marks =
                db->edit(*request.source, request.duration, request.marks, request.dirty);
            result.success = true;
        }
        catch (const std::exception &)
        {
            result.success = false;
        }
        lock.lock();
        results[finished++ % results.size()] = std::move(result);
    }
}
} // namespace dj::io
