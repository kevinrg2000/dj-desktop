#include "DeckLoader.h"
#include "AnalysisChoice.h"
#include "FileTags.h"
#include "MediaInfo.h"
#include "NativeReader.h"
#include "features/waveform/TrackPreparation.h"
#include <algorithm>
#include <cmath>
#include <new>
#include <utility>
namespace dj::io
{
namespace
{
auto stamp(const std::filesystem::path &path) -> library::Track
{
    try
    {
        const auto bytes = path.u8string();
        auto result = library::inspect(std::string(bytes.begin(), bytes.end()), false);
        if (result.status != library::Status::available)
            result.identity.clear();
        return result;
    }
    catch (const std::filesystem::filesystem_error &)
    {
        return {};
    }
}

auto compatibleAnalysis(const std::optional<library::Track> &expected, const audio::Track &track)
    -> const library::Analysis *
{
    if (!expected || !expected->analysis || expected->analysisVersion < 1 ||
        expected->analysisVersion > library::kAnalysisVersion)
        return nullptr;
    const auto &analysis = *expected->analysis;
    return analysis.rate == track.sampleRateHz &&
                   analysis.frames == static_cast<std::int64_t>(track.left.size())
               ? &analysis
               : nullptr;
}

auto validEq(const std::array<double, 3> &db) -> bool
{
    return std::ranges::all_of(db, [](double value) { return value >= -2. && value <= 0.; });
}

// Two detectors can anchor different cycles of the same grid. Allow one
// onset-envelope interval of phase error where their estimates overlap.
void fillGridGaps(library::Analysis &cached, const library::Analysis &measured)
{
    if ((!measured.pulseFrame && !measured.firstBeatFrame) ||
        (cached.firstBeatFrame && cached.pulseFrame))
        return;

    constexpr auto kBeatsPerBar = 4;
    const auto beatFrames = 6000. * cached.rate / cached.bpm100;
    const auto tolerance = cached.rate * .01;
    const auto aligned = [tolerance](auto a, auto b, double period)
    {
        return !a || !b ||
               std::abs(std::remainder(static_cast<double>(*a) - static_cast<double>(*b),
                                       period)) <= tolerance;
    };
    const auto cachedPhase = cached.pulseFrame ? cached.pulseFrame : cached.firstBeatFrame;
    if (!aligned(measured.pulseFrame, measured.firstBeatFrame, beatFrames) ||
        !aligned(cachedPhase, measured.pulseFrame, beatFrames) ||
        !aligned(cachedPhase, measured.firstBeatFrame, beatFrames) ||
        !aligned(cached.firstBeatFrame, measured.firstBeatFrame, kBeatsPerBar * beatFrames))
        return;
    if (!cached.pulseFrame)
        cached.pulseFrame = measured.pulseFrame;
    if (!cached.firstBeatFrame)
        cached.firstBeatFrame = measured.firstBeatFrame;
}

} // namespace

auto mergeAnalysis(const library::Track &track, const library::Analysis &measured)
    -> library::Analysis
{
    if (measured.sources || !track.analysis || track.analysis->sources ||
        track.analysis->frames != measured.frames || track.analysis->rate != measured.rate)
        return measured;
    // Versions 1–2 need the tempo-estimator upgrade. Version 3 onward keeps
    // its known tempo and key while allowing compatible phase to be filled in.
    const bool upgradingTempo = track.analysisVersion < 3 || track.damagedGrid;
    auto data = *track.analysis;
    if (measured.key >= 0 && (upgradingTempo || data.key < 0))
        data.key = measured.key;
    // The detected tempo and both positions come from the same measurement.
    // A manual grid remains independent of the automatic estimate.
    if (measured.bpm100 && (upgradingTempo || (!data.bpm100 && !track.grid)))
    {
        data.bpm100 = measured.bpm100;
        data.beatFrames = measured.beatFrames;
        data.pulseFrame = measured.pulseFrame;
        data.firstBeatFrame = measured.firstBeatFrame;
    }
    else if (data.bpm100 && data.bpm100 == measured.bpm100)
    {
        if (!measured.beatFrames.empty() || !data.beatFrames.empty())
        {
            // A local clock and its anchors travel together. Never reinterpret
            // the first sample of a varying tempo as the origin of a fixed grid.
            if (!track.grid && !data.firstBeatFrame &&
                (!data.pulseFrame || data.beatFrames == measured.beatFrames))
            {
                data.beatFrames = measured.beatFrames;
                data.pulseFrame = measured.pulseFrame;
                data.firstBeatFrame = measured.firstBeatFrame;
            }
        }
        else if (track.analysisVersion >= library::kFirstGapOnlyAnalysisVersion)
        {
            if (!track.grid)
                fillGridGaps(data, measured);
        }
        else
        {
            if (!data.pulseFrame &&
                (!data.firstBeatFrame || data.firstBeatFrame == measured.firstBeatFrame))
                data.pulseFrame = measured.pulseFrame;
            if (!data.firstBeatFrame &&
                (!data.pulseFrame || data.pulseFrame == measured.pulseFrame))
                data.firstBeatFrame = measured.firstBeatFrame;
        }
    }
    if (track.analysisVersion < library::kEqAnalysisVersion || !data.eqDb || !validEq(*data.eqDb))
        data.eqDb = measured.eqDb;
    if (!data.energy)
        data.energy = measured.energy;
    return data;
}

auto prepareFile(const std::filesystem::path &path, const std::optional<library::Track> &expected,
                 const Cancelled &cancelled, bool automaticGain, bool preferFile) -> DecodeResult
{
    try
    {
        const auto before = stamp(path);
        if (expected && !library::sameSource(*expected, before))
            return {ReadError::changed};
        if (expected && expected->status == library::Status::protectedContent)
            return {ReadError::protectedContent};
        auto output = readTrack(path, cancelled);
        if (!output.track || cancelled())
            return output;
        std::optional<library::Analysis> analysis;
        auto tags = readFileTags(path);
        if (cancelled())
            return {ReadError::cancelled};
        try
        {
            auto &track = *output.track;
            const auto *previous = compatibleAnalysis(expected, track);
            const bool changedMode =
                previous && previous->sources && previous->sources->preferFile != preferFile;
            if (changedMode)
                previous = nullptr;
            if (previous && library::currentAnalysis(*expected))
                analysis = *previous;
            output.waveform = wave::analyze(track.left, track.right, track.sampleRateHz, cancelled,
                                            0., analysis ? &*analysis : nullptr);
            if (analysis && output.waveform && !analysis->energy)
                analysis->energy = output.waveform->rhythmicEnergy();
            if (!analysis && output.waveform)
            {
                analysis = wave::prepareTrack(track, *output.waveform, cancelled);
                if (analysis && previous)
                {
                    if (expected->analysisVersion >= 3)
                        analysis = mergeAnalysis(*expected, *analysis);
                    analysis->gainDb = previous->gainDb;
                    analysis->peak = previous->peak;
                    analysis->rms = previous->rms;
                }
            }
            if (analysis)
            {
                validateFileTags(tags, *analysis);
                if (!analysis->sources)
                    applyFileTags(*analysis, tags, preferFile);
                if (output.waveform)
                {
                    // analyze builds a mutable waveform. This loader has the only reference
                    // until it publishes the merged analysis and waveform together.
                    const auto wave = std::const_pointer_cast<wave::Waveform>(output.waveform);
                    wave->bpm = analysis->bpm100 / 100.;
                    wave->beatFrames = analysis->beatFrames;
                    wave->pulseFrame = analysis->pulseFrame;
                    wave->firstBeatFrame = analysis->firstBeatFrame;
                }
            }
        }
        catch (const std::bad_alloc &)
        {
            // A display allocation failure must not prevent playback.
            output.waveform.reset();
        }
        if (cancelled())
            return {ReadError::cancelled};
        auto after = stamp(path);
        if (library::sameSource(before, after))
        {
            if (automaticGain && analysis &&
                !wave::applyGain(*output.track, analysis->gainDb, cancelled))
                return {cancelled() ? ReadError::cancelled : ReadError::damaged};
            if (analysis && analysis->eqDb)
            {
                const auto &db = *analysis->eqDb;
                if (validEq(db))
                    std::ranges::transform(
                        db, output.track->eqRoots.begin(), [](double value)
                        { return static_cast<float>(std::pow(10., value / 80.)); });
                else
                    analysis->eqDb.reset();
            }
            after.rate = output.track->sampleRateHz;
            if (analysis && analysis->sources && analysis->sources->cueCount)
                after.fileTags = std::make_shared<const library::FileAnalysis>(std::move(tags));
            after.analysis = std::move(analysis);
            if (after.analysis)
                after.analysisVersion = library::kAnalysisVersion;
            output.source = std::make_shared<const library::Track>(std::move(after));
        }
        else if (expected || (!before.identity.empty() && !after.identity.empty()))
            return {ReadError::changed};
        // Temporary files without a reliable identity remain playable.
        return output;
    }
    catch (const std::bad_alloc &)
    {
        return {ReadError::outOfMemory};
    }
}
DeckLoader::DeckLoader(std::function<void()> ready)
    : onReady(std::move(ready)), worker([this] { run(); })
{
}
DeckLoader::~DeckLoader()
{
    {
        std::lock_guard lock(mutex);
        stopping = true;
        ++generation;
    }
    changed.notify_one();
    worker.join();
}
void DeckLoader::request(std::filesystem::path path, std::optional<library::Track> expected,
                         bool automaticGain, bool preferFile)
{
    {
        std::lock_guard lock(mutex);
        ++generation;
        pending = Request{std::move(path), std::move(expected), automaticGain, preferFile};
        result.reset();
    }
    changed.notify_one();
}
void DeckLoader::cancel()
{
    std::lock_guard lock(mutex);
    ++generation;
    pending.reset();
    result.reset();
}
auto DeckLoader::take() -> std::optional<DecodeResult>
{
    std::lock_guard lock(mutex);
    return std::exchange(result, std::nullopt);
}
void DeckLoader::run()
{
    for (;;)
    {
        std::unique_lock lock(mutex);
        changed.wait(lock, [this] { return stopping || pending.has_value(); });
        if (stopping)
            return;
        const auto id = generation.load();
        const auto request = std::move(*pending);
        pending.reset();
        lock.unlock();
        const auto cancelled = [this, id] { return generation.load() != id; };
        auto output = prepareFile(request.path, request.expected, cancelled, request.automaticGain,
                                  request.preferFile);
        lock.lock();
        if (generation.load() == id)
        {
            result = std::move(output);
            lock.unlock();
            if (onReady)
                onReady();
        }
    }
}
} // namespace dj::io
