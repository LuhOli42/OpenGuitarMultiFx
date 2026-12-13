#pragma once

#include "ChannelKnobMemory.h"
#include "DualMono.h"
#include "EffectProcessor.h"
#include "NodalCircuit.h"
#include "TubeAmpCommon.h"

#include <array>

namespace openguitarmultifx
{

/**
    A Bogner Uberschall-style guitar amplifier, modelled at component level on NodalCircuit from the
    factory preamp schematic (educational tracing; docs/circuits/BognerUberschall.md -- read that file
    to understand this processor). The Uberschall ("super sound") is Reinhold Bogner's ~120 W flagship
    high-gain head: four cascaded preamp gain stages with an aggressive bright-cap voiced gain control,
    a TMB/presence network, and FOUR EL34 pentodes -- famous for extreme gain with an unusually TIGHT
    low end, courtesy of small coupling capacitors throughout.

    Modelled: both channels. The overdrive channel's four 12AX7 gain stages plus a cathode follower into the TMB
    stack; the clean channel (V1A -> its bass network and Gain -> V4b -> its own Treble / Middle stack, Presence and
    Volume, added 2026-11-02 from the same tracing); the 12AX7 long-tailed-pair phase inverter with global negative
    feedback and presence, four EL34s as two push-pull pairs in fixed bias, and the output transformer into a resonant
    speaker load. The FX loop buffers and the master-section tube buffers are not modelled (the FX loop is bypassed,
    as the real amp does when nothing is plugged in).

    Controls, page 1 (the real front panel: each channel has its own Gain / Volume / Bass / Middle / Treble /
    Presence, kept per channel by ChannelKnobMemory, plus the global Master): Channel, Gain, Volume, Treble, Middle,
    Bass, Presence, Master.
    Page 2 (synthetic): Power Drive (PI drive), Bias, Tube Feel, Speaker (4 / 8 / 16 ohm), Output.
*/
class BognerUberschallStyleAmplifierProcessor : public EffectProcessor
{
public:
    BognerUberschallStyleAmplifierProcessor();

    void prepare (double sampleRate, int maxBlockSize, int numChannels) override;
    void process (juce::AudioBuffer<float>& buffer) override;
    void reset() override { forceReprepare(); }

    juce::AudioProcessorParameterGroup* getParameters() override { return parameters.get(); }
    std::unique_ptr<juce::XmlElement> getState() const override;
    void setState (const juce::XmlElement& state) override;
    const char* getName() const override { return "Bogner Uberschall"; }
    juce::Colour getAccentColour() const override { return juce::Colour (0xff1c2a3a); } // Bogner blue-black
    void drawIcon (juce::Graphics& g, juce::Rectangle<float> b) const override;

    /** ~120 W into 16 ohm is ~62 V peak. */
    static constexpr double outputScale = 1.0 / 62.0;

    // ---- reduced-order power stage ----
    static inline bool reducedOrder = false;
    // Twin Reverb's fitted 6L6GC constants (same tube type and push-pull topology).
    static constexpr double bmGain0 = 17.0;
    static constexpr double bmLevelTrim = 0.484; // output level against the full netlist (refit 2026-11-01)
    static constexpr double bmYmax = 0.19;
    static constexpr double bmKneeN = 6.0;
    static inline bool kneeAdaa = true; // E02.1: ADAA on the power knee (KneeAdaa.h); tests A/B it
    static constexpr double bmShelfHz = 200.0;
    static constexpr double bmShelfHfGain = 2.2;

    // ---- diagnostics ----
    bool dcConverged() const noexcept { return dcOk; }
    enum class Probe { v1aPlate, v1bPlate, v2bPlate, v3aPlate, followerOut, toneStackOut,
                       phaseInverterGrid, phaseInverterPlateA, phaseInverterPlateB, phaseInverterTail,
                       powerPlateA, powerPlateB, powerGridA, speaker, biasNode, feedbackNode,
                       cleanV1aPlate, cleanV4bPlate, cleanOut, cleanMasterTop };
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
    /** Failed preamp solves and the worst per-sample Newton count, channel 0 (E02.2). */
    long long debugFailedSamples() const noexcept { return channels[0].pre.getFailedSamples(); }
    int debugWorstIterations() const noexcept { return channels[0].pre.getWorstSampleIterations(); }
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
        bool alignOutput = false;

        // clean channel preamp (its own netlist; its output joins the Master's top through swClean)
        NodalCircuit preClean;
        NodalCircuit::DynamicState preCleanRest;
        int cSrcIn = 0, cSrcE = 0, cSrcD = 0;
        int cGainTop = 0, cGainBot = 0, cBass = 0, cMid = 0, cTrebleTop = 0, cTrebleBot = 0, cPres = 0,
            cVolTop = 0, cVolBot = 0;
        NodalCircuit::Node cOut = 0, cPlateV1a = 0, cPlateV4b = 0;

        // preamp: four cascaded 12AX7 gain stages + cathode follower
        int pSrcV3 = 0, pSrcV2 = 0, pSrcE = 0, pSrcIn = 0;
        int rGainTop = 0, rGainBot = 0;
        NodalCircuit::Node pPlateV1a = 0, pPlateV1b = 0, pPlateV2b = 0, pPlateV3a = 0, pFollower = 0;
        double followerDc = 0.0;

        // power section
        int wSrcCf = 0, wSrcPi = 0, wSrcCt = 0, wSrcBias = 0;
        int rSpkRe = 0, rSpkRp = 0, rSpkEddy = 0, capSpkCp = 0, grpSpkLe = 0, grpSpkLp = 0;
        int wSrcClean = 0, swOd = 0, swClean = 0; // channel select at the Master's top
        NodalCircuit::Node wStackOut = 0;
        double masterDc = 0.0; // the OD stack's DC at the Master's top: the clean injection rides on it (no thump)
        double chanMix = 0.0;  // 0 = overdrive, 1 = clean (eased: fade out, flip the switch, fade in)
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
        double gain, treble, mid, bass, presence, master, powerDrive, bias, tubeFeel;
        int speaker;
        double volume = 0.5;
        int channel = 1; // 0 = clean, 1 = overdrive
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
    juce::AudioParameterFloat* channelParam = nullptr;
    juce::AudioParameterFloat* volumeParam = nullptr;
    std::unique_ptr<ChannelKnobMemory> knobMemory; // per-channel Gain / Volume / Treble / Middle / Bass / Presence
    juce::AudioParameterFloat* gainParam = nullptr;
    juce::AudioParameterFloat* trebleParam = nullptr;
    juce::AudioParameterFloat* midParam = nullptr;
    juce::AudioParameterFloat* bassParam = nullptr;
    juce::AudioParameterFloat* presenceParam = nullptr;
    juce::AudioParameterFloat* masterParam = nullptr;
    juce::AudioParameterFloat* outputParam = nullptr;
    juce::AudioParameterFloat* powerParam = nullptr;
    juce::AudioParameterFloat* biasParam = nullptr;
    juce::AudioParameterFloat* tubeFeelParam = nullptr;
    juce::AudioParameterFloat* speakerParam = nullptr;

    juce::SmoothedValue<float> smoothedVolume;
    juce::SmoothedValue<float> smoothedGain, smoothedTreble, smoothedMid, smoothedBass,
        smoothedPresence, smoothedMaster, smoothedOutput, smoothedPower, smoothedBias, smoothedFeel;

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

    bool cleanSwitched = false;   // the Master-top switch's current side (channel change, see process())
    double odVolumeHeld = 1.0;    // the OD Volume factor while the clean channel holds the visible knobs
    // Channel level match (docs/circuits/ChannelLevelMatch.md): Clean sat -46.7 dB (E3) / -62.9 dB (guitar DI) under
    // Overdrive at the defaults -- ~16 dB of it because the OD Volume is normalised to unity at noon while the clean
    // Volume keeps its real log law, the rest the saturated OD channel's compression. The midpoint is an output trim
    // (eased over ~10 ms): applied at the Master's top it drove the PI / EL34s into 20% THD and the clean was gone.
    static constexpr double cleanLevelMatchDb = 54.8;
    double chanTrim = 1.0;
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
