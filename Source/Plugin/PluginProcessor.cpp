#include "PluginProcessor.h"
#include "PluginEditor.h"

#include "../UI/MainComponent.h"
#include "../UI/OpenGuitarMultiFxLookAndFeel.h"
#include "../UI/Theme.h"

namespace openguitarmultifx
{

namespace
{
    /** One look-and-feel for every instance in this binary, the JUCE default while any instance lives (the standalone
        app sets it the same way in Main.cpp; popups and cards read the default). Message thread. */
    std::shared_ptr<OpenGuitarMultiFxLookAndFeel> acquireLookAndFeel()
    {
        static std::weak_ptr<OpenGuitarMultiFxLookAndFeel> shared;
        if (auto existing = shared.lock())
            return existing;
        theme::load();
        auto created = std::shared_ptr<OpenGuitarMultiFxLookAndFeel> (new OpenGuitarMultiFxLookAndFeel(),
                                                                      [] (OpenGuitarMultiFxLookAndFeel* lf)
                                                                      {
                                                                          if (&juce::LookAndFeel::getDefaultLookAndFeel() == lf)
                                                                              juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
                                                                          delete lf;
                                                                      });
        juce::LookAndFeel::setDefaultLookAndFeel (created.get());
        shared = created;
        return created;
    }

    constexpr int stateVersion = 1;
}

PluginProcessor::PluginProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    lookAndFeel = acquireLookAndFeel();
    mainComponent = std::make_unique<MainComponent> (true);
    startTimerHz (30);
}

PluginProcessor::~PluginProcessor()
{
    stopTimer();
    mainComponent = nullptr;   // stops the engine before the processors it runs go away
    lookAndFeel = nullptr;
}

bool PluginProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    const auto in = layouts.getMainInputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono())
        return false;
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void PluginProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    preparedBlockSize = juce::jmax (1, samplesPerBlock);
    const int numIn = getTotalNumInputChannels();
    inputCopy.setSize (juce::jmax (1, numIn), preparedBlockSize, false, true, false);
    mainComponent->getAudioEngine().hostPrepare (sampleRate, preparedBlockSize, numIn, getTotalNumOutputChannels());
}

void PluginProcessor::releaseResources()
{
    mainComponent->getAudioEngine().hostRelease();
}

void PluginProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    for (const auto metadata : midi)
    {
        const auto message = metadata.getMessage();
        if (! (message.isController() || message.isProgramChange()))
            continue;
        const auto scope = midiFifo.write (1);
        if (scope.blockSize1 + scope.blockSize2 == 0)
            break;   // full: drop, the UI is not keeping up anyway
        auto& slot = midiData[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)];
        const auto* raw = message.getRawData();
        slot = { raw[0], message.getRawDataSize() > 1 ? raw[1] : (juce::uint8) 0,
                 message.getRawDataSize() > 2 ? raw[2] : (juce::uint8) 0 };
    }
    midi.clear();

    const int numIn = juce::jmin (getTotalNumInputChannels(), inputCopy.getNumChannels());
    const int numOut = getTotalNumOutputChannels();
    const int total = buffer.getNumSamples();
    auto& engine = mainComponent->getAudioEngine();

    // A host may hand over more than it announced in prepareToPlay: run it in prepared-size chunks.
    for (int start = 0; start < total; start += preparedBlockSize)
    {
        const int n = juce::jmin (preparedBlockSize, total - start);
        const float* inputs[32] = {};
        float* outputs[32] = {};
        for (int ch = 0; ch < numIn && ch < 32; ++ch)
        {
            inputCopy.copyFrom (ch, 0, buffer, ch, start, n);
            inputs[ch] = inputCopy.getReadPointer (ch);
        }
        for (int ch = 0; ch < numOut && ch < 32; ++ch)
            outputs[ch] = buffer.getWritePointer (ch, start);
        engine.hostProcess (inputs, juce::jmin (numIn, 32), outputs, juce::jmin (numOut, 32), n);
    }
}

void PluginProcessor::timerCallback()
{
    const auto scope = midiFifo.read (midiFifo.getNumReady());
    const auto deliver = [this] (int start, int count)
    {
        for (int i = 0; i < count; ++i)
        {
            const auto& m = midiData[(size_t) (start + i)];
            const int size = juce::MidiMessage::getMessageLengthFromFirstByte (m[0]);
            mainComponent->handleHostMidi (juce::MidiMessage (m.data(), juce::jlimit (1, 3, size)));
        }
    };
    deliver (scope.startIndex1, scope.blockSize1);
    deliver (scope.startIndex2, scope.blockSize2);

    if (--stateRefreshCountdown <= 0)
    {
        stateRefreshCountdown = 30;   // ~1 s
        juce::MemoryBlock fresh;
        if (auto xml = mainComponent->createStateXml())
        {
            xml->setAttribute ("pluginStateVersion", stateVersion);
            copyXmlToBinary (*xml, fresh);
        }
        const juce::ScopedLock lock (stateLock);
        cachedState = std::move (fresh);
    }
}

void PluginProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (juce::MessageManager::existsAndIsCurrentThread())
    {
        if (auto xml = mainComponent->createStateXml())
        {
            xml->setAttribute ("pluginStateVersion", stateVersion);
            copyXmlToBinary (*xml, destData);
            const juce::ScopedLock lock (stateLock);
            cachedState = destData;
        }
        return;
    }
    const juce::ScopedLock lock (stateLock);
    destData = cachedState;
}

void PluginProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::shared_ptr<juce::XmlElement> xml (getXmlFromBinary (data, sizeInBytes));
    if (xml == nullptr)
        return;
    {
        const juce::ScopedLock lock (stateLock);
        cachedState.replaceAll (data, (size_t) sizeInBytes);
    }
    if (juce::MessageManager::existsAndIsCurrentThread())
    {
        mainComponent->restoreStateXml (*xml);
        return;
    }
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (mainComponent.get()), xml]
    {
        if (auto* main = safe.getComponent())
            main->restoreStateXml (*xml);
    });
}

juce::AudioProcessorEditor* PluginProcessor::createEditor()
{
    return new PluginEditor (*this);
}

} // namespace openguitarmultifx

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new openguitarmultifx::PluginProcessor();
}
