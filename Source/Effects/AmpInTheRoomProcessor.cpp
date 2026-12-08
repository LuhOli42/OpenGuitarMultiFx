#include "AmpInTheRoomProcessor.h"
#include "IconKit.h"

#include <IconData.h>

#include <cmath>

namespace openguitarmultifx
{

namespace
{
    // Shoebox geometry constants (metres). The cab is on the floor near the
    // back wall and the listener stands `distance` in front of it. The two
    // output channels share one image-source delay set; their side-wall tap
    // gains differ (head shadowing) so the left/right reflection patterns
    // are asymmetric without a delay difference that would comb-filter the
    // mono sum.
    constexpr float speedOfSoundMps = 343.0f;
    constexpr float cabHeightM = 0.35f;        // speaker centre of a cab on the floor
    constexpr float listenerEarHeightM = 1.2f;
    constexpr float headShadowGain = 0.5f;     // far-side wall heard at half level

    // Broadband wall absorption per reflection, and the one-pole lowpass
    // corner that gives each bounce its gentle frequency-dependent loss.
    constexpr float wallAbsorption[5] = { 0.72f, 0.88f, 0.80f, 0.82f, 0.82f };
    constexpr float reflectionCutoffHz[5] = { 2200.0f, 5200.0f, 6000.0f, 6500.0f, 6500.0f };
}

AmpInTheRoomProcessor::AmpInTheRoomProcessor()
{
    auto room = std::make_unique<juce::AudioParameterFloat> (
        "air_room", "Room", juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f);
    auto distance = std::make_unique<juce::AudioParameterFloat> (
        "air_distance", "Distance", juce::NormalisableRange<float> (0.5f, 4.0f), 1.5f);
    auto mix = std::make_unique<juce::AudioParameterFloat> (
        "air_mix", "Mix", juce::NormalisableRange<float> (0.0f, 1.0f), 0.35f);
    auto width = std::make_unique<juce::AudioParameterFloat> (
        "air_width", "Width", juce::NormalisableRange<float> (0.0f, 1.0f), 0.8f);

    roomParam = room.get();
    distanceParam = distance.get();
    mixParam = mix.get();
    widthParam = width.get();

    parameters = std::make_unique<juce::AudioProcessorParameterGroup> (
        "air", "Amp in the Room", "|",
        std::move (room), std::move (distance), std::move (mix), std::move (width));
}

void AmpInTheRoomProcessor::prepare (double sampleRate, int, int)
{
    currentSampleRate = sampleRate;

    // The largest shoebox plus the longest distance produces reflections far
    // below this ceiling, but the buffer is sized once here for the worst
    // case at whatever rate the device is running.
    const int delayLength = juce::jmax (4, (int) (maxDelayMs * 0.001f * sampleRate) + 4);
    delayLine.prepare (2, delayLength);

    for (int ch = 0; ch < 2; ++ch)
    {
        for (int d = 0; d < numDiffusers; ++d)
        {
            diffusers[(size_t) ch][(size_t) d].prepare (sampleRate, diffuserDelayMs[d]);
            diffusers[(size_t) ch][(size_t) d].feedback = 0.5f;
        }
        wetMatch[(size_t) ch].prepare (sampleRate, 0.8f);
    }

    // Direct sound (index 0) is not filtered; the five reflection taps share
    // these lowpass coefficients but keep independent state per output channel.
    lowpassCoeff.fill (0.0f);
    for (int t = 1; t < numTaps; ++t)
        lowpassCoeff[(size_t) t] = (float) (1.0 - std::exp (-2.0 * 3.14159265358979323846 * reflectionCutoffHz[t - 1] / sampleRate));

    smoothedRoom.reset (sampleRate, paramRampSeconds);
    smoothedRoom.setCurrentAndTargetValue (roomParam->get());
    smoothedDistance.reset (sampleRate, paramRampSeconds);
    smoothedDistance.setCurrentAndTargetValue (distanceParam->get());
    smoothedMix.reset (sampleRate, paramRampSeconds);
    smoothedMix.setCurrentAndTargetValue (mixParam->get());
    smoothedWidth.reset (sampleRate, paramRampSeconds);
    smoothedWidth.setCurrentAndTargetValue (widthParam->get());

    updateGeometry (roomParam->get(), distanceParam->get());
    reset();
}

void AmpInTheRoomProcessor::reset()
{
    delayLine.clear();
    for (auto& bank : diffusers)
        for (auto& d : bank)
            d.clear();
    for (auto& state : lowpassState)
        state.fill (0.0f);
    for (auto& m : wetMatch)
        m.reset();
}

void AmpInTheRoomProcessor::updateGeometry (float roomNorm, float distanceM)
{
    roomNorm = juce::jlimit (0.0f, 1.0f, roomNorm);
    distanceM = juce::jlimit (0.5f, 4.0f, distanceM);

    // Small / large shoeboxes, linearly interpolated. A continuous Room knob
    // keeps the parameter set small; the dimensions stay within the range
    // where the first reflections land before ~25 ms.
    const float roomWidth = 3.0f + 4.0f * roomNorm;
    const float roomDepth = 3.6f + 5.4f * roomNorm;
    const float roomHeight = 2.4f + 1.0f * roomNorm;

    const float sourceX = roomWidth * 0.5f;
    const float sourceY = juce::jmax (0.6f, roomDepth * 0.35f);
    const float sourceZ = cabHeightM;
    const float listenerX = sourceX;
    const float listenerY = sourceY + distanceM;
    const float listenerZ = listenerEarHeightM;
    const float dz = listenerZ - sourceZ;

    auto distanceSquared = [] (float dx, float dy, float dzOffset)
    {
        return dx * dx + dy * dy + dzOffset * dzOffset;
    };

    // Direct sound is the 0 dB reference; each image source spreads as 1/r
    // relative to that direct path and loses a little broadband energy to
    // its wall. The lowpass applies the frequency-dependent part per tap.
    const float directPath = std::sqrt (distanceSquared (0.0f, distanceM, dz));

    const float floorPath = std::sqrt (distanceSquared (0.0f, distanceM, listenerZ + sourceZ));
    const float ceilingPath = std::sqrt (distanceSquared (0.0f, distanceM, 2.0f * roomHeight - sourceZ - listenerZ));
    const float backPath = std::sqrt (distanceSquared (0.0f, listenerY + sourceY, dz));
    const float leftWallPath = std::sqrt (distanceSquared (sourceX + listenerX, distanceM, dz));
    const float rightWallPath = leftWallPath; // symmetric room, so the image distance is the same

    const float floorGain = directPath / floorPath * wallAbsorption[0];
    const float ceilingGain = directPath / ceilingPath * wallAbsorption[1];
    const float backGain = directPath / backPath * wallAbsorption[2];
    const float leftWallGain = directPath / leftWallPath * wallAbsorption[3];
    const float rightWallGain = directPath / rightWallPath * wallAbsorption[4];

    // Delays are RELATIVE to the direct path: the dry input already IS the direct sound (a close-mic'd cab), so the
    // wet's direct tap must line up with it sample for sample. An absolute delay (directPath / c, ~4.5 ms at 1.5 m)
    // put a delayed copy of the dry under the Mix crossfade -- a comb with notches every ~220 Hz, i.e. exactly the
    // boxy colouration this block exists to remove.
    auto makeTap = [&] (float pathM, float gain, int lowpassIndex)
    {
        const float delayMs = juce::jmax (0.0f, pathM - directPath) / speedOfSoundMps * 1000.0f;
        return Tap { delayMs, delayMs * 0.001f * (float) currentSampleRate, gain, lowpassIndex };
    };

    // Both channels share the same delays; only the side-wall gains differ
    // (the near-side wall is full level, the far-side wall is shadowed).
    // Keeping the delays identical is what makes L+R mono-compatible.
    for (int ch = 0; ch < 2; ++ch)
    {
        const float sideScaleLeft = (ch == 0) ? 1.0f : headShadowGain;
        const float sideScaleRight = (ch == 1) ? 1.0f : headShadowGain;

        taps[(size_t) ch][0] = makeTap (directPath, 1.0f, -1);
        taps[(size_t) ch][1] = makeTap (floorPath, floorGain, 1);
        taps[(size_t) ch][2] = makeTap (ceilingPath, ceilingGain, 2);
        taps[(size_t) ch][3] = makeTap (backPath, backGain, 3);
        taps[(size_t) ch][4] = makeTap (leftWallPath, leftWallGain * sideScaleLeft, 4);
        taps[(size_t) ch][5] = makeTap (rightWallPath, rightWallGain * sideScaleRight, 5);
    }
}

std::array<float, AmpInTheRoomProcessor::numTaps> AmpInTheRoomProcessor::getTapDelayTimesMs() const noexcept
{
    std::array<float, numTaps> times {};
    for (int t = 0; t < numTaps; ++t)
        times[(size_t) t] = taps[0][(size_t) t].delayMs;
    return times;
}

void AmpInTheRoomProcessor::process (juce::AudioBuffer<float>& buffer)
{
    if (currentSampleRate <= 0.0)
        return;

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    if (numSamples <= 0 || numChannels <= 0)
        return;

    const int numOutputs = juce::jmin (2, numChannels);
    const bool stereo = numOutputs == 2;

    auto* out0 = buffer.getWritePointer (0);
    auto* out1 = stereo ? buffer.getWritePointer (1) : nullptr;

    smoothedRoom.setTargetValue (roomParam->get());
    smoothedDistance.setTargetValue (distanceParam->get());
    smoothedMix.setTargetValue (mixParam->get());
    smoothedWidth.setTargetValue (widthParam->get());

    const float room = smoothedRoom.skip (numSamples);
    const float distance = smoothedDistance.skip (numSamples);

    const auto previousTaps = taps;
    updateGeometry (room, distance);

    float* delayData0 = delayLine.getChannelData (0);
    float* delayData1 = delayLine.getChannelData (1);
    const float invNumSamples = 1.0f / (float) numSamples;

    auto readTap = [&] (int channel, int tapIndex, float blend)
    {
        const auto& from = previousTaps[(size_t) channel][(size_t) tapIndex];
        const auto& to = taps[(size_t) channel][(size_t) tapIndex];
        const float delaySamples = from.delaySamples + (to.delaySamples - from.delaySamples) * blend;
        const float gain = from.gain + (to.gain - from.gain) * blend;

        int i0 = 0, i1 = 0;
        float frac = 0.0f;
        delayLine.getReadIndices (delaySamples, i0, i1, frac);
        const float* data = channel == 0 ? delayData0 : delayData1;
        float sample = data[i0] + frac * (data[i1] - data[i0]);

        const int lowpassIndex = to.lowpassIndex;
        if (lowpassIndex >= 0)
        {
            const float coefficient = lowpassCoeff[(size_t) lowpassIndex];
            float& state = lowpassState[(size_t) channel][(size_t) tapIndex];
            state += coefficient * (sample - state);
            sample = state;
        }

        return sample * gain;
    };

    for (int i = 0; i < numSamples; ++i)
    {
        const float blend = (float) (i + 1) * invNumSamples;
        const float dry0 = out0[i];
        const float dry1 = stereo ? out1[i] : 0.0f;
        const float mono = stereo ? 0.5f * (dry0 + dry1) : dry0;

        const int writePos = delayLine.writePos;
        delayData0[writePos] = mono;
        delayData1[writePos] = mono;

        // Only the reflections are diffused: smearing the direct tap's phase through the allpasses would make it
        // comb against the (undelayed) dry under the Mix crossfade, the same failure as an absolute direct delay.
        float wetL = 0.0f;
        float wetR = 0.0f;
        for (int t = 1; t < numTaps; ++t)
        {
            wetL += readTap (0, t, blend);
            wetR += readTap (1, t, blend);
        }

        for (int d = 0; d < numDiffusers; ++d)
        {
            wetL = diffusers[0][(size_t) d].process (wetL);
            wetR = diffusers[1][(size_t) d].process (wetR);
        }

        wetL += readTap (0, 0, blend);
        wetR += readTap (1, 0, blend);

        const float width = smoothedWidth.getNextValue();
        const float wetMid = 0.5f * (wetL + wetR);
        const float outWetL = wetMid + (wetL - wetMid) * width;
        const float outWetR = wetMid + (wetR - wetMid) * width;
        const float mix = smoothedMix.getNextValue();

        if (stereo)
        {
            wetMatch[0].accumulate (dry0, outWetL);
            wetMatch[1].accumulate (dry1, outWetR);

            if (mix <= 0.0f)
            {
                out0[i] = dry0;
                out1[i] = dry1;
            }
            else if (mix >= 1.0f)
            {
                out0[i] = outWetL * wetMatch[0].gain();
                out1[i] = outWetR * wetMatch[1].gain();
            }
            else
            {
                out0[i] = dry0 * (1.0f - mix) + outWetL * mix * wetMatch[0].gain();
                out1[i] = dry1 * (1.0f - mix) + outWetR * mix * wetMatch[1].gain();
            }
        }
        else
        {
            wetMatch[0].accumulate (dry0, wetMid);
            if (mix <= 0.0f)
                out0[i] = dry0;
            else if (mix >= 1.0f)
                out0[i] = wetMid * wetMatch[0].gain();
            else
                out0[i] = dry0 * (1.0f - mix) + wetMid * mix * wetMatch[0].gain();
        }

        delayLine.advance();
    }

    wetMatch[0].endBlock (numSamples, 1);
    if (stereo)
        wetMatch[1].endBlock (numSamples, 1);
}

void AmpInTheRoomProcessor::drawIcon (juce::Graphics& g, juce::Rectangle<float> b) const
{
    // Cabs category, and this block is fundamentally the cab-in-a-room box:
    // reuse cab.svg exactly like IRLoaderProcessor's "Cab" role and
    // DynamicCabProcessor do (see docs/icons/AGENT-icon-notes.md).
    static const std::unique_ptr<juce::Drawable> svg = icon::loadSvg (IconData::cab_svg, IconData::cab_svgSize);
    icon::drawSvg (g, b, svg.get());
}

} // namespace openguitarmultifx
