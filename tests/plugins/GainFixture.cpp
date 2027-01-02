#include <juce_audio_processors/juce_audio_processors.h>

namespace
{
class TestGain final : public juce::AudioProcessor
{
  public:
    TestGain()
        : AudioProcessor(BusesProperties()
                             .withInput("Input", juce::AudioChannelSet::stereo(), true)
                             .withOutput("Output", juce::AudioChannelSet::stereo(), true))
    {
    }

    auto getName() const -> const juce::String override { return "DJ Test Gain"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    using AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float> &buffer, juce::MidiBuffer &) override
    {
        buffer.applyGain(.25F);
    }
    auto isBusesLayoutSupported(const BusesLayout &layout) const -> bool override
    {
        return layout.getMainInputChannelSet() == juce::AudioChannelSet::stereo() &&
               layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
    }
    auto getTailLengthSeconds() const -> double override { return 0.; }
    auto acceptsMidi() const -> bool override { return false; }
    auto producesMidi() const -> bool override { return false; }
    auto createEditor() -> juce::AudioProcessorEditor * override { return nullptr; }
    auto hasEditor() const -> bool override { return false; }

    auto getNumPrograms() -> int override { return 1; }
    auto getCurrentProgram() -> int override { return 0; }
    void setCurrentProgram(int) override {}
    auto getProgramName(int) -> const juce::String override { return {}; }
    void changeProgramName(int, const juce::String &) override {}
    void getStateInformation(juce::MemoryBlock &data) override { data.reset(); }
    void setStateInformation(const void *, int) override {}
};
} // namespace

auto JUCE_CALLTYPE createPluginFilter() -> juce::AudioProcessor *
{
    // Ownership transfers to the JUCE plug-in wrapper.
    return new TestGain;
}
