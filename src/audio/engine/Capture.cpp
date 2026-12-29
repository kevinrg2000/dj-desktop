#include "Capture.h"
#include "Engine.h"
#include "domain/Arrangement.h"

#include <cmath>
#include <limits>

namespace dj::audio::detail
{
namespace
{
auto active(const DeckSnapshot &deck) noexcept -> bool
{
    return deck.state == State::playing ||
           std::ranges::any_of(deck.sampleActive, [](bool playing) { return playing; });
}

auto available(CaptureSource source, const DeckSnapshot &a, const DeckSnapshot &b) noexcept -> bool
{
    if (source == CaptureSource::a)
        return !a.commandPending && active(a);
    if (source == CaptureSource::b)
        return !b.commandPending && active(b);
    return source == CaptureSource::master && !a.commandPending && !b.commandPending &&
           (active(a) || active(b));
}

auto window(CaptureRequest request, std::uint64_t clock, int rate) noexcept -> CaptureRange
{
    const auto [source, anchor, bpm, bars] = request;
    if (anchor > clock || bpm < 6000 || bpm > 20000 ||
        (bars != 1 && bars != 2 && bars != 4 && bars != 8))
        return {};
    constexpr auto kMax = std::numeric_limits<std::uint64_t>::max();
    const auto tempo = static_cast<std::uint64_t>(bpm);
    const auto numerator = static_cast<std::uint64_t>(rate) * 1500 * clips::kBar;
    if (clock - anchor > (kMax - tempo) / tempo)
        return {};
    // First rounded bar strictly after clock, including half-frame ties.
    const auto bar = ((clock - anchor) * tempo + (tempo - 1) / 2) / numerator + 1;
    if (bar > static_cast<std::uint64_t>(std::numeric_limits<int>::max() / clips::kBar - bars))
        return {};
    const auto tick = static_cast<int>(bar) * clips::kBar;
    const auto first = clips::framesAt(tick, rate, bpm);
    const auto last = clips::framesAt(tick + bars * clips::kBar, rate, bpm);
    if (last <= first || last - first > 32ULL * 48000 || anchor > kMax - last)
        return {};
    return {anchor + first, anchor + last};
}

auto crossedAfter(double target, double cursor, double step) noexcept -> std::uint64_t
{
    // Round to a crossing only when the difference is source-frame roundoff.
    // A genuinely fractional crossing belongs to the next output frame.
    const auto distance = target - cursor;
    const auto nearest = std::round(distance / step);
    const auto tolerance = 4. * std::numeric_limits<double>::epsilon() * target;
    const auto offset =
        std::abs(distance - nearest * step) <= tolerance ? nearest : std::ceil(distance / step);
    return static_cast<std::uint64_t>(offset);
}

auto gridWindow(const GridCapture &request, const DeckSnapshot &deck, double rate,
                std::uint64_t clock) noexcept -> CaptureRange
{
    const bool settled = deck.state == State::playing && !deck.commandPending &&
                         deck.stableSpeed >= .4 && deck.stableSpeed <= 2. &&
                         deck.sourceRate >= 1. && deck.sourceRate <= 768000.;
    if (!settled || !request.generation || request.generation != deck.loadGeneration ||
        request.revision != deck.transportRevision)
        return {};
    const auto frames = std::round(deck.durationSeconds * deck.sourceRate);
    const bool inRange = deck.sourceFrame >= 0. && request.startFrame > deck.sourceFrame &&
                         request.endFrame > request.startFrame && request.endFrame <= frames &&
                         frames <= kMaxTrackFrames;
    if (!inRange)
        return {};

    // Use Voice's exact order of multiplication, including fractional pitch.
    const auto step = deck.sourceRate / rate * deck.stableSpeed;
    const auto first = crossedAfter(request.startFrame, deck.sourceFrame, step);
    const auto last = crossedAfter(request.endFrame, deck.sourceFrame, step);
    if (!first || last <= first ||
        last - first > clips::kMaxCaptureSeconds * static_cast<std::uint64_t>(rate) ||
        clock > std::numeric_limits<std::uint64_t>::max() - last)
        return {};
    return {clock + first, clock + last};
}
} // namespace

void Capture::configure(double newRate, std::uint64_t clock) noexcept
{
    // The device has quiesced render, including any outstanding cancellation.
    ++epoch;
    rate = newRate;
    routeStart = clock;
    interrupt();
}

void Capture::interrupt() noexcept
{
    const auto current = phase.load();
    if (current == Phase::armed || current == Phase::stopping)
        phase.store(Phase::cancelled);
}

auto Capture::arm(CaptureRequest request, const Snapshot &snapshot) noexcept -> bool
{
    const auto &[a, b] = snapshot.decks;
    if (phase.load() != Phase::idle || (rate != 44100 && rate != 48000) ||
        request.anchor < routeStart || !available(request.source, a, b))
        return false;
    const auto range = window(request, snapshot.clockFrames, static_cast<int>(rate));
    return reserve(request.source, snapshot, range, {});
}

auto Capture::armGrid(const GridCapture &request, const Snapshot &snapshot) noexcept -> bool
{
    if (phase.load() != Phase::idle || !snapshot.connected || request.epoch != epoch ||
        (rate != 44100 && rate != 48000) ||
        (request.source != CaptureSource::a && request.source != CaptureSource::b))
        return false;
    const auto &deck = snapshot.decks[static_cast<std::size_t>(request.source)];
    const auto range = gridWindow(request, deck, rate, snapshot.clockFrames);
    return reserve(request.source, snapshot, range, request.revision);
}

auto Capture::reserve(CaptureSource input, const Snapshot &snapshot, CaptureRange range,
                      std::optional<std::uint64_t> transport) noexcept -> bool
{
    const auto &[a, b] = snapshot.decks;
    if (!range.end)
        return false;
    try
    {
        auto pcm = std::make_unique<Track>();
        pcm->sampleRateHz = rate;
        pcm->left.resize(range.end - range.start);
        pcm->right.resize(range.end - range.start);
        buffer = std::move(pcm);
    }
    catch (const std::bad_alloc &)
    {
        return false;
    }
    start = range.start;
    end = range.end;
    source = input;
    revision = transport;
    generationA = a.loadGeneration;
    generationB = b.loadGeneration;
    written = 0;
    left = buffer->left;
    right = buffer->right;
    phase.store(Phase::armed, std::memory_order_release);
    return true;
}

auto Capture::status(std::uint64_t clock) const noexcept -> CaptureStatus
{
    CaptureStatus status{CaptureState::idle, rate, clock, start, end, epoch};
    switch (phase.load(std::memory_order_acquire))
    {
    case Phase::idle:
        break;
    case Phase::armed:
    case Phase::stopping:
        status.state = clock < start ? CaptureState::waiting : CaptureState::recording;
        break;
    case Phase::complete:
        status.state = CaptureState::complete;
        status.clock = std::max(clock, end);
        break;
    case Phase::cancelled:
        status.state = CaptureState::cancelled;
        break;
    case Phase::failed:
        status.state = CaptureState::failed;
        break;
    }
    return status;
}

void Capture::cancel() noexcept
{
    auto expected = Phase::armed;
    phase.compare_exchange_strong(expected, Phase::stopping);
}

void Capture::replacing(std::size_t deck) noexcept
{
    if (source == CaptureSource::master || static_cast<std::size_t>(source) == deck)
        cancel();
}

auto Capture::take() noexcept -> std::unique_ptr<Track>
{
    const auto current = phase.load(std::memory_order_acquire);
    if (current != Phase::complete && current != Phase::cancelled && current != Phase::failed)
        return {};
    if (current != Phase::complete)
        buffer.reset();
    left = right = {};
    start = end = 0;
    phase.store(Phase::idle, std::memory_order_release);
    return std::move(buffer);
}

auto Capture::begin(std::uint64_t clock, int frames) noexcept -> bool
{
    const auto current = phase.load(std::memory_order_acquire);
    if (current == Phase::stopping)
        phase.store(Phase::cancelled, std::memory_order_release);
    if (current != Phase::armed)
        return false;
    // Never publish a truncated take if a late arm missed its first frame.
    valid = clock == start + written || (written == 0 && clock < start);
    const auto length = static_cast<std::uint64_t>(frames);
    first = clock < start ? static_cast<int>(std::min(length, start - clock)) : 0;
    last = valid ? static_cast<int>(std::min(length, end - clock)) - 1 : -1;
    check = valid && end - clock > length ? frames : last;
    offset = written;
    return true;
}

void Capture::validate(const DeckSnapshot &a, const DeckSnapshot &b) noexcept
{
    if (revision)
    {
        // Validate both after command application and before the last required
        // sample. A pad may continue ringing beyond the deck's actual EOF.
        const auto &deck = source == CaptureSource::a ? a : b;
        const auto generation = source == CaptureSource::a ? generationA : generationB;
        valid = valid && deck.state == State::playing && deck.stableSpeed > 0. &&
                deck.transportRevision == *revision && deck.loadGeneration == generation;
        return;
    }
    valid = valid && available(source, a, b) &&
            (source == CaptureSource::b || a.loadGeneration == generationA) &&
            (source == CaptureSource::a || b.loadGeneration == generationB);
}

void Capture::finish() noexcept
{
    if (last >= first)
        written += static_cast<std::uint64_t>(last - first + 1);
    if (valid && written < end - start)
    {
        if (phase.load(std::memory_order_acquire) == Phase::stopping)
            phase.store(Phase::cancelled, std::memory_order_release);
        return;
    }
    auto expected = Phase::armed;
    if (!phase.compare_exchange_strong(expected, valid ? Phase::complete : Phase::failed))
        phase.store(Phase::cancelled, std::memory_order_release);
}
} // namespace dj::audio::detail
