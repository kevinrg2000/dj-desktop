#include "SilentCabin.h"
#include "infrastructure/MediaInfo.h"
#include "infrastructure/catalog/Catalog.h"
#include "ui/Cabin.h"
#include "ui/WaveDisplay.h"
#include "ui/WaveDrawing.h"
#include "ui/WaveOverview.h"
#include <fstream>

namespace
{
using namespace dj;
using namespace dj::fixture;
using audio::Deck;
struct Fixture
{
    std::unique_ptr<audio::test::TestBackend> backend =
        std::make_unique<audio::test::TestBackend>();
    const audio::test::Hardware &hw = backend->hw;
    app::Session session{std::move(backend)};
    app::LiveControls live{session};
    library::Library library;
    double now{};
    app::GridStudio grid{session, live, library, [this] { return now; }};
    explicit Fixture(const std::filesystem::path &path) : library(session, path) {}
    void wait(const auto &predicate, const char *name)
    {
        waitFor(
            &hw, session,
            [&](const auto &v)
            {
                live.update(v);
                library.update(v);
                grid.update(v);
                return predicate();
            },
            name);
    }
};

void synchronousEdits(Fixture &f, const juce::File &a)
{
    auto &g = f.grid;
    check(f.session.load(Deck::a, a) && f.session.load(Deck::b, a), "same source in both decks");
    f.wait([&] { return g.current().catalogued && g.edit(Deck::b).catalogued; },
           "match both decks");
    check(!g.current().draft.firstFrame && !g.current().draft.bpm100,
          "no arbitrary origin or tempo");
    g.setBpm(2999);
    g.setBpm(30001);
    check(!g.current().dirty, "reject tempo boundaries");
    for (int i = 0; i < 4; ++i)
    {
        g.tap();
        f.now += 500;
    }
    check(g.current().draft.bpm100 == 12000 && f.live.decks[0].tempo == 0,
          "Tap only affects preview");
    g.seek(44100);
    g.mark();
    check(!g.current().draft.firstFrame, "reject pending seek");
    f.wait([&] { return g.current().position == 44100; }, "seek confirmed");
    g.mark();
    g.nudge(-10);
    check(g.current().draft.firstFrame == 43659, "nudge in source frames");
    g.nudge(10);
    g.setBpm(12345);
    g.select(Deck::b);
    g.setBpm(8500);
    g.mark();
    g.nudge(-10);
    check(g.current().draft.firstFrame == 0, "no negative anchor");
    g.select(Deck::a);
    g.apply();
    check(g.current().saving, "catalog write submitted");
    for (int i = 0; i < 20; ++i)
    {
        library::Query query;
        query.text = std::to_string(i);
        f.library.search(query);
    }
    f.wait([&] { return !g.current().saving && !f.library.searching; }, "ack survives search");
    const grid::BeatGrid expected{12345, 44100};
    check(!g.current().dirty && g.current().applied == expected &&
              f.live.decks[0].tempo == 123.45 && f.live.decks[1].tempo == 123.45,
          "both decks use saved tempo");
    check(g.current().position == 44100 && !f.session.snapshot().decks[0].playRequested,
          "preview and apply preserve transport");
    g.select(Deck::b);
    check(g.current().dirty && g.current().draft == grid::BeatGrid{8500, 0},
          "second deck draft survives a save on A");
    g.discard();
    check(g.current().draft == expected, "discard reveals the latest saved version");
    f.library.save(true, false);
    f.wait([&] { return f.library.sources.saved[0].has_value(); }, "save paused position");
}

void restored(Fixture &f, const juce::File &temporary)
{
    auto &g = f.grid;
    f.wait([&] { return f.library.canRestore[0]; }, "saved deck available after restart");
    f.library.restore(true, false);
    f.wait([&] { return g.current().corrected && g.current().position == 44100; }, "restore grid");
    check(f.session.snapshot().decks[0].state == audio::State::paused &&
              g.current().applied == grid::BeatGrid{12345, 44100},
          "restored deck stays paused");
    g.clearMark();
    check(!g.current().draft.firstFrame && g.current().draft.bpm100 == 12345, "clear keeps tempo");
    g.reset();
    check(g.current().dirty && f.live.decks[0].tempo == 123.45, "reset previews original");
    g.apply();
    f.wait([&] { return !g.current().saving; }, "reset persisted");
    check(!g.current().corrected && !g.current().applied.bpm100 && f.live.decks[0].tempo == 0,
          "saved correction removed");
    g.setBpm(9700);
    g.mark();
    g.apply();
    check(f.session.load(Deck::a, temporary) != 0, "load replacement while writing");
    g.setBpm(8800);
    f.wait([&] { return g.current().available && g.current().rate == 48000; },
           "replacement confirmed");
    check(!g.current().dirty && !g.current().catalogued && !g.current().applied.bpm100,
          "old ack ignored");
    g.setBpm(13000);
    g.mark();
    g.apply();
    check(g.current().corrected && f.live.decks[0].tempo == 130, "apply in memory");
    const auto generation = g.current().generation;
    check(f.session.load(Deck::a, temporary) != 0, "reload temporary file");
    f.wait([&] { return g.current().available && g.current().generation != generation; },
           "temporary replacement");
    check(!g.current().corrected && !g.current().dirty && f.live.decks[0].tempo == 0,
          "temporary edits expire on reload");
}

void missing(Fixture &f, const juce::File &file)
{
    auto &g = f.grid;
    check(f.session.load(Deck::a, file) != 0, "load for source check");
    f.wait([&] { return g.current().catalogued && g.current().corrected; }, "resolve saved grid");
    auto other = file.getSiblingFile("moved.wav");
    check(file.moveFileTo(other), "temporarily disconnect silent fixture");
    g.setBpm(9999);
    g.apply();
    f.wait([&] { return !g.current().saving; }, "missing file rejected");
    check(g.current().dirty && g.current().applied.bpm100 == 9700 &&
              g.current().draft.bpm100 == 9999 && g.current().notice.isNotEmpty(),
          "retry retains draft");
    check(other.moveFileTo(file), "restore fixture");
    g.apply();
    f.wait([&] { return !g.current().saving; }, "retry completed");
    check(!g.current().dirty && g.current().applied.bpm100 == 9999, "retry succeeds");
}

void temporaryToLibrary(const std::filesystem::path &path, const juce::File &file)
{
    Fixture f(path);
    auto &g = f.grid;
    check(f.session.load(Deck::a, file) && f.session.load(Deck::b, file), "same temporary file");
    f.wait([&] { return g.current().available && g.edit(Deck::b).available && f.library.ready; },
           "temporary grids ready");
    g.select(Deck::b);
    g.setBpm(10550);
    g.mark();
    g.nudge(10);
    g.apply();
    g.select(Deck::a);
    g.setBpm(12765);
    g.mark();
    g.apply();
    f.session.play(Deck::a);
    f.wait([&] { return g.current().position > 0; }, "play silence");
    f.library.add({file});
    f.wait([&] { return g.current().catalogued && !f.library.importing; }, "index while playing");
    check(g.current().temporary && g.current().applied == grid::BeatGrid{12765, 0} &&
              !f.library.match(0)->grid && f.live.decks[0].tempo == 127.65,
          "indexing preserves live tempo without saving the temporary correction");
    g.apply();
    f.wait([&] { return !g.current().saving; }, "save promoted correction");
    check(!g.current().temporary && f.library.match(0)->grid == g.current().applied &&
              f.session.snapshot().decks[0].state == audio::State::playing,
          "explicit save leaves playback active");
    g.select(Deck::b);
    const grid::BeatGrid localB{10550, 480};
    check(g.current().temporary && g.current().draft == localB && g.current().applied == localB &&
              f.live.decks[1].tempo == 105.5,
          "second temporary edit survives the first save");
    g.apply();
    f.wait([&] { return !g.current().saving; }, "explicit save on second deck");
    check(!g.current().temporary && f.library.match(1)->grid == localB,
          "second deck can explicitly save its own correction");
}

void brokenLibrary(const std::filesystem::path &path, const juce::File &file)
{
    std::ofstream(path) << "synthetic corrupt library";
    Fixture f(path);
    auto &g = f.grid;
    f.wait([&] { return f.library.notice.isNotEmpty() && !f.library.ready; }, "library error");
    check(f.session.load(Deck::a, file) != 0, "temporary file without a database");
    f.wait([&] { return g.current().available; }, "fallback available");
    g.setBpm(10001);
    g.mark();
    g.apply();
    check(!g.current().catalogued && g.current().applied == grid::BeatGrid{10001, 0},
          "folder edits remain in memory");
}

// Numerical impulses feed only the offline analyzer. The simulated decks receive silence.
auto analysisFixture(int rate, int offsetMs, bool accented) -> app::RenderedMix
{
    const auto frames = static_cast<std::size_t>(rate) * 30;
    std::vector<float> impulses(frames);
    const auto offset = static_cast<std::size_t>(offsetMs * rate / 1000);
    const auto interval = static_cast<std::size_t>(rate * 3 / 5);
    for (std::size_t beat = 0, frame = offset; frame < frames; ++beat, frame += interval)
        impulses[frame] = accented && beat % 4 == 0 ? 1.F : .2F;
    const auto wave = wave::analyze(impulses, impulses, rate, [] { return false; }, 100.);
    auto silence = std::make_unique<audio::Track>();
    silence->sampleRateHz = rate;
    silence->left.resize(frames);
    silence->right.resize(frames);
    return {std::move(silence), wave};
}

void estimatedGrid()
{
    Fixture f(":memory:");
    auto &g = f.grid;
    const auto a = f.session.loadMix(Deck::a, analysisFixture(44100, 170, true), "A");
    const auto b = f.session.loadMix(Deck::b, analysisFixture(48000, 370, true), "B");
    check(a && b, "load isolated analyses with different phases");
    f.wait([&] { return g.edit(Deck::a).generation == a && g.edit(Deck::b).generation == b; },
           "both analyzed grids reach the editor");
    const auto original = g.edit(Deck::a).applied;
    const auto other = g.edit(Deck::b).applied;
    check(original.firstFrame && std::abs(*original.firstFrame - 7497) <= 441 && other.firstFrame &&
              std::abs(*other.firstFrame - 17760) <= 480,
          "estimated first times in their own source frames");
    check(original.bpm100 == 10000 && original == g.current().draft && !g.current().dirty,
          "analysis initially applied without creating a correction");
    g.clearMark();
    g.apply();
    check(g.current().applied == grid::BeatGrid{10000} && g.current().corrected,
          "manual deletion keeps tempo and disables the estimated mark");
    g.reset();
    check(g.current().draft == original && g.current().dirty, "reset previews complete analysis");
    g.apply();
    check(g.current().applied == original && !g.current().corrected &&
              g.edit(Deck::b).applied == other,
          "reset restores analysis independently per deck");
    check(f.session.eject(Deck::a), "eject before replacing rendered mix");
    f.wait([&] { return f.session.canRestore(Deck::a); }, "free A for next generation");
    const auto next = f.session.loadMix(Deck::a, analysisFixture(48000, 210, false), "A2");
    check(next != 0 && next != a, "replace with ambiguous accents");
    f.wait([&] { return g.edit(Deck::a).generation == next; }, "replacement analysis confirmed");
    check(g.current().applied == grid::BeatGrid{10000} && g.edit(Deck::b).applied == other,
          "insufficient accents cannot reuse a previous estimate");
    for (const auto &deck : f.session.snapshot().decks)
        check(!deck.playRequested && deck.positionSeconds == 0.0,
              "estimation and correction leave transport in pause at its initial position");
}

void measuredGrid()
{
    Fixture f(":memory:");
    auto &g = f.grid;
    auto mix = analysisFixture(48000, 200, false);
    auto measured = std::make_shared<wave::Waveform>(*mix.waveform);
    for (std::int64_t n = 0; n < 48; ++n)
        measured->beatFrames.push_back(9600 + n * 28800 + n % 2 * 2400);
    measured->pulseFrame = measured->beatFrames.front();
    measured->firstBeatFrame = measured->beatFrames[1];
    mix.waveform = measured;
    const auto a = f.session.loadMix(Deck::a, std::move(mix), "A");
    const auto b = f.session.loadMix(Deck::b, analysisFixture(48000, 200, true), "B");
    check(a && b, "load variable and uniform clocks");
    f.wait([&] { return g.current().generation == a && g.edit(Deck::b).generation == b; },
           "measured clock loaded");
    const auto original = g.current().applied;
    const auto &deck = f.live.decks[0];
    check(original.beatFrames.get() == &measured->beatFrames && !deck.pulse() &&
              f.live.decks[1].pulse(),
          "only the uniform deck provides an automatic Sync phase");
    f.live.dispatch("a.sync", 1.F);
    check(deck.sync && !deck.phaseTicket && !deck.phaseSynced, "variable Sync uses BPM only");
    for (int i = 0; i < 4; ++i)
    {
        g.tap();
        f.now += 500;
    }
    check(g.current().draft == grid::BeatGrid{12000} && g.current().applied == original,
          "manual Tap previews a uniform clock without copying a variable anchor");
    g.mark();
    g.apply();
    check(g.current().applied == grid::BeatGrid{12000, 0} && deck.pulse() == 0.,
          "manual timing overrides the measured map and enables phase matching");
    g.reset();
    g.apply();
    check(g.current().applied == original && !deck.pulse() && !deck.gridAnchor,
          "restoring measured analysis clears manual phase matching");
}

void upperPulseStrip()
{
    using namespace ui;
    const auto waveform = analysisFixture(48000, 200, false).waveform;
    check(waveform && waveform->pulseAtTempo(10000) && !waveform->firstBeatFrame,
          "pulse-only source has phase without a first beat");
    const auto strip = [&](grid::BeatGrid grid, double start, juce::Colour colour)
    {
        juce::Image image(juce::Image::RGB, 1200, 10, true);
        juce::Graphics graphics(image);
        graphics.fillAll(style::kWell);
        waveDrawing::beats(graphics, image.getBounds().toFloat(), {start, 6.0}, grid, *waveform,
                           colour, true);
        return image;
    };
    const auto plain = strip({10000}, 0.0, style::kDeckA);
    const auto pulse = *waveform->pulseAtTempo(10000);
    const auto x = static_cast<int>(std::lround(static_cast<double>(pulse) / 240.0));
    for (int beat = 0; beat < 8; ++beat)
    {
        check(plain.getPixelAt(x + beat * 120, 5) == style::kDeckA, "regular pulse uses deck ink");
        check(plain.getPixelAt(x + beat * 120, 2) == style::kWell, "no invented first beat");
    }
    const auto manual = strip({10000, 24000}, 0.0, style::kDeckB);
    check(
        manual.getPixelAt(100, 2) == style::kFocus && manual.getPixelAt(580, 2) == style::kFocus &&
            manual.getPixelAt(220, 5) == style::kDeckB && manual.getPixelAt(220, 2) == style::kWell,
        "manual phase overrides measured pulse and highlights each first beat");
    const auto shifted = strip({10000, 24000}, .25, style::kDeckB);
    check(shifted.getPixelAt(50, 2) == style::kFocus && shifted.getPixelAt(100, 2) == style::kWell,
          "pulse strip moves with waveform coordinates");
    const auto estimated = strip({12000}, 0.0, style::kDeckB);
    check(estimated.getPixelAt(98, 5) != style::kWell &&
              estimated.getPixelAt(100, 5) == style::kWell,
          "estimated strip uses hollow ticks");
    for (int y = 0; y < estimated.getHeight(); ++y)
        for (int xOffset = -10; xOffset < 10; ++xOffset)
            check(estimated.getPixelAt(100 + xOffset, y) == estimated.getPixelAt(400 + xOffset, y),
                  "BPM-only strip has no fourth-pulse badge");
}

auto zoomFixture() -> std::shared_ptr<const wave::Waveform>
{
    std::vector<float> left(48000 * 32), right(left.size());
    left[48000 * 16 + 12000] = .55F;
    left[48000 * 16 + 36000] = 1.F;
    right[48000 * 16 + 36000] = -1.F;
    return wave::analyze(left, right, 48000., [] { return false; }, 120.);
}

class WaveZoomSample final : public juce::Component
{
  public:
    explicit WaveZoomSample(const wave::Waveform &source) : waveform(source) { setSize(960, 104); }
    ui::waveDrawing::Window view{};

    void paint(juce::Graphics &graphics) override
    {
        using namespace ui;
        graphics.fillAll(style::kWell);
        const auto area = getLocalBounds().toFloat().reduced(3.F);
        waveDrawing::peaks(graphics, waveform, area.withTrimmedBottom(waveDrawing::kTimeTickHeight),
                           view, false, style::kDeckA);
        const auto duration = static_cast<double>(waveform.frameCount()) / waveform.sampleRate();
        waveDrawing::timeTicks(graphics, area, view, duration);
        waveDrawing::playhead(graphics, area.withTrimmedBottom(waveDrawing::kTimeTickHeight),
                              area.getCentreX(), true);
    }

  private:
    const wave::Waveform &waveform;
};

void waveformZoomPixels()
{
    using namespace ui;
    const auto wave = zoomFixture();
    check(wave != nullptr, "non-musical zoom fixture");
    const auto render = [&](double span, float height, bool mono,
                            waveDrawing::Channels channels = waveDrawing::Channels::automatic,
                            float signalHeight = 60.F)
    {
        juce::Image image(juce::Image::RGB, 640, 70, true);
        juce::Graphics graphics(image);
        graphics.fillAll(style::kWell);
        graphics.setColour(style::kDeckA);
        waveDrawing::peaks(graphics, *wave, {0.F, 5.F, 640.F, signalHeight},
                           {16.5 - span / 2., span, height, channels}, mono, style::kDeckA);
        return image;
    };
    for (const auto span : {1., 2., 4., 8., 16., 32.})
    {
        const auto image = render(span, 1.F, true);
        std::vector<int> starts;
        for (int x = 0; x < image.getWidth(); ++x)
            if (image.getPixelAt(x, 30) != style::kWell &&
                (x == 0 || image.getPixelAt(x - 1, 30) == style::kWell))
                starts.push_back(x);
        check(starts.size() == 2, "two distinct impulses at each zoom");
        const auto tolerance = 2. + 640. * 128. / (48000. * span);
        check(std::abs(starts[1] - starts[0] - 320. / span) <= tolerance,
              "impulse separation follows seconds shown");
    }

    int previous{};
    for (const auto height : {.5F, .75F, 1.F, 1.5F, 2.F})
    {
        const auto image = render(4., height, true);
        int pixels{};
        for (int y = 5; y < 35; ++y)
            pixels += image.getPixelAt(280, y) != style::kWell ? 1 : 0;
        check(pixels > previous && image.getPixelAt(280, 4) == style::kWell &&
                  image.getPixelAt(280, 65) == style::kWell,
              "all five heights grow within the signal area");
        previous = pixels;
    }
    const auto stereo = render(4., 2.F, false);
    check(stereo.getPixelAt(360, 5) != style::kWell && stereo.getPixelAt(360, 64) != style::kWell &&
              stereo.getPixelAt(360, 4) == style::kWell &&
              stereo.getPixelAt(360, 65) == style::kWell &&
              stereo.getPixelAt(360, 36) == style::kWell,
          "stereo extension stops at each channel band");
    const auto combined = render(4., 2.F, false, waveDrawing::Channels::combined, 24.F);
    const auto split = render(4., 2.F, false, waveDrawing::Channels::separate, 24.F);
    const auto mono = render(4., 2.F, true, waveDrawing::Channels::separate, 24.F);
    check(combined.getPixelAt(360, 7) != style::kWell &&
              combined.getPixelAt(360, 17) != style::kWell &&
              combined.getPixelAt(360, 27) != style::kWell,
          "combined silhouette spans both extrema of an antiphase pulse");
    check(split.getPixelAt(360, 7) != style::kWell && split.getPixelAt(360, 17) == style::kWell &&
              split.getPixelAt(360, 27) != style::kWell,
          "explicit L/R keeps both bands separate at compact heights");
    check(mono.getPixelAt(360, 7) != style::kWell && mono.getPixelAt(360, 27) == style::kWell,
          "mono uses a single band even in explicit L/R mode");
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("grid-screens");
    check(folder.createDirectory().wasOk(), "zoom screenshots");
    WaveZoomSample sample(*wave);
    for (const int seconds : {4, 32})
        for (const int percent : {50, 200})
        {
            sample.view = {16.5 - seconds / 2., static_cast<double>(seconds),
                           static_cast<float>(percent) / 100.F};
            capture(sample, folder, "onda-" + juce::String(seconds) + "s-" + juce::String(percent));
        }
}

auto autoHeightFixture() -> std::shared_ptr<const wave::Waveform>
{
    constexpr std::size_t kRate = 48000;
    std::vector<float> left(kRate * 8), right(left.size());
    for (std::size_t frame = 0; frame < left.size(); ++frame)
    {
        const auto second = frame / kRate;
        const bool dense = second < 2 || (second >= 4 && second < 7);
        const auto sample = frame % 2 == 0 ? .7F : -.7F;
        left[frame] = dense || frame % 256 < 2 ? sample : 0.F;
        right[frame] = second >= 4 ? left[frame] * .5F : 0.F;
    }
    return wave::analyze(left, right, kRate, [] { return false; });
}

void waveformAutoHeightPixels()
{
    using namespace ui;
    const auto wave = autoHeightFixture();
    check(wave != nullptr, "non-musical Auto height fixture");
    const auto render = [&](double start, float height)
    {
        juce::Image image(juce::Image::RGB, 640, 70, true);
        juce::Graphics graphics(image);
        graphics.fillAll(style::kWell);
        waveDrawing::peaks(graphics, *wave, {0.F, 5.F, 640.F, 60.F}, {start, 8., height}, false,
                           style::kDeckA);
        return image;
    };

    const auto manual = render(0., 1.F);
    const auto automatic = render(0., 0.F);
    const auto shifted = render(1., 0.F);
    for (int y = 5; y < 65; ++y)
    {
        check(manual.getPixelAt(100, y) == manual.getPixelAt(260, y),
              "manual height retains the original peak display");
        check(automatic.getPixelAt(100, y) == shifted.getPixelAt(20, y),
              "Auto height at the same source frame is stable when scrolling");
    }
    const auto sparsePeak = automatic.getPixelAt(260, 10);
    check(automatic.getPixelAt(100, 10) == style::kDeckA && sparsePeak != style::kWell &&
              sparsePeak != style::kDeckA,
          "Auto shows distinct RMS bodies where the peak height is the same");
    check(automatic.getPixelAt(100, 50) == style::kWell &&
              automatic.getPixelAt(400, 50) == style::kDeckA &&
              automatic.getPixelAt(100, 5) == style::kWell,
          "Auto preserves the silent right channel and leaves top margin");

    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("grid-screens");
    check(folder.createDirectory().wasOk(), "Auto height screenshots");
    WaveZoomSample sample(*wave);
    sample.view = {0., 8., 1.F};
    capture(sample, folder, "altura-manual-100", 2);
    sample.view.heightScale = 0.F;
    capture(sample, folder, "altura-auto", 2);
}

auto find(juce::Component &parent, const juce::String &id) -> juce::Component *
{
    if (auto *item = parent.findChildWithID(id))
        return item;
    for (auto *child : parent.getChildren())
        if (auto *item = find(*child, id))
            return item;
    return nullptr;
}

auto loopPixels(const juce::Image &image, juce::Rectangle<int> area) -> int
{
    int pixels{};
    for (auto y = area.getY(); y < area.getBottom(); ++y)
        for (auto x = area.getX(); x < area.getRight(); ++x)
            pixels += image.getPixelAt(x, y) == ui::style::kLoopActive;
    return pixels;
}

void overviewDynamics()
{
    using namespace ui;
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("overview-screens");
    check(folder.createDirectory().wasOk(), "create overview gallery");
    constexpr std::size_t kSection = 192000;
    std::vector<float> samples(4 * kSection);
    for (std::size_t i = kSection; i < samples.size(); ++i)
    {
        // Same positive/negative peaks, but a different density in each section.
        const auto density = i < 2 * kSection ? 2U : i < 3 * kSection ? 12U : 44U;
        if (i % 64 < density)
            samples[i] = i % 2 ? -1.F : 1.F;
    }
    app::TrackInfo track;
    track.generation = 1;
    track.waveform = wave::analyze(samples, samples, 48000., [] { return false; }, 158.);
    check(track.waveform != nullptr, "overview dynamics fixture");
    for (const auto id : {Deck::a, Deck::b})
    {
        WaveOverview tiny(id);
        for (const int width : {320, 480, 760})
        {
            tiny.setSize(width, 38);
            tiny.setRange(0., 16.);
            tiny.setValue(1., juce::dontSendNotification);
            tiny.show(track, {}, 1., 16., 1);
            const auto image = tiny.createComponentSnapshot(tiny.getLocalBounds());
            const auto body = [&](int x)
            {
                int pixels{};
                for (int y = 0; y < image.getHeight(); ++y)
                    pixels += image.getPixelAt(x, y).getBrightness() > .52F;
                return pixels;
            };
            check(body(width / 8) == 0 && body(3 * width / 8) >= 2 &&
                      body(3 * width / 8) + 3 < body(5 * width / 8) &&
                      body(5 * width / 8) + 3 < body(7 * width / 8),
                  "same peaks retain different RMS silhouettes and silent section");
            check(image.getPixelAt(7 * width / 8, 4) == style::kPanel &&
                      image.getPixelAt(7 * width / 8, 33) == style::kPanel,
                  "overview leaves headroom above and below dense audio");
            tiny.setGrid({15800, 0});
            capture(tiny, folder, "overview-" + style::deckLetter(id) + "-" + juce::String(width));
            app::DeckControls controls;
            controls.generation = track.generation;
            controls.sound.loop = true;
            controls.sound.loopStart = 8.;
            controls.sound.loopEnd = 10.;
            controls.marks[0] = 9.;
            tiny.show(track, controls, 1., 16., 1);
            const auto active = tiny.createComponentSnapshot(tiny.getLocalBounds());
            check(loopPixels(active, active.getBounds()) > width / 8,
                  "overview emphasizes an active loop above the dense waveform");
            capture(tiny, folder,
                    "overview-loop-" + style::deckLetter(id) + "-" + juce::String(width));
            controls.savedLoop = {{8., 10.}};
            controls.sound.loop = false;
            tiny.show(track, controls, 1., 16., 1);
            const auto saved = tiny.createComponentSnapshot(tiny.getLocalBounds());
            check(loopPixels(saved, saved.getBounds()) == 0,
                  "a stored loop loses the active overview ink when switched off");
            tiny.setGrid({});
        }
    }
}

constexpr int kDenseOverviewRate = 44100;
constexpr int kDenseOverviewBpm = 130;
constexpr double kDenseOverviewSeconds = 180.;

auto denseOverviewFixture() -> app::TrackInfo
{
    constexpr std::size_t kSectionFrames = kDenseOverviewRate * 45;
    std::vector<float> samples(4 * kSectionFrames);
    for (std::size_t i = kSectionFrames; i < samples.size(); ++i)
    {
        // Hold the same peaks while varying the energy of the non-musical test signal.
        const auto density = i < 2 * kSectionFrames ? 2U : i < 3 * kSectionFrames ? 12U : 44U;
        if (i % 64 < density)
            samples[i] = i % 2 ? -1.F : 1.F;
    }
    app::TrackInfo track;
    track.generation = 1;
    track.waveform = wave::analyze(
        samples, samples, kDenseOverviewRate, [] { return false; }, kDenseOverviewBpm);
    check(track.waveform != nullptr, "dense overview fixture");
    return track;
}

void checkDenseOverviewRows(const juce::Image &plain, const juce::Image &grid, int scale)
{
    // The cached image can blend adjacent logical rows when drawn at 2x.
    const auto bottomBand = plain.getHeight() - 5 * scale;
    bool bottomMarks{};
    for (int y = 0; y < plain.getHeight(); ++y)
        for (int x = 0; x < plain.getWidth(); ++x)
        {
            if (grid.getPixelAt(x, y) == plain.getPixelAt(x, y))
                continue;
            check(y >= bottomBand, "dense grid leaves the overview top and waveform unchanged");
            bottomMarks = true;
        }
    check(bottomMarks, "dense grid remains visible at the bottom of the overview");
}

void denseOverviewGrid()
{
    const auto track = denseOverviewFixture();
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("overview-screens");
    check(folder.createDirectory().wasOk(), "create dense overview gallery");
    constexpr double kPosition = 26.;
    for (const auto id : {Deck::a, Deck::b})
    {
        ui::WaveOverview overview(id);
        overview.setRange(0., kDenseOverviewSeconds);
        overview.setValue(kPosition, juce::dontSendNotification);
        overview.show(track, {}, kPosition, kDenseOverviewSeconds, 6);
        for (const int width : {320, 650})
        {
            overview.setSize(width, 38);
            const auto snapshot = [&](int scale)
            {
                return overview.createComponentSnapshot(overview.getLocalBounds(), true,
                                                        static_cast<float>(scale));
            };
            overview.setGrid({});
            const std::array plain{snapshot(1), snapshot(2)};
            overview.setGrid({kDenseOverviewBpm * 100, 0});
            for (const int scale : {1, 2})
            {
                checkDenseOverviewRows(plain[static_cast<std::size_t>(scale - 1)], snapshot(scale),
                                       scale);
                capture(overview, folder,
                        "overview-dense-grid-" + ui::style::deckLetter(id) + "-" +
                            juce::String(width) + "-" + juce::String(scale) + "x",
                        scale);
            }
        }
    }
}

void loopMarkerPixels()
{
    using namespace ui;
    const auto render =
        [](const waveDrawing::Markers &marks, waveDrawing::Window window, bool withHead)
    {
        juce::Image image(juce::Image::RGB, 320, 72, true);
        juce::Graphics graphics(image);
        graphics.fillAll(style::kWell);
        const juce::Rectangle<float> signal{8.F, 4.F, 304.F, 64.F};
        waveDrawing::markers(graphics, signal, marks, window, style::kDeckB);
        if (withHead)
            waveDrawing::playhead(graphics, signal, 160.F);
        return image;
    };
    app::TrackInfo track;
    track.generation = 7;
    app::DeckControls controls;
    controls.generation = 7;
    controls.marks[0] = 4.5;
    controls.sound.loop = true;
    controls.sound.loopStart = 3.;
    controls.sound.loopEnd = 5.;
    const auto markers = [&] { return waveDrawing::trackMarkers(track, &controls); };
    const auto full = render(markers(), {2., 4.}, false);
    check(loopPixels(full, {120, 59, 20, 9}) >= 38 && loopPixels(full, {20, 59, 20, 9}) == 0 &&
              loopPixels(full, {270, 59, 20, 9}) == 0,
          "four beats get a distinct bottom rail only inside their duration");
    check(loopPixels(full, {82, 53, 5, 15}) > loopPixels(full, {120, 53, 5, 15}) &&
              loopPixels(full, {234, 53, 5, 15}) > loopPixels(full, {120, 53, 5, 15}),
          "both visible loop ends have caps");
    const auto clipped = render(markers(), {4., 4.}, false);
    check(loopPixels(clipped, {8, 53, 5, 15}) == loopPixels(clipped, {30, 53, 5, 15}) &&
              loopPixels(clipped, {82, 53, 5, 15}) > loopPixels(clipped, {30, 53, 5, 15}),
          "clipping to the left edge preserves the rail without adding a cap");
    const auto clippedRight = render(markers(), {0., 4.}, false);
    check(
        loopPixels(clippedRight, {307, 53, 5, 15}) == loopPixels(clippedRight, {285, 53, 5, 15}) &&
            loopPixels(clippedRight, {234, 53, 5, 15}) > loopPixels(clippedRight, {285, 53, 5, 15}),
        "clipping to the right edge preserves the rail without adding a cap");
    const auto outside = render(markers(), {5., 1.}, false);
    check(loopPixels(outside, outside.getBounds()) == 0, "outside loop paints no active pixels");
    const auto sliver = render(markers(), {4.95, 4.}, false);
    check(loopPixels(sliver, {8, 59, 5, 9}) > 0 && loopPixels(sliver, {15, 53, 15, 15}) == 0,
          "a long loop clipped to a sliver does not acquire a false compact cap");

    controls.sound.loopStart = 4. - 1. / 128.;
    controls.sound.loopEnd = 4. + 1. / 128.;
    const auto narrow = render(markers(), {2., 4.}, true);
    check(narrow.getPixelAt(160, 62) == style::kText && loopPixels(narrow, {153, 53, 5, 15}) > 0 &&
              loopPixels(narrow, {162, 53, 5, 15}) > 0,
          "the active 1/32-beat indicator brackets the still-visible playhead");
    for (auto generation : {std::uint64_t{0}, std::uint64_t{8}})
    {
        controls.generation = generation;
        if (generation == 0)
            track.generation = 0;
        check(markers() == waveDrawing::Markers{}, "invalid generation suppresses all markers");
    }
    track.generation = controls.generation;
    track.loading = true;
    check(markers() == waveDrawing::Markers{}, "loading suppresses previous track markers");
    check(waveDrawing::trackMarkers(track, nullptr) == waveDrawing::Markers{},
          "no markers without deck controls");
}

void barLineRendering()
{
    using namespace ui;
    const auto waveform = analysisFixture(48000, 200, false).waveform;
    check(waveform != nullptr, "bar line fixture");
    const auto paint = [&](int width, double seconds, const grid::BeatGrid &grid, bool overview)
    {
        juce::Image image(juce::Image::RGB, width, 20, true);
        juce::Graphics graphics(image);
        graphics.fillAll(style::kWell);
        waveDrawing::barLines(graphics, image.getBounds().toFloat(), {0.0, seconds}, grid,
                              *waveform, overview);
        return image;
    };
    const auto detailed = paint(1200, 6.0, {10000, 144000}, false);
    for (const int x : {120, 600, 1080})
        check(detailed.getPixelAt(x, 0) != style::kWell &&
                  detailed.getPixelAt(x, 19) != style::kWell,
              "bar line spans signal height before and after manual anchor");
    check(detailed.getPixelAt(240, 0) == style::kWell &&
              paint(1200, 6.0, {10000}, false).getPixelAt(120, 0) == style::kWell,
          "ordinary beats and pulse without meter have no bar lines");
    const auto overview = paint(30, 30.0, {30000, 384000}, true);
    check(overview.getPixelAt(8, 19) != style::kWell &&
              overview.getPixelAt(9, 19) == style::kWell &&
              overview.getPixelAt(11, 19) != style::kWell &&
              overview.getPixelAt(8, 10) == style::kWell &&
              overview.getPixelAt(11, 10) == style::kWell,
          "miniature groups bars at the bottom without shifting the anchor");
}

void provisionalOverviewGrid()
{
    using namespace ui;
    const auto waveform = analysisFixture(48000, 200, false).waveform;
    check(waveform && waveform->pulseAtTempo(10000) && !waveform->pulseAtTempo(12000),
          "provisional overview distinguishes a measured pulse from tempo alone");
    const auto render = [&](const grid::BeatGrid &grid, juce::Colour ink)
    {
        juce::Image image(juce::Image::RGB, 1200, 34, true);
        juce::Graphics graphics(image);
        graphics.fillAll(style::kWell);
        waveDrawing::rhythmLines(graphics, image.getBounds().toFloat(), {0., 6.}, grid, *waveform,
                                 ink, true);
        return image;
    };
    const auto a = render({10000}, style::kDeckA);
    const auto b = render({10000}, style::kDeckB);
    const auto pulse = *waveform->pulseAtTempo(10000);
    const auto x = static_cast<int>(pulse / 240);
    const auto blue = a.getPixelAt(x, 33);
    const auto orange = b.getPixelAt(x, 33);
    check(blue != style::kWell && orange != style::kWell && blue != orange &&
              blue.getBlue() > blue.getRed() && orange.getRed() > orange.getBlue(),
          "provisional bottom pulse uses its deck colour");
    check(a.getPixelAt(x, 32) == blue && a.getPixelAt(x, 31) == style::kWell &&
              a.getPixelAt(x - 1, 33) == style::kWell && a.getPixelAt(x + 1, 33) == style::kWell,
          "provisional pulse occupies a single column of two logical pixels");
    const auto estimated = render({12000}, style::kDeckB);
    check(estimated.getPixelAt(0, 33) != style::kWell &&
              estimated.getPixelAt(0, 32) == style::kWell &&
              estimated.getPixelAt(1, 33) == style::kWell,
          "tempo without a pulse occupies one bottom pixel at the estimated grid origin");
}

void beatIndicators()
{
    using namespace ui;
    Fixture f(":memory:");
    WaveDisplay display(f.session);
    display.setSize(960, 104);
    const auto *button = find(display, "grid-open-a");
    check(button && button->getParentComponent(), "beat lane available");
    const auto *plot = find(display, "wave-detail-a");
    check(plot && plot->getParentComponent(), "find deck A waveform lane");
    const auto &lane = *plot->getParentComponent();
    app::ViewState view;
    auto &track = view.tracks[0];
    auto &deck = view.engine.decks[0];
    track.waveform = analysisFixture(48000, 200, false).waveform;
    track.generation = deck.loadGeneration = 1;
    deck.durationSeconds = 30.0;
    deck.state = audio::State::paused;
    deck.positionSeconds = 1.5;
    display.show(view);
    check(lane.getDescription().isEmpty(), "no lit beat until the grid has an anchor");
    display.setGrid(Deck::a, {12000, 24000}, false, true);
    check(lane.getDescription().endsWith("3"), "grid edit refreshes resting playhead beat");
    view.tracks[1] = track;
    view.engine.decks[1] = deck;
    display.setGrid(Deck::b, {12000, 0}, false, true);
    display.show(view);
    check(display.activeBeats() == std::array{3, 4}, "header receives two independent beats");
    deck.positionSeconds = 0.25;
    display.show(view);
    check(lane.getDescription().endsWith("4"), "seek backward before the anchor shows beat four");
    deck.positionSeconds = 0.5;
    display.show(view);
    check(lane.getDescription().endsWith("1"), "first time lights exactly at the anchor");
    deck.state = audio::State::ended;
    display.show(view);
    check(lane.getDescription().isEmpty(), "ended transport clears highlight");
    deck.state = audio::State::playing;
    track.loading = true;
    display.show(view);
    check(lane.getDescription().isEmpty(), "loading clears highlight");
}

void headerLightPixels()
{
    using namespace ui;
    for (const auto compact : {false, true})
    {
        const int firstCentre = compact ? 18 : 13;
        const int step = compact ? 16 : 19;
        const int secondRow = compact ? 14 : 15;
        juce::Image image(juce::Image::RGB, 84, 18, true);
        juce::Graphics graphics(image);
        graphics.fillAll(style::kWell);
        waveDrawing::beatLights(graphics, image.getBounds(), {1, 3}, compact);
        check(image.getPixelAt(firstCentre, 4) == style::kDeckA &&
                  image.getPixelAt(firstCentre + 2 * step, secondRow) == style::kDeckB &&
                  image.getPixelAt(firstCentre + step, 4) == style::kRule &&
                  image.getPixelAt(firstCentre, secondRow) == style::kRule,
              "stacked lights keep separate colours, including beat one");
    }
}

class GuideGallery final : public juce::Component
{
  public:
    explicit GuideGallery(app::Session &session) : waves(session)
    {
        addAndMakeVisible(waves);
        setSize(1280, 198);
        waves.setZoom(4, 100);
    }

    void resized() override { waves.setBounds(getLocalBounds().withTrimmedTop(26)); }

    void paint(juce::Graphics &g) override
    {
        g.fillAll(ui::style::kWell);
        ui::waveDrawing::beatLights(g, lamps(), waves.activeBeats(), false, waves.guides());
    }

    auto lamps() const -> juce::Rectangle<int> { return {getWidth() / 2 - 42, 4, 84, 18}; }

    ui::WaveDisplay waves;
};

struct GuidePlayback
{
    Fixture fixture{":memory:"};
    GuideGallery gallery{fixture.session};
    app::ViewState view;

    GuidePlayback()
    {
        const auto waveform = analysisFixture(48000, 200, false).waveform;
        check(waveform && waveform->pulseAtTempo(10000) && !waveform->firstBeatFrame,
              "fixture contains a pulse and no first beat");
        view.engine.connected = true;
        for (std::size_t i = 0; i < view.tracks.size(); ++i)
        {
            auto &track = view.tracks[i];
            auto &deck = view.engine.decks[i];
            track.generation = deck.loadGeneration = i + 1;
            track.channels = 2;
            track.waveform = waveform;
            deck.state = audio::State::playing;
            deck.durationSeconds = 30.0;
        }
        gallery.waves.setGrid(Deck::a, {10000}, false, true);
        gallery.waves.setGrid(Deck::b, {12000}, false, true);
    }

    auto pulseFrame() const -> std::int64_t
    {
        return *view.tracks[0].waveform->pulseAtTempo(10000);
    }

    void show(std::int64_t frame, std::int64_t other)
    {
        view.engine.decks[0].positionSeconds = static_cast<double>(frame) / 48000.0;
        view.engine.decks[1].positionSeconds = static_cast<double>(other) / 48000.0;
        gallery.waves.show(view);
    }
};

void provisionalLamps(GuidePlayback &playback, const juce::File &folder)
{
    using enum ui::waveDrawing::Guide;
    auto &gallery = playback.gallery;
    playback.show(0, 0);
    check(gallery.waves.guides() == std::array{pulse, tempo} &&
              gallery.waves.activeBeats() == std::array{4, 1},
          "time zero maps to the provisional pulse on A and the tempo grid on B");
    capture(gallery, folder, "guias-provisionales-cero");
    juce::Image unlit(juce::Image::RGB, 84, 18, true);
    {
        juce::Graphics graphics(unlit);
        graphics.fillAll(ui::style::kWell);
        ui::waveDrawing::beatLights(graphics, unlit.getBounds(), {0, 0}, false,
                                    gallery.waves.guides());
    }
    constexpr std::int64_t stride = 28800;
    for (int index = 0; index < 4; ++index)
    {
        const auto frame = playback.pulseFrame() + index * stride;
        const auto other = index * 24000;
        playback.show(frame - 1, other);
        check(gallery.waves.activeBeats() == std::array{index == 0 ? 4 : index, index + 1},
              "one sample before pulse keeps the previous light");
        playback.show(frame, other);
        check(gallery.waves.activeBeats() == std::array{index + 1, index + 1},
              "the exact source frame advances each provisional beat");
        playback.show(frame + 1, other + 1);
        check(gallery.waves.activeBeats() == std::array{index + 1, index + 1},
              "one sample after the pulse keeps the new beat");
        const auto lamps = gallery.createComponentSnapshot(gallery.lamps());
        const auto x = 13 + index * 19;
        const auto differs = [&](int top)
        {
            for (int y = top; y < top + 7; ++y)
                for (int px = x - 5; px <= x + 5; ++px)
                    if (lamps.getPixelAt(px, y) != unlit.getPixelAt(px, y))
                        return true;
            return false;
        };
        check(lamps.getPixelAt(x, 4) != ui::style::kDeckA &&
                  lamps.getPixelAt(x, 15) != ui::style::kDeckB && differs(0) && differs(11),
              "both provisional lights have an outline without a solid fill");
        capture(gallery, folder, "guias-contorno-" + juce::String(index + 1));
    }
}

void guideLifecycle(GuidePlayback &playback, const juce::File &folder)
{
    using enum ui::waveDrawing::Guide;
    auto &gallery = playback.gallery;
    auto &waves = gallery.waves;
    const auto anchor = playback.pulseFrame();
    auto &deck = playback.view.engine.decks[0];
    deck.state = audio::State::paused;
    playback.show(anchor + 28800, 24000);
    check(waves.guides()[0] == pulse && waves.activeBeats()[0] == 2,
          "paused playhead retains its provisional pulse");
    capture(gallery, folder, "guias-provisionales-pausa");
    waves.setGrid(Deck::a, {10000, anchor + 28800}, false, true);
    check(waves.guides()[0] == bar && waves.activeBeats()[0] == 1,
          "a confirmed first beat changes the indicator without moving a paused deck");
    check(gallery.createComponentSnapshot(gallery.lamps()).getPixelAt(13, 4) == ui::style::kDeckA,
          "confirmed first beat uses solid deck ink");
    capture(gallery, folder, "guias-compas-confirmado");
    playback.show(anchor + 28800 - 1, 24000);
    check(waves.activeBeats()[0] == 4, "backward seek crosses the confirmed first beat");
    playback.show(anchor + 28800 + 1, 24000);
    check(waves.activeBeats()[0] == 1, "forward seek restores beat one");
    deck.state = audio::State::ended;
    playback.show(30 * 48000, 24000);
    check(waves.guides()[0] == none && waves.activeBeats()[0] == 0, "end clears the header guide");
    deck.state = audio::State::playing;
    playback.view.tracks[0].loading = true;
    playback.show(0, 24000);
    check(waves.guides() == std::array{none, tempo} && waves.activeBeats() == std::array{0, 2},
          "loading clears only the affected deck");
    capture(gallery, folder, "guias-cargando");
}

void detailGuidePixels(GuidePlayback &playback, const juce::File &folder)
{
    auto &gallery = playback.gallery;
    auto &waves = gallery.waves;
    const auto anchor = playback.pulseFrame();
    playback.show(anchor + 3 * 28800, 72000);
    const auto withGuides = gallery.createComponentSnapshot(gallery.getLocalBounds());
    capture(gallery, folder, "guias-lineas-detalle");
    const auto longestDash = [&](const char *id, double offset, juce::Colour ink)
    {
        auto *plot = find(waves, id);
        check(plot != nullptr, "wave detail plot is available");
        const auto rect = gallery.getLocalArea(plot, plot->getLocalBounds());
        const auto x = rect.getX() + std::lround(rect.getWidth() * (0.5 + offset / 4.0));
        const auto foreground = ink.interpolatedWith(ui::style::kText, .30F);
        int longest{}, run{};
        for (int y = rect.getY() + 2; y < rect.getY() + 23; ++y)
        {
            bool on{};
            for (int shift = -2; shift <= 2; ++shift)
                on |= withGuides.getPixelAt(static_cast<int>(x) + shift, y) == foreground;
            run = on ? run + 1 : 0;
            longest = std::max(longest, run);
        }
        return longest;
    };
    const auto pulseDivision = longestDash("wave-detail-a", .6, ui::style::kDeckA);
    const auto ordinaryPulse = longestDash("wave-detail-a", 1.2, ui::style::kDeckA);
    check(pulseDivision == 7 && ordinaryPulse == 4,
          "measured relative fourth pulses are longer while both guides remain dashed");
    const auto estimatedFourth = longestDash("wave-detail-b", .5, ui::style::kDeckB);
    const auto estimatedNext = longestDash("wave-detail-b", 1.0, ui::style::kDeckB);
    check(estimatedFourth == 4 && estimatedNext == 4,
          "tempo-only pulses are dashed with the same span on every beat");
}

void guideGallery()
{
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("grid-screens");
    check(folder.createDirectory().wasOk(), "native guide screenshots");
    GuidePlayback playback;
    provisionalLamps(playback, folder);
    detailGuidePixels(playback, folder);
    guideLifecycle(playback, folder);
}

void estimatedContrast(GuideGallery &gallery, const app::ViewState &view, const juce::File &folder)
{
    using namespace ui;
    gallery.waves.setGrid(Deck::a, {10000}, false, true);
    gallery.waves.setGrid(Deck::b, {15000}, false, true);
    gallery.waves.show(view);
    for (const auto size : {std::pair{1280, 4}, std::pair{960, 16}})
    {
        const auto zoom = size.second;
        gallery.setSize(size.first, 198);
        gallery.waves.setZoom(zoom, 100);
        const auto image = gallery.createComponentSnapshot(gallery.getLocalBounds());
        const auto verify = [&, zoom](const char *id, double pulse, juce::Colour ink)
        {
            const auto *plot = find(gallery.waves, id);
            if (!plot || !plot->getParentComponent())
                throw std::runtime_error("wave plot for estimated guide gallery");
            check(plot->getWantsKeyboardFocus() && plot->getParentComponent()->getDescription() ==
                                                       "Pulsos estimados por BPM, sin ancla",
                  "focusable waveform exposes tempo-only guides without an ordinal");
            const auto rect = gallery.getLocalArea(plot, plot->getLocalBounds());
            const auto x =
                rect.getX() + static_cast<int>(std::floor(rect.getWidth() * (.5 + pulse / zoom)));
            const auto foreground = ink.interpolatedWith(style::kText, .30F);
            bool light{}, shadow{}, gap{};
            for (int y = rect.getY() + 8; y < rect.getBottom() - 25; ++y)
            {
                bool segment{};
                for (auto column = x - 1; column <= x + 1; ++column)
                {
                    const auto pixel = image.getPixelAt(column, y);
                    segment |= pixel == foreground;
                    shadow |= pixel == foreground &&
                              image.getPixelAt(column - 1, y).getBrightness() < .16F;
                }
                light |= segment;
                gap |= !segment && image.getPixelAt(x, y).getBrightness() > .3F;
            }
            check(light && shadow && gap,
                  "outlined dashed pulse survives a dense waveform and zoom");
        };
        verify("wave-detail-a", .6, style::kDeckA);
        verify("wave-detail-b", .4, style::kDeckB);
        capture(gallery, folder, "pulsos-estimados-densos-" + juce::String(size.first));
    }
}

void loopGallery()
{
    using namespace ui;
    Fixture fixture(":memory:");
    GuideGallery gallery(fixture.session);
    gallery.waves.setControls(fixture.live);
    std::vector<float> samples(48000 * 24);
    for (std::size_t i = 0; i < samples.size(); ++i)
        samples[i] = i % 2 == 0 ? .82F : -.82F;
    const library::Analysis cached{static_cast<std::int64_t>(samples.size()), 48000, 12000};
    const auto waveform =
        wave::analyze(samples, samples, 48000., [] { return false; }, 0., &cached);
    check(waveform != nullptr, "dense numerical waveform for active loop gallery");
    app::ViewState view;
    view.engine.connected = true;
    for (std::size_t i = 0; i < view.tracks.size(); ++i)
    {
        const auto id = static_cast<Deck>(i);
        auto &track = view.tracks[i];
        auto &deck = view.engine.decks[i];
        auto &controls = fixture.live.decks[i];
        controls.generation = track.generation = deck.loadGeneration = i + 1;
        track.channels = 2;
        track.waveform = waveform;
        deck.state = audio::State::playing;
        deck.durationSeconds = 24.;
        deck.positionSeconds = 12.;
        controls.marks[0] = 11.5;
        controls.marks[1] = 12.5;
        controls.sound.loop = true;
        controls.sound.loopStart = 11.;
        controls.sound.loopEnd = 13.;
        gallery.waves.setGrid(id, {12000, 48000}, false, true);
    }
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("grid-screens");
    check(folder.createDirectory().wasOk(), "native loop gallery");
    const auto captureCase = [&](const char *name, int seconds)
    {
        gallery.waves.setZoom(seconds, 100);
        gallery.waves.show(view);
        capture(gallery, folder, name);
    };
    const auto detail = [&](const char *id)
    {
        auto *plot = find(gallery.waves, id);
        check(plot != nullptr, "wave plot for active loop gallery");
        return gallery.createComponentSnapshot(gallery.getLocalArea(plot, plot->getLocalBounds()));
    };
    captureCase("loop-4-beats", 4);
    for (const auto *id : {"wave-detail-a", "wave-detail-b"})
    {
        const auto image = detail(id);
        check(loopPixels(image, image.getBounds()) > image.getWidth() / 2,
              "four beats stand out against both dense detail waves");
    }
    auto &a = fixture.live.decks[0];
    auto &b = fixture.live.decks[1];
    a.sound.loopStart = 12. - 1. / 128.;
    a.sound.loopEnd = 12. + 1. / 128.;
    b.savedLoop = {{11., 13.}};
    b.sound.loop = false;
    captureCase("loop-1-32-con-cursor-e-inactivo", 32);
    const auto inactive = detail("wave-detail-b");
    check(loopPixels(inactive, inactive.getBounds()) == 0, "stored B interval has no active ink");
    const auto narrow = detail("wave-detail-a");
    check(loopPixels(narrow, narrow.getBounds()) > 4, "1/32 loop survives at 32 second zoom");
    a.sound.loopStart = 4.;
    a.sound.loopEnd = 20.;
    b.sound.loop = true;
    b.sound.loopStart = 8.;
    b.sound.loopEnd = 10.;
    captureCase("loop-32-beats-ambos-limites-fuera", 1);
    const auto clipped = detail("wave-detail-a");
    const auto outside = detail("wave-detail-b");
    check(loopPixels(clipped, clipped.getBounds()) > clipped.getWidth() &&
              loopPixels(outside, outside.getBounds()) == 0,
          "zoom keeps an intersecting interval with both ends clipped and omits an outside one");
    a.sound.loop = b.sound.loop = false;
    estimatedContrast(gallery, view, folder);
}

void checkActiveLabel(juce::Button &button)
{
    check(button.getToggleState(), "selected grid button is active");
    const auto foreground = button.findColour(juce::TextButton::textColourOnId);
    const auto image = button.createComponentSnapshot(button.getLocalBounds());
    const auto inside = image.getBounds().reduced(5);
    std::size_t icon{}, label{};
    for (int y = inside.getY(); y < inside.getBottom(); ++y)
        for (int x = inside.getX(); x < inside.getRight(); ++x)
            if (image.getPixelAt(x, y) == foreground)
                ++(x < 28 ? icon : label);
    check(icon != 0 && label != 0, "active grid icon and label use the contrasting foreground");
}

void panel(const std::filesystem::path &path, const juce::File &a, const juce::File &b)
{
    auto backend = std::make_unique<audio::test::TestBackend>();
    const auto &hw = backend->hw;
    app::Session session(std::move(backend));
    ui::Cabin cabin(session, false, path);
    cabin.setSize(1280, 800);
    const auto button = [&](const char *id) -> juce::Button &
    {
        auto *component = dynamic_cast<juce::Button *>(find(cabin, id));
        check(component && !component->getTitle().isEmpty(), id);
        return *component;
    };
    const auto click = [&](const char *id)
    {
        auto &control = button(id);
        check(control.isEnabled() && control.isVisible() && control.onClick, id);
        control.onClick();
    };
    check(!button("grid-open-a").isEnabled(), "empty grid disabled");
    check(session.load(Deck::a, a) && session.load(Deck::b, b), "load UI fixtures");
    waitFor(
        &hw, session,
        [&](const auto &)
        {
            juce::Timer::callPendingTimersSynchronously();
            return button("grid-open-a").isEnabled() && button("grid-open-b").isEnabled();
        },
        "edit both wave lanes");
    session.seek(Deck::a, 12.0);
    session.seek(Deck::b, 8.0);
    waitFor(
        &hw, session,
        [&](const auto &v)
        {
            juce::Timer::callPendingTimersSynchronously();
            return v.engine.decks[0].positionSeconds == 12 &&
                   v.engine.decks[1].positionSeconds == 8;
        },
        "navigate to interior beats");
    click("grid-open-a");
    auto *bpm = dynamic_cast<juce::TextEditor *>(find(cabin, "grid-bpm"));
    check(bpm && bpm->getText() == "99,99", "loaded tempo appears in panel");
    const auto input = [&](const char *text)
    {
        bpm->setText(text, false);
        bpm->onTextChange();
    };
    input("300,01");
    check(!button("grid-apply").isEnabled() && !button("grid-mark").isEnabled(), "bad BPM blocked");
    input("128.50");
    click("grid-mark");
    click("grid-later");
    click("grid-go");
    waitFor(
        &hw, session,
        [&](const auto &v)
        {
            juce::Timer::callPendingTimersSynchronously();
            auto *fine = dynamic_cast<juce::Slider *>(find(cabin, "grid-fine"));
            return fine && fine->getValue() > 529500 &&
                   std::abs(v.engine.decks[0].positionSeconds - 12.01) < .00002;
        },
        "go to confirmed mark");
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile("grid-screens");
    check(folder.createDirectory().wasOk(), "native grid screenshots");
    for (auto [width, height] : {std::pair{960, 660}, std::pair{1280, 800}, std::pair{1920, 1080}})
    {
        cabin.setSize(width, height);
        auto *editor = find(cabin, "grid-panel");
        check(editor && editor->isVisible(), "grid open");
        for (auto *child : editor->getChildren())
            if (child->isVisible() && child->getComponentID().startsWith("grid-"))
                check(!child->getBounds().isEmpty() &&
                          editor->getLocalBounds().contains(child->getBounds()),
                      child->getComponentID().toRawUTF8());
        checkActiveLabel(button("grid-open-a"));
        capture(cabin, folder, "grid-" + juce::String(width));
    }
    click("grid-open-b");
    checkActiveLabel(button("grid-open-b"));
    check(bpm->getText().isEmpty() && button("grid-apply").getButtonText().contains("solo"),
          "temporary mode");
    input("120,00");
    click("grid-mark");
    click("grid-apply");
    click("grid-open-a");
    check(bpm->getText() == "128,50", "draft survives switching");
    click("grid-discard");
    click("grid-collapse");
    check(!button("grid-open-a").getToggleState(), "folding removes preview immediately");
    check(!find(cabin, "grid-panel")->isVisible(), "return to cabin");
    for (auto [width, height] : {std::pair{960, 660}, std::pair{1280, 800}, std::pair{1920, 1080}})
    {
        cabin.setSize(width, height);
        const auto compact = width == 960;
        const juce::Rectangle<int> lights{width / 2 - 42, compact ? 3 : (height > 800 ? 18 : 14),
                                          84, compact ? 16 : 18};
        for (const auto *child : cabin.getChildren())
            check(!child->isVisible() || !child->getBounds().intersects(lights),
                  "header beat lights fit between the controls");
        const auto lamps = cabin.createComponentSnapshot(lights);
        const int first = compact ? 18 : 13;
        const int step = compact ? 16 : 19;
        const int bottom = compact ? 13 : 14;
        check(lamps.getPixelAt(first + 2 * step, 3) == ui::style::kDeckA &&
                  lamps.getPixelAt(first, bottom) == ui::style::kDeckB &&
                  lamps.getPixelAt(first, 3) == ui::style::kRule,
              "discard A and apply B immediately restore beats three and one in the header");
        capture(cabin, folder, "grid-pulses-" + juce::String(width));
        capture(cabin, folder, "grid-bars-" + juce::String(width));
    }
    cabin.setSize(1280, 800);
    capture(cabin, folder, "grid-folded");
}

struct Workspace
{
    juce::File dir =
        juce::File::getCurrentWorkingDirectory().getNonexistentChildFile("grid-test", "");
    Workspace() { check(dir.createDirectory().wasOk(), "grid temp directory"); }
    ~Workspace() { dir.deleteRecursively(); }
};
} // namespace

void checkGrid()
{
    Workspace sandbox;
    SilentFile a(sandbox.dir, juce::String::fromUTF8("Silencio Ñ"), 44100, 16);
    SilentFile b(sandbox.dir, "Temporal", 48000, 24);
    const auto path =
        std::filesystem::path(sandbox.dir.getFullPathName().toStdString()) / "catalog.sqlite";
    {
        library::Catalog db(path);
        check(db.add({library::inspect(a.file.getFullPathName().toStdString(), true)}) == 1,
              "add silent grid fixture");
    }
    {
        Fixture f(path);
        synchronousEdits(f, a.file);
    }
    {
        Fixture f(path);
        restored(f, b.file);
    }
    {
        Fixture f(path);
        missing(f, a.file);
    }
    panel(path, a.file, b.file);
    temporaryToLibrary(path.parent_path() / "add.sqlite", b.file);
    brokenLibrary(path.parent_path() / "broken.sqlite", b.file);
    estimatedGrid();
    measuredGrid();
    upperPulseStrip();
    waveformZoomPixels();
    waveformAutoHeightPixels();
    overviewDynamics();
    denseOverviewGrid();
    loopMarkerPixels();
    barLineRendering();
    provisionalOverviewGrid();
    beatIndicators();
    headerLightPixels();
    guideGallery();
    loopGallery();
    std::cout
        << "PASS: grid edits, stale responses, same track, recovery, restore and native controls"
        << std::endl;
}
