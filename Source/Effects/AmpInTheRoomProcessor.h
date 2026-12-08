#pragma once

#include "EffectProcessor.h"
#include "DelayLine.h"
#include "WetLevelMatcher.h"

#include <array>
#include <memory>

namespace openguitarmultifx
{

/**
    The near/early field of a guitar cabinet radiating into a small room --
    image-source early reflections (roughly 2-50 ms) followed by a little
    diffusion, with no reverb tail. It is meant to sit right after a cab
    (IR cab, Dynamic Cab, an amp's own cab voicing, NAM amp+cab) so the
    close-mic'd near-field capture gets the missing wall/floor/ceiling
    bounces of a real cabinet in a room. Unlike RoomReverbProcessor this is
    not a tail generator: after ~150 ms the energy is gone.
*/
class AmpInTheRoomProcessor : public EffectProcessor
{
public:
    AmpInTheRoomProcessor();

    void prepare (double sampleRate, int maxBlockSize, int numChannels) override;
    void process (juce::AudioBuffer<float>& buffer) override;
    void reset() override;

    juce::AudioProcessorParameterGroup* getParameters() override { return parameters.get(); }
    const char* getName() const override { return "Amp in the Room"; }
    juce::Colour getAccentColour() const override { return juce::Colour (0xff7a5c2d); }
    void drawIcon (juce::Graphics& g, juce::Rectangle<float> b) const override;

    static constexpr int numTaps = 6;
    std::array<float, numTaps> getTapDelayTimesMs() const noexcept;

private:
    struct Tap
    {
        float delayMs = 0.0f;
        float delaySamples = 0.0f;
        float gain = 0.0f;
        int lowpassIndex = -1;
    };

    void updateGeometry (float roomNorm, float distanceM);

    std::unique_ptr<juce::AudioProcessorParameterGroup> parameters;
    juce::AudioParameterFloat* roomParam = nullptr;
    juce::AudioParameterFloat* distanceParam = nullptr;
    juce::AudioParameterFloat* mixParam = nullptr;
    juce::AudioParameterFloat* widthParam = nullptr;

    static constexpr float maxDelayMs = 120.0f;
    static constexpr int numDiffusers = 3;
    static constexpr float diffuserDelayMs[numDiffusers] = { 2.7f, 1.3f, 0.63f };

    FractionalDelayLine delayLine;
    std::array<std::array<Tap, numTaps>, 2> taps;
    std::array<std::array<float, numTaps>, 2> lowpassState;
    std::array<float, numTaps> lowpassCoeff;
    std::array<std::array<AllpassFilter, numDiffusers>, 2> diffusers;
    std::array<WetLevelMatcher, 2> wetMatch;

    double currentSampleRate = 0.0;
    juce::SmoothedValue<float> smoothedRoom, smoothedDistance, smoothedMix, smoothedWidth;
};

} // namespace openguitarmultifx
