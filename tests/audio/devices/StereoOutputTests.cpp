#include "TestBackend.h"
#include "audio/devices/StereoOutput.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <utility>

namespace dj::audio
{
namespace
{
using test::Hardware;
using test::TestBackend;

template <int Frames = 128> using OutputBlock = std::array<std::array<float, Frames>, 4>;

void expectChannel(const auto &samples, float expected, float tolerance = 0.F)
{
    CHECK(std::ranges::all_of(samples, [expected, tolerance](float sample)
                              { return std::abs(sample - expected) <= tolerance; }));
}

struct OutputFixture
{
    OutputFixture() : OutputFixture(std::make_unique<TestBackend>()) {}
    explicit OutputFixture(std::unique_ptr<TestBackend> type)
        : backend(*type), hw(type->hw), output(engine, std::move(type))
    {
    }

    auto renderBlock(int channels, int missing = -1) -> OutputBlock<>
    {
        return renderEndpoint(hw, channels, missing);
    }

    template <int Frames = 128>
    static auto renderEndpoint(const Hardware &device, int channels, int missing = -1)
        -> OutputBlock<Frames>
    {
        REQUIRE(device.callback != nullptr);
        OutputBlock<Frames> outputBlock{};
        std::array<float *, 4> buffers{};
        for (std::size_t i = 0; i < buffers.size(); ++i)
        {
            outputBlock[i].fill(std::numeric_limits<float>::quiet_NaN());
            if (static_cast<int>(i) != missing)
                buffers[i] = outputBlock[i].data();
        }
        device.callback->audioDeviceIOCallbackWithContext(nullptr, 0, buffers.data(), channels,
                                                          Frames, {});
        return outputBlock;
    }

    void block(int channels = 2)
    {
        const auto samples = renderBlock(channels);
        for (int channel = 0; channel < channels; ++channel)
            expectChannel(samples[static_cast<std::size_t>(channel)], 0.0F);
    }

    void playSignal(Deck deck, float left, float right)
    {
        auto track = std::make_unique<Track>();
        track->sampleRateHz = 48000;
        track->left.assign(8192, left);
        track->right.assign(8192, right);
        const auto loaded = engine.load(deck, std::move(track));
        REQUIRE(loaded);
        REQUIRE(engine.play(deck));
    }

    void startMix()
    {
        REQUIRE(output.open({}).isEmpty());
        for (const auto deck : {Deck::a, Deck::b})
        {
            auto track = std::make_unique<Track>();
            track->sampleRateHz = 48000;
            track->left.resize(48000);
            track->right.resize(48000);
            const auto loaded = engine.load(deck, std::move(track));
            REQUIRE(loaded);
            REQUIRE(engine.play(deck));
        }
        block();
        REQUIRE(engine.snapshot().decks[0].state == State::playing);
        REQUIRE(engine.snapshot().decks[1].state == State::playing);
    }

    void startUsbMix()
    {
        hw.names.add("Phones");
        REQUIRE(output.open(usbMaster).isEmpty());
        REQUIRE(engine.setCrossfader(0.0F));
        REQUIRE(engine.setLevel(Deck::b, 0.0F));
        REQUIRE(engine.setMonitor(false, true, 0.0F, 0.5F));
        playSignal(Deck::a, 0.25F, -0.125F);
        playSignal(Deck::b, -0.5F, 0.75F);
        for (int i = 0; i < 3; ++i)
            static_cast<void>(renderBlock(2));
    }

    template <int Frames = 128> auto pumpCue() -> OutputBlock<Frames>
    {
        auto consumed = 0;
        OutputBlock<Frames> cue{};
        const auto rate = backend.phones.defaultRate;
        constexpr int kBlocks = Frames <= 128 ? 16 : 24;
        for (int i = 1; i <= kBlocks; ++i)
        {
            static_cast<void>(renderBlock(2));
            const auto expected = static_cast<int>(i * 128. / Frames * rate / usbMaster.rate);
            if (consumed < expected)
            {
                cue = renderEndpoint<Frames>(backend.phones, 2);
                ++consumed;
            }
        }
        return cue;
    }

    Engine engine;
    TestBackend &backend;
    Hardware &hw;
    StereoOutput output;
    const OutputSettings usb{"USB", 44100, 256, 2};
    const OutputSettings pfl{"USB", 48000, 128, 0, true};
    const OutputSettings usbMaster{"USB", 48000, 128, 0};
    const OutputSettings usbWithCue{"USB", 48000, 128, 0, false, "Phones"};
};
} // namespace

TEST_CASE_METHOD(OutputFixture,
                 "Injected output opens only on request and preserves an unchanged route")
{
    CHECK(hw.opens == 0);
    CHECK(output.diagnostics().isEmpty());
    CHECK_FALSE(engine.snapshot().connected);
    startMix();
    const OutputSettings desk{"Desk", 48000, 128, 0};
    CHECK(output.settings() == desk);
    CHECK(output.capabilities("USB").channels.size() == 4);
    REQUIRE(output.open(desk).isEmpty());
    CHECK(hw.opens == 1);
    CHECK(hw.stops == 0);
    block();
    CHECK(engine.snapshot().clockFrames == 256);
    CHECK(engine.snapshot().decks[0].state == State::playing);
}

TEST_CASE_METHOD(OutputFixture, "Reject a stale route before interrupting the active output")
{
    startMix();
    const auto active = output.settings();
    REQUIRE(output.capabilities("USB").rates.contains(usb.rate));
    SECTION("missing device") { hw.names.removeString("USB"); }
    SECTION("missing stereo pair") { hw.usbChannels = juce::StringArray{"1", "2"}; }
    SECTION("missing sample rate") { hw.usbRates.removeAllInstancesOf(usb.rate); }
    SECTION("missing block size") { hw.usbBuffers.removeAllInstancesOf(usb.frames); }
    backend.changed();
    CHECK(output.open(usb).isNotEmpty());
    output.poll();
    CHECK(output.settings() == active);
    CHECK(hw.opens == 1);
    CHECK(hw.stops == 0);
    block();
    CHECK(engine.snapshot().decks[0].state == State::playing);
    CHECK(engine.snapshot().decks[1].state == State::playing);
}

TEST_CASE_METHOD(OutputFixture, "A new stereo pair pauses both decks at the prior position")
{
    startMix();
    const auto before = engine.snapshot();
    REQUIRE(output.open(usb).isEmpty());
    CHECK(output.settings() == usb);
    CHECK(hw.stops == 1);
    block();
    const auto after = engine.snapshot();
    CHECK(after.connected);
    for (std::size_t i = 0; i < after.decks.size(); ++i)
    {
        CHECK(after.decks[i].state == State::paused);
        CHECK(after.decks[i].positionSeconds == before.decks[i].positionSeconds);
    }
}

TEST_CASE_METHOD(OutputFixture, "A channel remap invalidates the active stereo pair")
{
    startMix();
    REQUIRE(output.open(usb).isEmpty());
    REQUIRE(engine.play(Deck::a));
    block();
    hw.usbChannels.set(0, "Unrelated channel");
    backend.changed();
    output.poll();
    REQUIRE(engine.snapshot().connected);
    const auto position = engine.snapshot().decks[0].positionSeconds;
    SECTION("left channel replaced") { hw.usbChannels.set(2, "Different left"); }
    SECTION("right channel replaced") { hw.usbChannels.set(3, "Different right"); }
    SECTION("last pair removed") { hw.usbChannels = juce::StringArray{"1", "2"}; }
    backend.changed();
    output.poll();
    const auto state = engine.snapshot();
    CHECK_FALSE(state.connected);
    CHECK(state.decks[0].state == State::paused);
    CHECK(state.decks[0].positionSeconds == position);
    CHECK(output.settings().name.isEmpty());
    CHECK(output.diagnostics().isEmpty());
    CHECK(hw.callback == nullptr);
}

TEST_CASE_METHOD(OutputFixture, "Failed switch leaves no active route or automatic fallback")
{
    startMix();
    SECTION("open refused") { hw.refuseOpen = true; }
    SECTION("different stereo mask") { hw.wrongPair = true; }
    SECTION("failed start") { hw.refuseStart = true; }
    CHECK(output.open(usb).isNotEmpty());
    output.poll();
    CHECK(hw.opens == 2);
    CHECK(hw.callback == nullptr);
    CHECK(output.settings().name.isEmpty());
    CHECK_FALSE(engine.snapshot().connected);
    CHECK_FALSE(engine.play(Deck::a));
}

TEST_CASE_METHOD(OutputFixture,
                 "Device faults mute immediately and reconnection never resumes playback")
{
    startMix();
    const auto before = engine.snapshot();
    SECTION("driver error")
    {
        hw.callback->audioDeviceError("Disconnected");
        block();
    }
    SECTION("driver stopped") { hw.callback->audioDeviceStopped(); }
    SECTION("unexpected restart")
    {
        hw.callback->audioDeviceAboutToStart(nullptr);
        block();
    }
    SECTION("callback lost a channel") { block(1); }
    SECTION("device disappeared")
    {
        const auto revision = output.revision();
        hw.names.removeString("Desk");
        backend.changed();
        CHECK(output.revision() != revision);
    }
    output.poll();
    CHECK(output.error().isNotEmpty());
    CHECK_FALSE(engine.snapshot().connected);
    CHECK(engine.snapshot().clockFrames == before.clockFrames);
    hw.names.addIfNotAlreadyThere("Desk");
    backend.changed();
    output.poll();
    CHECK_FALSE(engine.snapshot().connected);
    REQUIRE(output.open({}).isEmpty());
    block();
    const auto after = engine.snapshot();
    for (std::size_t i = 0; i < after.decks.size(); ++i)
    {
        CHECK(after.decks[i].state == State::paused);
        CHECK(after.decks[i].positionSeconds == before.decks[i].positionSeconds);
    }
}

TEST_CASE_METHOD(OutputFixture, "PFL uses its own stereo pair and ignores the deck fader")
{
    REQUIRE(output.open(pfl).isEmpty());
    REQUIRE(output.settings() == pfl);
    REQUIRE(engine.setCrossfader(0.0F));
    REQUIRE(engine.setLevel(Deck::b, 0.0F));
    REQUIRE(engine.setMonitor(false, true, 0.0F, 0.5F));
    playSignal(Deck::a, 0.25F, -0.125F);
    playSignal(Deck::b, -0.5F, 0.75F);

    // Allow two whole blocks for each 5 ms ramp before checking settled samples.
    static_cast<void>(renderBlock(4));
    static_cast<void>(renderBlock(4));
    const auto samples = renderBlock(4);
    expectChannel(samples[0], 0.25F);
    expectChannel(samples[1], -0.125F);
    expectChannel(samples[2], -0.25F);
    expectChannel(samples[3], 0.375F);
}

TEST_CASE_METHOD(OutputFixture, "An invalid PFL proposal preserves the current stereo route")
{
    startMix();
    const auto active = output.settings();
    auto requested = pfl;
    SECTION("master pair is not first") { requested.firstChannel = 2; }
    SECTION("endpoint provides only two channels") { requested.name = "Desk"; }
    SECTION("second pair is incomplete") { hw.usbChannels.remove(3); }
    CHECK(output.open(requested).isNotEmpty());
    CHECK(output.settings() == active);
    CHECK(hw.opens == 1);
    CHECK(hw.stops == 0);
    block();
    CHECK(engine.snapshot().decks[0].state == State::playing);
}

TEST_CASE_METHOD(OutputFixture, "PFL cannot open if the driver only activates the master pair")
{
    hw.wrongPair = true;
    CHECK(output.open(pfl).isNotEmpty());
    CHECK(hw.opens == 1);
    CHECK(hw.callback == nullptr);
    CHECK_FALSE(engine.snapshot().connected);
    CHECK(output.settings().name.isEmpty());
}

TEST_CASE_METHOD(OutputFixture, "Losing the PFL pair pauses both decks without stereo fallback")
{
    REQUIRE(output.open(pfl).isEmpty());
    playSignal(Deck::a, 0.25F, 0.125F);
    playSignal(Deck::b, 0.5F, 0.75F);
    static_cast<void>(renderBlock(4));
    const auto before = engine.snapshot();
    SECTION("the callback loses the entire second pair")
    {
        block(2);
        CHECK(engine.snapshot().clockFrames == before.clockFrames);
        block(4);
    }
    SECTION("the device loses the second pair")
    {
        hw.usbChannels = juce::StringArray{"1", "2"};
        backend.changed();
    }
    SECTION("the right PFL buffer is missing")
    {
        const auto samples = renderBlock(4, 3);
        for (std::size_t channel = 0; channel < 3; ++channel)
            expectChannel(samples[channel], 0.0F);
        CHECK(engine.snapshot().clockFrames == before.clockFrames);
    }
    SECTION("the driver sends frames without an output table")
    {
        REQUIRE(hw.callback != nullptr);
        hw.callback->audioDeviceIOCallbackWithContext(nullptr, 0, nullptr, 4, 128, {});
        CHECK(engine.snapshot().clockFrames == before.clockFrames);
        block(4);
    }
    output.poll();
    CHECK(output.error().isNotEmpty());
    CHECK_FALSE(engine.snapshot().connected);
    CHECK(engine.snapshot().clockFrames == before.clockFrames);
    CHECK(hw.callback == nullptr);
    CHECK(hw.opens == 1);
    for (std::size_t deck = 0; deck < before.decks.size(); ++deck)
    {
        const auto paused = engine.snapshot().decks[deck];
        CHECK(paused.state == State::paused);
        CHECK(paused.positionSeconds == before.decks[deck].positionSeconds);
    }
}
TEST_CASE_METHOD(OutputFixture,
                 "External cue is stereo pre-fader and only the master advances time")
{
    SECTION("Matching rates") { backend.phones.defaultRate = 48000; }
    SECTION("Independent 44100 and 48000 rates") { backend.phones.defaultRate = 44100; }
    startUsbMix();
    const auto before = engine.snapshot();
    REQUIRE(output.open(usbWithCue).isEmpty());
    CHECK(output.settings().hasMonitor());
    REQUIRE(backend.phones.callback != nullptr);
    CHECK(hw.opens == 1);
    CHECK(hw.stops == 0);

    const auto empty = renderEndpoint(backend.phones, 2);
    expectChannel(empty[0], 0.F);
    expectChannel(empty[1], 0.F);
    CHECK(engine.snapshot().clockFrames == before.clockFrames);
    const auto cue = pumpCue();
    expectChannel(cue[0], -.25F, 1.e-5F);
    expectChannel(cue[1], .375F, 1.e-5F);
    CHECK(engine.snapshot().clockFrames == before.clockFrames + 16 * 128);
    const auto master = renderBlock(2);
    expectChannel(master[0], .25F);
    expectChannel(master[1], -.125F);

    REQUIRE(output.open(usbMaster).isEmpty());
    CHECK_FALSE(output.settings().hasMonitor());
    CHECK(backend.phones.callback == nullptr);
    CHECK(hw.opens == 1);
    CHECK(hw.stops == 0);
    CHECK(engine.snapshot().decks[0].state == State::playing);
}

TEST_CASE_METHOD(OutputFixture, "External cue negotiates a buffer independent of its master")
{
    backend.phones.defaultFrames = 512;
    startUsbMix();
    REQUIRE(output.open(usbWithCue).isEmpty());
    const auto cue = pumpCue<512>();
    expectChannel(cue[0], -.25F, 1.e-5F);
    expectChannel(cue[1], .375F, 1.e-5F);
    CHECK(engine.snapshot().clockFrames == 27 * 128);
    CHECK(hw.opens == 1);
    CHECK(hw.stops == 0);
}

TEST_CASE_METHOD(OutputFixture, "External cue rejects stale combinations without interrupting USB")
{
    startUsbMix();
    auto requested = usbWithCue;
    SECTION("External endpoint absent") { hw.names.removeString("Phones"); }
    SECTION("Master and phones on the same named endpoint") { requested.headphones = "USB"; }
    SECTION("Simultaneous internal and external cue") { requested.monitor = true; }
    SECTION("Driver refuses phones open") { backend.phones.refuseOpen = true; }
    SECTION("Driver refuses phones start") { backend.phones.refuseStart = true; }
    CHECK(output.open(requested).isNotEmpty());
    CHECK(output.settings() == usbMaster);
    CHECK(hw.opens == 1);
    CHECK(hw.stops == 0);
    CHECK(backend.phones.callback == nullptr);
    CHECK(engine.snapshot().decks[0].state == State::playing);
    const auto master = renderBlock(2);
    expectChannel(master[0], .25F);
    expectChannel(master[1], -.125F);
}

TEST_CASE_METHOD(OutputFixture, "External cue faults leave USB playing and require manual reopen")
{
    startUsbMix();
    REQUIRE(output.open(usbWithCue).isEmpty());
    REQUIRE(backend.phones.callback != nullptr);
    SECTION("Device is unplugged")
    {
        hw.names.removeString("Phones");
        backend.changed();
    }
    SECTION("A duplicate headphone name makes the routing ambiguous")
    {
        hw.names.add("Phones");
        backend.changed();
    }
    SECTION("Driver error")
    {
        backend.phones.callback->audioDeviceError("Disconnected");
        const auto quiet = renderEndpoint(backend.phones, 2);
        expectChannel(quiet[0], 0.F);
        expectChannel(quiet[1], 0.F);
    }
    SECTION("Driver stops") { backend.phones.callback->audioDeviceStopped(); }
    output.poll();
    CHECK(output.error().isNotEmpty());
    CHECK(output.settings() == usbMaster);
    CHECK(backend.phones.callback == nullptr);
    CHECK(engine.snapshot().decks[0].state == State::playing);
    const auto master = renderBlock(2);
    expectChannel(master[0], .25F);
    expectChannel(master[1], -.125F);
    hw.names.addIfNotAlreadyThere("Phones");
    backend.changed();
    output.poll();
    CHECK(backend.phones.callback == nullptr);
    CHECK(backend.phones.opens == 1);
    CHECK(hw.opens == 1);
    CHECK(hw.stops == 0);
}

TEST_CASE_METHOD(OutputFixture, "A master failure mutes headphones and keeps both outputs closed")
{
    hw.names.add("Phones");
    REQUIRE(output.open(usbWithCue).isEmpty());
    REQUIRE(output.settings() == usbWithCue);
    REQUIRE(output.settings().hasMonitor());
    REQUIRE(hw.callback != nullptr);
    REQUIRE(backend.phones.callback != nullptr);
    block();
    const auto time = engine.snapshot().clockFrames;
    hw.callback->audioDeviceError("Master disconnected");
    output.poll();
    CHECK(hw.callback == nullptr);
    CHECK(backend.phones.callback == nullptr);
    CHECK_FALSE(engine.snapshot().connected);
    CHECK(engine.snapshot().clockFrames == time);
    backend.changed();
    output.poll();
    CHECK(hw.opens == 1);
    CHECK(backend.phones.opens == 1);
}

TEST_CASE_METHOD(OutputFixture,
                 "Compases starts at the visible Cue gain before any monitor control is touched")
{
    REQUIRE(output.open(pfl).isEmpty());
    auto clip = std::make_unique<Track>();
    clip->sampleRateHz = 48000;
    clip->left.assign(256, .5F);
    clip->right.assign(256, -.25F);
    const auto accepted = engine.previewClip(std::move(clip), true, false);
    REQUIRE(accepted);
    static_cast<void>(renderBlock(4));
    const auto bus = renderBlock(4);
    expectChannel(bus[0], 0.F);
    expectChannel(bus[1], 0.F);
    expectChannel(bus[2], .25F);
    expectChannel(bus[3], -.125F);
}

TEST_CASE_METHOD(OutputFixture, "Compases is cancelled when a USB cue pair changes or disappears")
{
    backend.phones.phoneChannels = juce::StringArray{"Front L", "Front R", "Cue L", "Cue R"};
    startUsbMix();
    REQUIRE(output.open(usbWithCue).isEmpty());
    const auto epoch = engine.clipPreviewEpoch();
    auto clip = std::make_unique<Track>();
    clip->sampleRateHz = 44100;
    clip->left.assign(441, .25F);
    clip->right.assign(441, -.25F);
    const auto accepted = engine.previewClip(std::move(clip), true, false);
    REQUIRE(accepted);
    const auto mixed = pumpCue();
    expectChannel(mixed[0], -.125F, 1.e-5F);
    expectChannel(mixed[1], .25F, 1.e-5F);
    REQUIRE(engine.clipPreviewActive());
    SECTION("switch to 3–4 during a loop")
    {
        auto next = usbWithCue;
        next.headphoneFirstChannel = 2;
        REQUIRE(output.open(next).isEmpty());
        REQUIRE(backend.phones.requestedMask.toInteger() == 12);
    }
    SECTION("disconnect, then manually reopen")
    {
        backend.phones.callback->audioDeviceError("lost");
        output.poll();
        REQUIRE_FALSE(output.settings().hasMonitor());
        REQUIRE_FALSE(engine.clipPreviewActive());
        REQUIRE(output.open(usbWithCue).isEmpty());
    }
    REQUIRE(engine.clipPreviewEpoch() != epoch);
    REQUIRE_FALSE(engine.clipPreviewActive());
    const auto restored = pumpCue();
    expectChannel(restored[0], -.25F, 1.e-5F);
    expectChannel(restored[1], .375F, 1.e-5F);
    const auto main = renderBlock(2);
    expectChannel(main[0], .25F);
    expectChannel(main[1], -.125F);
    CHECK(engine.snapshot().decks[0].state == State::playing);
    CHECK(engine.snapshot().decks[1].state == State::playing);
    CHECK(hw.opens == 1);
    CHECK(hw.stops == 0);
}

TEST_CASE_METHOD(OutputFixture, "Reopening external cue cannot play samples from its old route")
{
    startUsbMix();
    REQUIRE(output.open(usbWithCue).isEmpty());
    const auto prior = pumpCue();
    CHECK(prior[0].back() < -.24F);
    for (int i = 0; i < 4; ++i)
        static_cast<void>(renderBlock(2));
    REQUIRE(output.open(usbMaster).isEmpty());
    REQUIRE(engine.setMonitor(true, false, 0.0F, 0.5F));
    REQUIRE(output.open(usbWithCue).isEmpty());
    const auto blank = renderEndpoint(backend.phones, 2);
    expectChannel(blank[0], 0.F);
    expectChannel(blank[1], 0.F);
    const auto newCue = pumpCue();
    CHECK(newCue[0].back() > .12F);
    CHECK(newCue[1].back() < -.06F);
    CHECK(hw.opens == 1);
    CHECK(hw.stops == 0);
}

TEST_CASE_METHOD(OutputFixture, "Independent second cue pair isolates B with two hardware clocks")
{
    auto &phones = backend.phones;
    hw.names.add("Phones");
    hw.defaultRate = 88200.;
    hw.defaultFrames = 512;
    phones.defaultRate = 44100.;
    phones.defaultFrames = 256;
    phones.phoneChannels = juce::StringArray{"Out L", "Out R", "Cue L", "Cue R"};
    const OutputSettings master{"Desk"};
    auto request = master;
    request.headphones = "Phones";
    request.headphoneFirstChannel = 2;
    REQUIRE(output.open(master).isEmpty());
    REQUIRE(engine.setCrossfader(0.F));
    REQUIRE(engine.setLevel(Deck::b, 0.F));
    REQUIRE(engine.setMonitor(false, true, 0.F, .5F));
    playSignal(Deck::a, .25F, -.125F);
    playSignal(Deck::b, -.5F, .75F);
    static_cast<void>(renderEndpoint<512>(hw, 2));
    REQUIRE(output.open(request).isEmpty());
    REQUIRE(output.selection() == request);
    REQUIRE(phones.requestedMask.toInteger() == 12);
    REQUIRE(hw.requestedMask.toInteger() == 3);
    REQUIRE(hw.stops == 0);
    const auto before = engine.snapshot().clockFrames;
    OutputBlock<256> physical{};
    for (int i = 0; i < 12; ++i)
    {
        const auto main = renderEndpoint<512>(hw, 2);
        expectChannel(main[0], .25F);
        expectChannel(main[1], -.125F);
        const auto cue = renderEndpoint<256>(phones, 2);
        std::size_t compact = 0;
        for (int ch = 0; ch < 4; ++ch)
            if (phones.requestedMask[ch])
                physical[static_cast<std::size_t>(ch)] = cue[compact++];
    }
    expectChannel(physical[0], 0.F);
    expectChannel(physical[1], 0.F);
    expectChannel(physical[2], -.25F, 1.e-5F);
    expectChannel(physical[3], .375F, 1.e-5F);
    CHECK(engine.snapshot().clockFrames == before + 12 * 512);
    SECTION("Selecting a new pair flushes all old samples")
    {
        request.headphoneFirstChannel = 0;
        REQUIRE(output.open(request).isEmpty());
        CHECK(phones.requestedMask.toInteger() == 3);
        const auto quiet = renderEndpoint<256>(phones, 2);
        expectChannel(quiet[0], 0.F);
        expectChannel(quiet[1], 0.F);
        REQUIRE(phones.stops == 1);
        request.headphoneFirstChannel = 2;
        REQUIRE(output.open(request).isEmpty());
        CHECK(phones.requestedMask.toInteger() == 12);
        CHECK(phones.stops == 2);
    }
    SECTION("A missing or reordered pair disables cue without falling back")
    {
        SECTION("missing") { phones.phoneChannels.remove(3); }
        SECTION("reordered")
        {
            phones.phoneChannels = juce::StringArray{"Out L", "Out R", "Cue R", "Cue L"};
        }
        backend.changed();
        output.poll();
        CHECK(output.selection() == master);
        CHECK(phones.callback == nullptr);
        REQUIRE(phones.opens == 1);
        CHECK(output.error().isNotEmpty());
    }
    CHECK(hw.stops == 0);
    CHECK(hw.opens == 1);
    CHECK(engine.snapshot().decks[1].state == State::playing);
}

TEST_CASE_METHOD(OutputFixture, "Cue rejects malformed channel offsets and driver substitution")
{
    startUsbMix();
    backend.phones.phoneChannels = juce::StringArray{"1", "2", "3", "4"};
    auto request = usbWithCue;
    request.headphoneFirstChannel = 2;
    SECTION("negative") { request.headphoneFirstChannel = -2; }
    SECTION("odd") { request.headphoneFirstChannel = 1; }
    SECTION("past end") { request.headphoneFirstChannel = std::numeric_limits<int>::max() - 1; }
    SECTION("without a device") { request.headphones.clear(); }
    SECTION("driver reports 1-2") { backend.phones.wrongPair = true; }
    REQUIRE(output.open(request).isNotEmpty());
    CHECK(output.settings() == usbMaster);
    CHECK(backend.phones.callback == nullptr);
    CHECK(hw.stops == 0);
    CHECK(engine.snapshot().decks[0].state == State::playing);
}
} // namespace dj::audio
