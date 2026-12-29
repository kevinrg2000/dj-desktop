#pragma once

#include "app/LiveControls.h"
#include "domain/BeatGrid.h"

namespace dj::library
{
class Library;
}

namespace dj::app
{
struct GridEdit
{
    grid::BeatGrid draft, applied;
    std::shared_ptr<const wave::Waveform> waveform;
    juce::String name, notice;
    unsigned rate{};
    std::int64_t frames{}, position{};
    std::uint64_t generation{};
    int detectedBpm100{}, taps{};
    [[nodiscard]] auto nextBars(double cursor, int bars) const -> std::optional<grid::FrameWindow>;
    [[nodiscard]] auto estimated() const -> grid::BeatGrid
    {
        if (!waveform || !detectedBpm100)
            return {detectedBpm100};
        grid::BeatGrid result{detectedBpm100, waveform->firstBeatFrame};
        if (!waveform->beatFrames.empty())
            result.beatFrames = {waveform, &waveform->beatFrames};
        return result;
    }
    bool available{}, catalogued{}, dirty{}, saving{}, mono{}, corrected{}, resetting{},
        temporary{};
};

// UI thread only. A deck owns its preview until a different load is acknowledged.
class GridStudio final
{
  public:
    using Deck = audio::Deck;
    GridStudio(Session &, LiveControls &, library::Library &,
               LiveControls::TapClock clock = juce::Time::getMillisecondCounterHiRes);
    void update(const ViewState &);
    void select(Deck id) { selected = id; }
    auto deck() const -> Deck { return selected; }
    auto edit(Deck id) const -> const GridEdit &
    {
        return slots[static_cast<std::size_t>(id)].view;
    }
    auto current() const -> const GridEdit & { return edit(selected); }
    void setBpm(int hundredths);
    void mark();
    void clearMark();
    void nudge(int milliseconds);
    void tap();
    void seek(std::int64_t frame);
    void apply();
    void discard();
    void reset();

  private:
    struct Slot
    {
        GridEdit view;
        std::optional<library::Track> source;
        std::array<double, 8> tapTimes{};
        std::uint64_t request{};
        bool blocked{};
    };
    auto slot() -> Slot & { return slots[static_cast<std::size_t>(selected)]; }
    void sync(std::size_t, const TrackInfo &);
    void accept(Deck, std::optional<grid::BeatGrid>);
    void preview(grid::BeatGrid);
    auto editable() -> bool;
    Session &session;
    LiveControls &live;
    library::Library &catalog;
    LiveControls::TapClock tapClock;
    std::array<Slot, 2> slots;
    Deck selected{};
};
} // namespace dj::app
