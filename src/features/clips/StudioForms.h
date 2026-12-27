#pragma once

namespace juce
{
class Component;
}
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
} // namespace dj::ui
