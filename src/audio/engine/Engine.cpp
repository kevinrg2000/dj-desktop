#include "Engine.h"
#include "ClipPreview.h"
#include "Crossfader.h"
#include "Latest.h"
#include "PhaseSync.h"
#include "PlayHistory.h"
#include "PluginSend.h"
#include "TempoFollow.h"
#include "TransportQueue.h"
#include "domain/Vinyl.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <optional>
#include <utility>

namespace dj::audio
{
namespace
{
static_assert(std::atomic<bool>::is_always_lock_free);
static_assert(std::atomic<float>::is_always_lock_free);
static_assert(std::atomic<CrossfaderCurve>::is_always_lock_free);
static_assert(std::atomic<unsigned>::is_always_lock_free);
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);

auto validRate(double rate) noexcept -> bool { return rate >= 1.0 && rate <= 768000.0; }

auto normalized(float value) noexcept -> bool { return value >= 0.0F && value <= 1.0F; }

using detail::Action;
using detail::Command;

struct Publication
{
    Snapshot data;
    detail::Progress progress;
};

struct PadControl
{
    std::uint64_t install{}, press{};
    bool assigned{};
    std::atomic<float> gain{1.F};

    auto pending(std::uint64_t sequence) const noexcept -> bool
    {
        return sequence < std::max(install, press);
    }
};

auto validPad(const std::unique_ptr<Track> &source) noexcept -> bool
{
    if (!source)
        return true;
    const auto rate = source->sampleRateHz;
    const auto finite = [](float value) { return std::isfinite(value); };
    return (rate == 44100 || rate == 48000) && !source->left.empty() &&
           source->left.size() <= 32 * static_cast<std::size_t>(rate) &&
           source->left.size() == source->right.size() &&
           std::ranges::all_of(source->left, finite) && std::ranges::all_of(source->right, finite);
}

struct Control
{
    // Only this producer can replace or reclaim PCM. Audio swaps its owner
    // with a command, never mutating the samples. Never export this observer.
    const Track *source{};
    bool playing{};
    bool loaded{};
    bool loadPending{};
    std::uint64_t lastCommand{};
    double duration{}, sourceRate{};
    Performance settings;
    std::array<PadControl, kSampleSlotCount> pads{};
};

auto validLoop(const Control &control, const Performance &settings) noexcept -> bool
{
    if (!settings.loop)
        return true;
    const auto start = settings.loopStart * control.sourceRate;
    const auto end = settings.loopEnd * control.sourceRate;
    return control.loaded && settings.loopStart >= 0. && settings.loopEnd <= control.duration &&
           std::ceil(start) < std::ceil(end) && std::round(start) < std::round(end);
}
} // namespace

struct Engine::Impl
{
    explicit Impl(PluginExchange *exchange) : plugins(exchange) {}
    detail::PluginSend plugins;
    detail::TransportQueue transport;
    detail::PhaseSync phase;
    detail::TempoFollow follow;
    std::array<Control, kDeckCount> controls{};
    std::array<std::atomic<float>, kDeckCount> levels{1.0F, 1.0F};
    std::atomic<float> crossfader{0.5F};
    std::atomic<CrossfaderCurve> curve{CrossfaderCurve::linear};
    detail::Latest<Publication> snapshots;
    detail::Latest<detail::Monitor> monitor;
    std::atomic<float> master{1.0F};
    std::atomic<bool> adaptive{};
    detail::OutputMix mix;
    detail::Peaks peaks;
    detail::MasterScope scope;
    detail::PlayHistory history;
    detail::Capture capture;
    detail::ClipPreview preview;
    MasterRecorder recorder;
    double rate{48000.0};

    std::array<detail::Voice, kDeckCount> voices{};
    detail::Crossfader cross;
    std::uint64_t clock{};
    detail::Progress progress;
    int fadeLength{1};
    bool connected{};

    auto acknowledged() noexcept -> const Publication &
    {
        const auto &latest = snapshots.read();
        transport.reclaim(latest.progress);
        return latest;
    }

    auto observe() noexcept -> Snapshot
    {
        const auto &latest = acknowledged();
        auto snapshot = latest.data;
        preview.reclaim();
        for (std::size_t i = 0; i < controls.size(); ++i)
        {
            auto &control = controls[i];
            auto &deck = snapshot.decks[i];
            deck.commandPending = latest.progress.sequence < control.lastCommand;
            if (deck.commandPending || control.settings.loop ||
                deck.stableSpeed != control.settings.speed || follow.targets(i) ||
                phase.awaiting(i, snapshot.phaseTicket))
                deck.stableSpeed = 0.;
            if (!snapshot.decks[i].commandPending)
            {
                const auto state = snapshot.decks[i].state;
                control.playing = state == State::playing;
                control.loaded = state != State::empty;
                control.loadPending = false;
            }
            snapshot.decks[i].playRequested = control.playing;
        }
        return snapshot;
    }

    auto accept(Control &control, const Command &command) const noexcept -> bool
    {
        if (command.action == Action::replace)
        {
            const auto live = command.load.replacePlaying;
            if (control.playing != live || (control.loadPending && command.track) ||
                (live && (!connected || !command.track || !command.load.generation ||
                          command.load.pausedFrame)))
                return false;

            control.playing = false;
            control.source = command.track.get();
            control.loaded = command.track != nullptr;
            control.sourceRate = command.track ? command.track->sampleRateHz : 0;
            control.duration =
                command.track ? static_cast<double>(command.track->left.size()) / control.sourceRate
                              : 0;
            control.settings.loop = false;
            control.loadPending = control.loadPending || control.loaded;
            return true;
        }
        if (!control.loaded || (command.action == Action::play && !connected))
            return false;
        if (command.action == Action::sample)
            return command.duration == 0 || (connected && command.seconds < control.duration);
        if (command.action == Action::play)
            control.playing = true;
        return true;
    }

    auto submit(Command command, const Performance *edit = nullptr) noexcept -> bool
    {
        observe();
        const auto index = static_cast<std::size_t>(command.deck);
        if (index >= controls.size() || transport.full())
            return false;
        if (!accept(controls[index], command))
            return false;

        if (command.action == Action::replace)
            capture.replacing(index);
        if (command.action != Action::sample && command.action != Action::installPad &&
            command.action != Action::playPad)
            follow.cancel();
        auto &control = controls[index];
        if (edit)
            control.settings = *edit;
        if (edit || command.action == Action::replace)
            control.lastCommand = transport.push(std::move(command),
                                                 detail::prepareParameters(control.settings, rate));
        else
            control.lastCommand = transport.push(std::move(command));
        flushIfStopped();
        return true;
    }

    auto submitBeat(Deck deck, detail::BeatEdit edit, Action action) noexcept -> bool
    {
        const auto index = static_cast<std::size_t>(deck);
        if (index >= kDeckCount || !edit.generation)
            return false;
        const auto view = observe().decks[index];
        const auto &control = controls[index];
        if (view.loadGeneration != edit.generation || control.loadPending)
            return false;
        if (control.settings.loop)
        {
            edit.beginFrame = control.settings.loopStart * control.sourceRate;
            edit.endFrame = std::min(control.settings.loopEnd * control.sourceRate,
                                     static_cast<double>(control.source->left.size()));
        }
        const auto bpm = edit.timing.bpm100;
        if (bpm < grid::kMinBpm100 || bpm > grid::kMaxBpm100 ||
            (action == Action::roll && (!connected || !view.playRequested || view.spinning ||
                                        !edit.fitsRoll(control.sourceRate))))
            return false;
        Command command{action, deck};
        command.beat = std::move(edit);
        return submit(std::move(command));
    }

    auto stop(Deck deck, std::optional<double> cue, bool jogging = false) noexcept -> bool
    {
        observe();
        const auto index = static_cast<std::size_t>(deck);
        if (index >= controls.size() || !controls[index].loaded)
            return false;
        auto &control = controls[index];
        control.playing = jogging && control.playing;
        // A coalesced pause can predate a pad release still awaiting the next block.
        follow.cancel();
        const auto sequence = transport.stop(index, cue, control.playing);
        control.lastCommand = std::max(control.lastCommand, sequence);
        flushIfStopped();
        return true;
    }

    auto target(Deck deck, double seconds) const noexcept -> double
    {
        const auto i = static_cast<std::size_t>(deck);
        if (i < controls.size() && controls[i].settings.loop)
        {
            const auto &p = controls[i].settings;
            return loopPosition(seconds, p.loopStart, p.loopEnd);
        }
        return std::max(0., seconds);
    }

    void beginBlock() noexcept
    {
        peaks = {};
        const auto &request = phase.pending();
        std::array<detail::Parameters, kDeckCount> parameters;
        progress = transport.consume(voices, parameters);
        history.begin(clock, rate, {voices[0].generation(), voices[1].generation()});
        follow.adjust(voices, parameters, connected, phase.needsAlignment(request));
        const auto position = crossfader.load(std::memory_order_relaxed);
        const bool adapt = adaptive.load(std::memory_order_relaxed);

        for (std::size_t i = 0; i < voices.size(); ++i)
        {
            voices[i].level.set(levels[i].load(std::memory_order_relaxed), fadeLength);
            for (unsigned slot = 0; slot < kSampleSlotCount; ++slot)
                voices[i].setPadLevel(slot,
                                      controls[i].pads[slot].gain.load(std::memory_order_relaxed));
            voices[i].gate(position == (i == 0 ? 1.F : 0.F));
            voices[i].set(parameters[i], adapt);
        }
        phase.consume(request, progress.sequence, voices, connected && !capture.busy());
        mix.set(master.load(std::memory_order_relaxed), monitor.read(), fadeLength);
        cross.set(position, curve.load(std::memory_order_relaxed), fadeLength);
    }

    auto mixFrame(detail::Voice::Frame &a, detail::Voice::Frame &b, int offset) noexcept
        -> detail::Stereo
    {
        const auto gains = cross.next();
        const auto levelA = voices[0].level.next(), levelB = voices[1].level.next();
        a = voices[0].next(levelA * gains.a);
        b = voices[1].next(levelB * gains.b);
        const auto volume = mix.master.next();
        if (history.listening())
        {
            const auto frame = clock + static_cast<std::uint64_t>(offset);
            history.count(Deck::a, frame, a.transport, volume);
            history.count(Deck::b, frame, b.transport, volume);
        }
        return detail::scaled(plugins.mix(a.master, b.master), volume);
    }

    // REC has copied the deck mix. Meter the entire public block exactly once,
    // including its dry remainder when a preview or its fade ends mid-block.
    void mixPreview(float *left, float *right, int frames, detail::Ramp gain) noexcept
    {
        for (int i = 0; i < frames; ++i)
        {
            const auto sample = preview.mixMaster({left[i], right[i]}, gain.next());
            peaks.measureMaster(sample);
            left[i] = detail::safeSample(sample.left);
            right[i] = detail::safeSample(sample.right);
            scope.capture(left[i], right[i]);
        }
    }

    void publish() noexcept
    {
        Snapshot snapshot{{voices[0].snapshot(), voices[1].snapshot()},
                          cross.target,
                          connected,
                          clock,
                          peaks.left,
                          peaks.right};
        snapshot.decks[0].peak = peaks.a;
        snapshot.decks[1].peak = peaks.b;
        snapshot.crossfaderCurve = cross.curve;
        snapshot.historySession = history.session();
        phase.report(snapshot);
        follow.report(snapshot);
        snapshots.publish({snapshot, progress});
    }

    void flushIfStopped() noexcept
    {
        if (!connected)
        {
            beginBlock();
            publish();
        }
    }
};

Engine::Engine() : Engine(nullptr) {}
Engine::Engine(PluginExchange *exchange) : impl(std::make_unique<Impl>(exchange)) {}
Engine::~Engine() = default;

auto Engine::prepare(double sampleRateHz) noexcept -> bool
{
    impl->connected = validRate(sampleRateHz);
    const auto rate = impl->connected ? sampleRateHz : 48000.0;
    impl->rate = rate;
    impl->follow.cancel();
    impl->scope.reset(rate);
    impl->preview.configure(rate);
    if (impl->connected)
    {
        try
        {
            for (auto &voice : impl->voices)
                voice.processor.prepare(rate);
        }
        catch (const std::bad_alloc &)
        {
            impl->connected = false;
        }
    }
    impl->plugins.configure(impl->connected ? rate : 0.);
    impl->recorder.configure(impl->connected ? rate : 0.0);
    impl->capture.configure(impl->connected ? rate : 0.0, impl->clock);
    for (std::size_t i = 0; i < kDeckCount; ++i)
        impl->transport.setParameters(i,
                                      detail::prepareParameters(impl->controls[i].settings, rate));
    impl->beginBlock();
    impl->fadeLength = detail::rampFrames(rate);
    for (auto &voice : impl->voices)
        voice.configure(rate, impl->fadeLength);
    impl->cross.set(impl->cross.target, impl->cross.curve, 0);
    impl->mix.set(impl->master.load(), impl->monitor.read(), 0);
    impl->publish();
    return impl->connected;
}

void Engine::disconnect() noexcept { prepare(0.0); }

auto Engine::load(Deck deck, std::unique_ptr<Track> track, LoadOptions options) noexcept -> bool
{
    if (!track || !validRate(track->sampleRateHz) || track->left.empty() ||
        track->left.size() > kMaxTrackFrames || track->left.size() != track->right.size())
        return false;
    for (float root : track->eqRoots)
        if (!std::isfinite(root) || root < .94406F || root > 1.F)
            return false;
    if (options.pausedFrame)
    {
        const auto i = static_cast<std::size_t>(deck);
        if (i >= kDeckCount || !options.generation || *options.pausedFrame > track->left.size())
            return false;
        const auto current = snapshot().decks[i];
        if (current.state != State::empty || current.commandPending || current.playRequested)
            return false;
    }
    Command command{Action::replace, deck, 0.0, std::move(track)};
    command.load = options;
    return impl->submit(std::move(command));
}

auto Engine::unload(Deck deck) noexcept -> bool { return impl->submit({Action::replace, deck}); }

auto Engine::copyPausedSlice(Deck deck, std::uint64_t generation, std::uint64_t frames) const
    -> std::unique_ptr<Track>
{
    const auto i = static_cast<std::size_t>(deck);
    if (i >= kDeckCount || !generation || !frames)
        return {};
    const auto state = snapshot().decks[i];
    if (state.loadGeneration != generation || state.commandPending || state.playRequested ||
        (state.state != State::paused && state.state != State::ready) ||
        std::ranges::any_of(state.sampleActive, [](bool active) { return active; }))
        return {};
    const auto position = state.positionSeconds * impl->controls[i].sourceRate;
    if (!std::isfinite(position) || position < 0. ||
        position > static_cast<double>(kMaxTrackFrames))
        return {};
    return copySourceSlice(deck, generation, static_cast<std::uint64_t>(std::llround(position)),
                           frames);
}

auto Engine::copySourceSlice(Deck deck, std::uint64_t generation, std::uint64_t start,
                             std::uint64_t frames) const -> std::unique_ptr<Track>
try
{
    const auto i = static_cast<std::size_t>(deck);
    if (i >= kDeckCount || !generation || !frames)
        return {};
    const auto state = snapshot().decks[i];
    const auto &control = impl->controls[i];
    if (state.loadGeneration != generation || control.loadPending || !control.loaded)
        return {};
    // Replacement and reclamation are both serialized on the control thread.
    const auto *source = control.source;
    if (!source || (source->sampleRateHz != 44100. && source->sampleRateHz != 48000.) ||
        frames > 32 * static_cast<std::uint64_t>(source->sampleRateHz) ||
        start >= source->left.size() || frames > source->left.size() - start)
        return {};
    const auto left = std::span(source->left).subspan(start, frames);
    const auto right = std::span(source->right).subspan(start, frames);
    const auto finite = [](float x) { return std::isfinite(x); };
    if (!std::ranges::all_of(left, finite) || !std::ranges::all_of(right, finite))
        return {};
    auto result = std::make_unique<Track>();
    result->sampleRateHz = source->sampleRateHz;
    result->left.assign(left.begin(), left.end());
    result->right.assign(right.begin(), right.end());
    return result;
}
catch (const std::bad_alloc &)
{
    return {};
}

auto Engine::play(Deck deck, float launchSpeed) noexcept -> bool
{
    if (!vinyl::validRate(launchSpeed))
        return false;
    Command command{Action::play, deck};
    command.launchSpeed = launchSpeed;
    return impl->submit(std::move(command));
}

auto Engine::setReverse(Deck deck, bool enabled) noexcept -> bool
{
    const auto i = static_cast<std::size_t>(deck);
    if (i >= kDeckCount || !impl->controls[i].loaded)
        return false;
    if (enabled && (!impl->connected || !impl->observe().decks[i].playRequested))
        return false;
    if (enabled)
    {
        impl->phase.cancel();
        impl->follow.cancel();
    }
    impl->controls[i].lastCommand = impl->transport.setReverse(i, enabled);
    impl->flushIfStopped();
    return true;
}

auto Engine::updateSpin(Deck deck, float velocity) noexcept -> bool
{
    const auto i = static_cast<std::size_t>(deck);
    if (i >= kDeckCount || !impl->controls[i].loaded || !vinyl::validRate(velocity) ||
        (velocity != 0.F && (!impl->connected || !impl->controls[i].playing)))
        return false;
    impl->controls[i].lastCommand = impl->transport.updateSpin(i, velocity);
    impl->flushIfStopped();
    return true;
}

auto Engine::pause(Deck deck) noexcept -> bool { return impl->stop(deck, std::nullopt); }

auto Engine::returnToCue(Deck deck, double seconds) noexcept -> bool
{
    return std::isfinite(seconds) && impl->stop(deck, impl->target(deck, seconds));
}

auto Engine::jog(Deck deck, double seconds) noexcept -> bool
{
    return std::isfinite(seconds) && impl->stop(deck, impl->target(deck, seconds), true);
}

auto Engine::seek(Deck deck, double seconds) noexcept -> bool
{
    if (!std::isfinite(seconds))
        return false;
    return impl->submit({Action::seek, deck, impl->target(deck, seconds)});
}

auto Engine::recallHotCue(Deck deck, std::uint64_t generation, double seconds,
                          std::optional<LoopBounds> loop) noexcept -> bool
{
    const auto index = static_cast<std::size_t>(deck);
    if (index >= kDeckCount || !generation || !std::isfinite(seconds) || seconds < 0.)
        return false;
    const auto current = impl->observe().decks[index];
    const auto &control = impl->controls[index];
    if (current.loadGeneration != generation || control.loadPending || !control.settings.loop ||
        seconds >= control.duration)
        return false;
    auto settings = control.settings;
    settings.loop = loop.has_value();
    Command command{loop ? Action::loopEntry : Action::seek, deck, seconds};
    if (loop)
    {
        if (loop->start != seconds || !std::isfinite(loop->end))
            return false;
        settings.loopStart = seconds;
        settings.loopEnd = command.loopEnd = loop->end;
        if (!validLoop(control, settings))
            return false;
    }
    return impl->submit(std::move(command), &settings);
}

auto Engine::beatJump(Deck deck, std::uint64_t generation, int beats,
                      const grid::BeatGrid &timing) noexcept -> bool
{
    if (beats < -8 || beats > 8 || !std::has_single_bit(static_cast<unsigned>(std::abs(beats))))
        return false;
    return impl->submitBeat(deck, {generation, beats, timing}, Action::beatJump);
}

auto Engine::startRoll(Deck deck, std::uint64_t generation, unsigned slot,
                       const grid::BeatGrid &timing, bool oneShot) noexcept -> bool
{
    if (impl->submitBeat(deck, {generation, 0, timing, slot, oneShot}, Action::roll))
        return true;
    const auto i = static_cast<std::size_t>(deck);
    if (i < kDeckCount && generation && !impl->controls[i].loadPending &&
        snapshot().decks[i].loadGeneration == generation)
        stopRoll(deck);
    return false;
}

auto Engine::stopRoll(Deck deck) noexcept -> bool
{
    const auto i = static_cast<std::size_t>(deck);
    if (i >= kDeckCount || !impl->controls[i].loaded)
        return false;
    impl->controls[i].lastCommand = impl->transport.releaseRoll(i);
    impl->flushIfStopped();
    return true;
}

auto Engine::returnToLoop(Deck deck) noexcept -> bool
{
    const auto i = static_cast<std::size_t>(deck);
    if (i >= kDeckCount || !impl->controls[i].settings.loop)
        return false;
    const auto &settings = impl->controls[i].settings;
    Command command{Action::loopEntry, deck, settings.loopStart};
    command.loopEnd = settings.loopEnd;
    return impl->submit(std::move(command));
}

auto Engine::setLevel(Deck deck, float value) noexcept -> bool
{
    const auto index = static_cast<std::size_t>(deck);
    if (index >= impl->levels.size() || !normalized(value))
        return false;
    impl->levels[index].store(value, std::memory_order_relaxed);
    impl->flushIfStopped();
    return true;
}

auto Engine::setCrossfader(float value) noexcept -> bool
{
    if (!normalized(value))
        return false;
    impl->crossfader.store(value, std::memory_order_relaxed);
    impl->flushIfStopped();
    return true;
}

auto Engine::setCrossfaderCurve(CrossfaderCurve curve) noexcept -> bool
{
    if (!detail::Crossfader::valid(curve))
        return false;
    impl->curve.store(curve, std::memory_order_relaxed);
    impl->flushIfStopped();
    return true;
}

void Engine::setHistorySession(std::uint64_t id) noexcept
{
    impl->history.request(id);
    impl->flushIfStopped();
}

auto Engine::popHistory(HistoryEvent &event) noexcept -> bool { return impl->history.pop(event); }
auto Engine::historyOverflowed() const noexcept -> bool { return impl->history.overflowed(); }

auto Engine::setPerformance(Deck deck, const Performance &settings) noexcept -> bool
{
    const auto index = static_cast<std::size_t>(deck);
    if (index >= impl->controls.size() || !detail::valid(settings))
        return false;
    auto &control = impl->controls[index];
    if (!validLoop(control, settings))
        return false;
    if (settings.loop)
        impl->follow.cancel();
    control.settings = settings;
    impl->transport.setParameters(index, detail::prepareParameters(settings, impl->rate));
    impl->flushIfStopped();
    return true;
}

auto Engine::triggerSample(Deck deck, unsigned slot, double start, double length,
                           bool repeat) noexcept -> bool
{
    const auto index = static_cast<std::size_t>(deck);
    if (index >= kDeckCount || slot >= kSampleSlotCount || !std::isfinite(start) ||
        !std::isfinite(length) || start < 0 || length < 0)
        return false;
    auto &control = impl->controls[index];
    if (length > 0 && impl->acknowledged().progress.sequence < control.pads[slot].install)
        return false;
    if (repeat && length == 0)
    {
        if (!control.loaded)
            return false;
        control.lastCommand = impl->transport.releaseSample(index, slot);
        impl->flushIfStopped();
        return true;
    }
    Command command{Action::sample, deck, start, {}, slot, length};
    command.repeat = repeat;
    if (!impl->submit(std::move(command)))
        return false;
    if (length > 0)
        control.pads[slot].press = control.lastCommand;
    return true;
}

auto Engine::installPad(Deck deck, unsigned slot, std::unique_ptr<Track> &source) noexcept -> bool
{
    const auto i = static_cast<std::size_t>(deck);
    if (i >= kDeckCount || slot >= kSampleSlotCount)
        return false;
    const auto &latest = impl->acknowledged();
    auto &pad = impl->controls[i].pads[slot];
    if (impl->transport.full() || pad.pending(latest.progress.sequence) ||
        latest.data.decks[i].sampleActive[slot] || !validPad(source))
        return false;
    pad.assigned = source != nullptr;
    pad.gain.store(1.F, std::memory_order_relaxed);
    pad.install = impl->transport.push({Action::installPad, deck, 0., std::move(source), slot});
    impl->flushIfStopped();
    return true;
}

auto Engine::installPadBank(Deck deck, std::array<std::unique_ptr<Track>, kSampleSlotCount> &tracks,
                            const std::array<unsigned, kSampleSlotCount> &levels) noexcept -> bool
{
    const auto i = static_cast<std::size_t>(deck);
    const auto &latest = impl->acknowledged();
    if (i >= kDeckCount || impl->transport.full(tracks.size()))
        return false;
    auto &pads = impl->controls[i].pads;
    for (std::size_t slot = 0; slot < pads.size(); ++slot)
    {
        if (pads[slot].pending(latest.progress.sequence) ||
            latest.data.decks[i].sampleActive[slot] || levels[slot] > 100 ||
            !validPad(tracks[slot]))
            return false;
    }
    for (std::size_t slot = 0; slot < pads.size(); ++slot)
    {
        pads[slot].assigned = tracks[slot] != nullptr;
        pads[slot].gain.store(static_cast<float>(levels[slot]) / 100.F, std::memory_order_relaxed);
    }
    const auto sequence = impl->transport.pushPadBank(deck, tracks);
    for (auto &pad : pads)
        pad.install = sequence;
    impl->flushIfStopped();
    return true;
}

auto Engine::padBankReady(Deck deck) const noexcept -> bool
{
    const auto i = static_cast<std::size_t>(deck);
    if (i >= kDeckCount)
        return false;
    const auto sequence = impl->acknowledged().progress.sequence;
    return std::ranges::all_of(impl->controls[i].pads,
                               [sequence](const auto &pad) { return pad.install <= sequence; });
}

auto Engine::setPadLevel(Deck deck, unsigned slot, unsigned percent) noexcept -> bool
{
    const auto i = static_cast<std::size_t>(deck);
    if (i >= kDeckCount || slot >= kSampleSlotCount || percent > 100)
        return false;
    auto &pad = impl->controls[i].pads[slot];
    if (!pad.assigned || impl->acknowledged().progress.sequence < pad.install)
        return false;
    pad.gain.store(static_cast<float>(percent) / 100.F, std::memory_order_relaxed);
    return true;
}

auto Engine::padPending(Deck deck, unsigned slot) const noexcept -> bool
{
    const auto i = static_cast<std::size_t>(deck);
    if (i >= kDeckCount || slot >= kSampleSlotCount)
        return false;
    const auto &pad = impl->controls[i].pads[slot];
    return pad.pending(impl->acknowledged().progress.sequence);
}

auto Engine::triggerPad(Deck deck, unsigned slot, bool down) noexcept -> bool
{
    const auto i = static_cast<std::size_t>(deck);
    if (i >= kDeckCount || slot >= kSampleSlotCount)
        return false;
    auto &control = impl->controls[i];
    auto &pad = control.pads[slot];
    if (!down)
    {
        control.lastCommand = impl->transport.releaseSample(i, slot);
        impl->flushIfStopped();
        return true;
    }
    if (!impl->connected || !pad.assigned || impl->acknowledged().progress.sequence < pad.install ||
        impl->transport.full())
        return false;
    pad.press = control.lastCommand = impl->transport.push({Action::playPad, deck, 0., {}, slot});
    return true;
}

auto Engine::syncPhase(Deck follower, const PhaseGrid &grid) noexcept -> std::uint64_t
{
    if (!impl->connected || impl->capture.busy())
        return 0;
    return impl->phase.request(follower, grid, impl->transport.sequence(), snapshot());
}

auto Engine::startFollow(Deck id, const std::optional<PhaseGrid> &grid) noexcept -> std::uint64_t
{
    if (impl->capture.busy())
        return 0;
    return impl->follow.start(id, snapshot(), grid);
}

void Engine::refreshFollow(std::uint64_t ticket, const std::optional<PhaseGrid> &grid) noexcept
{
    impl->follow.refresh(ticket, grid);
}

void Engine::cancelFollow() noexcept { impl->follow.cancel(); }

void Engine::cancelPhase() noexcept { impl->phase.cancel(); }

void Engine::setAdaptiveEq(bool enabled) noexcept
{
    impl->adaptive.store(enabled, std::memory_order_relaxed);
}
auto Engine::adaptiveEq() const noexcept -> bool
{
    return impl->adaptive.load(std::memory_order_relaxed);
}

auto Engine::setMaster(float gain) noexcept -> bool
{
    if (!normalized(gain))
        return false;
    impl->master.store(gain, std::memory_order_relaxed);
    return true;
}

auto Engine::setMonitor(bool a, bool b, float mix, float volume) noexcept -> bool
{
    if (!normalized(mix) || !normalized(volume))
        return false;
    impl->monitor.publish({a, b, mix, volume});
    return true;
}

auto Engine::previewClip(std::unique_ptr<Track> track, bool loop, bool replaceAtWrap,
                         PreviewRoute route) noexcept -> bool
{
    return impl->connected && impl->preview.start(std::move(track), loop, replaceAtWrap, route);
}
void Engine::stopClipPreview() noexcept { impl->preview.stop(); }
void Engine::invalidateClipPreview() noexcept { impl->preview.invalidate(); }
auto Engine::clipPreviewEpoch() const noexcept -> std::uint64_t { return impl->preview.epoch(); }
auto Engine::clipPreviewActive() const noexcept -> bool { return impl->preview.active(); }
auto Engine::clipPreviewSeconds() const noexcept -> double { return impl->preview.seconds(); }

auto Engine::snapshot() const noexcept -> Snapshot { return impl->observe(); }

auto Engine::captureStatus() const noexcept -> CaptureStatus
{
    return impl->capture.status(snapshot().clockFrames);
}

auto Engine::armCapture(CaptureSource source, std::uint64_t anchor, int bpm100, int bars) noexcept
    -> bool
{
    return impl->capture.arm({source, anchor, bpm100, bars}, snapshot());
}

auto Engine::armGridCapture(const GridCapture &request) noexcept -> bool
{
    return impl->capture.armGrid(request, snapshot());
}

void Engine::cancelCapture() noexcept { impl->capture.cancel(); }

auto Engine::takeCapture() noexcept -> std::unique_ptr<Track> { return impl->capture.take(); }

auto Engine::recorder() noexcept -> MasterRecorder & { return impl->recorder; }

auto Engine::readScope(std::span<ScopePoint> destination) noexcept -> std::size_t
{
    return impl->scope.read(destination);
}

void Engine::render(float *left, float *right, int frames, float *cueLeft, float *cueRight) noexcept
{
    if (frames <= 0)
        return;

    if (!impl->connected || !left || !right)
    {
        impl->plugins.invalidate();
        impl->recorder.interrupt();
        impl->capture.interrupt();
        impl->preview.begin(false, false);
        impl->preview.publish();
        if (impl->connected)
        {
            impl->beginBlock();
            for (auto &voice : impl->voices)
            {
                voice.stopRoll();
                voice.stopStoredPads();
            }
            impl->publish();
        }
        for (auto *channel : {left, right, cueLeft, cueRight})
            if (channel)
                std::fill_n(channel, frames, 0.0F);
        return;
    }

    const bool recording = impl->recorder.beginBlock();
    impl->beginBlock();
    auto &capture = impl->capture;
    const bool stereoCue = cueLeft && cueRight && cueLeft != cueRight && cueLeft != left &&
                           cueLeft != right && cueRight != left && cueRight != right;
    impl->preview.begin(true, stereoCue);
    const auto previewGain = impl->mix.master;
    const auto publicPreview = impl->preview.feedsMaster();
    const bool armed = capture.begin(impl->clock, frames);
    auto &a = impl->voices[0];
    auto &b = impl->voices[1];
    impl->plugins.begin(a.generation(), b.generation());
    if (armed && capture.followsDeck())
        capture.validate(a.snapshot(), b.snapshot());
    for (int i = 0; i < frames; ++i)
    {
        if (armed && i == capture.checkFrame())
            capture.validate(a.snapshot(), b.snapshot());
        detail::Voice::Frame frameA, frameB;
        const auto sample = impl->mixFrame(frameA, frameB, i);
        const auto first = frameA.output, second = frameB.output;
        impl->peaks.measure(first, second, publicPreview ? detail::Stereo{} : sample);
        const auto cue = impl->mix.cue(first, second, sample, impl->preview.cue());
        if (cueLeft)
            cueLeft[i] = cueRight ? detail::safeSample(cue.left) : 0;
        if (cueRight)
            cueRight[i] = cueLeft ? detail::safeSample(cue.right) : 0;
        left[i] = detail::safeSample(sample.left);
        right[i] = detail::safeSample(sample.right);
        if (!publicPreview)
            impl->scope.capture(left[i], right[i]);
        if (armed)
            capture.write(i, first, second, {left[i], right[i]});
    }
    if (armed && frames == capture.checkFrame())
        capture.validate(a.snapshot(), b.snapshot());
    if (recording)
        impl->recorder.commitBlock(impl->clock, left, right, frames);
    if (publicPreview)
        impl->mixPreview(left, right, frames, previewGain);
    impl->preview.publish();
    impl->clock += static_cast<std::uint64_t>(frames);
    impl->publish();
    if (armed)
        capture.finish();
}
} // namespace dj::audio
