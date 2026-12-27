// Included inside the anonymous namespace of OutputPanelChecks.cpp to reuse its simulated rig.
struct SavedOutput
{
    juce::File folder =
        juce::File::getCurrentWorkingDirectory().getNonexistentChildFile("output-preferences", {});
    juce::File file = folder.getChildFile("output.json");
    dj::app::OutputPreferences preferences{file};

    SavedOutput() { require(folder.createDirectory().wasOk(), "Create isolated settings"); }
    ~SavedOutput() { folder.deleteRecursively(); }

    void bind(Rig &rig, Panel &panel)
    {
        panel.view.onApplied = [&rig, this](const auto &choice)
        { return preferences.save(rig.output, choice); };
    }

    auto text() const -> juce::String
    {
        require(file.existsAsFile(), "Successful output confirmation must save preferences");
        return file.loadFileAsString();
    }
};

void addSavedHeadphones(SavedOutput &saved, Rig &rig)
{
    auto track = std::make_unique<dj::audio::Track>();
    track->sampleRateHz = 48000;
    track->left.resize(48000);
    track->right.resize(48000);
    require(rig.engine.load(dj::audio::Deck::a, std::move(track)) &&
                rig.engine.play(dj::audio::Deck::a),
            "Start silent master before changing only headphones");
    dj::fixture::renderSilentBlock(rig.backend.hw);
    const auto prior = rig.engine.snapshot();
    const auto opens = rig.backend.hw.opens;
    const auto stops = rig.backend.hw.stops;
    Panel cueOnly(rig);
    saved.bind(rig, cueOnly);
    cueOnly.cue.setSelectedId(cueOnly.cueOption("Phones"), juce::sendNotificationSync);
    cueOnly.apply.onClick();
    dj::fixture::renderSilentBlock(rig.backend.hw);
    const auto after = rig.engine.snapshot();
    require(rig.backend.hw.opens == opens && rig.backend.hw.stops == stops &&
                after.decks[0].playRequested && after.clockFrames > prior.clockFrames,
            "Adding Phones leaves the negotiated master and playback running");
}

void savedExternalPair()
{
    SavedOutput saved;
    Rig source;
    const juce::StringArray channels{"Main L", "Main R", "Cue L", "Cue R"};
    source.backend.hw.names.add("Phones");
    source.backend.phones.phoneChannels = channels;
    const OutputSettings choice{"Desk", 0, 0, 0, false, "Phones", 2};
    require(source.output.open(choice).isEmpty() &&
                saved.preferences.save(source.output, choice).isEmpty(),
            "Save the second stereo pair of an independent device");
    const auto original = saved.text();
    const auto data = juce::JSON::parse(original);
    const auto *cue = data["cue"].getArray();
    require(data["headphoneFirstChannel"].isInt() &&
                static_cast<int>(data["headphoneFirstChannel"]) == 2 && cue && cue->size() == 2 &&
                (*cue)[0].toString() == "Cue L" && (*cue)[1].toString() == "Cue R",
            "Persist the second pair index and both channel names");
    Rig restart;
    restart.backend.hw.names.add("Phones");
    restart.backend.phones.phoneChannels = channels;
    require(saved.preferences.restore(restart.output).isEmpty() &&
                restart.output.selection() == choice && saved.text() == original,
            "Restore exactly the second pair without rewriting preferences");
    for (const auto &changed :
         {juce::StringArray{"Main L", "Main R"}, juce::StringArray{"Main L", "Main R", "Cue L"},
          juce::StringArray{"Main L", "Main R", "Cue R", "Cue L"}})
    {
        Rig unavailable;
        unavailable.backend.hw.names.add("Phones");
        unavailable.backend.phones.phoneChannels = changed;
        require(saved.preferences.restore(unavailable.output).isNotEmpty() &&
                    unavailable.output.settings() == OutputSettings{"Desk", 48000, 128, 0} &&
                    unavailable.backend.phones.opens == 0 && saved.text() == original,
                "A missing or renamed cue pair preserves the master and never opens pair one");
    }
}

void savedAutomatic()
{
    SavedOutput saved;
    {
        Rig rig;
        require(saved.preferences.restore(rig.output).isEmpty() &&
                    rig.output.settings().name == "Desk" && !saved.file.exists(),
                "Missing preferences use the default without saving it");
        rig.backend.hw.names.add("Phones");
        Panel panel(rig);
        saved.bind(rig, panel);
        panel.chooseUsb();
        panel.apply.onClick();
        const auto initial = juce::JSON::parse(saved.text());
        require(static_cast<double>(initial["rate"]) == 0 &&
                    static_cast<int>(initial["frames"]) == 0,
                "Applying the master initially saves automatic rate and buffer");
        addSavedHeadphones(saved, rig);
        require(rig.output.settings() == OutputSettings{"USB", 48000, 128, 2, false, "Phones"},
                "Apply external headphones to the automatic USB master");
    }
    const auto original = saved.text();
    const auto json = juce::JSON::parse(original);
    const auto version = json.getProperty("version", {});
    require(json.isObject() && version.isInt() && static_cast<int>(version) == 2 &&
                !original.trim().containsChar('\n') && static_cast<double>(json["rate"]) == 0 &&
                static_cast<int>(json["frames"]) == 0,
            "Changing only Phones keeps the compact saved master settings automatic");
    Rig restarted;
    auto &hw = restarted.backend.hw;
    hw.names = juce::StringArray{"Phones", "Desk", "USB"};
    hw.defaultRate = 44100;
    hw.defaultFrames = 256;
    restarted.backend.phones.defaultRate = 44100;
    restarted.backend.phones.defaultFrames = 256;
    require(saved.preferences.restore(restarted.output).isEmpty(), "Restore by name reordered");
    require(restarted.output.settings() == OutputSettings{"USB", 44100, 256, 2, false, "Phones"} &&
                hw.requestedRate == 0 && hw.requestedFrames == 0 && saved.text() == original &&
                !restarted.engine.snapshot().decks[0].playRequested &&
                !restarted.engine.snapshot().decks[1].playRequested,
            "Automatic settings are re-negotiated without playback or rewriting preferences");

    auto legacy = juce::JSON::parse(original);
    legacy.getDynamicObject()->setProperty("version", 1);
    legacy.getDynamicObject()->removeProperty("headphoneFirstChannel");
    const auto legacyText = juce::JSON::toString(legacy, true);
    require(saved.file.replaceWithText(legacyText), "Write the legacy first-pair fixture");
    Rig previousVersion;
    previousVersion.backend.hw.names.add("Phones");
    require(saved.preferences.restore(previousVersion.output).isEmpty() &&
                previousVersion.output.selection() ==
                    OutputSettings{"USB", 0, 0, 2, false, "Phones"} &&
                saved.text() == legacyText,
            "The legacy first pair is restored without rewriting the stored format");
    savedExternalPair();
}

void savedManual()
{
    SavedOutput saved;
    Rig source;
    Panel panel(source);
    saved.bind(source, panel);
    panel.chooseDevice("USB");
    panel.pair.setSelectedId(1, juce::sendNotificationSync);
    panel.rate.setSelectedItemIndex(0, juce::sendNotificationSync);
    panel.buffer.setSelectedItemIndex(1, juce::sendNotificationSync);
    panel.cue.setSelectedId(panel.cueOption("Misma interfaz"), juce::sendNotificationSync);
    panel.apply.onClick();
    const auto original = saved.text();

    Rig restarted;
    require(saved.preferences.restore(restarted.output).isEmpty() &&
                restarted.output.settings() == OutputSettings{"USB", 44100, 256, 0, true} &&
                restarted.backend.hw.requestedRate == 44100 &&
                restarted.backend.hw.requestedFrames == 256 && saved.text() == original,
            "Restore manual rate, buffer, pair and same-interface PFL");
    Rig lostShared;
    lostShared.backend.hw.usbChannels = juce::StringArray{"1", "2"};
    require(saved.preferences.restore(lostShared.output).isNotEmpty() &&
                lostShared.output.settings() == OutputSettings{"USB", 44100, 256, 0} &&
                saved.text() == original,
            "A missing 3-4 pair restores the original master without enabling PFL");
    Rig refusedShared;
    refusedShared.backend.hw.wrongPair = true;
    const auto warning = saved.preferences.restore(refusedShared.output);
    require(warning.contains("preescucha") && refusedShared.engine.snapshot().connected &&
                refusedShared.output.settings() == OutputSettings{"USB", 44100, 256, 0} &&
                saved.text() == original,
            "If the driver rejects shared channels, reopen the same validated master only");
    for (int change = 0; change < 6; ++change)
    {
        Rig incompatible;
        auto &hw = incompatible.backend.hw;
        switch (change)
        {
        case 0:
            hw.names.removeString("USB");
            break;
        case 1:
            hw.names.add("USB");
            break;
        case 2:
            hw.usbChannels.set(0, "New channel");
            break;
        case 3:
            hw.usbChannels = juce::StringArray{"1"};
            break;
        case 4:
            hw.usbRates.removeAllInstancesOf(44100.);
            break;
        case 5:
            hw.usbBuffers.removeAllInstancesOf(256);
            break;
        }
        require(saved.preferences.restore(incompatible.output).isNotEmpty() &&
                    incompatible.output.settings().name.isEmpty() && hw.opens == 0 &&
                    saved.text() == original,
                "Incompatible or ambiguous saved master remains closed without fallback");
    }
    Rig refused;
    refused.backend.hw.refuseOpen = true;
    require(saved.preferences.restore(refused.output).isNotEmpty() &&
                refused.output.settings().name.isEmpty() && !refused.engine.snapshot().connected &&
                saved.text() == original,
            "Backend open failure cannot rewrite the saved route or open the default");
}

void missingSavedPhones()
{
    SavedOutput saved;
    Rig source;
    source.backend.hw.names.add("Phones");
    Panel panel(source);
    saved.bind(source, panel);
    panel.chooseDevice("Desk");
    panel.cue.setSelectedId(panel.cueOption("Phones"), juce::sendNotificationSync);
    panel.apply.onClick();
    const auto original = saved.text();
    source.backend.hw.names.removeString("Phones");
    source.backend.changed();
    source.output.poll();
    require(source.output.settings().name == "Desk" && !source.output.settings().hasMonitor() &&
                saved.text() == original,
            "Losing the running cue route never changes the saved choice");
    Rig restarted;
    require(saved.preferences.restore(restarted.output).isNotEmpty() &&
                restarted.output.settings().name == "Desk" &&
                !restarted.output.settings().hasMonitor() && saved.text() == original,
            "Missing headphones keep the valid master and preserve the saved intention");
    restarted.backend.hw.names.add("Phones");
    restarted.backend.changed();
    restarted.output.poll();
    require(restarted.backend.phones.opens == 0 && !restarted.output.settings().hasMonitor(),
            "Hot-plug cannot activate a saved cue route");
    auto backend = std::make_unique<TestBackend>();
    backend->hw.names.add("Phones");
    dj::app::Session reopened(std::move(backend), saved.file);
    const auto view = reopened.poll();
    require(view.monitorAvailable && view.route.contains("PFL Phones") &&
                saved.text() == original && !view.engine.decks[0].playRequested &&
                !view.engine.decks[1].playRequested,
            "A new session can restore the original pair without autoplay");

    Rig forget;
    require(saved.preferences.restore(forget.output).isNotEmpty(), "Restore master without Phones");
    Panel disable(forget);
    saved.bind(forget, disable);
    disable.cue.setSelectedId(disable.cueOption("Desactivada"), juce::sendNotificationSync);
    require(disable.apply.isEnabled(), "Allow explicitly forgetting missing saved Phones");
    disable.apply.onClick();
    const auto cleared = saved.text();
    require(cleared != original && juce::JSON::parse(cleared)["headphones"].toString().isEmpty() &&
                forget.backend.hw.opens == 1 && forget.backend.hw.stops == 0,
            "Explicitly disabled cue persists without reopening the master");
    Rig wantedOff;
    wantedOff.backend.hw.names.add("Phones");
    require(saved.preferences.restore(wantedOff.output).isEmpty() &&
                !wantedOff.output.settings().hasMonitor() && wantedOff.backend.phones.opens == 0 &&
                saved.text() == cleared,
            "A forgotten USB route does not return when its device is available");
}

void savedUnicodeAndDisconnect()
{
    SavedOutput saved;
    const auto device = juce::String::fromUTF8("Interfaz Ñ \"Mezcla\" · 日本 (1)");
    Rig source;
    source.backend.hw.names.add(device);
    Panel panel(source);
    saved.bind(source, panel);
    panel.chooseDevice(device);
    panel.apply.onClick();
    const auto original = saved.text();

    Rig restarted;
    restarted.backend.hw.names.insert(0, device);
    require(saved.preferences.restore(restarted.output).isEmpty() &&
                restarted.output.settings().name == device,
            "Preserve Unicode output name exactly across startup");
    Rig ambiguous;
    ambiguous.backend.hw.names.add(device);
    ambiguous.backend.hw.names.add(juce::String::fromUTF8("Interfaz Ñ \"Mezcla\" · 日本 (2)"));
    require(saved.preferences.restore(ambiguous.output).isNotEmpty() &&
                ambiguous.backend.hw.opens == 0 && saved.text() == original,
            "Reject alternate scan order of ordinal duplicates");
    Panel close(restarted);
    saved.bind(restarted, close);
    close.disconnect.onClick();
    close.cancel.onClick();
    require(saved.text() == original, "Cancel must not remember a disconnection");
    Panel confirm(restarted);
    saved.bind(restarted, confirm);
    confirm.disconnect.onClick();
    confirm.apply.onClick();
    require(!restarted.engine.snapshot().connected && saved.text() != original,
            "Confirm Disconnect persists the intentional offline route");
    Rig offline;
    require(saved.preferences.restore(offline.output).isEmpty() && offline.backend.hw.opens == 0 &&
                !offline.engine.snapshot().connected,
            "Remember an intentional disconnection across startup");
}

void saveAndOpenFailures()
{
    SavedOutput saved;
    Rig source;
    Panel original(source);
    saved.bind(source, original);
    original.chooseDevice("Desk");
    original.apply.onClick();
    const auto previous = saved.text();
    Panel edit(source);
    saved.bind(source, edit);
    edit.chooseUsb();
    edit.cancel.onClick();
    require(saved.text() == previous && source.output.settings().name == "Desk",
            "Editing and closing without Apply retains disk and route");
    Panel failing(source);
    saved.bind(source, failing);
    failing.chooseUsb();
    source.backend.hw.refuseOpen = true;
    failing.apply.onClick();
    require(saved.text() == previous, "A failed device open cannot replace the last choice");

    Rig unableToWrite;
    const auto blocked = saved.folder.getChildFile("blocked");
    require(blocked.createDirectory().wasOk(), "Create occupied settings destination");
    const auto marker = blocked.getChildFile("existing");
    require(marker.replaceWithText("untouched"), "Create sentinel inside occupied destination");
    dj::app::OutputPreferences preferences(blocked);
    Panel panel(unableToWrite);
    juce::String warning;
    panel.view.onApplied = [&](const auto &choice)
    {
        warning = preferences.save(unableToWrite.output, choice);
        return warning;
    };
    panel.chooseDevice("Desk");
    panel.apply.onClick();
    require(warning.isNotEmpty() && unableToWrite.output.settings().name == "Desk" &&
                unableToWrite.engine.snapshot().connected &&
                marker.loadFileAsString() == "untouched",
            "Writing failure warns without interrupting the confirmed route or truncating files");
    bool visibleWarning{};
    for (auto *child : panel.view.getChildren())
        if (auto *status = dynamic_cast<juce::Label *>(child))
            visibleWarning |= status->isVisible() && status->getText() == warning;
    require(visibleWarning, "The panel displays the preference write failure");
}

void unreadableSavedOutput()
{
    SavedOutput saved;
    Rig source;
    Panel panel(source);
    saved.bind(source, panel);
    panel.chooseDevice("Desk");
    panel.apply.onClick();
    const auto valid = saved.text();
    const auto variant = [&valid](const juce::Identifier &key, const juce::var &value)
    {
        auto parsed = juce::JSON::parse(valid);
        parsed.getDynamicObject()->setProperty(key, value);
        return juce::JSON::toString(parsed, true);
    };
    for (const auto &contents : juce::StringArray{
             "{", "[]", "{\"version\":99}", "{\"version\":1}",
             juce::String::repeatedString("x", 131072), valid + " null",
             variant("rate", juce::var{"48000"}), variant("headphoneFirstChannel", 1),
             variant("headphoneFirstChannel", 2), variant("headphoneFirstChannel", juce::var{"0"}),
             variant("frames", juce::var(juce::int64{2147483648})),
             variant("name", juce::JSON::parse("{\"device\":[[\"Desk\"]]}"))})
    {
        require(saved.file.replaceWithText(contents), "Write a corrupt or unknown fixture");
        Rig rig;
        require(saved.preferences.restore(rig.output).isNotEmpty() && rig.backend.hw.opens == 0 &&
                    !rig.engine.snapshot().connected && saved.text() == contents,
                "Invalid or oversized stored data fails closed and remains unchanged");
    }
}
