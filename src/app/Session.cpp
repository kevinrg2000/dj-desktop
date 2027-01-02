#include "Session.h"
#if JUCE_MAC
#include "PluginProcess.h"
#endif
#include "EffectMemories.h"
#include "OutputPreferences.h"
#include "PlayingReplacement.h"
#include "SessionText.h"
#include "Text.h"
#include "audio/devices/StereoOutput.h"
#include "domain/Arrangement.h"
#include "infrastructure/DeckLoader.h"
#include "infrastructure/TrackMemory.h"
#include <algorithm>
#include <cmath>
#include <optional>

namespace dj::app
{
using audio::Deck;

struct Session::Impl
{
    Impl(std::unique_ptr<juce::AudioIODeviceType> backend, const juce::File &file)
        : output(engine, std::move(backend)), preferences(file), effects(file)
    {
        engine.setAdaptiveEq(preferences.adaptiveEq());
        engine.setCrossfaderCurve(preferences.curve());
        rejected = preferences.restore(output);
        rejectedAt = juce::Time::getMillisecondCounter();
    }

#if JUCE_MAC
    PluginProcess plugins;
    audio::Engine engine{plugins.exchange()};
#else
    audio::Engine engine;
#endif
    std::array<io::DeckLoader, 2> loaders;
    std::array<TrackInfo, 2> tracks;
    audio::StereoOutput output;
    std::optional<audio::Deck> capturingGrid;
    OutputPreferences preferences;
    EffectMemories effects;
    DeckLayout layout{preferences.deckLayout()};
    DeckColours colours{preferences.deckColours()};
    WaveOptions waveOptions{preferences.waveOptions()};
    struct Pending
    {
        juce::File file;
        std::optional<std::uint64_t> frame{};
        double rate{};
        std::uint64_t frames{};
        std::shared_ptr<const library::Track> source{};
        std::uint64_t discardGeneration{};
    };
    std::array<std::optional<Pending>, 2> replacing{};
    std::array<detail::PlayingReplacement, 2> live;
    std::array<bool, 2> samplePending{};
    std::array<std::uint64_t, 2> activity{};
    std::uint64_t generation{};
    bool automaticGain{true};
    bool preferFile{preferences.preferFileAnalysis()};
    juce::String rejected;
    juce::uint32 rejectedAt{};

    auto samplerBusy(std::size_t i, const audio::DeckSnapshot &deck) const -> bool
    {
        if (deck.commandPending)
        {
            const auto id = static_cast<Deck>(i);
            for (unsigned slot = 0; slot < audio::kSampleSlotCount; ++slot)
                if (engine.padPending(id, slot))
                    return true;
            if (std::ranges::any_of(engine.snapshot().decks[i].sampleActive,
                                    [](bool on) { return on; }))
                return true;
        }
        return (deck.commandPending && samplePending[i]) ||
               std::ranges::any_of(deck.sampleActive, [](bool active) { return active; });
    }

    void acknowledge(bool accepted)
    {
        if (accepted)
            return;
        rejected =
            tr("No se pudo aplicar la orden. Comprueba el estado del deck y vuelve a intentarlo.");
        rejectedAt = juce::Time::getMillisecondCounter();
    }

    void requestDecode(std::size_t i, const juce::File &file,
                       std::optional<library::Track> expected)
    {
        const auto path = file.getFullPathName().toStdString();
        loaders[i].request(std::u8string(path.begin(), path.end()), std::move(expected),
                           automaticGain, preferFile);
    }

    auto start(std::size_t i, Pending request, std::optional<library::Track> expected = {})
        -> std::uint64_t
    {
        samplePending[i] = false;
        tracks[i] = {request.file.getFileName(), tr("Cargando audio"), {}, true, {}, ++generation};
        tracks[i].automaticGain = automaticGain;
        requestDecode(i, request.file, std::move(expected));
        replacing[i] = std::move(request);
        return generation;
    }

    void finish(std::size_t i, io::DecodeResult result)
    {
        auto &info = tracks[i];
        info.loading = false;
        info.error = detail::trackError(result.error);
        info.detail.clear();
        if (!result.track)
            return;
        auto &request = *replacing[i];
        if (request.frame && (!result.source || request.rate != result.track->sampleRateHz ||
                              *request.frame > result.track->left.size()))
        {
            info.error = detail::trackError(io::ReadError::changed);
            return;
        }
        request.rate = result.track->sampleRateHz;
        request.frames = result.track->left.size();
        info.detail = detail::trackDetail(result, info.automaticGain);
        request.source = std::move(result.source);
        info.channels = result.channels;
        if (engine.load(static_cast<Deck>(i), std::move(result.track),
                        {info.generation, request.frame}))
            info.waveform = std::move(result.waveform);
        else
            info.error = tr("No se cargó la pista. Vuelve a seleccionarla.");
    }

    auto liveOrigin(std::size_t i, const audio::Snapshot &snapshot) const
        -> detail::PlayingReplacement::Origin
    {
        return {snapshot.decks[i].loadGeneration, activity[i], engine.captureStatus().epoch};
    }

    auto eligibleLive(std::size_t i, const audio::Snapshot &snapshot, bool held) const -> bool
    {
        const auto &deck = snapshot.decks[i];
        return snapshot.connected && !held && !replacing[i] && !deck.commandPending &&
               deck.state == audio::State::playing && deck.playRequested &&
               deck.loadGeneration != 0 && deck.loadGeneration == tracks[i].generation &&
               !samplerBusy(i, deck);
    }

    void prepareLive(std::size_t i, const audio::Snapshot &snapshot, bool held)
    {
        auto &pending = live[i];
        if (!pending.preparing())
            return;
        if (!eligibleLive(i, snapshot, held) || !pending.matches(liveOrigin(i, snapshot)))
            return pending.cancel(loaders[i]);
        if (auto decoded = loaders[i].take())
            pending.submit(engine, static_cast<Deck>(i), std::move(*decoded));
    }

    void confirm(std::size_t i, const audio::DeckSnapshot &deck)
    {
        if (!deck.commandPending)
            samplePending[i] = false;
        if (live[i].confirm(deck, tracks[i]))
            ++activity[i];
        auto &info = tracks[i];
        if (!replacing[i] || deck.commandPending || info.loading || replacing[i]->discardGeneration)
            return;
        const auto request = std::move(*replacing[i]);
        replacing[i].reset();
        if (!info.generation || info.error.isNotEmpty())
            return;
        const bool positioned =
            !request.frame || (deck.state == audio::State::paused && !deck.playRequested &&
                               std::abs(deck.positionSeconds * request.rate -
                                        static_cast<double>(*request.frame)) <= 1);
        if (deck.loadGeneration != info.generation || !positioned)
        {
            info.error = tr("No se confirmó la carga. Revisa el deck.");
            info.waveform.reset();
            return;
        }
        info.file = request.file;
        info.sampleRate = request.rate;
        info.frames = request.frames;
        info.source = request.source;
    }
};

Session::Session() : Session(audio::StereoOutput::nativeBackend(), OutputPreferences::location()) {}
Session::Session(std::unique_ptr<juce::AudioIODeviceType> backend, juce::File preferences)
    : impl(std::make_unique<Impl>(std::move(backend), preferences)),
      memoryFile(preferences == juce::File{} ? juce::File{}
                                             : preferences.getSiblingFile("marks.sqlite3")),
      shelf(impl->engine, preferences), masterRun(impl->engine)
{
}
auto Session::rememberOutput(const audio::OutputSettings &choice) -> juce::String
{
    impl->rejected.clear();
    return impl->preferences.save(impl->output, choice);
}

auto Session::startFollow(Deck id, const std::optional<audio::PhaseGrid> &grid) -> std::uint64_t
{
    return impl->engine.startFollow(id, grid);
}
void Session::refreshFollow(std::uint64_t ticket, const std::optional<audio::PhaseGrid> &grid)
{
    impl->engine.refreshFollow(ticket, grid);
}
void Session::cancelFollow() { impl->engine.cancelFollow(); }

void Session::cancelPhase() { impl->engine.cancelPhase(); }

auto Session::syncPhase(Deck id, const audio::PhaseGrid &grid) -> std::uint64_t
{
    return impl->engine.syncPhase(id, grid);
}
auto Session::waveOptions() const -> WaveOptions { return impl->waveOptions; }

void Session::setWaveOptions(WaveOptions next)
{
    if (impl->waveOptions == next)
        return;
    impl->waveOptions = next;
    if (!impl->preferences.saveWaveOptions(next))
    {
        impl->rejected =
            tr("Ondas ajustadas solo en esta sesión. Revisa el espacio y los permisos.");
        impl->rejectedAt = juce::Time::getMillisecondCounter();
    }
}

auto Session::deckLayout() const -> DeckLayout { return impl->layout; }

void Session::setDeckLayout(DeckLayout layout)
{
    impl->layout = layout;
    if (!impl->preferences.saveDeckLayout(layout))
    {
        impl->rejected =
            tr("Vista aplicada solo en esta sesión. Revisa el espacio y los permisos.");
        impl->rejectedAt = juce::Time::getMillisecondCounter();
    }
}

auto Session::deckColours() const -> DeckColours { return impl->colours; }

auto Session::setDeckColours(DeckColours colours) -> bool
{
    if (!impl->preferences.saveDeckColours(colours))
    {
        impl->rejected = tr(
            "No se pudieron guardar los colores. Elige dos colores distintos y revisa el espacio "
            "y los permisos.");
        impl->rejectedAt = juce::Time::getMillisecondCounter();
        return false;
    }
    impl->colours = colours;
    return true;
}

auto Session::adaptiveEq() const -> bool { return impl->engine.adaptiveEq(); }

void Session::setAdaptiveEq(bool enabled)
{
    impl->engine.setAdaptiveEq(enabled);
    if (!impl->preferences.saveEq(enabled))
    {
        impl->rejected = tr("EQ aplicada. No se pudo guardar el modo. Revisa espacio y permisos.");
        impl->rejectedAt = juce::Time::getMillisecondCounter();
    }
}

Session::~Session()
{
    masterRun.stop();
    impl->output.close();
    masterRun.finishAfterDisconnect();
}

#if JUCE_MAC
auto Session::openPlugins(const juce::String &argument, unsigned percent) -> bool
{
    const auto executable = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
    const auto host = executable.getSiblingFile("dj_fx_host");
    auto *link = impl->plugins.exchange();
    if (!link || impl->plugins.running() || !link->rate.load() || percent > 100 ||
        !host.existsAsFile())
        return false;
    link->percent.store(percent);
    return impl->plugins.open(host.getFullPathName().toStdString(), argument.toStdString());
}
#endif

auto Session::effectMemories() noexcept -> EffectMemories & { return impl->effects; }

auto Session::poll() -> ViewState
{
    impl->output.poll();
    masterRun.poll();
    impl->effects.poll();
#if JUCE_MAC
    if (!impl->plugins.poll())
    {
        impl->rejected = tr("El proceso de efectos terminó. Se conserva la señal directa.");
        impl->rejectedAt = juce::Time::getMillisecondCounter();
    }
#endif
    if (shelf.busy())
    {
        shelf.poll();
        if (!shelf.busy() && shelf.error().isNotEmpty())
        {
            impl->rejected = shelf.error();
            impl->rejectedAt = juce::Time::getMillisecondCounter();
        }
    }
    // Wait for a preceding unload before taking a decoded replacement. The
    // engine permits only one incoming PCM allocation at a time per deck.
    const auto before = impl->engine.snapshot();
    for (const auto deck : {Deck::a, Deck::b})
    {
        const auto i = static_cast<std::size_t>(deck);
        if (impl->live[i].active())
        {
            impl->prepareLive(i, before, platterHeld[i]);
            continue;
        }
        if (!impl->replacing[i] || before.decks[i].commandPending)
            continue;
        auto &discard = impl->replacing[i]->discardGeneration;
        if (discard)
        {
            if (discard != before.decks[i].loadGeneration || impl->engine.unload(deck))
                discard = 0;
        }
        else if (auto result = impl->loaders[i].take())
            impl->finish(i, std::move(*result));
    }
    if (juce::Time::getMillisecondCounter() - impl->rejectedAt > 3500U)
        impl->rejected.clear();
    const auto warning = impl->output.error().isNotEmpty() ? impl->output.error() : impl->rejected;
    const auto snapshot = impl->engine.snapshot();
    for (std::size_t i = 0; i < impl->tracks.size(); ++i)
        impl->confirm(i, snapshot.decks[i]);
    return detail::sessionView(impl->output, snapshot, impl->tracks,
                               {impl->replacing[0].has_value(), impl->replacing[1].has_value()},
                               warning);
}

auto Session::load(Deck deck, const juce::File &file, std::optional<library::Track> expected)
    -> std::uint64_t
{
    const auto i = static_cast<std::size_t>(deck);
    if (i >= impl->tracks.size() || platterHeld[i] || file == juce::File{} ||
        impl->live[i].active())
        return 0;
    const auto current = impl->engine.snapshot().decks[i];
    if (impl->samplerBusy(i, current))
    {
        impl->rejected = tr("Espera a que termine el sampler antes de cambiar de pista.");
        impl->rejectedAt = juce::Time::getMillisecondCounter();
        return 0;
    }
    Impl::Pending request{file};
    if (!impl->engine.unload(deck))
    {
        // If the queue is full, wait for the incoming restoration to be
        // acknowledged and discard it before taking the new decode.
        if (!impl->replacing[i] || !impl->replacing[i]->frame || current.playRequested ||
            current.state == audio::State::playing)
        {
            impl->acknowledge(false);
            return 0;
        }
        request.discardGeneration = impl->tracks[i].generation;
    }
    ++impl->activity[i];
    return impl->start(i, std::move(request), std::move(expected));
}

auto Session::canReplacePlaying(Deck deck) const -> bool
{
    const auto i = static_cast<std::size_t>(deck);
    return i < impl->tracks.size() && !impl->live[i].active() &&
           impl->eligibleLive(i, impl->engine.snapshot(), platterHeld[i]);
}

auto Session::replacePlaying(Deck deck, const juce::File &file,
                             std::optional<library::Track> expected) -> std::uint64_t
{
    const auto i = static_cast<std::size_t>(deck);
    if (i >= impl->tracks.size() || file == juce::File{} || impl->live[i].active())
        return 0;
    const auto snapshot = impl->engine.snapshot();
    if (!impl->eligibleLive(i, snapshot, platterHeld[i]))
        return 0;
    TrackInfo next;
    next.file = file;
    next.name = file.getFileName();
    next.automaticGain = impl->automaticGain;
    next.generation = ++impl->generation;
    impl->live[i].begin(std::move(next), impl->liveOrigin(i, snapshot));
    impl->requestDecode(i, file, std::move(expected));
    return impl->generation;
}

auto Session::replacementReceipt(Deck deck) const -> ReplacementReceipt
{
    const auto i = static_cast<std::size_t>(deck);
    return i < impl->live.size() ? impl->live[i].receipt() : ReplacementReceipt{};
}

auto Session::preferFileAnalysis() const -> bool { return impl->preferFile; }

auto Session::setPreferFileAnalysis(bool enabled) -> bool
{
    if (!impl->preferences.saveAnalysisSource(enabled))
        return false;
    impl->preferFile = enabled;
    return true;
}

void Session::setAutomaticGain(bool enabled) { impl->automaticGain = enabled; }
auto Session::automaticGain() const -> bool { return impl->automaticGain; }
auto Session::loadGeneration(Deck deck) const -> std::uint64_t
{
    const auto i = static_cast<std::size_t>(deck);
    return i < impl->tracks.size() ? impl->tracks[i].generation : 0;
}
auto Session::activity(Deck deck) const -> std::uint64_t
{
    const auto i = static_cast<std::size_t>(deck);
    return i < impl->activity.size() ? impl->activity[i] : 0;
}

auto Session::browserLoadBlock(Deck deck) const -> BrowserLoadBlock
{
    const auto i = static_cast<std::size_t>(deck);
    if (i >= impl->tracks.size())
        return BrowserLoadBlock::invalidDeck;
    if (platterHeld[i])
        return BrowserLoadBlock::platterHeld;
    const auto state = impl->engine.snapshot().decks[i];
    if (impl->samplerBusy(i, state))
        return BrowserLoadBlock::sampleActive;
    const auto &pending = impl->replacing[i];
    if (impl->live[i].active() || (pending ? !pending->frame.has_value() : state.commandPending))
        return BrowserLoadBlock::pending;
    return state.state == audio::State::playing || state.playRequested ? BrowserLoadBlock::playing
                                                                       : BrowserLoadBlock::none;
}

auto Session::canLoadFromBrowser(Deck deck) const -> bool
{
    return browserLoadBlock(deck) == BrowserLoadBlock::none;
}

auto Session::canRestore(Deck deck) const -> bool
{
    const auto i = static_cast<std::size_t>(deck);
    if (i >= impl->tracks.size() || impl->replacing[i])
        return false;
    const auto state = impl->engine.snapshot().decks[i];
    return state.state == audio::State::empty && !state.commandPending && !state.playRequested &&
           !impl->samplerBusy(i, state);
}

auto Session::canSave(Deck deck) const -> bool
{
    const auto i = static_cast<std::size_t>(deck);
    if (i >= impl->tracks.size() || impl->replacing[i])
        return false;
    const auto &info = impl->tracks[i];
    const auto state = impl->engine.snapshot().decks[i];
    return info.source && info.error.isEmpty() && info.generation == state.loadGeneration &&
           !state.commandPending && state.state != audio::State::empty &&
           std::isfinite(state.positionSeconds) && state.positionSeconds >= 0 &&
           state.positionSeconds <= state.durationSeconds;
}

auto Session::restore(Deck deck, const juce::File &file, std::uint64_t frame, double sampleRate,
                      const library::Track &expected) -> std::uint64_t
{
    if (!canRestore(deck) || file == juce::File{} || expected.identity.empty() ||
        (sampleRate != 44100 && sampleRate != 48000) || frame > audio::kMaxTrackFrames)
        return 0;
    return impl->start(static_cast<std::size_t>(deck), {file, frame, sampleRate}, expected);
}

auto Session::loadMix(Deck deck, RenderedMix mix, juce::String displayName) -> std::uint64_t
{
    if (!canRestore(deck) || !mix.valid() || displayName.isEmpty())
        return 0;
    const auto rate = mix.track->sampleRateHz;
    const auto frames = mix.track->left.size();
    const auto i = static_cast<std::size_t>(deck);
    const auto detail = tr("Compases · ") + frequencyText(rate) + tr(" · Estéreo");
    if (!impl->engine.load(deck, std::move(mix.track), {impl->generation + 1, 0}))
        return 0;
    impl->replacing[i] = Impl::Pending{{}, 0, rate, frames};
    impl->tracks[i] = {std::move(displayName), detail, {}, false, std::move(mix.waveform),
                       ++impl->generation,     2};
    return impl->generation;
}

auto Session::sliceLength(Deck deck, int steps, int bpm100) const -> SliceLength
{
    const auto info = takeSource(deck);
    return info ? info->length(info->cursor, steps, bpm100) : SliceLength{};
}

auto Session::TakeSource::length(std::uint64_t start, int steps, int bpm100) const -> SliceLength
{
    if (!waveform || !clips::validSteps(steps, true))
        return {};
    const auto rate = waveform->sampleRate();
    const auto frames = clips::framesAt(steps, static_cast<int>(rate), bpm100);
    if (!frames)
        return {};
    const auto total = waveform->frameCount();
    return {static_cast<double>(frames) / rate, start < total && frames <= total - start};
}

auto Session::takeSource(Deck deck) const -> std::optional<TakeSource>
{
    const auto i = static_cast<std::size_t>(deck);
    if (i >= audio::kDeckCount || impl->replacing[i] || impl->live[i].active())
        return {};
    const auto &t = impl->tracks[i];
    const auto state = snapshot().decks[i];
    if (t.loading || t.error.isNotEmpty() || !t.waveform || !t.generation ||
        state.loadGeneration != t.generation || state.state == audio::State::empty ||
        (t.source && t.source->status == library::Status::protectedContent) ||
        (t.sampleRate != 44100. && t.sampleRate != 48000.) || !t.frames ||
        t.waveform->frameCount() != t.frames || t.waveform->sampleRate() != t.sampleRate)
        return {};
    const auto position = state.positionSeconds * t.sampleRate;
    if (!std::isfinite(position) || position < 0. || position > static_cast<double>(t.frames) + .5)
        return {};
    return TakeSource{t.waveform, t.generation,
                      std::min(t.frames, static_cast<std::uint64_t>(std::llround(position)))};
}

auto Session::copySourceSlice(Deck deck, std::uint64_t generation, std::uint64_t start,
                              std::uint64_t frames) const -> std::unique_ptr<audio::Track>
{
    const auto source = takeSource(deck);
    if (!source || source->generation != generation)
        return {};
    return impl->engine.copySourceSlice(deck, generation, start, frames);
}

auto Session::copyPausedSlice(Deck deck, std::uint64_t generation, int ticks, int bpm100)
    -> std::unique_ptr<audio::Track>
{
    if (!canEject(deck) || !clips::validSteps(ticks, true))
        return {};
    const auto &track = impl->tracks[static_cast<std::size_t>(deck)];
    if (track.generation != generation || !track.waveform || track.error.isNotEmpty() ||
        (track.source && track.source->status == library::Status::protectedContent) ||
        (track.sampleRate != 44100. && track.sampleRate != 48000.))
        return {};
    const auto count = clips::framesAt(ticks, static_cast<int>(track.sampleRate), bpm100);
    return impl->engine.copyPausedSlice(deck, generation, count);
}

auto Session::canEject(Deck deck) const -> bool
{
    const auto i = static_cast<std::size_t>(deck);
    if (i >= impl->tracks.size() || platterHeld[i] || impl->replacing[i] || impl->live[i].active())
        return false;
    const auto state = snapshot().decks[i];
    return state.state != audio::State::empty && state.state != audio::State::playing &&
           !state.playRequested && !state.commandPending && !impl->samplerBusy(i, state) &&
           state.loadGeneration != 0 && state.loadGeneration == impl->tracks[i].generation;
}

auto Session::eject(Deck deck) -> bool
{
    if (!canEject(deck) || !impl->engine.unload(deck))
        return false;
    const auto i = static_cast<std::size_t>(deck);
    ++impl->activity[i];
    impl->tracks[i] = {};
    if (snapshot().decks[i].commandPending)
        impl->replacing[i] = Impl::Pending{};
    return true;
}

void Session::cancel(Deck deck)
{
    const auto i = static_cast<std::size_t>(deck);
    if (i >= impl->tracks.size())
        return;
    ++impl->activity[i];
    impl->live[i].cancel(impl->loaders[i]);
    if (!impl->replacing[i] || !impl->tracks[i].generation)
        return;
    // A full ring can delay disposal. Hide the cancelled generation now,
    // then discard only that generation when the engine acknowledges it.
    impl->loaders[i].cancel();
    if (const auto discard = impl->replacing[i]->discardGeneration)
        impl->replacing[i] = Impl::Pending{.discardGeneration = discard};
    else if (!impl->tracks[i].loading && !impl->engine.unload(deck))
        impl->replacing[i]->discardGeneration = impl->tracks[i].generation;
    else if (impl->engine.snapshot().decks[i].commandPending)
        impl->replacing[i] = Impl::Pending{};
    else
        impl->replacing[i].reset();
    impl->tracks[i] = {};
}

auto Session::noteDeckEdit(Deck deck) -> bool
{
    const auto i = static_cast<std::size_t>(deck);
    if (i >= impl->tracks.size())
        return false;
    if (impl->replacing[i] && impl->replacing[i]->frame)
    {
        cancel(deck);
        return true;
    }
    ++impl->activity[i];
    impl->live[i].cancel(impl->loaders[i]);
    return false;
}

auto Session::manualTransport(Deck deck) -> bool
{
    const auto i = static_cast<std::size_t>(deck);
    return i < impl->tracks.size() && !noteDeckEdit(deck) && !impl->replacing[i] &&
           !impl->live[i].active();
}

void Session::play(Deck deck, float launchSpeed)
{
    if (manualTransport(deck))
        impl->acknowledge(impl->engine.play(deck, launchSpeed));
}
auto Session::reverse(Deck deck, bool enabled) -> bool
{
    return (!enabled || manualTransport(deck)) && impl->engine.setReverse(deck, enabled);
}
void Session::followSpin(Deck deck, float velocity)
{
    impl->acknowledge(impl->engine.updateSpin(deck, velocity));
}
void Session::cancelSpin(Deck deck) { impl->acknowledge(impl->engine.cancelSpin(deck)); }
void Session::pause(Deck deck)
{
    const auto i = static_cast<std::size_t>(deck);
    if (!manualTransport(deck))
        return;
    const auto state = impl->engine.snapshot().decks[i];
    // A short Cue press can enqueue Play and Pause before one audio block.
    if (state.state == audio::State::playing || state.commandPending)
        impl->acknowledge(impl->engine.pause(deck));
}
void Session::returnToCue(Deck deck, double seconds)
{
    if (manualTransport(deck))
        impl->acknowledge(impl->engine.returnToCue(deck, seconds));
}
void Session::jog(Deck deck, double seconds)
{
    if (manualTransport(deck))
        impl->acknowledge(impl->engine.jog(deck, seconds));
}
void Session::seek(Deck deck, double seconds)
{
    if (manualTransport(deck))
        impl->acknowledge(impl->engine.seek(deck, seconds));
}
auto Session::startRoll(Deck deck, std::uint64_t generation, unsigned slot,
                        const grid::BeatGrid &timing, bool oneShot) -> bool
{
    if (!generation || generation != loadGeneration(deck) || !manualTransport(deck))
        return false;
    return impl->engine.startRoll(deck, generation, slot, timing, oneShot);
}

auto Session::stopRoll(Deck deck) -> bool
{
    // Release must also reach the audio thread during a pending replacement.
    return impl->engine.stopRoll(deck);
}

auto Session::recallHotCue(Deck deck, std::uint64_t generation, double seconds,
                           std::optional<audio::LoopBounds> loop) -> bool
{
    if (!generation || generation != loadGeneration(deck) || !manualTransport(deck))
        return false;
    const auto accepted = impl->engine.recallHotCue(deck, generation, seconds, loop);
    impl->acknowledge(accepted);
    return accepted;
}

auto Session::beatJump(Deck deck, std::uint64_t generation, int beats, const grid::BeatGrid &timing)
    -> bool
{
    if (!generation || generation != loadGeneration(deck) || !manualTransport(deck))
        return false;
    const auto accepted = impl->engine.beatJump(deck, generation, beats, timing);
    impl->acknowledge(accepted);
    return accepted;
}
void Session::returnToLoop(Deck deck)
{
    if (manualTransport(deck))
        impl->acknowledge(impl->engine.returnToLoop(deck));
}
void Session::setLevel(Deck deck, float level)
{
    impl->acknowledge(impl->engine.setLevel(deck, level));
}
void Session::setHistorySession(std::uint64_t id) { impl->engine.setHistorySession(id); }
auto Session::historyOverflowed() const -> bool { return impl->engine.historyOverflowed(); }
auto Session::popHistory(audio::HistoryEvent &event) -> bool
{
    return impl->engine.popHistory(event);
}

void Session::setCrossfaderCurve(audio::CrossfaderCurve curve)
{
    if (!impl->engine.setCrossfaderCurve(curve))
        return impl->acknowledge(false);
    if (!impl->preferences.saveCurve(curve))
    {
        impl->rejected = tr("Curva aplicada solo en esta sesión.");
        impl->rejectedAt = juce::Time::getMillisecondCounter();
    }
}
void Session::setCrossfader(float level) { impl->acknowledge(impl->engine.setCrossfader(level)); }

auto Session::performance(Deck deck, const audio::Performance &settings) -> bool
{
    const auto ok = impl->engine.setPerformance(deck, settings);
    impl->acknowledge(ok);
    return ok;
}
auto Session::snapshot() const -> audio::Snapshot { return impl->engine.snapshot(); }
auto Session::captureStatus() const -> audio::CaptureStatus { return impl->engine.captureStatus(); }
auto Session::armCapture(audio::CaptureSource source, std::uint64_t anchor, int bpm100, int bars)
    -> bool
{
    return impl->engine.armCapture(source, anchor, bpm100, bars);
}
auto Session::armGridCapture(const audio::GridCapture &request) -> bool
{
    if (!impl->engine.armGridCapture(request))
        return false;
    impl->capturingGrid = request.source == audio::CaptureSource::a ? Deck::a : Deck::b;
    return true;
}
void Session::invalidateCaptureGrid(Deck deck)
{
    if (impl->capturingGrid == deck)
        cancelCapture();
}
void Session::cancelCapture() { impl->engine.cancelCapture(); }
auto Session::takeCapture() -> std::unique_ptr<audio::Track>
{
    auto take = impl->engine.takeCapture();
    if (impl->engine.captureStatus().state == audio::CaptureState::idle)
        impl->capturingGrid.reset();
    return take;
}

auto Session::readScope(std::span<audio::ScopePoint> destination) noexcept -> std::size_t
{
    return impl->engine.readScope(destination);
}
void Session::sample(Deck id, unsigned slot, double start, double length, bool repeat)
{
    const auto i = static_cast<std::size_t>(id);
    if (i >= impl->tracks.size() || ((!repeat || length != 0.) && !manualTransport(id)))
        return;
    if (repeat && length == 0 && shelf.state(id, slot).name.isNotEmpty())
    {
        shelf.play(id, slot, false);
        return;
    }
    const bool accepted = impl->engine.triggerSample(id, slot, start, length, repeat);
    if (accepted && length > 0)
        impl->samplePending[i] = true;
    impl->acknowledge(accepted);
}
auto Session::previewClip(std::unique_ptr<audio::Track> track, bool loop, bool replaceAtWrap,
                          audio::PreviewRoute route) -> bool
{
    return clipPreviewAvailable(route) &&
           impl->engine.previewClip(std::move(track), loop, replaceAtWrap, route);
}
void Session::stopClipPreview() { impl->engine.stopClipPreview(); }
auto Session::clipPreviewEpoch() const -> std::uint64_t { return impl->engine.clipPreviewEpoch(); }
auto Session::clipPreviewRoute(audio::PreviewRoute route) const -> juce::String
{
    const auto destination = impl->output.settings();
    if (route == audio::PreviewRoute::master)
        return destination.name + " " + channelPair(destination.firstChannel);
    return destination.monitor
               ? destination.name + " 3–4"
               : destination.headphones + " " + channelPair(destination.headphoneFirstChannel);
}
auto Session::clipPreviewAvailable(audio::PreviewRoute route) const -> bool
{
    return impl->engine.snapshot().connected &&
           (route == audio::PreviewRoute::master ||
            (route == audio::PreviewRoute::headphones && impl->output.settings().hasMonitor()));
}
auto Session::clipPreviewActive() const -> bool { return impl->engine.clipPreviewActive(); }
auto Session::clipPreviewSeconds() const -> double { return impl->engine.clipPreviewSeconds(); }

void Session::monitor(bool a, bool b, float mix, float volume)
{
    impl->acknowledge(impl->engine.setMonitor(a, b, mix, volume));
}
void Session::master(float value) { impl->acknowledge(impl->engine.setMaster(value)); }

auto Session::output() -> audio::StereoOutput & { return impl->output; }
} // namespace dj::app
