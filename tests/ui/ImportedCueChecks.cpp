#include "PadFixture.h"

#include "domain/FileAnalysis.h"

#include <iostream>
#include <memory>

namespace
{
constexpr juce::uint32 kCueColour = 0xD65A91U;

auto hasCueSwatch(juce::TextButton &pad) -> bool
{
    const auto image = pad.createComponentSnapshot(pad.getLocalBounds());
    const auto colour = juce::Colour{0xFF000000U | kCueColour};
    for (int y = 0; y < image.getHeight(); ++y)
        for (int x = 0; x < image.getWidth(); ++x)
            if (image.getPixelAt(x, y) == colour)
                return true;
    return false;
}
} // namespace

void checkImportedCues()
{
    using namespace dj;
    using fixture::check;
    fixture::PadDeck deck{audio::Deck::a};
    deck.view.setSize(520, 350);
    deck.desk.load(deck.id, 0.);
    auto &state = deck.desk.live.decks[deck.index()];
    auto track = std::make_shared<library::Track>();
    auto tags = std::make_shared<library::FileAnalysis>();
    tags->cues[0] = library::FileCue{4.25, "Entrada", kCueColour};
    tags->cues[1] = library::FileCue{3., "Manual wins", kCueColour};
    tags->cues[2] = library::FileCue{4.5, "Corte", {}};
    track->fileTags = tags;
    state.markSource = track;
    state.importedCues = 1U | (1U << 2U);
    state.marks = {4.25, 2.5, 4.5};
    deck.tick();

    auto &hot = deck.pad(1);
    check(hot.getButtonText() == "1" && hot.getToggleState() && hasCueSwatch(hot),
          "imported cue keeps its pad number and existing selected state");
    check(hot.getTooltip().contains("Entrada") && hot.getDescription().contains("Entrada") &&
              hot.getDescription().contains(app::transitionTime(4.25)),
          "imported cue exposes its full name and time");
    check(!hasCueSwatch(deck.pad(2)) && !deck.pad(2).getTooltip().contains("Manual wins"),
          "a local cue does not inherit file colours or names from the same slot");
    check(!hasCueSwatch(deck.pad(3)) && deck.pad(3).getDescription().contains("Corte"),
          "a file cue without a colour still exposes its name");

    deck.mode().setSelectedId(2, juce::sendNotificationSync);
    deck.tick();
    check(!hasCueSwatch(hot) && !hot.getTooltip().contains("Entrada"),
          "switching away from Hot Cue clears colour and help");
    deck.mode().setSelectedId(1, juce::sendNotificationSync);
    deck.view.setDeckColours({2, 3});
    deck.tick();
    check(hasCueSwatch(hot), "deck palette changes preserve the cue's source colour");
    check(deck.desk.session.eject(deck.id), "eject the simulated source");
    deck.tick();
    check(!hasCueSwatch(hot) && !hot.getTooltip().contains("Entrada"),
          "eject removes a previous source's cue details");
    std::cout << "PASS: Imported Hot Cue names, accessible times, source colour and reset\n";
}
