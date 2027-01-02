#include "features/library/TrackBrowser.h"

#include "app/Text.h"

#include <algorithm>
#include <utility>

namespace dj::ui
{
auto TrackBrowser::trackTone(const library::Track *track) -> int
{
    return track && track->status == library::Status::available && track->analysis &&
                   library::validKey(track->analysis->key)
               ? track->analysis->key
               : -1;
}

void TrackBrowser::toggleFifths()
{
    fifthsOpen = !fifthsOpen;
    // The arrangement view can leave less than one compact wheel below the toolbar.
    if (fifthsOpen && docked && !expanded() && getHeight() < 134)
        setExpanded(true);
    if (fifthsOpen && source.kind != Origin::temporary)
        searchPage(false);
    updateFooter();
    if (fifthsOpen)
        fifths.focusWheel();
    else if (fifthsToggle.isShowing())
        fifthsToggle.grabKeyboardFocus();
}

void TrackBrowser::setTone(std::optional<int> tone)
{
    if (query.tone == tone || (tone && *tone != -1 && !library::validKey(*tone)))
        return;
    leaveSources();
    drag.token.clear();
    if (!query.tone && tone)
        toneReturn =
            ToneReturn{source, query.text, table.selectionKey(), selectedFile(), query.history};

    const bool temporary = source.kind == Origin::temporary;
    preferred = juce::File{};
    restoreToneRow = 0;
    if (!tone)
    {
        const auto previous = std::exchange(toneReturn, {});
        if (previous && previous->origin == source && previous->text == query.text &&
            previous->history == query.history)
        {
            if (!temporary)
                restoreToneRow = previous->row;
            else if (std::ranges::find(tracks, previous->file) != tracks.end())
                preferred = previous->file;
        }
    }
    query.tone = tone;
    ordering = false;
    searchPage();
}

void TrackBrowser::updateWheel()
{
    const auto action =
        fifthsOpen ? tr("Ocultar círculo de quintas") : tr("Mostrar círculo de quintas");
    const auto description =
        query.tone ? action + tr(" · Filtro por ") + toneName(*query.tone) : action;
    fifthsToggle.setTitle(description);
    fifthsToggle.setTooltip(description);
    fifthsToggle.setButtonText(query.tone ? tr("Quintas ·") : tr("Quintas"));
    fifthsToggle.setToggleState(fifthsOpen || query.tone.has_value(), juce::dontSendNotification);
    if (!fifthsOpen)
        return;
    const bool temporary = source.kind == Origin::temporary;
    const bool unopened = source.kind == Origin::history && !query.history;
    const bool busy = temporary ? scanning : libraryModel.searching;
    const auto *track = temporary ? folderTrack(selectedFile()) : selectedTrack();
    const bool selected = track || (temporary && selectedFile() != juce::File{});
    const auto &counts = temporary ? folderTones : libraryModel.page.tones;
    fifths.show(unopened ? library::ToneCounts{} : counts, query.tone,
                selected ? std::optional{trackTone(track)} : std::nullopt, busy && !unopened);
}

void TrackBrowser::updateWheelDecks(const app::ViewState &view)
{
    const auto a = libraryModel.deckTone(view, 0);
    const auto b = libraryModel.deckTone(view, 1);
    fifths.showDecks({view.tracks[0].name, view.tracks[1].name}, {a.key, b.key},
                     {a.between, b.between});
}

void TrackBrowser::layoutWheel(juce::Rectangle<int> &area)
{
    table.setFifthsVisible(fifths.isVisible());
    if (!fifths.isVisible())
        return;
    const auto width = std::min(FifthsWheel::preferredWidth(area.getHeight()), area.getWidth() / 2);
    fifths.setBounds(area.removeFromLeft(width));
}
} // namespace dj::ui
