#pragma once

#include "ui/CabinetStyle.h"

#include <array>
#include <functional>

namespace dj::ui::browserDialog
{
void readOnly(juce::Component &, const juce::String &, const juce::String &, const juce::String &);
void confirm(juce::Component &owner, juce::String title, juce::String message, juce::String action,
             std::function<void()> accepted);
void text(juce::Component &owner, juce::String title, juce::String message, juce::String initial,
          std::function<void(juce::String)> accepted);
void choose(juce::Component &owner, juce::String title, juce::String message,
            juce::StringArray choices, std::function<void(int)> accepted);
void decks(juce::Component &owner, juce::String title, juce::String message, juce::String action,
           const std::array<juce::String, 2> &names, const std::array<bool, 2> &enabled,
           std::function<void(bool, bool)> accepted);
} // namespace dj::ui::browserDialog
