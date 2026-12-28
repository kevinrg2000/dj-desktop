#include "../audio/devices/TestBackend.h"
#include "SilentCabin.h"
#include "app/OutputPreferences.h"
#include "app/SessionText.h"
#include "app/Text.h"
#include "ui/OutputPanel.h"

#include <memory>
#include <stdexcept>
#include <utility>

namespace
{
using dj::audio::OutputSettings;
using dj::audio::test::TestBackend;
using dj::ui::OutputPanel;

void require(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}

struct Rig
{
    Rig() : Rig(std::make_unique<TestBackend>()) {}
    explicit Rig(std::unique_ptr<TestBackend> type)
        : backend(*type), output(engine, std::move(type))
    {
    }

    dj::audio::Engine engine;
    TestBackend &backend;
    dj::audio::StereoOutput output;
};

template <typename Control> auto byOrder(OutputPanel &panel, int order) -> Control &
{
    for (auto *child : panel.getChildren())
    {
        if (child->getExplicitFocusOrder() == order)
            if (auto *control = dynamic_cast<Control *>(child))
                return *control;
    }
    throw std::runtime_error("Missing output control in keyboard order");
}

struct Panel
{
    explicit Panel(Rig &rig) : view(rig.output) {}

    void chooseDevice(const juce::String &name)
    {
        for (int i = 0; i < device.getNumItems(); ++i)
        {
            if (device.getItemText(i) == name)
            {
                device.setSelectedItemIndex(i, juce::sendNotificationSync);
                return;
            }
        }
        throw std::runtime_error("Output device was not listed");
    }

    void chooseUsb()
    {
        chooseDevice("USB");
        require(pair.getNumItems() == 2 && pair.getSelectedId() == 0 && !apply.isEnabled(),
                "Four-channel output must require a manual stereo pair");
        pair.setSelectedId(3, juce::sendNotificationSync);
        require(apply.isEnabled(), "Channels 3-4 should allow automatic rate and buffer");
    }

    OutputPanel view;
    juce::ComboBox &device = byOrder<juce::ComboBox>(view, 1);
    juce::Button &refresh = byOrder<juce::Button>(view, 2);
    juce::ComboBox &pair = byOrder<juce::ComboBox>(view, 3);
    juce::ComboBox &rate = byOrder<juce::ComboBox>(view, 4);
    juce::ComboBox &buffer = byOrder<juce::ComboBox>(view, 5);
    juce::ComboBox &cue = byOrder<juce::ComboBox>(view, 6);
    juce::Button &disconnect = byOrder<juce::Button>(view, 7);
    juce::Button &cancel = byOrder<juce::Button>(view, 8);
    juce::Button &apply = byOrder<juce::Button>(view, 9);

    auto cueOption(const juce::String &prefix) -> int
    {
        for (int i = 0; i < cue.getNumItems(); ++i)
            if (cue.getItemText(i).startsWith(prefix) ||
                cue.getItemText(i).endsWith(juce::String::fromUTF8(" · ") + prefix))
                return cue.getItemId(i);
        return 0;
    }

    auto label(const juce::String &id) -> juce::String
    {
        auto *component = dynamic_cast<juce::Label *>(view.findChildWithID(id));
        require(component, "Missing accessible output status");
        return component->getText();
    }
};

void automaticNegotiation()
{
    Rig rig;
    const auto &hw = rig.backend.hw;
    {
        Panel panel(rig);
        require(panel.device.getSelectedId() == 0 && !panel.apply.isEnabled(),
                "An offline panel must wait for an explicit choice");
        panel.chooseDevice("Desk");
        require(panel.pair.getSelectedId() == 1 && panel.apply.isEnabled(),
                "A stereo-only device should propose its sole pair");
        require(hw.opens == 0, "Selecting a device must not open it");
        panel.apply.onClick();
        require(hw.requestedRate == 0 && hw.requestedFrames == 0, "Expected negotiated defaults");
        require(rig.output.settings() == OutputSettings{"Desk", 48000, 128, 0},
                "Desk must display its negotiated format");
    }
    Panel panel(rig);
    require(!panel.apply.isEnabled(), "The active route has no changes to apply");
    panel.chooseUsb();
    panel.chooseDevice("Desk");
    require(!panel.apply.isEnabled(), "Returning to current device must preserve its settings");
    panel.chooseUsb();
    panel.apply.onClick();
    require(hw.requestedRate == 0 && hw.requestedFrames == 0, "USB must request automatic values");
    require(rig.output.settings() == OutputSettings{"USB", 48000, 128, 2},
            "USB must negotiate on the selected pair");
}

void confirmDisconnect()
{
    Rig rig;
    require(rig.output.open({}).isEmpty(), "Open initial stereo output");
    {
        Panel panel(rig);
        panel.disconnect.onClick();
        require(panel.apply.isEnabled() && rig.engine.snapshot().connected, "Await confirmation");
        panel.disconnect.onClick();
        require(!panel.apply.isEnabled(), "Withdraw disconnection request");
        panel.disconnect.onClick();
        panel.cancel.onClick();
        require(rig.engine.snapshot().connected, "Cancel must leave current route open");
    }
    {
        Panel panel(rig);
        panel.disconnect.onClick();
        panel.apply.onClick();
        require(!rig.engine.snapshot().connected, "Confirmed disconnect must stop output");
    }
    Panel offline(rig);
    rig.backend.changed();
    rig.output.poll();
    offline.refresh.onClick();
    require(!offline.apply.isEnabled() && !offline.disconnect.isEnabled() &&
                offline.device.getSelectedId() == 0 && rig.backend.hw.opens == 1,
            "Refreshing after disconnect must not select or reopen a device");
}

enum class Loss
{
    device,
    pair,
    renamedPair,
    rate,
    buffer
};

auto removeOption(Rig &rig, Panel &panel, Loss loss) -> juce::ComboBox &
{
    auto &hw = rig.backend.hw;
    switch (loss)
    {
    case Loss::device:
        hw.names.removeString("USB");
        return panel.device;
    case Loss::pair:
        hw.usbChannels = juce::StringArray{"1", "2"};
        return panel.pair;
    case Loss::renamedPair:
        hw.usbChannels.set(2, "Different output");
        return panel.pair;
    case Loss::rate:
        hw.usbRates.removeAllInstancesOf(44100.0);
        return panel.rate;
    case Loss::buffer:
        hw.usbBuffers.removeAllInstancesOf(256);
        return panel.buffer;
    }
    throw std::runtime_error("Unknown device change");
}

void staleSelection(Loss loss, bool applyImmediately)
{
    Rig rig;
    require(rig.output.open({}).isEmpty(), "Open healthy output");
    const auto active = rig.output.settings();
    Panel panel(rig);
    panel.chooseUsb();
    panel.rate.setSelectedItemIndex(0, juce::sendNotificationSync);
    panel.buffer.setSelectedItemIndex(1, juce::sendNotificationSync);
    require(panel.apply.isEnabled(), "Explicit USB settings should be available");
    auto &invalid = removeOption(rig, panel, loss);
    rig.backend.changed();
    if (applyImmediately)
    {
        panel.apply.onClick();
        require(!panel.apply.isEnabled(), "Reject a stale candidate during Apply");
    }
    for (int pass = 0; pass < 2; ++pass)
    {
        panel.refresh.onClick();
        require(invalid.getSelectedId() == 0 && !panel.apply.isEnabled(),
                "Refreshing twice must not substitute a missing setting with a default");
        require(rig.output.settings() == active && rig.backend.hw.opens == 1 &&
                    rig.backend.hw.stops == 0 && rig.engine.snapshot().connected,
                "Preserve the healthy route after the candidate changes");
    }
}

void unplugAndReturn()
{
    Rig rig;
    require(rig.output.open({}).isEmpty(), "Open route before device removal");
    Panel panel(rig);
    rig.backend.hw.names.removeString("Desk");
    rig.backend.changed();
    rig.output.poll();
    panel.refresh.onClick();
    require(!rig.engine.snapshot().connected && !panel.apply.isEnabled(),
            "Device removal must not switch to USB");
    rig.backend.hw.names.add("Desk");
    rig.backend.changed();
    rig.output.poll();
    panel.refresh.onClick();
    require(panel.device.getSelectedId() == 0 && !panel.apply.isEnabled() &&
                rig.backend.hw.opens == 1 && !rig.engine.snapshot().connected,
            "The returning device must wait for explicit reconnection");
}

void sharedMonitor()
{
    Rig rig;
    require(rig.output.open({"USB", 48000, 128, 0}).isEmpty(), "Open four-channel master");
    Panel panel(rig);
    const auto shared = panel.cueOption("Misma interfaz");
    require(shared != 0 && panel.cue.isItemEnabled(shared) && panel.cueOption("USB") == 0,
            "Same device is offered only as a shared 3-4 route");
    panel.cue.setSelectedId(shared, juce::sendNotificationSync);
    require(panel.label("output-warning").contains("pausar") && panel.apply.isEnabled(),
            "Switching the master channel mask warns that both decks pause");
    panel.apply.onClick();
    require(rig.output.settings() == OutputSettings{"USB", 48000, 128, 0, true},
            "Shared 3-4 uses only the monitor flag");
    Panel next(rig);
    require(next.label("output-cue-route").contains("USB"), "Display active shared prelisten");
    next.pair.setSelectedId(3, juce::sendNotificationSync);
    require(!next.cue.isItemEnabled(shared) && next.cue.getSelectedId() != shared,
            "Master on 3-4 prevents sharing the same pair");
}

void externalMonitor()
{
    using dj::audio::Deck;
    using dj::fixture::renderSilentBlock;
    Rig rig;
    auto &hw = rig.backend.hw;
    hw.names.add("Phones");
    require(rig.output.open({}).isEmpty(), "Open master before adding headphones");
    auto track = std::make_unique<dj::audio::Track>();
    track->sampleRateHz = 48000;
    track->left.resize(48000);
    track->right.resize(48000);
    require(rig.engine.load(Deck::a, std::move(track)) && rig.engine.play(Deck::a),
            "Prepare silent playback on the simulated route");
    renderSilentBlock(hw);

    Panel panel(rig);
    const auto phones = panel.cueOption("Phones");
    require(phones != 0 && panel.cueOption("Desk") == 0 &&
                !panel.cue.isItemEnabled(panel.cueOption("Misma interfaz")),
            "List a distinct stereo device and preserve channel constraints");
    panel.cue.setSelectedId(phones, juce::sendNotificationSync);
    require(panel.label("output-warning").contains("mantiene") && panel.apply.isEnabled(),
            "External prelisten change promises to retain the master");
    hw.names.move(hw.names.indexOf("Phones"), 0);
    panel.refresh.onClick();
    require(panel.cue.getSelectedId() == panel.cueOption("Phones"), "Preserve identity on refresh");
    const auto captures = juce::File::getCurrentWorkingDirectory().getChildFile("output-screens");
    require(captures.createDirectory().wasOk(), "Create output screenshot directory");
    dj::fixture::capture(panel.view, captures, "output-external-pending");
    panel.apply.onClick();
    const auto active = rig.output.settings();
    require(active.headphones == "Phones" && !active.monitor && hw.opens == 1 && hw.stops == 0 &&
                rig.backend.phones.opens == 1,
            "Open the first pair of the alternate device without reopening the master");
    const auto before = rig.engine.snapshot();
    renderSilentBlock(hw);
    const auto after = rig.engine.snapshot();
    require(after.decks[0].playRequested && after.clockFrames > before.clockFrames,
            "The master clock and playback continue across the change");
    const auto session = dj::app::detail::sessionView(rig.output, after, {}, {}, {});
    require(session.monitorAvailable && session.route.contains("PFL Phones"),
            "Cabin announces the external PFL route and makes prelisten available");

    Panel current(rig);
    require(current.label("output-master-route").contains("Desk") &&
                current.label("output-cue-route").contains("Phones"),
            "Display the distinct active routes");
    dj::fixture::capture(current.view, captures, "output-external");
    current.cue.setSelectedId(current.cueOption("Desactivada"), juce::sendNotificationSync);
    current.apply.onClick();
    require(rig.output.settings().headphones.isEmpty() && hw.stops == 0 &&
                rig.engine.snapshot().decks[0].playRequested && rig.backend.phones.stops == 1,
            "Removing the external pair also preserves playback");
}

void replacedExternalChoice()
{
    Rig rig;
    auto &hw = rig.backend.hw;
    hw.names.add("Phones");
    require(rig.output.open({}).isEmpty(), "Open healthy master");
    Panel panel(rig);
    panel.cue.setSelectedId(panel.cueOption("Phones"), juce::sendNotificationSync);
    require(panel.apply.isEnabled(), "External device selected");
    hw.names.removeString("Phones");
    rig.backend.changed();
    panel.apply.onClick();
    for (int pass = 0; pass < 2; ++pass)
    {
        panel.refresh.onClick();
        require(panel.cue.getSelectedId() == 0 && !panel.apply.isEnabled() && hw.stops == 0,
                "Repeated refresh must not substitute another headphone device");
    }
}

void alternateHeadphonePair()
{
    using dj::channelPair;
    Rig rig;
    auto &hw = rig.backend.hw;
    auto &phones = rig.backend.phones;
    hw.names.add("Phones");
    hw.usbRates.add(88200.0);
    phones.defaultRate = 44100.0;
    phones.phoneChannels = juce::StringArray{"1", "2", "3", "4"};
    require(rig.output.open({"USB", 88200.0, 128, 0, false, "Phones", 0}).isEmpty(),
            "Open an independent 44.1 kHz cue beside the 88.2 kHz master");

    Panel panel(rig);
    const auto second = juce::String::fromUTF8("3–4 · Phones");
    const auto first = juce::String::fromUTF8("1–2 · Phones");
    require(panel.cueOption(first) != 0 && panel.cueOption(second) != 0 &&
                panel.cue.getSelectedId() == panel.cueOption(first),
            "Show both complete stereo pairs by channel before the device name");
    panel.cue.setSelectedId(panel.cueOption(second), juce::sendNotificationSync);
    require(panel.label("output-cue-route").endsWith(first) && panel.apply.isEnabled() &&
                panel.cue.getTooltip().contains(second) &&
                panel.cue.getDescription().contains(second),
            "Pending pair has accessibility details while the header retains the active pair");
    hw.names.move(hw.names.indexOf("Phones"), 0);
    panel.refresh.onClick();
    require(panel.cue.getText() == second, "Refresh preserves the channel index as well as device");
    panel.apply.onClick();
    const auto current = rig.output.settings();
    require(current.headphones == "Phones" && current.headphoneFirstChannel == 2 && hw.opens == 1 &&
                hw.stops == 0 && phones.opens == 2 && phones.requestedMask[2] &&
                phones.requestedMask[3] && phones.requestedMask.countNumberOfSetBits() == 2,
            "Applying 3-4 updates only the headphone device with exactly two output channels");
    const auto session =
        dj::app::detail::sessionView(rig.output, rig.engine.snapshot(), {}, {}, {});
    require(session.monitorAvailable && session.route.contains("PFL Phones " + channelPair(2)),
            "Cabin displays the actual alternate headphone pair");
    Panel active(rig);
    require(active.label("output-cue-route").endsWith(second), "Header displays active pair 3-4");
    const auto gallery = juce::File::getCurrentWorkingDirectory().getChildFile("output-screens");
    require(gallery.createDirectory().wasOk(), "Create headphone pair screenshot folder");
    dj::fixture::capture(active.view, gallery, "output-external-pair-3-4");
}

void lostHeadphonePair(bool renamed)
{
    Rig rig;
    auto &hw = rig.backend.hw;
    auto &phones = rig.backend.phones;
    hw.names.add("Phones");
    phones.phoneChannels = juce::StringArray{"1", "2", "3", "4"};
    require(rig.output.open({"Desk", 48000., 128, 0, false, "Phones", 0}).isEmpty(),
            "Open an active cue on the first pair");
    Panel panel(rig);
    const auto second = juce::String::fromUTF8("3–4 · Phones");
    panel.cue.setSelectedId(panel.cueOption(second), juce::sendNotificationSync);
    require(panel.apply.isEnabled(), "Prepare the alternate pair before it changes");
    if (renamed)
        phones.phoneChannels.set(2, "Replacement channel");
    else
        phones.phoneChannels.remove(3);
    rig.backend.changed();
    panel.apply.onClick();
    panel.refresh.onClick();
    require(panel.cue.getSelectedId() == 0 && !panel.apply.isEnabled() &&
                panel.label("output-error").contains("ya no") &&
                (panel.cueOption(second) != 0) == renamed &&
                panel.cueOption(juce::String::fromUTF8("1–2 · Phones")) != 0 &&
                rig.output.settings().headphoneFirstChannel == 0 && phones.opens == 1 &&
                hw.stops == 0,
            "Pair disappearance or rename avoids fallback, preserves active routing and needs "
            "reselection");
}
#include "OutputPreferencesChecks.h"
} // namespace

void checkOutputPanel()
{
    automaticNegotiation();
    confirmDisconnect();
    for (auto loss : {Loss::device, Loss::pair, Loss::renamedPair, Loss::rate, Loss::buffer})
    {
        staleSelection(loss, false);
        staleSelection(loss, true);
    }
    unplugAndReturn();
    sharedMonitor();
    externalMonitor();
    replacedExternalChoice();
    alternateHeadphonePair();
    lostHeadphonePair(false);
    lostHeadphonePair(true);
    savedAutomatic();
    savedManual();
    missingSavedPhones();
    savedUnicodeAndDisconnect();
    saveAndOpenFailures();
    unreadableSavedOutput();
}
