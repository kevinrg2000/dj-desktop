#pragma once
#include "features/midi/MidiBindings.h"
#include <functional>
#include <juce_audio_basics/juce_audio_basics.h>

namespace dj::app
{
class LiveControls;
}
namespace dj::audio
{
struct Snapshot;
}
namespace dj::midi
{
// Message-thread feedback. Native lamp locations never follow learned input assignments.
class MixtrackLights final
{
  public:
    using Send = std::function<void(const juce::MidiMessage &)>;
    void attach(Send);
    void detach();
    void update(const app::LiveControls &, const audio::Snapshot &, const MidiBindings &);

  private:
    void emit(int status, int number, int value);
    void deckLights(int index, const app::LiveControls &, const audio::Snapshot &,
                    const MidiBindings &);
    Send send;
    // Notes on channels 1,2,5,6,9,10 and meter CCs on channels 1,2.
    std::array<std::array<int, 65>, 12> last{};
};
} // namespace dj::midi
