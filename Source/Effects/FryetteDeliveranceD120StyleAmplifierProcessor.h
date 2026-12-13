#pragma once

#include "DualMono.h"
#include "EffectProcessor.h"
#include "NodalCircuit.h"
#include "TubeAmpCommon.h"

#include <array>

namespace openguitarmultifx
{

/**
    A Fryette Deliverance D120-style guitar amplifier, modelled at component level on NodalCircuit
    (docs/circuits/FryetteDeliveranceD120.md -- read that file to understand this processor). The
    Deliverance D120 is Steven Fryette's ~120 W single-channel high-gain head: two cascaded gain controls
    (Gain I with a treble-bleed voicing network, Gain II), a front-panel More/Less switch that adds a
    fourth preamp gain stage, a TMB stack with presence, and FOUR KT88 beam tetrodes at ~520V on the
    plates -- an amp built for tight, saturated aggression.

    Modelled: up to four 12AX7 gain stages plus a cathode follower into the TMB stack, the 12AX7
    long-tailed-pair phase inverter with global negative feedback and presence, four KT88s as two
    push-pull pairs in fixed bias, and the output transformer into a resonant speaker load. The effects
    loop, the series/parallel output wiring and the footswitch relays are not modelled.

    Controls, page 1 (mirrors the front panel): Gain I, Gain II, More, Treble, Mid, Bass, Presence,
    Depth, Master. Page 2 (synthetic): Power Drive (PI drive), Bias, Tube Feel, Speaker (4 / 8 / 16 ohm), Output.
*/
class FryetteDeliveranceD120StyleAmplifierProcessor : public EffectProcessor
{
public:
    FryetteDeliveranceD120StyleAmplifierProcessor();

    void prepare (double sampleRate, int maxBlockSize, int numChannels) override;
    void process (juce::AudioBuffer<float>& buffer) override;
    void reset() override { forceReprepare(); }

    juce::AudioProcessorParameterGroup* getParameters() override { return parameters.get(); }
    std::unique_ptr<juce::XmlElement> getState() const override { return EffectProcessor::getState(); }
    void setState (const juce::XmlElement& state) override { EffectProcessor::setState (state); }
    const char* getName() const override { return "Fryette Deliverance D120"; }
    juce::Colour getAccentColour() const override { return juce::Colour (0xff2e1a0a); } // dark bronze
    void drawIcon (juce::Graphics& g, juce::Rectangle<float> b) const override;

    /** ~120 W into 16 ohm is ~62 V peak. */
    static constexpr double outputScale = 1.0 / 62.0;

    // ---- reduced-order power stage ----
    // Less vs More at the default knobs (AmpSwitchLevelSurvey: the dB midpoint of the E3 tone and the guitar DI, so neither picking strength is off by more than ~6 dB): Less is raised by this much so the switch keeps
    // the level (user request 2026-11-02: "salto de volume bizarro").
    static constexpr double lessLevelMatchDb = 25.7;
    static inline bool reducedOrder = false;
    // Twin Reverb's fitted 6L6GC constants (same tube type and push-pull topology).
    static constexpr double bmGain0 = 9.5;
    static constexpr double bmYmax = 0.198;
    static constexpr double bmKneeN = 6.0;
    static inline bool kneeAdaa = true; // E02.1: ADAA on the power knee (KneeAdaa.h); tests A/B it
    static constexpr double bmShelfHz = 90.0;
    static constexpr double bmShelfHfGain = 1.3;  // refitted after the cathodyne + CF-driver rebuild

    // ---- diagnostics ----
    bool dcConverged() const noexcept { return dcOk; }
    enum class Probe { v1aPlate, v1bPlate, v2aPlate, v2bPlate, followerOut, toneStackOut,
                       phaseInverterGrid, phaseInverterPlateA, phaseInverterPlateB, phaseInverterTail,
                       powerPlateA, powerPlateB, powerGridA, speaker, biasNode, feedbackNode };
    double debugVoltage (Probe p) const noexcept;
    double getSolveFailureRate() const noexcept
    {
        return sampleCount > 0 ? (double) failureCount / (double) sampleCount : 0.0;
    }
    double railPlates() const noexcept { return channels[0].supply.voltage (channels[0].sA); }
    double railScreens() const noexcept { return channels[0].supply.voltage (channels[0].sB); }
    double railPi() const noexcept { return channels[0].supply.voltage (channels[0].sC); }
    double railV2() const noexcept { return channels[0].supply.voltage (channels[0].sD); }
    double railV1() const noexcept { return channels[0].supply.voltage (channels[0].sE); }
    double debugIterations (int block) const noexcept;
    int debugLastPowerIterations() const noexcept;
    long long debugPreFailures() const noexcept { return failuresPre; }
    long long debugPowerFailures() const noexcept { return failuresPower; }
    long long debugSanityRejects() const noexcept { return sanityRejects; }
    double debugWorstSaneVolts() const noexcept { return worstSaneVolts; }
    int debugRecoveries() const noexcept { return recoveries; }
    bool debugLastSampleOk() const noexcept { return lastSampleOk; }
    void debugSetResistiveLoad (double ohms);
    void debugSetFeedbackResistance (double ohms);
    void debugFreezeSupplyCurrent (bool freeze) { supplyCurrentFrozen = freeze; }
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
        double chanTrim = 1.0; // eased channel level match
        bool alignOutput = false;

        // preamp: up to four cascaded 12AX7 gain stages + cathode follower
        int pSrcV3 = 0, pSrcV2 = 0, pSrcE = 0, pSrcIn = 0;
        int rGain1Top = 0, rGain1Bot = 0, rGain2Top = 0, rGain2Bot = 0, rMoreSeries = 0, rMoreBypass = 0;
        NodalCircuit::Node pPlateV1a = 0, pPlateV1b = 0, pPlateV2a = 0, pPlateV2b = 0, pFollower = 0;
        double followerDc = 0.0;

        // power section
        int wSrcCf = 0, wSrcPi = 0, wSrcCt = 0, wSrcBias = 0;
        int rSpkRe = 0, rSpkRp = 0, rSpkEddy = 0, capSpkCp = 0, grpSpkLe = 0, grpSpkLp = 0;
        int rFeedback = 0, rTrebleTop = 0, rTrebleBottom = 0, rBass = 0, rMidTop = 0, rMidBottom = 0,
            rPresTop = 0, rPresBottom = 0, rBiasTrim = 0, rMasterTop = 0, rMasterBottom = 0;
        int penA = 0, penB = 0;
        NodalCircuit::Node wToneIn = 0, wOut = 0, wPlateA = 0, wPlateB = 0, wGridA = 0, wTail = 0,
                           wTone = 0, wPP1 = 0, wPP2 = 0, wPowerGridA = 0, wBias = 0, wFeedback = 0;
        double screenDropA = 0.0, screenDropB = 0.0;
        double vScreen = 460.0;
        double vCt = 460.0;

        // reducedOrder behavioural power stage state
        double bmRail = 0.0, bmEnvelope = 0.0, bmOutput = 0.0, bmToneState = 0.0;
        double bmPrevU = 0.0; // the knee\'s previous normalised input (ADAA)
        double bmDepthLp = 0.0;
        int rDepth = 0, grpDepthL = 0;
        tubeamp::PowerStageTail bmTail; // OT + speaker reaction + even-order tail (TubeAmpCommon.h)
        tubeamp::CouplingCapHighpass piCoupling; // the PI's input cap, which reducedOrder otherwise skips

        // supply
        int iA = 0, iB = 0, iC = 0, iD = 0, iE = 0, srcVoc = 0;
        int rRect = 0;
        NodalCircuit::Node sA = 0, sB = 0, sC = 0, sD = 0, sE = 0;
        double sumPlate = 0.0, sumScreen = 0.0;
        int sumCount = 0;
        int supplyCounter = 0;
    };

    void buildChannel (Channel& ch);
    struct Knobs
    {
        double gain1, gain2, treble, mid, bass, presence, master, powerDrive, bias, tubeFeel;
        int speaker;
        int more;
        double depth = 0.5;
    };
    void updatePots (const Knobs& k);
    void recover (Channel& ch) const;
    void applySpeaker (Channel& ch, int index) const;
    int appliedSpeaker = -1;
    double speakerGain = 1.0;
    bool resistiveLoadForced = false;
    mutable int recoveries = 0;
    long long sanityRejects = 0;
    double worstSaneVolts = 0.0;
    Knobs lastKnobs {};
    double idleSupplyCurrent = 0.0;
    double feedbackOverride = 0.0;
    bool supplyCurrentFrozen = false;
    void updateSupply (Channel& ch) const;
    double behavioralPowerStage (Channel& ch, double toneVoltage) const noexcept;

    std::array<Channel, 2> channels;
    DualMonoShortcut shortcut;

    juce::AudioParameterFloat* cabParam = nullptr;
    std::unique_ptr<juce::AudioProcessorParameterGroup> parameters;
    juce::AudioParameterFloat* gain1Param = nullptr;
    juce::AudioParameterFloat* gain2Param = nullptr;
    juce::AudioParameterFloat* moreParam = nullptr;
    juce::AudioParameterFloat* trebleParam = nullptr;
    juce::AudioParameterFloat* midParam = nullptr;
    juce::AudioParameterFloat* bassParam = nullptr;
    juce::AudioParameterFloat* presenceParam = nullptr;
    juce::AudioParameterFloat* depthParam = nullptr;
    juce::AudioParameterFloat* masterParam = nullptr;
    juce::AudioParameterFloat* outputParam = nullptr;
    juce::AudioParameterFloat* powerParam = nullptr;
    juce::AudioParameterFloat* biasParam = nullptr;
    juce::AudioParameterFloat* tubeFeelParam = nullptr;
    juce::AudioParameterFloat* speakerParam = nullptr;

    juce::SmoothedValue<float> smoothedGain1, smoothedGain2, smoothedTreble, smoothedMid, smoothedBass,
        smoothedPresence, smoothedDepth, smoothedMaster, smoothedOutput, smoothedPower, smoothedBias, smoothedFeel;

        /** JUCE's reset() must return the circuit to its DC operating point -- an
        empty reset() (the bug this fixes) left stale capacitor state forever.
        prepare() deliberately no-ops on a same-rate re-prepare to protect live
        state during the UI's chain-reorder, so reset() re-arms the rate and
        forces the rebuild. Control thread only. */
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
    bool lastSampleOk = true;

    static constexpr int controlInterval = 16;
    static constexpr int supplyInterval = 8;
    static constexpr int restRefreshInterval = 512;
};

} // namespace openguitarmultifx
