#pragma once

#include "app/PadShelf.h"
#include "app/Text.h"
#include "ui/CabinetStyle.h"

#include <algorithm>
#include <array>

namespace dj::ui
{
class StudioSamplerTargets final : public juce::Component
{
  public:
    StudioSamplerTargets()
    {
        setFocusContainerType(FocusContainerType::focusContainer);
        for (std::size_t i = 0; i < decks.size(); ++i)
        {
            auto &button = decks[i];
            button.setComponentID(i ? "clips-sampler-deck-b" : "clips-sampler-deck-a");
            button.setExplicitFocusOrder(static_cast<int>(i + 1));
            addAndMakeVisible(button);
        }
        bank.setComponentID("clips-sampler-bank");
        bank.setTitle(tr("Banco de Sampler"));
        bank.setExplicitFocusOrder(3);
        for (unsigned i = 1; i <= app::PadShelf::kBanks; ++i)
            bank.addItem(bankName(i), static_cast<int>(i));
        addAndMakeVisible(bank);
        for (std::size_t i = 0; i < pads.size(); ++i)
        {
            auto &button = pads[i];
            button.setComponentID("clips-sampler-pad-" + juce::String(static_cast<int>(i + 1)));
            button.setExplicitFocusOrder(static_cast<int>(i + 4));
            addAndMakeVisible(button);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds();
        auto deckRow = area.removeFromTop(30);
        decks[0].setBounds(deckRow.removeFromLeft(70).withTrimmedRight(4));
        decks[1].setBounds(deckRow.removeFromLeft(70));
        deckRow.removeFromLeft(8);
        bank.setBounds(deckRow.removeFromLeft(128));
        area.removeFromTop(4);
        for (int row = 0; row < 2; ++row)
        {
            auto line = area.removeFromTop(area.getHeight() / (2 - row));
            for (int col = 0; col < 4; ++col)
                pads[static_cast<std::size_t>(row * 4 + col)].setBounds(
                    line.removeFromLeft(line.getWidth() / (4 - col)).reduced(2));
        }
    }

    auto keyPressed(const juce::KeyPress &key) -> bool override
    {
        const auto delta = key.isKeyCode(juce::KeyPress::leftKey)    ? -1
                           : key.isKeyCode(juce::KeyPress::rightKey) ? 1
                           : key.isKeyCode(juce::KeyPress::upKey)    ? -4
                           : key.isKeyCode(juce::KeyPress::downKey)  ? 4
                                                                     : 0;
        if (!delta)
            return false;
        const auto focused =
            std::ranges::find_if(pads, [](const auto &pad) { return pad.hasKeyboardFocus(false); });
        if (focused == pads.end())
            return false;
        const auto next = static_cast<int>(focused - pads.begin()) + delta;
        if (juce::isPositiveAndBelow(next, static_cast<int>(pads.size())) &&
            pads[static_cast<std::size_t>(next)].isEnabled())
            pads[static_cast<std::size_t>(next)].grabKeyboardFocus();
        return true;
    }

    static auto bankName(unsigned number) -> juce::String
    {
        return tr("Banco ") + juce::String(static_cast<int>(number));
    }

    FocusedComboBox bank;
    std::array<CabinButton, 2> decks{CabinButton{"A"}, CabinButton{"B"}};
    std::array<CabinButton, audio::kSampleSlotCount> pads;
};
} // namespace dj::ui
