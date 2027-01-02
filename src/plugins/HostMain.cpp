#include "PluginRunner.h"
#include "SharedExchange.h"
#include <CoreFoundation/CoreFoundation.h>

namespace
{
using namespace dj::plugins;

// The non-interactive entry point doubles as an end-to-end test of the installed
// helper. Only a single, explicitly named effect can be activated this way.
class DirectSession final
{
  public:
    explicit DirectSession(dj::audio::PluginExchange &shared) : link(shared), runner(shared) {}
    auto run(const juce::String &argument) -> int
    {
        const bool deckB = argument.startsWith("--fx-b=");
        if (!deckB && !argument.startsWith("--fx-a="))
            return 2;
        const auto id = argument.substring(7);
        auto choices = juce::Array<juce::PluginDescription>{};
        if (id.startsWith("AudioUnit:Effects/aufx,"))
        {
            for (const auto &item : PluginLoader::audioUnits())
                if (item.fileOrIdentifier == id)
                    choices.add(item);
        }
        else if (juce::File::isAbsolutePath(id))
            choices = PluginLoader::vst3(juce::File(id));
        if (choices.size() != 1)
            return 4;
        juce::String error;
        if (!runner.load(choices.getReference(0), error) || !runner.start(deckB))
            return 5;
        // A console child does not have an NSApplication dispatch loop. Pump
        // the main CF run loop for AU notifications without showing a window.
        while (!link.quit.load() && getppid() != 1 && runner.active())
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, .02, false);
        return link.quit.load() ? 0 : 6;
    }

  private:
    dj::audio::PluginExchange &link;
    PluginRunner runner;
};
} // namespace

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    auto *link = dj::plugins::mapExchange(dj::plugins::kSharedDescriptor);
    if (!link)
        return 3;
    close(dj::plugins::kSharedDescriptor);
    juce::ScopedJuceInitialiser_GUI gui;
    const auto argument = juce::String::fromUTF8(argv[1]);
    const int result = DirectSession(*link).run(argument);
    link->token.store(0);
    munmap(link, sizeof(*link));
    return result;
}
