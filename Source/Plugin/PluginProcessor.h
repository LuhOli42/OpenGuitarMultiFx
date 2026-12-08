#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <memory>

namespace openguitarmultifx
{

class MainComponent;
class OpenGuitarMultiFxLookAndFeel;

/**
    The VST3 / AU build. The whole standalone app lives inside: one MainComponent (chain, presets, snapshots, the
    AudioEngine in hosted mode) per plugin instance, created with the processor and kept alive while the editor
    window opens and closes -- the editor only shows it. The audio path is the same AudioEngine code the standalone
    app runs, fed by processBlock instead of an audio device.

    Realtime: processBlock copies the input (the host's buffer is in place, the engine needs it separate), runs the
    engine in chunks of at most the prepared block size, and moves MIDI into a lock-free FIFO that a message-thread
    timer drains (MainComponent's MIDI handling posts to the message thread itself, which allocates).
*/
class PluginProcessor : public juce::AudioProcessor,
                        private juce::Timer
{
public:
    PluginProcessor();
    ~PluginProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    MainComponent& getMainComponent() noexcept { return *mainComponent; }

private:
    void timerCallback() override;

    std::shared_ptr<OpenGuitarMultiFxLookAndFeel> lookAndFeel;
    std::unique_ptr<MainComponent> mainComponent;
    juce::AudioBuffer<float> inputCopy;
    int preparedBlockSize = 0;

    // Short MIDI messages (CC / Program Change -- all this app reacts to), audio thread -> message thread.
    static constexpr int midiFifoSize = 512;
    juce::AbstractFifo midiFifo { midiFifoSize };
    std::array<std::array<juce::uint8, 3>, midiFifoSize> midiData {};

    // getStateInformation may come from a non-message thread in some hosts; then the last state the timer built is
    // returned instead of touching the UI-owned chain.
    juce::CriticalSection stateLock;
    juce::MemoryBlock cachedState;
    int stateRefreshCountdown = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginProcessor)
};

} // namespace openguitarmultifx
