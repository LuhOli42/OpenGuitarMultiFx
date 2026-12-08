#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace openguitarmultifx
{

class PluginProcessor;

/**
    Shows the processor's MainComponent (which outlives this window). The app is laid out for a 1280x850 touch panel,
    so it keeps that logical size and the editor scales it to whatever size the user drags the window to (fixed aspect
    ratio), instead of re-laying it out.
*/
class PluginEditor : public juce::AudioProcessorEditor
{
public:
    explicit PluginEditor (PluginProcessor&);
    ~PluginEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int logicalWidth = 1280;
    static constexpr int logicalHeight = 850;

private:
    PluginProcessor& processor;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginEditor)
};

} // namespace openguitarmultifx
