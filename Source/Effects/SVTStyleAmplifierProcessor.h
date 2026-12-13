#pragma once

#include "EffectProcessor.h"
#include "NodalCircuit.h"
#include "TubeAmpCommon.h"

#include <array>

namespace openguitarmultifx
{

/**
    An Ampeg SVT-CL-style bass amplifier, modelled at component level on NodalCircuit from the amp's
    service schematic (see docs/circuits/AmpegSVT.md -- read that file to understand this processor).

    Two solver blocks plus a small power-supply model:
      1. the preamp -- V1:B and V1:A 12AX7 gain stages around the Ultra-Lo network and the Gain pot, the
         Baxandall-style bass/treble tone section, the V2:B recovery stage, the tapped-inductor mid trap
         with its 3-position frequency select, the Master pot and the V2:A cathode-follower output;
      2. everything the global feedback loop passes through -- the 12AX7 long-tailed-pair phase splitter,
         the two 12AU7 common-cathode drivers with their resistive level-shifters (which is where the
         output tubes' -45 V bias actually comes from), the six 6550s as two push-pull triples, the output
         transformer (coupled inductors), the speaker and the negative feedback into the phase splitter;
      3. the rectifier / filter supply, whose sag under load is a large part of the character.

    Controls, page 1: Input (0 dB / -15 dB -- the amp's two front-panel jacks), Gain, Ultra-Lo, Ultra-Hi
    (the faceplate rocker switches), Bass, Mid + Mid Frequency (the 3-position 220/800/3000 Hz tapped-
    inductor select), Treble, Master. Page 2 (synthetic, plus Output -- a plug-in level control): Power
    Drive (a master volume between the preamp and the phase splitter), Bias (the driver level-shifter tap,
    so hot/cold like the amp's own bias trims), Tube Feel (how much the supply sags and how little negative
    feedback there is: 0 = stiff and solid-state-like, 1 = the real amp) and Speaker (2 / 4 / 8 ohm, a
    speaker with its voice-coil inductance and cone resonance).
*/
class SVTStyleAmplifierProcessor : public EffectProcessor
{
public:
    SVTStyleAmplifierProcessor();

    void prepare (double sampleRate, int maxBlockSize, int numChannels) override;
    void process (juce::AudioBuffer<float>& buffer) override;
    void reset() override { forceReprepare(); }

    juce::AudioProcessorParameterGroup* getParameters() override { return parameters.get(); }
    const char* getName() const override { return "SVT"; }
    juce::Colour getAccentColour() const override { return juce::Colour (0xff4a78c9); }
    void drawIcon (juce::Graphics& g, juce::Rectangle<float> b) const override;

    /** Amplifier output (speaker-terminal volts) is scaled by this to get a signal level. */
    static constexpr double outputScale = 1.0 / 55.0;   // reducedOrder speaker-level mapping (below)
    static constexpr double fullOutputScale = 1.0 / 55.0; // 300 W into 4 ohm is ~49 Vrms at the terminal

    /** Ships reducedOrder in the app (the full LTP + drivers + 6x6550 + OT + NFB netlist is the
        calibration reference -- same pattern as AmpegB15StyleAmplifierProcessor). EffectRegistry.cpp
        flips this on centrally; the unit tests reset it to false so they keep probing the reference
        model. Calibrated (SVT_POWERCAL) against this amp's own stabilised reference. */
    static inline bool reducedOrder = false;
    static constexpr double bmGain0 = 1.1;       // closed-loop gain, cin -> speaker volts, at the nominal rail (SVT_POWERCAL)
    static constexpr double bmYmax = 0.052;      // peak output as a fraction of the (possibly sagged) rail at full drive
    static constexpr double bmKneeN = 6.0;
    static inline bool kneeAdaa = true; // E02.1: ADAA on the power knee (KneeAdaa.h); tests A/B it
    static constexpr double bmShelfHz = 70.0;    // speaker-magnetics low-shelf pole
    static constexpr double bmShelfHfGain = 1.0;
    static constexpr double bmAsym = 0.0;       // push-pull clip asymmetry, envelope-scaled (PowerStageAsymBench fit)
    static constexpr double bmSoftS = 15.0;     // scale of the gated low-level cubic bloom (speaker volts)
    static constexpr double bmSoftOdd = 1.45;    // odd-order bloom weight (fades as the knee engages)
    static constexpr double bmSoftEven = 0.015; // even-order bloom weight, per volt of swing
    static constexpr double bmDcHz = 8.0;        // OT low-frequency saturation rolloff
    static constexpr double bmLevelTrim = 1.0;   // post-stage level trim fitted against this amp's own netlist

    // ---- diagnostics for tests ----
    bool dcConverged() const noexcept { return dcOk; }
    enum class Probe { firstPlate, secondPlate, toneStackOut, recoveryPlate, midNode, followerOut,
                       phaseInverterGrid, phaseInverterPlateA, phaseInverterPlateB, phaseInverterTail,
                       driverPlateA, powerGridA, powerPlateA, powerPlateB, speaker, powerInput };
    double debugVoltage (Probe p) const noexcept;
    double getSolveFailureRate() const noexcept
    {
        return sampleCount > 0 ? (double) failureCount / (double) sampleCount : 0.0;
    }
    /** Supply rails at the last update: plates (B+), screens/drivers, preamp+PI. */
    double railPlates() const noexcept { return channels[0].supply.voltage (channels[0].sA); }
    double railScreens() const noexcept { return channels[0].supply.voltage (channels[0].sB); }
    double railPreamp() const noexcept { return channels[0].supply.voltage (channels[0].sC); }
    /** Development/test hook: replaces the negative-feedback resistor (a huge value opens the loop). */
    void debugSetFeedbackResistance (double ohms);
    /** Test hook: replaces the speaker by a plain resistor. */
    void debugSetResistiveLoad (double ohms);

    double debugIterations (int block) const noexcept;
    long long debugPreFailures() const noexcept { return failuresPre; }
    long long debugPowerFailures() const noexcept { return failuresPower; }
    long long debugSanityRejects() const noexcept { return sanityRejects; }
    double debugWorstRejectedVolts() const noexcept { return worstRejectedVolts; }
    double debugWorstSaneVolts() const noexcept { return worstSaneVolts; }
    int debugRecoveries() const noexcept { return recoveries; }
    double plateCurrentTotal() const noexcept;
    double screenCurrentTotal() const noexcept;

private:
    struct Channel
    {
        NodalCircuit pre, power, supply;
        NodalCircuit::DynamicState preRest, powerRest, supplyRest;
        int failStreak = 0;
        int restRefreshCounter = 0;
        double lastEmitted = 0.0, declick = 0.0;
        bool alignOutput = false;

        // preamp
        int pSrcVcc = 0, pSrcIn = 0;
        int rGainTop = 0, rGainBot = 0, rBassTop = 0, rBassBot = 0, rTrebleTop = 0, rTrebleBot = 0;
        int rMasterTop = 0, rMasterBot = 0, rMid = 0, swUlGainVx = 0, swUlR20 = 0, swUlGainC7 = 0, swUlC8 = 0, swUhC10 = 0;
        int grpMidL = 0, capMidC = 0;
        NodalCircuit::Node pPlate1 = 0, pPlate2 = 0, pTone = 0, pPlate3 = 0, pMid = 0, pFollower = 0;

        // power section
        int wSrcPre = 0, wSrcPi = 0, wSrcCt = 0, wSrcNeg = 0, wSrcVdr = 0;
        int rFeedback = 0, rBiasTapA = 0, rBiasTapB = 0;
        int rSpkRe = 0, rSpkRp = 0, capSpkCp = 0, grpSpkLe = 0, grpSpkLp = 0;
        int penA = 0, penB = 0;
        NodalCircuit::Node wGridA = 0, wPlateA = 0, wPlateB = 0, wTail = 0, wDrvPlateA = 0,
                           wPowerGridA = 0, wPP1 = 0, wPP2 = 0, wOut = 0;
        double screenDropA = 0.0, screenDropB = 0.0;
        double vScreen = 365.0;

        // supply
        int iA = 0, iB = 0, iC = 0, srcVoc = 0, srcVoc2 = 0, rRect = 0, rRect2 = 0;
        NodalCircuit::Node sA = 0, sB = 0, sC = 0;
        double sumPlate = 0.0, sumScreen = 0.0;
        int sumCount = 0;
        int supplyCounter = 0;

        // reducedOrder behavioural-stage state (EffectRegistry.cpp flips reducedOrder on for the
        // shipping build): the fitted power-stage envelope/rail, the latest sample output and the
        // tone/dc filters that shape it.
        NodalCircuit::Node wTone = 0; ///< survives in the reduced path -- the PI coupling cap's input node.
        double bmRail = 0.0;      // latest sag-managed plate-rail estimate, volts
        double bmPrevU = 0.0; // the knee\'s previous normalised input (ADAA)
        double bmEnvelope = 0.0;  // |input| follower, volts
        double bmInState = 0.0;   // input coupling-cap (DC blocker on the drive) state
        double bmOutput = 0.0;
        double bmToneState = 0.0;
        double bmDcState = 0.0;
        tubeamp::PowerStageTail bmTail;
    };

    void buildChannel (Channel& ch);
    struct Knobs
    {
        double input, gain, ultraLo, ultraHi, bass, middle, midFreq, treble, master;
        double powerDrive, bias, tubeFeel;
        int speaker; // 0 = 2 ohm, 1 = 4, 2 = 8
    };
    void updatePots (const Knobs& k);
    void applySpeaker (Channel& ch, int index) const;
    void applyMidFreq (Channel& ch, int index) const;
    void recover (Channel& ch) const;
    mutable int recoveries = 0;
    long long sanityRejects = 0;
    double worstRejectedVolts = 0.0;
    double worstSaneVolts = 0.0;
    Knobs lastKnobs {};
    double speakerGain = 1.0;
    double idleSupplyCurrent = 0.0;
    bool resistiveLoadForced = false;
    double feedbackOverride = 0.0;
    void updateSupply (Channel& ch) const;

    /** reducedOrder: sag-managed plate-rail estimate from the envelope follower (fitted, SVT_POWERCAL). */
    double sagRail (double envelope) const noexcept;
    /** reducedOrder: fitted power-stage surrogate -- the envelope-scaled knee + the OT/speaker shaping
        all the removed blocks used to provide. process() calls it with the follower/tone-stack output. */
    double behavioralPowerStage (Channel& ch, double toneVoltage, double bias, double feel) const noexcept;

    std::array<Channel, 2> channels;

    juce::AudioParameterFloat* cabParam = nullptr;
    std::unique_ptr<juce::AudioProcessorParameterGroup> parameters;
    juce::AudioParameterFloat* inputParam = nullptr;
    juce::AudioParameterFloat* gainParam = nullptr;
    juce::AudioParameterFloat* ultraLoParam = nullptr;
    juce::AudioParameterFloat* ultraHiParam = nullptr;
    juce::AudioParameterFloat* bassParam = nullptr;
    juce::AudioParameterFloat* middleParam = nullptr;
    juce::AudioParameterFloat* midFreqParam = nullptr;
    juce::AudioParameterFloat* trebleParam = nullptr;
    juce::AudioParameterFloat* masterParam = nullptr;
    juce::AudioParameterFloat* outputParam = nullptr;
    juce::AudioParameterFloat* powerParam = nullptr;
    juce::AudioParameterFloat* biasParam = nullptr;
    juce::AudioParameterFloat* tubeFeelParam = nullptr;
    juce::AudioParameterFloat* speakerParam = nullptr;

    juce::SmoothedValue<float> smoothedGain, smoothedBass, smoothedMiddle, smoothedTreble,
        smoothedMaster, smoothedOutput, smoothedPower, smoothedBias, smoothedFeel;
    int appliedSpeaker = -1;
    int appliedMidFreq = -1;

    void forceReprepare()
    {
        if (sampleRate <= 0.0)
            return;
        const double sr = sampleRate;
        sampleRate = 0.0;
        prepare (sr, 0, 0);
    }

    double sampleRate = 0.0;
    int controlCounter = 0;
    long long sampleCount = 0, failureCount = 0, failuresPre = 0, failuresPower = 0;
    bool dcOk = false;
    bool channel1Stale = false;
    bool channelsSynced = true;
    long long identicalRun = 0;

    static constexpr int controlInterval = 16;
    static constexpr int supplyInterval = 8;
    static constexpr int restRefreshInterval = 512;
};

} // namespace openguitarmultifx
