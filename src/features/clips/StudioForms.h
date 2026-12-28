#pragma once

#include "domain/Arrangement.h"
#include <functional>
#include <optional>

namespace juce
{
class Component;
class String;
class ComboBox;
} // namespace juce
namespace dj::app
{
class ClipStudio;
class Session;
} // namespace dj::app
namespace dj::ui
{
void showSoundForm(juce::Component &parent, app::ClipStudio &, app::Session &, int source);
void showOutputForm(juce::Component &parent, app::ClipStudio &, app::Session &, int target,
                    bool sequence);
void populateStudioRange(juce::ComboBox &first, juce::ComboBox &last, int bars,
                         clips::BarRange defaults);
auto studioRangeDuration(clips::BarRange, int bpm100) -> juce::String;
void showSamplerForm(juce::Component &, app::ClipStudio &, app::Session &, bool sequence,
                     std::function<void(juce::String)> assigned);
void showPreviewRangeForm(juce::Component &parent, app::ClipStudio &studio, bool sequence,
                          std::optional<clips::BarRange> requested,
                          std::function<juce::String(std::optional<clips::BarRange>)> accepted);
} // namespace dj::ui
