#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace dj::ui
{
inline constexpr int kFavoriteCellWidth{26};
void drawFavoriteStar(juce::Graphics &, juce::Rectangle<int>, bool filled);
} // namespace dj::ui
