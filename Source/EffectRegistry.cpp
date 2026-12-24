#include "EffectRegistry.h"

#include "Effects/CompressorProcessor.h"
#include "Effects/DelayProcessor.h"
#include "Effects/TapeDelayProcessor.h"
#include "Effects/NoiseGates/GateProcessor.h"
#include "Effects/IRLoaderProcessor.h"
#include "Effects/DynamicCabProcessor.h"
#include "Effects/AmpInTheRoomProcessor.h"
#include "Effects/NAMProcessor.h"
#include "Effects/OversampledEffect.h"
#include <atomic>
#include "Effects/OutputTrimEffect.h"
#include "Effects/PickupLoadEffect.h"
#include "Effects/SlewRateLimitEffect.h"
#include "Effects/TransistorBandwidthEffect.h"
#include "Effects/PositiveGroundBoosterProcessor.h"
#include "Effects/DS1StyleDistortionProcessor.h"
#include "Effects/OD1StyleOverdriveProcessor.h"
#include "Effects/TubeScreamerStyleOverdriveProcessor.h"
#include "Effects/TS9BStyleOverdriveProcessor.h"
#include "Effects/ODB3StyleOverdriveProcessor.h"
#include "Effects/MuTronIIIStyleFilterProcessor.h"
#include "Effects/EnvelopeAutoWahProcessor.h"
#include "Effects/TraceElliotGP12StyleAmplifierProcessor.h"
#include "Effects/CentaurStyleOverdriveProcessor.h"
#include "Effects/BD2StyleOverdriveProcessor.h"
#include "Effects/BassmanStyleAmplifierProcessor.h"
#include "Effects/SuperLeadStyleAmplifierProcessor.h"
#include "Effects/TwinReverbStyleAmplifierProcessor.h"
#include "Effects/DeluxeReverbStyleAmplifierProcessor.h"
#include "Effects/SuperSonicStyleAmplifierProcessor.h"
#include "Effects/JC120StyleAmplifierProcessor.h"
#include "Effects/JTM45StyleAmplifierProcessor.h"
#include "Effects/JCM800StyleAmplifierProcessor.h"
#include "Effects/AC15StyleAmplifierProcessor.h"
#include "Effects/AC30StyleAmplifierProcessor.h"
#include "Effects/MatchlessHC30StyleAmplifierProcessor.h"
#include "Effects/HotCat30StyleAmplifierProcessor.h"
#include "Effects/CarmenGhiaStyleAmplifierProcessor.h"
#include "Effects/Astroverb16StyleAmplifierProcessor.h"
#include "Effects/SLO100StyleAmplifierProcessor.h"
#include "Effects/MarkIICPlusStyleAmplifierProcessor.h"
#include "Effects/DualRectifierStyleAmplifierProcessor.h"
#include "Effects/EVH5150StyleAmplifierProcessor.h"
#include "Effects/ENGLPowerballStyleAmplifierProcessor.h"
#include "Effects/RockerverbStyleAmplifierProcessor.h"
#include "Effects/SVTStyleAmplifierProcessor.h"
#include "Effects/TrainwreckExpressStyleAmplifierProcessor.h"
#include "Effects/KometConcordeStyleAmplifierProcessor.h"
#include "Effects/GibsonEH150StyleAmplifierProcessor.h"
#include "Effects/GarnetHerzogStyleAmplifierProcessor.h"
#include "Effects/RiveraKnuckleheadStyleAmplifierProcessor.h"
#include "Effects/DiezelStyleAmplifierProcessor.h"
#include "Effects/CarrRamblerStyleAmplifierProcessor.h"
#include "Effects/JimKelleyStyleAmplifierProcessor.h"
#include "Effects/DividedBy13FTR37StyleAmplifierProcessor.h"
#include "Effects/DumbleSteelStringStyleAmplifierProcessor.h"
#include "Effects/DumbleODSStyleAmplifierProcessor.h"
#include "Effects/SunnModelTStyleAmplifierProcessor.h"
#include "Effects/FryetteDeliveranceD120StyleAmplifierProcessor.h"
#include "Effects/BognerUberschallStyleAmplifierProcessor.h"
#include "Effects/AmpegB15StyleAmplifierProcessor.h"
#include "Effects/AmpegV4BStyleAmplifierProcessor.h"
#include "Effects/MesaBass400PlusStyleAmplifierProcessor.h"
#include "Effects/Acoustic360StyleAmplifierProcessor.h"
#include "Effects/BluesBreakerStyleOverdriveProcessor.h"
#include "Effects/GuvnorStyleDistortionProcessor.h"
#include "Effects/OpAmpClipperDistortionProcessor.h"
#include "Effects/RatStyleDistortionProcessor.h"
#include "Effects/GE7StyleEqualizerProcessor.h"
#include "Effects/GEB7StyleEqualizerProcessor.h"
#include "Effects/BassBigMuffStyleFuzzProcessor.h"
#include "Effects/DarkglassB7KStyleOverdriveProcessor.h"
#include "Effects/SansAmpBDDIStyleOverdriveProcessor.h"
#include "Effects/Pitch/BossOC2StyleOctaverProcessor.h"
#include "Effects/ParametricEQProcessor.h"
#include "Effects/RingModProcessor.h"
#include "Effects/DeviceIoProcessors.h"
#include "Effects/NoiseGates/DS201StyleNoiseGateProcessor.h"
#include "Effects/NoiseGates/NS2StyleNoiseSuppressorProcessor.h"
#include "Effects/DynaCompStyleCompressorProcessor.h"
#include "Effects/SqueezerStyleCompressorProcessor.h"
#include "Effects/Dbx160StyleCompressorProcessor.h"
#include "Effects/GSeriesStyleBusCompressorProcessor.h"
#include "Effects/Urei1176StyleCompressorProcessor.h"
#include "Effects/La2aStyleCompressorProcessor.h"
#include "Effects/CrunchBoxStyleDistortionProcessor.h"
#include "Effects/ZendriveStyleOverdriveProcessor.h"
#include "Effects/OCDStyleOverdriveProcessor.h"
#include "Effects/BigMuffStyleFuzzProcessor.h"
#include "Effects/DT1StyleDistortionProcessor.h"
#include "Effects/ODR1StyleOverdriveProcessor.h"
#include "Effects/OverdriverStyleOverdriveProcessor.h"
#include "Effects/EPStyleBoosterProcessor.h"
#include "Effects/TubeDriverStyleOverdriveProcessor.h"
#include "Effects/MetalZoneStyleDistortionProcessor.h"
#include "Effects/FuzzFaceStyleFuzzProcessor.h"
#include "Effects/ToneBenderStyleFuzzProcessor.h"
#include "Effects/HM2StyleDistortionProcessor.h"
#include "Effects/ReverbProcessor.h"
#include "Effects/SpringReverbProcessor.h"
#include "Effects/HallReverbProcessor.h"
#include "Effects/PlateReverbProcessor.h"
#include "Effects/RoomReverbProcessor.h"
#include "Effects/ShimmerReverbProcessor.h"
#include "Effects/GatedReverbProcessor.h"
#include "Effects/AnalogDelayProcessor.h"
#include "Effects/DualDelayProcessor.h"
#include "Effects/MultiTapDelayProcessor.h"
#include "Effects/TremoloProcessor.h"
#include "Effects/Modulation/Chorus/ChorusProcessor.h"
#include "Effects/Modulation/Chorus/CE2StyleChorusProcessor.h"
#include "Effects/Modulation/Chorus/SmallCloneStyleChorusProcessor.h"
#include "Effects/Modulation/Chorus/CE1StyleChorusProcessor.h"
#include "Effects/Modulation/Chorus/DC2StyleChorusProcessor.h"
#include "Effects/Modulation/Chorus/SCH1StyleChorusProcessor.h"
#include "Effects/Modulation/Chorus/TriChorusProcessor.h"
#include "Effects/Modulation/Chorus/StringEnsembleProcessor.h"
#include "Effects/Modulation/Vibrato/VibratoProcessor.h"
#include "Effects/Modulation/Vibrato/VibratoPedalProcessor.h"
#include "Effects/Modulation/Vibrato/AlgorithmicVibratoProcessor.h"
#include "Effects/Modulation/Flanger/FlangerProcessor.h"
#include "Effects/Modulation/Flanger/BbdFlangerProcessor.h"
#include "Effects/Modulation/Flanger/AlgorithmicFlangerProcessor.h"
#include "Effects/Delay/BbdDelayProcessor.h"
#include "Effects/Delay/TapeEchoProcessor.h"
#include "Effects/Delay/AlgorithmicDelayProcessor.h"
#include "Effects/Modulation/Phaser/PhaserProcessor.h"
#include "Effects/RotaryProcessor.h"
#include "Effects/Modulation/Phaser/UniVibeProcessor.h"
#include "Effects/Modulation/Phaser/PhaserPedalProcessor.h"
#include "Effects/Modulation/Phaser/AlgorithmicPhaserProcessor.h"
#include "Effects/PitchModProcessor.h"
#include "Effects/Pitch/PitchShiftProcessor.h"
#include "Effects/Pitch/OctaverProcessor.h"
#include "Effects/Pitch/HarmonizerProcessor.h"
#include "Effects/Pitch/OctaveFuzzProcessor.h"
#include "Effects/Pitch/DividerOctaverProcessor.h"
#include "Effects/Pitch/GuitarSynthProcessor.h"
#include "Effects/Pitch/AlgorithmicPitchProcessor.h"
#include "Effects/LooperProcessor.h"
#include "Effects/PingPongDelayProcessor.h"
#include "Effects/ReverseDelayProcessor.h"
#include "Effects/MultiType/MultiTypeDelayProcessor.h"
#include "Effects/MultiType/MultiTypeReverbProcessor.h"
#include "Effects/MultiType/MultiTypeModulationProcessors.h"
#include "Effects/MultiType/MultiTypeCompressorProcessor.h"
#include "Effects/MultiType/MultiTypePitchProcessor.h"
#include "Effects/GuitarSynth/GuitarToBassProcessor.h"
#include "Effects/GuitarSynth/SubOctaveSynthProcessor.h"
#include "Effects/GuitarSynth/TrackedSynthProcessor.h"
#include "Effects/GuitarSynth/SpectralMorphProcessor.h"
#include "Effects/HoldProcessor.h"
#include "Effects/GuitarPedalSTM32Processor.h"

namespace openguitarmultifx
{

namespace
{
    /** Wraps a clipping pedal so it runs at 2x (order 1) or 4x (order 2) the host rate: what a real circuit's
        harmonics above Nyquist would otherwise fold back as inharmonic fizz. Factors come from the measurements
        in docs/circuits/Oversampling.md -- the pedals that are absent from the list (Centaur, Booster, the
        old Overdrive) were already clean at 1x (< -80 dB) and are not worth the CPU. */
    struct Orders { int eco, balanced, high; }; // 0 = none, 1 = 2x, 2 = 4x

    template <typename Processor, typename... Args>
    std::unique_ptr<EffectProcessor> oversampled (Orders orders, Args&&... args)
    {
        using Q = EffectRegistry::OversamplingQuality;
        const auto quality = EffectRegistry::getOversamplingQuality();
        const int order = quality == Q::eco ? orders.eco : (quality == Q::high ? orders.high : orders.balanced);
        auto processor = std::make_unique<Processor> (std::forward<Args> (args)...);
        if (order <= 0)
            return processor;
        return std::make_unique<OversampledEffect> (std::move (processor), order);
    }

    /** Same as oversampled<>(), plus the real op-amp's own slew rate (SlewRateLimitEffect, docs/circuits/HarshnessDiagnosis.md):
        applied to the raw processor BEFORE the oversampling wrap, so it runs at the oversampled rate -- the physically
        correct one to slew-limit at. `slewVoltsPerUs` is the chip's datasheet spec (a hard-clipping op-amp pedal's edges
        cannot move faster than this in reality; an ideal solver's could). */
    template <typename Processor, typename... Args>
    std::unique_ptr<EffectProcessor> oversampledSlew (Orders orders, double slewVoltsPerUs, Args&&... args)
    {
        using Q = EffectRegistry::OversamplingQuality;
        const auto quality = EffectRegistry::getOversamplingQuality();
        const int order = quality == Q::eco ? orders.eco : (quality == Q::high ? orders.high : orders.balanced);
        std::unique_ptr<EffectProcessor> processor = std::make_unique<Processor> (std::forward<Args> (args)...);
        processor = std::make_unique<SlewRateLimitEffect> (std::move (processor), slewVoltsPerUs);
        if (order <= 0)
            return processor;
        return std::make_unique<OversampledEffect> (std::move (processor), order);
    }

    /** Sets a pedal's noon-everything setting to unity gain for the reference signal in PedalUnityLevelTests (an E3
        with harmonics 1..10 at 1/k amplitude, 0.1 RMS = -20 dBFS): the trims are minus the measured RMS gain there,
        so the pedals are interchangeable without the amp after them being driven 20 dB harder by one than another.
        Re-measure (the test prints them) after touching a pedal's circuit. */
    /** The guitar's pickup (R + L) and a standard cable (shunt C) reacting with THIS pedal's own input impedance --
        docs/circuits/PickupLoading.md. Universal: every real guitar rig has this in front of whatever pedal it feeds,
        so every drive/distortion/fuzz pedal is wrapped with its own (documented where the schematic gives it, else a
        representative estimate for the topology -- see the call sites). */
    std::unique_ptr<EffectProcessor> pickupLoaded (std::unique_ptr<EffectProcessor> pedal, double inputImpedanceOhms)
    {
        return std::make_unique<PickupLoadEffect> (std::move (pedal), inputImpedanceOhms);
    }

    std::unique_ptr<EffectProcessor> trimmed (std::unique_ptr<EffectProcessor> pedal, float trimDb)
    {
        return std::make_unique<OutputTrimEffect> (std::move (pedal), trimDb);
    }

    // Amp models only: same unity trim plus the output ceiling -- a model emitting over full scale
    // hard-clips in the host (real amps can't swing past their rails). Pedals stay unlimited on
    // purpose: their Level knobs are meant to drive the next effect several volts hot.
    std::unique_ptr<EffectProcessor> trimmedLimited (std::unique_ptr<EffectProcessor> amp, float trimDb)
    {
        return std::make_unique<OutputTrimEffect> (std::move (amp), trimDb, true);
    }
}

namespace
{
    juce::File qualityFile()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("OpenGuitarMultiFx").getChildFile ("render_quality.txt");
    }

    /** "eco" / "normal" (also "balanced") / "high"; anything else (or an empty string) is not a choice. */
    bool parseQuality (const juce::String& text, EffectRegistry::OversamplingQuality& out)
    {
        using Q = EffectRegistry::OversamplingQuality;
        const auto t = text.trim().toLowerCase();
        if (t == "eco") { out = Q::eco; return true; }
        if (t == "normal" || t == "balanced") { out = Q::balanced; return true; }
        if (t == "high") { out = Q::high; return true; }
        return false;
    }

    juce::File cabVoicingFile()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                   .getChildFile ("OpenGuitarMultiFx").getChildFile ("cab_voicing.txt");
    }

    /** Loads the persisted cab preference into tubeamp::cabVoicingEnabled once per process: the saved file
        first, then the OGMFX_CAB development override on top (same precedence as OGMFX_QUALITY). It is now
        only the DEFAULT a newly built amp's page-2 Cab selector starts at -- the #65 global kill switch is
        gone (per-amp parameter instead), and a preset's own `*_cab` attribute overrides it. The file is
        still read (never written: there is no UI for it any more) so installs that saved the old Settings
        toggle keep the default they chose. Called from registerBuiltInEffects -- the one entry point the
        app, RenderFx and every test harness share. */
    void loadCabVoicingPreference()
    {
        static const bool once = []
        {
            bool on = true;
            if (cabVoicingFile().existsAsFile())
                on = cabVoicingFile().loadFileAsString().trim().toLowerCase() != "off";
            const auto env = juce::SystemStats::getEnvironmentVariable ("OGMFX_CAB", {}).trim().toLowerCase();
            if (env == "off" || env == "0" || env == "false")
                on = false;
            else if (env == "on" || env == "1" || env == "true")
                on = true;
            tubeamp::cabVoicingEnabled.store (on);
            return true;
        }();
        (void) once;
    }

    std::atomic<int>& qualityStorage()
    {
        static std::atomic<int> value = [] {
            using Q = EffectRegistry::OversamplingQuality;
            Q q = Q::eco; // eco unless the user chose otherwise
            if (qualityFile().existsAsFile())
                parseQuality (qualityFile().loadFileAsString(), q);
            parseQuality (juce::SystemStats::getEnvironmentVariable ("OGMFX_QUALITY", {}), q); // development override
            return (int) q;
        }();
        return value;
    }
}

void EffectRegistry::setOversamplingQuality (OversamplingQuality quality) noexcept { qualityStorage().store ((int) quality); }
EffectRegistry::OversamplingQuality EffectRegistry::getOversamplingQuality() noexcept { return (OversamplingQuality) qualityStorage().load(); }

void EffectRegistry::saveOversamplingQuality()
{
    const char* names[] = { "eco", "normal", "high" };
    qualityFile().getParentDirectory().createDirectory();
    qualityFile().replaceWithText (names[(int) getOversamplingQuality()]);
}

bool EffectRegistry::dependsOnOversamplingQuality (const juce::String& key) const { return qualityDependentKeys.count (key) > 0; }

void registerBuiltInEffects (EffectRegistry& registry)
{
    loadCabVoicingPreference();

    registry.registerType ("NoiseGate", EffectRegistry::Category::dynamics, [] { return std::make_unique<GateProcessor>(); }, "Gate");
    registry.registerType ("Compressor", EffectRegistry::Category::dynamics, [] { return std::make_unique<CompressorProcessor>(); }, "Compressor");

    // Physically-modelled (Ebers-Moll transistor, not neural) -- see
    // Source/Effects/AGENTS.md's decision log and docs/circuits/
    // PositiveGroundBooster.md for the full circuit-fidelity rationale.
    // The real circuit's transistor is the only treble limit it has (docs/circuits/PositiveGroundBooster.md: no
    // collector/Miller capacitor in the schematic); the hand-derived companion-model solve has no capacitance there
    // at all (infinite bandwidth), which measured an unbounded, ever-rising gain with frequency instead of the real
    // germanium transistor's own fT settling it -- docs/circuits/HarshnessDiagnosis.md. 6 kHz is an estimate.
    registry.registerType ("PositiveGroundBooster", EffectRegistry::Category::overdriveBoost, [] { return trimmed (pickupLoaded (std::make_unique<TransistorBandwidthEffect> (std::make_unique<PositiveGroundBoosterProcessor>(), 6000.0), 470000.0), -3.2f); }, "Booster");
    // DS-1, HM-2 and the RAT / RAT 2 hard-clip so hard that at 1x they leave -23 .. -33 dB of in-band non-harmonic energy on a 1.1 kHz note
    // (docs/circuits/HarshnessDiagnosis.md): their Eco tier is 2x, not 1x.
    registry.markQualityDependent ("DS1StyleDistortion");
    registry.registerType ("DS1StyleDistortion", EffectRegistry::Category::distortion, [] { return trimmed (pickupLoaded (oversampledSlew<DS1StyleDistortionProcessor> (Orders { 1, 2, 3 }, 0.6), 470000.0), 2.87f); });
    registry.markQualityDependent ("OD1StyleOverdrive");
    registry.registerType ("OD1StyleOverdrive", EffectRegistry::Category::overdriveBoost, [] { return trimmed (pickupLoaded (oversampled<OD1StyleOverdriveProcessor> (Orders { 0, 0, 1 }), 1000000.0), 1.18f); }, "Overdrive");

    // One class, three models (TS808/TS9/TS10 share one circuit, see
    // docs/circuits/TubeScreamerStyleOverdrive.md).
    using TSModel = TubeScreamerStyleOverdriveProcessor::Model;
    registry.markQualityDependent ("TS808StyleOverdrive");
    registry.registerType ("TS808StyleOverdrive", EffectRegistry::Category::overdriveBoost, [] { return trimmed (pickupLoaded (oversampled<TubeScreamerStyleOverdriveProcessor> (Orders { 0, 0, 1 }, TSModel::ts808), 500000.0), 10.88f); }, "Overdrive");
    registry.markQualityDependent ("TS9StyleOverdrive");
    registry.registerType ("TS9StyleOverdrive", EffectRegistry::Category::overdriveBoost, [] { return trimmed (pickupLoaded (oversampled<TubeScreamerStyleOverdriveProcessor> (Orders { 0, 0, 1 }, TSModel::ts9), 500000.0), 10.84f); }, "Overdrive");
    // One class, two models (USA V3 and the Russian green one share one circuit, see
    // docs/circuits/BigMuffStyleFuzz.md). reducedOrder: the four transistors become one-port
    // saturating devices in Eco (fitted vs the two-port netlist in ReducedOrderEquivalenceTests,
    // worst band 0.61 dB).
    using MuffModel = BigMuffStyleFuzzProcessor::Model;
    BigMuffStyleFuzzProcessor::reducedOrder = true;
    registry.markQualityDependent ("BigMuffStyleFuzz");
    // The three Big Muffs run the pipeline engine (linear network + fixed-cost ports, docs/PerformancePipeline.md);
    // the Newton netlist stays in the class as the test reference (PipelineEquivalenceTests).
    registry.registerType ("BigMuffStyleFuzz", EffectRegistry::Category::fuzz, [] { return trimmed (pickupLoaded (oversampled<BigMuffStyleFuzzProcessor> (Orders { 1, 1, 2 }, MuffModel::usV3, true), 65000.0), -5.42f); }, "Big Muff");
    registry.markQualityDependent ("SovtekBigMuffStyleFuzz");
    registry.registerType ("SovtekBigMuffStyleFuzz", EffectRegistry::Category::fuzz, [] { return trimmed (pickupLoaded (oversampled<BigMuffStyleFuzzProcessor> (Orders { 1, 1, 2 }, MuffModel::sovtekFirstEdition, true), 65000.0), -9.72f); }, "Big Muff");
    registry.markQualityDependent ("RussianBigMuffStyleFuzz");
    registry.registerType ("RussianBigMuffStyleFuzz", EffectRegistry::Category::fuzz, [] { return trimmed (pickupLoaded (oversampled<BigMuffStyleFuzzProcessor> (Orders { 1, 1, 2 }, MuffModel::russianGreen, true), 65000.0), -9.71f); }, "Big Muff");
    // The bass variant of the same circuit family: Sovtek voicing + Bass Boost / DRY switches
    // (docs/circuits/BassBigMuffStyleFuzz.md). Same input loading as the other muffs' ~100k.
    // Same reducedOrder treatment as BigMuff above -- identical resistor values, same fitted
    // saturation multipliers (equivalence measured in ReducedOrderEquivalenceTests).
    BassBigMuffStyleFuzzProcessor::reducedOrder = true;
    registry.markQualityDependent ("BassBigMuffStyleFuzz");
    registry.registerType ("BassBigMuffStyleFuzz", EffectRegistry::Category::fuzz, [] { return trimmed (pickupLoaded (oversampled<BassBigMuffStyleFuzzProcessor> (Orders { 1, 1, 2 }), 100000.0), -8.40f); }, "Big Muff");
    using FFModel = FuzzFaceStyleFuzzProcessor::Model;
    registry.markQualityDependent ("FuzzFaceStyleFuzz");
    registry.registerType ("FuzzFaceStyleFuzz", EffectRegistry::Category::fuzz, [] { return trimmed (pickupLoaded (oversampled<FuzzFaceStyleFuzzProcessor> (Orders { 1, 1, 2 }, FFModel::germanium), 15000.0), 13.40f); }, "Fuzz Face");
    registry.markQualityDependent ("SiliconFuzzFaceStyleFuzz");
    registry.registerType ("SiliconFuzzFaceStyleFuzz", EffectRegistry::Category::fuzz, [] { return trimmed (pickupLoaded (oversampled<FuzzFaceStyleFuzzProcessor> (Orders { 1, 1, 2 }, FFModel::silicon), 15000.0), 19.93f); }, "Fuzz Face");
    using TBModel = ToneBenderStyleFuzzProcessor::Model;
    // reducedOrder stays OFF: Q1/Q3 one-ports + real two-port Q2 + satExcessToBase improved
    // the fit (worst level 1.68 dB, worst band 2.26 dB) but it still
    // misses the 1.2 dB band bar -- the top octaves stay ~2-4 dB hot on the germanium model.
    // Measured eco cost if it shipped: 29.2% -> 20.2% Ge, 17.9% -> 11.9% Si.
    // See docs/circuits/ToneBenderStyleFuzz.md.
    registry.markQualityDependent ("ToneBenderStyleFuzz");
    registry.registerType ("ToneBenderStyleFuzz", EffectRegistry::Category::fuzz, [] { return trimmed (pickupLoaded (oversampled<ToneBenderStyleFuzzProcessor> (Orders { 1, 2, 3 }, TBModel::germanium), 8000.0), 5.91f); }, "Tone Bender");
    registry.markQualityDependent ("SiliconToneBenderStyleFuzz");
    registry.registerType ("SiliconToneBenderStyleFuzz", EffectRegistry::Category::fuzz, [] { return trimmed (pickupLoaded (oversampled<ToneBenderStyleFuzzProcessor> (Orders { 1, 2, 3 }, TBModel::silicon), 8000.0), 1.14f); }, "Tone Bender");
    registry.markQualityDependent ("OverdriverStyleOverdrive");
    registry.registerType ("OverdriverStyleOverdrive", EffectRegistry::Category::overdriveBoost, [] { return trimmed (pickupLoaded (oversampled<OverdriverStyleOverdriveProcessor> (Orders { 0, 1, 2 }), 1000000.0), -12.73f); }, "Booster");
    // reducedOrder ON: the nested leg/stage Newtons that cost ~3x the full path are replaced
    // by fitted curves -- per-leg (u,q)->{v1,vb,ve} LUTs + a closed-form affine stage root --
    // so the reduced render is ~2x cheaper than the netlist while staying inside the
    // 2.0/1.2 dB equivalence bar (0.46/0.51). Details + pitfalls in
    // docs/circuits/MetalZoneStyleDistortion.md.
    registry.markQualityDependent ("MetalZoneStyleDistortion");
    registry.registerType ("MetalZoneStyleDistortion", EffectRegistry::Category::distortion, [] { return trimmed (pickupLoaded (oversampledSlew<MetalZoneStyleDistortionProcessor> (Orders { 1, 1, 2 }, 2.0), 470000.0), 2.23f); });
    // reducedOrder: IC1b swaps the two-diode macro for the zero-port macro-lite (same pole, same
    // rails, bleed-resistor anti-windup); the 12AX7 pair stays the full Koren model. Fitted in
    // ReducedOrderEquivalenceTests.
    TubeDriverStyleOverdriveProcessor::reducedOrder = true;
    registry.markQualityDependent ("TubeDriverStyleOverdrive");
    registry.registerType ("TubeDriverStyleOverdrive", EffectRegistry::Category::overdriveBoost, [] { return trimmed (pickupLoaded (oversampledSlew<TubeDriverStyleOverdriveProcessor> (Orders { 1, 1, 2 }, 13.0), 1000000.0), 4.01f); }, "Overdrive");
    registry.markQualityDependent ("EPStyleBooster");
    // Same missing treble limit as the Rangemaster-style booster above (docs/circuits/EPStyleBooster.md's own
    // netlist has no collector/output shunt capacitor either) — but the pole only exists to stop the solve's
    // unbounded ultrasonic rise, not to voice it: a real JFET+BJT EP-3 stage stays flat with a slight top
    // lift through the audio band (measured +2..+4 dB at 9-12 kHz with no pole), so the corner sits just
    // below the band edge rather than at the 7 kHz estimate that killed the top end.
    registry.registerType ("EPStyleBooster", EffectRegistry::Category::overdriveBoost, [] { return trimmed (pickupLoaded (std::make_unique<TransistorBandwidthEffect> (oversampled<EPStyleBoosterProcessor> (Orders { 0, 1, 1 }), 20000.0), 1000000.0), -6.66f); }, "Booster");
    // reducedOrder: U1A keeps its pole via the zero-port macro-lite, U2A/U2B collapse to plain rail
    // switches (their GBW poles are above the audio band), Q2's rail-bolted collector becomes a
    // one-port BJT. Fitted in ReducedOrderEquivalenceTests.
    ODR1StyleOverdriveProcessor::reducedOrder = true;
    registry.markQualityDependent ("ODR1StyleOverdrive");
    registry.registerType ("ODR1StyleOverdrive", EffectRegistry::Category::overdriveBoost, [] { return trimmed (pickupLoaded (oversampledSlew<ODR1StyleOverdriveProcessor> (Orders { 1, 1, 2 }, 1.7), 1000000.0), -1.77f); }, "Overdrive");
    registry.markQualityDependent ("DT1StyleDistortion");
    registry.registerType ("DT1StyleDistortion", EffectRegistry::Category::distortion, [] { return trimmed (pickupLoaded (oversampledSlew<DT1StyleDistortionProcessor> (Orders { 1, 1, 2 }, 1.7), 1000000.0), 10.17f); });
    // reducedOrder ON: the #79 pop's mechanism was the one-port transistors lacking the bc junction
    // entirely, so the self-biased stages recovered differently on hard edges. Restoring each junction
    // as a diode (Is = Is/betaR x0.25, swept on the HM2_SWEEP harness) crushes the windowed-peak edge
    // error from ~6 dB to ~0.3 dB while keeping the equivalence bounds (worst band 1.04 dB).
    // See docs/circuits/HM2StyleDistortion.md.
    HM2StyleDistortionProcessor::reducedOrder = true;
    registry.markQualityDependent ("HM2StyleDistortion");
    // HM-2 at balanced is 2x: its 2x aliasing (-62.7 dB nonharmonic, docs/circuits/Oversampling.md) is already
    // inaudible, and 4x there doubled the pedal's cost for nothing.
    registry.registerType ("HM2StyleDistortion", EffectRegistry::Category::distortion, [] { return trimmed (pickupLoaded (oversampledSlew<HM2StyleDistortionProcessor> (Orders { 1, 1, 2 }, 2.0), 470000.0), 11.09f); });
    using ClipModel = OpAmpClipperDistortionProcessor::Model;
    registry.markQualityDependent ("DistortionPlusStyleDistortion");
    registry.registerType ("DistortionPlusStyleDistortion", EffectRegistry::Category::distortion, [] { return trimmed (pickupLoaded (oversampledSlew<OpAmpClipperDistortionProcessor> (Orders { 0, 0, 1 }, 0.5, ClipModel::distortionPlus), 1000000.0), 8.95f); });
    registry.markQualityDependent ("DOD250StyleOverdrive");
    registry.registerType ("DOD250StyleOverdrive", EffectRegistry::Category::overdriveBoost, [] { return trimmed (pickupLoaded (oversampledSlew<OpAmpClipperDistortionProcessor> (Orders { 0, 0, 1 }, 0.5, ClipModel::dod250), 1000000.0), 4.02f); }, "Overdrive");
    registry.markQualityDependent ("GuvnorStyleDistortion");
    registry.registerType ("GuvnorStyleDistortion", EffectRegistry::Category::distortion, [] { return trimmed (pickupLoaded (oversampledSlew<GuvnorStyleDistortionProcessor> (Orders { 0, 0, 1 }, 13.0), 1000000.0), 4.43f); });
    registry.markQualityDependent ("BluesBreakerStyleOverdrive");
    registry.registerType ("BluesBreakerStyleOverdrive", EffectRegistry::Category::overdriveBoost, [] { return trimmed (pickupLoaded (oversampledSlew<BluesBreakerStyleOverdriveProcessor> (Orders { 0, 0, 1 }, 13.0), 1000000.0), 8.89f); }, "Overdrive");
    registry.markQualityDependent ("RatStyleDistortion");
    registry.registerType ("RatStyleDistortion", EffectRegistry::Category::distortion, [] { return trimmed (pickupLoaded (oversampledSlew<RatStyleDistortionProcessor> (Orders { 1, 2, 3 }, 0.3), 1000000.0), 1.17f); });
    // The RAT 2 and the Turbo RAT share the RAT's class (docs/circuits/RatStyleDistortion.md, "Versions"); trims are
    // set from PedalUnityLevelTests' printout.
    using RatModel = RatStyleDistortionProcessor::Model;
    registry.markQualityDependent ("RAT2StyleDistortion");
    registry.registerType ("RAT2StyleDistortion", EffectRegistry::Category::distortion, [] { return trimmed (pickupLoaded (oversampledSlew<RatStyleDistortionProcessor> (Orders { 1, 2, 3 }, 0.3, RatModel::rat2), 1000000.0), 1.25f); });
    registry.markQualityDependent ("TurboRatStyleDistortion");
    registry.registerType ("TurboRatStyleDistortion", EffectRegistry::Category::distortion, [] { return trimmed (pickupLoaded (oversampledSlew<RatStyleDistortionProcessor> (Orders { 1, 1, 2 }, 0.17, RatModel::turbo), 1000000.0), -7.85f); });
    // Linear circuit (no clipping stage worth oversampling): a graphic equaliser from the manufacturer's diagram.
    registry.registerType ("GE7StyleEqualizer", EffectRegistry::Category::pitchFilter, [] { return trimmed (std::make_unique<GE7StyleEqualizerProcessor>(), -0.05f); }, "EQ"); // its own +0.05 dB at flat, trimmed to unity
    // Bass graphic, same gyrator topology retuned to the GEB-7's centres (docs/circuits/GEB7StyleEqualizer.md).
    registry.registerType ("GEB7StyleEqualizer", EffectRegistry::Category::pitchFilter, [] { return trimmed (std::make_unique<GEB7StyleEqualizerProcessor>(), 0.0f); }, "EQ");
    // Envelope-followed resonant filter (docs/circuits/MuTronIIIStyleFilter.md); the only nonlinearity is the summer's soft rail.
    registry.markQualityDependent ("MuTronIIIStyleFilter");
    registry.registerType ("MuTronIIIStyleFilter", EffectRegistry::Category::pitchFilter, [] { return trimmed (pickupLoaded (oversampled<MuTronIIIStyleFilterProcessor> (Orders { 0, 1, 1 }), 500000.0), -10.0f); }, "Filter");
    // Auto-wahs (docs/circuits/EnvelopeAutoWah.md): one class, three circuits. Linear filters with a soft rail, so no
    // oversampling. Trims from PedalUnityLevelTests' printout; input impedances from the schematics.
    using AutoWahModel = EnvelopeAutoWahProcessor::Model;
    registry.registerType ("MXREnvelopeFilterStyleAutoWah", EffectRegistry::Category::pitchFilter, [] { return trimmed (pickupLoaded (std::make_unique<EnvelopeAutoWahProcessor> (AutoWahModel::mxrEnvelopeFilter), 200000.0), 16.13f); }, "Filter");
    registry.registerType ("MXRBassEnvelopeFilterStyleAutoWah", EffectRegistry::Category::pitchFilter, [] { return trimmed (pickupLoaded (std::make_unique<EnvelopeAutoWahProcessor> (AutoWahModel::mxrBassEnvelopeFilter), 200000.0), 3.22f); }, "Filter");
    registry.registerType ("DoctorQStyleAutoWah", EffectRegistry::Category::pitchFilter, [] { return trimmed (pickupLoaded (std::make_unique<EnvelopeAutoWahProcessor> (AutoWahModel::doctorQ), 32000.0), -8.78f); }, "Filter");
    // Solid-state bass preamp: dual-band compressor + 12-band gyrator graphic EQ (docs/circuits/TraceElliotGP12StyleAmplifier.md).
    registry.registerType ("TraceElliotGP12StyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (pickupLoaded (std::make_unique<TraceElliotGP12StyleAmplifierProcessor>(), 500000.0), 2.5f); }, "Bass");
    registry.registerType ("ParametricEQ", EffectRegistry::Category::pitchFilter, [] { return std::make_unique<ParametricEQProcessor>(); }, "EQ");
    registry.registerType ("DS201StyleNoiseGate", EffectRegistry::Category::dynamics, [] { return std::make_unique<DS201StyleNoiseGateProcessor>(); }, "Gate");
    registry.registerType ("NS2StyleNoiseSuppressor", EffectRegistry::Category::dynamics, [] { return std::make_unique<NS2StyleNoiseSuppressorProcessor>(); }, "Gate");
    // OTA compressors (docs/circuits/DynaCompStyleCompressor.md): the OTA's tanh is soft and the levels are small: no oversampling.
    using CompModel = DynaCompStyleCompressorProcessor::Model;
    registry.registerType ("DynaCompStyleCompressor", EffectRegistry::Category::dynamics, [] { return trimmed (std::make_unique<DynaCompStyleCompressorProcessor> (CompModel::dynaComp), -2.21f); }, "Compressor");
    // Studio compressors (behavioural, calibrated to the manuals): docs/circuits/StudioCompressors.md
    registry.registerType ("Dbx160StyleCompressor", EffectRegistry::Category::dynamics, [] { return std::make_unique<Dbx160StyleCompressorProcessor>(); }, "Compressor");
    registry.registerType ("GSeriesStyleBusCompressor", EffectRegistry::Category::dynamics, [] { return std::make_unique<GSeriesStyleBusCompressorProcessor>(); }, "Compressor");
    registry.registerType ("Urei1176StyleCompressor", EffectRegistry::Category::dynamics, [] { return std::make_unique<Urei1176StyleCompressorProcessor>(); }, "Compressor");
    registry.registerType ("La2aStyleCompressor", EffectRegistry::Category::dynamics, [] { return std::make_unique<La2aStyleCompressorProcessor>(); }, "Compressor");
    registry.registerType ("SqueezerStyleCompressor", EffectRegistry::Category::dynamics, [] { return trimmed (std::make_unique<SqueezerStyleCompressorProcessor>(), 3.86f); }, "Compressor");
    registry.registerType ("RossStyleCompressor", EffectRegistry::Category::dynamics, [] { return trimmed (std::make_unique<DynaCompStyleCompressorProcessor> (CompModel::ross), -0.55f); }, "Compressor");
    // The diode bridge's harmonics fall only 20 dB per octave (Parker): oversampled like the clipping pedals (tiers set from the alias measurement).
    registry.markQualityDependent ("RingMod");
    registry.registerType ("RingMod", EffectRegistry::Category::pitchFilter, [] { return oversampled<RingModProcessor> (Orders { 1, 2, 3 }); }, "Filter");
    // The OC-2's +-0.5 choppers are hard-switched multipliers: oversampled like the other non-linear pedals
    // (docs/circuits/BossOC2StyleOctaver.md).
    registry.markQualityDependent ("BossOC2StyleOctaver");
    registry.registerType ("BossOC2StyleOctaver", EffectRegistry::Category::pitch, [] { return trimmed (pickupLoaded (oversampled<BossOC2StyleOctaverProcessor> (Orders { 1, 2, 3 }), 470000.0), -1.39f); }, "Pitch");
    registry.markQualityDependent ("CrunchBoxStyleDistortion");
    registry.registerType ("CrunchBoxStyleDistortion", EffectRegistry::Category::distortion, [] { return trimmed (pickupLoaded (oversampledSlew<CrunchBoxStyleDistortionProcessor> (Orders { 1, 1, 2 }, 7.0), 1000000.0), -14.25f); });
    registry.markQualityDependent ("ZendriveStyleOverdrive");
    registry.registerType ("ZendriveStyleOverdrive", EffectRegistry::Category::overdriveBoost, [] { return trimmed (pickupLoaded (oversampledSlew<ZendriveStyleOverdriveProcessor> (Orders { 0, 0, 1 }, 20.0), 1000000.0), -9.49f); }, "Overdrive");
    registry.markQualityDependent ("OCDStyleOverdrive");
    registry.registerType ("OCDStyleOverdrive", EffectRegistry::Category::overdriveBoost, [] { return trimmed (pickupLoaded (oversampledSlew<OCDStyleOverdriveProcessor> (Orders { 1, 1, 2 }, 13.0), 1000000.0), -13.52f); }, "Overdrive");
    registry.markQualityDependent ("BD2StyleOverdrive");
    registry.registerType ("BD2StyleOverdrive", EffectRegistry::Category::overdriveBoost, [] { return trimmed (pickupLoaded (oversampledSlew<BD2StyleOverdriveProcessor> (Orders { 1, 1, 2 }, 2.0), 1000000.0), -4.42f); }, "Overdrive");
    // Bass overdrives modelled from traced schematics (docs/circuits/): the Darkglass's 4049 CMOS clipper and
    // the SansAmp's op-amp-saturating drive both produce odd-order harmonics past Nyquist at 1x.
    registry.markQualityDependent ("DarkglassB7KStyleOverdrive");
    registry.registerType ("DarkglassB7KStyleOverdrive", EffectRegistry::Category::overdriveBoost, [] { return trimmed (pickupLoaded (oversampled<DarkglassB7KStyleOverdriveProcessor> (Orders { 1, 2, 3 }), 500000.0), 4.13f); }, "Bass");
    registry.markQualityDependent ("SansAmpBDDIStyleOverdrive");
    registry.registerType ("SansAmpBDDIStyleOverdrive", EffectRegistry::Category::overdriveBoost, [] { return trimmed (pickupLoaded (oversampled<SansAmpBDDIStyleOverdriveProcessor> (Orders { 0, 2, 3 }), 470000.0), 5.9f); }, "Bass");
    registry.registerType ("CentaurStyleOverdrive", EffectRegistry::Category::overdriveBoost, [] { return trimmed (pickupLoaded (std::make_unique<CentaurStyleOverdriveProcessor>(), 1000000.0), -12.09f); }, "Overdrive");
    registry.markQualityDependent ("TS10StyleOverdrive");
    registry.registerType ("TS10StyleOverdrive", EffectRegistry::Category::overdriveBoost, [] { return trimmed (pickupLoaded (oversampled<TubeScreamerStyleOverdriveProcessor> (Orders { 0, 0, 1 }, TSModel::ts10), 500000.0), 11.34f); }, "Overdrive");
    // Bass variants of the family (docs/circuits/TS9BStyleOverdrive.md, ODB3StyleOverdrive.md).
    registry.markQualityDependent ("TS9BStyleOverdrive");
    registry.registerType ("TS9BStyleOverdrive", EffectRegistry::Category::overdriveBoost, [] { return trimmed (pickupLoaded (oversampled<TS9BStyleOverdriveProcessor> (Orders { 0, 0, 1 }), 500000.0), 13.8f); }, "Bass");
    registry.markQualityDependent ("ODB3StyleOverdrive");
    registry.registerType ("ODB3StyleOverdrive", EffectRegistry::Category::overdriveBoost, [] { return trimmed (pickupLoaded (oversampled<ODB3StyleOverdriveProcessor> (Orders { 0, 0, 1 }), 500000.0), 18.19f); }, "Bass");

    // A full tube amplifier modelled from its schematic (docs/circuits/Bassman5F6A.md): 8 tubes, an output transformer,
    // global feedback and a sagging supply. Quality tiers: 1x, 1x, 2x (the tubes' clipping is soft; see the doc).
    // Behavioural power stage (docs/circuits/SuperLead1959.md, "reduced-order power stage"): the class defaults to the full
    // reference netlist (every OTHER test in SuperLeadStyleAmplifierProcessorTests.cpp assumes that topology) -- turned on
    // HERE, once, for the real app only, after the user listened to it against the TS808+Super Lead preset and approved it.
    SuperLeadStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("SuperLeadStyleAmplifier");
    // -18.99f (was -15.83f): re-measured 2026-09-27 via PedalUnityLevelTests -- the reference's own raw gain had drifted
    // ~2.76 dB since -15.83 was last calibrated (unrelated to reducedOrder, likely an earlier fix this session), and
    // reducedOrder itself adds another ~0.4 dB on top (see docs/circuits/SuperLead1959.md).
    registry.registerType ("SuperLeadStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<SuperLeadStyleAmplifierProcessor> (Orders { 0, 0, 1 }), -19.31f); }, "Crunch");
    // Behavioural power stage (docs/circuits/Bassman5F6A.md, "reduced-order power stage"): same reasoning and the same
    // 2026-09-27 user approval as the Super Lead's own switch just above.
    BassmanStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("BassmanStyleAmplifier");
    registry.registerType ("BassmanStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<BassmanStyleAmplifierProcessor> (Orders { 0, 1, 1 }), -24.76f); }, "Crunch");
    // docs/circuits/TwinReverbAB763.md. reducedOrder calibrated (TR_POWERCAL) and verified (level tracks the reference
    // within 0.01-0.06 dB, PedalUnityLevelTests passing) -- shipped as the default, same as the Super Lead/Bassman.
    TwinReverbStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("TwinReverbStyleAmplifier");
    registry.registerType ("TwinReverbStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<TwinReverbStyleAmplifierProcessor> (Orders { 0, 0, 1 }), 4.19f); }, "Clean");
    // docs/circuits/DeluxeReverbAB763.md. reducedOrder calibrated (DR_POWERCAL) and verified (level tracks the reference
    // within 0.00-0.02 dB, PedalUnityLevelTests passing) -- shipped as the default, same as the Super Lead/Bassman/Twin
    // Reverb. Trim placeholder pending PedalUnityLevelTests measurement.
    DeluxeReverbStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("DeluxeReverbStyleAmplifier");
    registry.registerType ("DeluxeReverbStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<DeluxeReverbStyleAmplifierProcessor> (Orders { 0, 0, 1 }), 2.34f); }, "Clean");
    // Fender Super-Sonic 22 (docs/circuits/SuperSonic22.md): Vintage / Burn channels, Fat, spring reverb.
    SuperSonicStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("SuperSonicStyleAmplifier");
    registry.registerType ("SuperSonicStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<SuperSonicStyleAmplifierProcessor> (Orders { 0, 0, 1 }), -19.85f); }, "High-Gain");
    // docs/circuits/JC120JazzChorus.md. Solid-state (op-amp preamp, a saturating-op-amp power stage standing in for the
    // real discrete Class AB output pair, real BBD chorus).
    registry.registerType ("JC120StyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (std::make_unique<JC120StyleAmplifierProcessor>(), 14.10f); }, "Clean");
    // docs/circuits/JTM45Marshall.md. reducedOrder calibrated (JM_POWERCAL) against this amp's own (stabilised, see
    // the doc's "power-stage instability" section) reference model -- shipped as the default, same as the other amps.
    JTM45StyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("JTM45StyleAmplifier");
    registry.registerType ("JTM45StyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<JTM45StyleAmplifierProcessor> (Orders { 0, 1, 1 }), 14.11f); }, "Crunch");
    // docs/circuits/JCM8002203.md. Reuses the Super Lead's own (already stable) power section unchanged; the preamp is
    // newly built (4 cascaded gain stages). reducedOrder placeholder trim pending its own J8_POWERCAL measurement.
    JCM800StyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("JCM800StyleAmplifier");
    registry.registerType ("JCM800StyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<JCM800StyleAmplifierProcessor> (Orders { 0, 0, 1 }), -11.91f); }, "High-Gain");
    // docs/circuits/AC15Twin.md. Genuinely new family: EF86 pentode preamp, cathodyne (split-load) phase inverter,
    // cathode-biased EL84 pair, no global feedback. reducedOrder calibrated (A15_POWERCAL) against this amp's own
    // stable reference (no instability investigation needed, unlike the JTM45/JCM800).
    AC15StyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("AC15StyleAmplifier");
    registry.registerType ("AC15StyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<AC15StyleAmplifierProcessor> (Orders { 0, 1, 1 }), -7.56f); }, "Crunch");
    // docs/circuits/AC30TopBoost.md. Top Boost channel only. Cathode-biased 4xEL84 (two parallel pairs), a genuine
    // long-tailed-pair phase inverter, no global feedback (confirmed absent on the factory power-amp drawing).
    // Amp oversampling tiers (E02, docs/circuits/Oversampling.md "Amp tiers"): every amp whose 1x alias floor at max drive is
    // audible (worse than -45 dB inharmonic at 1318 Hz) and that 2x improves by >= 6 dB runs 2x at Normal as well as High;
    // Eco stays 1x everywhere (the board's tier -- the user's choice for the Diezel, 2026-12-13, applied to the rest).
    // Mark IIC+: 1x / 2x / 2x since its gain blocks stop ringing at 2x (gainBlockTheta; 2x now gains 6-10 dB). 5150 stays
    // 1x / 1x / 2x: 2x gains < 5 dB even after the V3A grid fix (both 2026-12-22, E02 follow-up).
    AC30StyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("AC30StyleAmplifier");
    registry.registerType ("AC30StyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<AC30StyleAmplifierProcessor> (Orders { 1, 1, 2 }), -14.34f); }, "Crunch");
    // docs/circuits/MatchlessHC30.md.
    MatchlessHC30StyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("MatchlessHC30StyleAmplifier");
    registry.registerType ("MatchlessHC30StyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<MatchlessHC30StyleAmplifierProcessor> (Orders { 0, 1, 1 }), -1.5f); }, "Crunch");
    // docs/circuits/BadCatHotCat30.md.
    HotCat30StyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("HotCat30StyleAmplifier");
    registry.registerType ("HotCat30StyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<HotCat30StyleAmplifierProcessor> (Orders { 0, 1, 1 }), -0.07f); }, "Crunch");
    // docs/circuits/DrZCarmenGhia.md.
    CarmenGhiaStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("CarmenGhiaStyleAmplifier");
    registry.registerType ("CarmenGhiaStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<CarmenGhiaStyleAmplifierProcessor> (Orders { 0, 1, 1 }), -6.33f); }, "Crunch");
    // docs/circuits/SoldanoAstroverb16.md.
    Astroverb16StyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("Astroverb16StyleAmplifier");
    registry.registerType ("Astroverb16StyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<Astroverb16StyleAmplifierProcessor> (Orders { 0, 1, 1 }), -9.39f); }, "High-Gain");
    // docs/circuits/SLO100.md. Soldano SLO-100 OD channel. Five cascaded 12AX7 gain stages, TMB tone stack,
    // LTP PI, 4x6L6GC fixed-bias push-pull. reducedOrder calibrated placeholder (Twin Reverb's 6L6GC constants).
    SLO100StyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("SLO100StyleAmplifier");
    registry.registerType ("SLO100StyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<SLO100StyleAmplifierProcessor> (Orders { 0, 1, 1 }), -17.98f); }, "High-Gain");
    // docs/circuits/MarkIICPlus.md. Mesa/Boogie Mark IIC+ Lead channel. Five cascaded 12AX7 gain stages with unique
    // inter-stage EQ/gain network, TMB tone stack, LTP PI, 4x6L6GC fixed-bias push-pull. reducedOrder calibrated
    // placeholder (Twin Reverb's 6L6GC constants).
    MarkIICPlusStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("MarkIICPlusStyleAmplifier");
    registry.registerType ("MarkIICPlusStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<MarkIICPlusStyleAmplifierProcessor> (Orders { 0, 1, 1 }), -11.30f); }, "High-Gain");
    // docs/circuits/DualRectifier.md. Mesa/Boogie Dual Rectifier RED channel. Four cascaded 12AX7 gain stages with
    // unbypassed compression stage, TMB tone stack with Master, LTP PI, 4x6L6GC fixed-bias push-pull.
    DualRectifierStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("DualRectifierStyleAmplifier");
    registry.registerType ("DualRectifierStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<DualRectifierStyleAmplifierProcessor> (Orders { 0, 1, 1 }), -16.13f); }, "High-Gain");
    // docs/circuits/EVH5150.md. Peavey/EVH 5150 Ultra channel. Five cascaded 12AX7 gain stages plus
    // post-tonestack gain recovery, TMB tone stack, LTP PI, 4x6L6GC fixed-bias push-pull.
    EVH5150StyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("EVH5150StyleAmplifier");
    registry.registerType ("EVH5150StyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<EVH5150StyleAmplifierProcessor> (Orders { 0, 0, 1 }), -1.75f); }, "High-Gain");
    // docs/circuits/ENGLPowerball.md. ENGL Powerball Hi Lead channel. Six cascaded 12AX7 gain stages
    // (3 pre-tonestack + 3 post-tonestack), FMV tone stack, LTP PI, 4x6L6GC fixed-bias push-pull.
    ENGLPowerballStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("ENGLPowerballStyleAmplifier");
    registry.registerType ("ENGLPowerballStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<ENGLPowerballStyleAmplifierProcessor> (Orders { 0, 1, 1 }), -15.65f); }, "High-Gain");
    // Orange Rockerverb 50 MK1 Dirty channel. Four cascaded 12AX7 gain stages, FMV tone stack,
    // LTP PI, 4x6V6 fixed-bias push-pull.
    RockerverbStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("RockerverbStyleAmplifier");
    registry.registerType ("RockerverbStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<RockerverbStyleAmplifierProcessor> (Orders { 0, 1, 1 }), 6.86f); }, "High-Gain");

    // The Ampeg SVT-CL bass head, modelled from its service schematic (docs/circuits/AmpegSVT.md): four 12AX7
    // in the preamp, Baxandall + tapped-inductor mid section, a 12AX7 phase splitter, two 12AU7 drivers and
    // six 6550s. Full netlist, behavioural power stage in reducedOrder.
    SVTStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("SVTStyleAmplifier");
    // Measured +0.15 dB at noon for the PedalUnityLevel reference. The ~20 dB the kg1-softened PI
    // took out of the power block is restored inside the model by piInputSensitivity at the PI's
    // input (see SVTStyleAmplifierProcessor.cpp) -- scaling the setpoint the global-NFB loop
    // regulates toward, so the physical outputScale = 1/55 stays and the rated ~49 V output keeps
    // its ~0.9 full-scale headroom instead of needing a >0 dB trim that would clip it.
    registry.registerType ("SVTStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<SVTStyleAmplifierProcessor> (Orders { 0, 0, 1 }), 0.59f); }, "Bass");
    // Trainwreck Express (docs/circuits/TrainwreckExpress.md) and the Trainwreck-descended Komet Concorde
    // (docs/circuits/KometConcorde.md): three-12AX7 anode-driven preamps, LTP, 2x EL34; NFB on the Express only. Full
    // netlist; one reducedOrder flag on the shared base class serves both models (each has its own fitted constants).
    TrainwreckExpressStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("TrainwreckExpressStyleAmplifier");
    registry.registerType ("TrainwreckExpressStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<TrainwreckExpressStyleAmplifierProcessor> (Orders { 0, 1, 1 }), -16.85f); }, "Crunch");
    KometConcordeStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("KometConcordeStyleAmplifier");
    registry.registerType ("KometConcordeStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<KometConcordeStyleAmplifierProcessor> (Orders { 0, 1, 1 }), -20.31f); }, "Crunch");
    // Gibson EH-150 Style 4 (docs/circuits/GibsonEH150.md): 6SQ7 octal preamp, 6N7 paraphase PI, 2x 6L6
    // cathode-biased, no global feedback, 5U4G sag. Full netlist, behavioural power stage in reducedOrder.
    GibsonEH150StyleAmplifierProcessor::reducedOrder = true; // behavioural power stage, same as the other heavy amps
    registry.markQualityDependent ("GibsonEH150StyleAmplifier");
    registry.registerType ("GibsonEH150StyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<GibsonEH150StyleAmplifierProcessor> (Orders { 0, 0, 1 }), -10.74f); }, "Clean");
    // Garnet Herzog (docs/circuits/GarnetHerzog.md): two 12AX7 stages -> single-ended 6V6 -> ~6R dummy load ->
    // instrument-level tap. Full netlist, behavioural power stage in reducedOrder.
    GarnetHerzogStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("GarnetHerzogStyleAmplifier");
    registry.registerType ("GarnetHerzogStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<GarnetHerzogStyleAmplifierProcessor> (Orders { 0, 1, 1 }), -2.28f); }, "Crunch");
    // Rivera Knucklehead Reverb K100 (docs/circuits/RiveraKnucklehead.md): CH1 clean + CH2 high-gain channel
    // paths, TMB EQs, LTP PI, 4x6L6GC, global NFB with Presence + Focus. Full netlist, behavioural power stage
    // in reducedOrder; the preamp is two netlists so only the selected channel is solved per sample.
    RiveraKnuckleheadStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("RiveraKnuckleheadStyleAmplifier");
    registry.registerType ("RiveraKnuckleheadStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<RiveraKnuckleheadStyleAmplifierProcessor> (Orders { 0, 0, 1 }), 13.24f); }, "High-Gain");
    // Diezel VH4 (docs/circuits/Diezel.md): four channel netlists (Clean / Crunch / Mega / Lead,
    // progressively hotter), LTP PI, 4xKT77, global NFB with Presence + Deep. reducedOrder power stage;
    // the preamp nets are per-channel so only the selected channel solves per sample.
    // Oversampling 1x / 2x / 2x (eco / normal / high): its preamp aliases (-14 dB inharmonic at 1318 Hz, max drive,
    // 1x; -30 at 2x -- docs/circuits/Oversampling.md, E02). Eco stays 1x by the user's choice (2x is 11 -> 21 % CPU).
    DiezelStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("DiezelStyleAmplifier");
    registry.registerType ("DiezelStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<DiezelStyleAmplifierProcessor> (Orders { 0, 1, 1 }), -19.14f); }, "High-Gain");
    // Carr Rambler (docs/circuits/CarrRambler.md): blackface-like single-channel preamp, LTP PI, cathode-biased
    // 2x6L6GC, zero global feedback, bias-vary tremolo, pentode/triode switch. reducedOrder behavioral power stage.
    CarrRamblerStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("CarrRamblerStyleAmplifier");
    registry.registerType ("CarrRamblerStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<CarrRamblerStyleAmplifierProcessor> (Orders { 0, 1, 1 }), -8.24f); }, "Clean");
    // Jim Kelley Single Channel Reverb (docs/circuits/JimKelley.md): Dumble-adjacent boutique cascade
    // (V1a -> Gain -> V1b with 1N914 grid clamps -> Baxandall shelving stack -> V3a), V4a mixer with
    // global NFB + presence at its cathode, V4b cathodyne PI, 4x6V6GTA fixed-bias quad, behavioral
    // spring return. reducedOrder placeholder trim pending its own POWERCAL measurement.
    JimKelleyStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("JimKelleyStyleAmplifier");
    registry.registerType ("JimKelleyStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<JimKelleyStyleAmplifierProcessor> (Orders { 0, 1, 1 }), -8.20f); }, "Crunch");
    // Divided by 13 FTR 37 (docs/circuits/DividedBy13FTR37.md): 5879 pentode "click" channel + blackface-like clean
    // channel mixed into an LTP PI and a fixed-bias 4x6V6 push-pull (Full/Half power). reducedOrder power stage.
    DividedBy13FTR37StyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("DividedBy13FTR37StyleAmplifier");
    registry.registerType ("DividedBy13FTR37StyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<DividedBy13FTR37StyleAmplifierProcessor> (Orders { 0, 1, 1 }), -8.64f); }, "Crunch");

    // Four new big-iron heads (docs/circuits/{DumbleSteelString,SunnModelT,FryetteDeliveranceD120,
    // BognerUberschall}.md): LTP + NFB + push-pull pentode quads; each has a reducedOrder path.
    DumbleSteelStringStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("DumbleSteelStringStyleAmplifier");
    registry.registerType ("DumbleSteelStringStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<DumbleSteelStringStyleAmplifierProcessor> (Orders { 0, 0, 1 }), 13.73f); }, "Clean");
    // The Overdrive Special: the 70s trace with the #124 switches (docs/circuits/DumbleODS.md).
    DumbleODSStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("DumbleODSStyleAmplifier");
    registry.registerType ("DumbleODSStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<DumbleODSStyleAmplifierProcessor> (Orders { 0, 0, 1 }), 7.12f); }, "Crunch");
    SunnModelTStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("SunnModelTStyleAmplifier");
    registry.registerType ("SunnModelTStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<SunnModelTStyleAmplifierProcessor> (Orders { 0, 0, 1 }), 0.68f); }, "Crunch");
    FryetteDeliveranceD120StyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("FryetteDeliveranceD120StyleAmplifier");
    registry.registerType ("FryetteDeliveranceD120StyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<FryetteDeliveranceD120StyleAmplifierProcessor> (Orders { 0, 1, 1 }), -9.49f); }, "High-Gain");
    BognerUberschallStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("BognerUberschallStyleAmplifier");
    registry.registerType ("BognerUberschallStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<BognerUberschallStyleAmplifierProcessor> (Orders { 0, 1, 1 }), -7.21f); }, "High-Gain");

    // The bass heads (docs/circuits/AmpegB15.md, AmpegV4B.md, MesaBass400Plus.md, Acoustic360.md):
    // B-15 Portaflex (3x6SL7, paraphase PI, 2x6L6GC, 25 W), V4B (SVT-family preamp, 4x7027A, 100 W),
    // Bass 400+ (Mesa preamp + 7-band graphic EQ, 12x6L6GC) and the solid-state Acoustic 360
    // (2-stage BJT preamp, Variamp EQ, saturating-op-amp 200 W stage). Full netlists; no reducedOrder.
    AmpegB15StyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("AmpegB15StyleAmplifier");
    registry.registerType ("AmpegB15StyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<AmpegB15StyleAmplifierProcessor> (Orders { 0, 0, 1 }), -3.20f); }, "Bass");
    AmpegV4BStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("AmpegV4BStyleAmplifier");
    registry.registerType ("AmpegV4BStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<AmpegV4BStyleAmplifierProcessor> (Orders { 0, 0, 1 }), -0.22f); }, "Bass");
    MesaBass400PlusStyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("MesaBass400PlusStyleAmplifier");
    registry.registerType ("MesaBass400PlusStyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<MesaBass400PlusStyleAmplifierProcessor> (Orders { 0, 1, 1 }), 12.10f); }, "Bass");
    Acoustic360StyleAmplifierProcessor::reducedOrder = true;
    registry.markQualityDependent ("Acoustic360StyleAmplifier");
    registry.registerType ("Acoustic360StyleAmplifier", EffectRegistry::Category::amps, [] { return trimmedLimited (oversampled<Acoustic360StyleAmplifierProcessor> (Orders { 0, 0, 1 }), -6.38f); }, "Bass");

    // Same wrapper class, three chain roles -- only the .nam file loaded
    // into each instance determines whether it sounds like an amp, an
    // amp+cab, or a pedal. Amp and Amp+Cab process identically (see
    // NAMProcessor.h) and only exist as separate blocks so TONE3000 search
    // can be scoped to one gear at a time, per user request.
    registry.registerType ("NeuralAmp", EffectRegistry::Category::neural, [] { return std::make_unique<NAMProcessor> ("Neural Amp"); });
    registry.registerType ("NeuralAmpCab", EffectRegistry::Category::neural, [] { return std::make_unique<NAMProcessor> ("Neural Amp + Cab"); });
    registry.registerType ("NeuralPedal", EffectRegistry::Category::neural, [] { return std::make_unique<NAMProcessor> ("Neural Pedal"); });

    // Same story, one class, two roles -- IRLoaderProcessor convolves with
    // a WAV impulse response either way; "Cab" vs "Reverb" is just which
    // TONE3000 gear (cab vs space) the loaded IR came from. See
    // IRLoaderProcessor.h -- this is NOT the same technology as NAM above.
    registry.registerType ("Cab", EffectRegistry::Category::cabs, [] { return std::make_unique<IRLoaderProcessor> ("Cab"); });
    registry.registerType ("Reverb", EffectRegistry::Category::reverb, [] { return std::make_unique<IRLoaderProcessor> ("Reverb"); }, "Special");

    // Two independently-loaded cab IRs crossfaded together -- static
    // multi-mic blending (Dynamics=0) and level-dependent blending
    // (Dynamics>0) in one processor, since they're the same DSP underneath
    // (two convolutions + a crossfade), not two separate features. See
    // DynamicCabProcessor.h.
    registry.registerType ("DynamicCab", EffectRegistry::Category::cabs, [] { return std::make_unique<DynamicCabProcessor>(); });

    // Early reflections only -- the cab's missing near field in a room, not
    // a reverb tail. Registered under Cabs (not Reverb) because it belongs
    // right after a cab/amp+cab and the Reverb tab is the long-tail spaces.
    registry.registerType ("AmpInTheRoom", EffectRegistry::Category::cabs, [] { return std::make_unique<AmpInTheRoomProcessor>(); });

    // Phase 2: Delay + Reverb. Working through the icon sheet's named
    // variants one at a time -- each remaining Delay/Reverb glyph stays
    // documented-but-unbuilt in docs/icons/AGENT-icon-notes.md until it
    // gets its own processor (only glyphs the user has already approved
    // get wired up; see that doc's rule on never guessing a new one).
    registry.registerType ("DigitalDelay", EffectRegistry::Category::delay, [] { return std::make_unique<DelayProcessor>(); }, "Digital");
    registry.registerType ("TapeDelay", EffectRegistry::Category::delay, [] { return std::make_unique<TapeDelayProcessor>(); }, "Tape");
    registry.registerType ("AnalogDelay", EffectRegistry::Category::delay, [] { return std::make_unique<AnalogDelayProcessor>(); }, "Analog");
    registry.registerType ("DualDelay", EffectRegistry::Category::delay, [] { return std::make_unique<DualDelayProcessor>(); }, "Digital");
    registry.registerType ("MultiTapDelay", EffectRegistry::Category::delay, [] { return std::make_unique<MultiTapDelayProcessor>(); }, "Multi-Tap");
    // Delay pedals modelled from their schematics (Source/Effects/Delay, docs/circuits/*Delay*.md), tape echoes, algorithms.
    registry.registerType ("DM2StyleDelay", EffectRegistry::Category::delay, [] { return pickupLoaded (std::make_unique<BbdDelayProcessor> (DelayModel::dm2), 470000.0); }, "Analog");
    registry.registerType ("MemoryManStyleDelay", EffectRegistry::Category::delay, [] { return pickupLoaded (std::make_unique<BbdDelayProcessor> (DelayModel::memoryMan), 1000000.0); }, "Analog");
    registry.registerType ("MXR118StyleDelay", EffectRegistry::Category::delay, [] { return pickupLoaded (std::make_unique<BbdDelayProcessor> (DelayModel::mxr118), 470000.0); }, "Analog");
    registry.registerType ("AD9StyleDelay", EffectRegistry::Category::delay, [] { return pickupLoaded (std::make_unique<BbdDelayProcessor> (DelayModel::ad9), 510000.0); }, "Analog");
    registry.registerType ("AD80StyleDelay", EffectRegistry::Category::delay, [] { return pickupLoaded (std::make_unique<BbdDelayProcessor> (DelayModel::ad80), 510000.0); }, "Analog");
    registry.registerType ("FX90StyleDelay", EffectRegistry::Category::delay, [] { return pickupLoaded (std::make_unique<BbdDelayProcessor> (DelayModel::fx90), 470000.0); }, "Analog");
    registry.registerType ("SAD1StyleDelay", EffectRegistry::Category::delay, [] { return pickupLoaded (std::make_unique<BbdDelayProcessor> (DelayModel::sad1), 470000.0); }, "Analog");
    registry.registerType ("DD2StyleDelay", EffectRegistry::Category::delay, [] { return pickupLoaded (std::make_unique<BbdDelayProcessor> (DelayModel::dd2), 1000000.0); }, "Digital");
    registry.registerType ("SpaceEchoStyleDelay", EffectRegistry::Category::delay, [] { return std::make_unique<TapeEchoProcessor> (TapeEchoModel::spaceEcho); }, "Tape");
    registry.registerType ("EchoplexStyleDelay", EffectRegistry::Category::delay, [] { return std::make_unique<TapeEchoProcessor> (TapeEchoModel::echoplex); }, "Tape");
    registry.registerType ("EchorecStyleDelay", EffectRegistry::Category::delay, [] { return std::make_unique<TapeEchoProcessor> (TapeEchoModel::echorec); }, "Tape");
    registry.registerType ("DuckingDelay", EffectRegistry::Category::delay, [] { return std::make_unique<AlgorithmicDelayProcessor> (AlgorithmicDelay::ducking); }, "Special");
    registry.registerType ("ShimmerDelay", EffectRegistry::Category::delay, [] { return std::make_unique<AlgorithmicDelayProcessor> (AlgorithmicDelay::shimmer); }, "Special");
    registry.registerType ("LoFiDelay", EffectRegistry::Category::delay, [] { return std::make_unique<AlgorithmicDelayProcessor> (AlgorithmicDelay::lofi); }, "Special");
    registry.registerType ("GranularDelay", EffectRegistry::Category::delay, [] { return std::make_unique<AlgorithmicDelayProcessor> (AlgorithmicDelay::granular); }, "Special");

    // Phase 3: Modulation.
    registry.registerType ("Tremolo", EffectRegistry::Category::modulation, [] { return std::make_unique<TremoloProcessor>(); }, "Tremolo");
    registry.registerType ("Chorus", EffectRegistry::Category::modulation, [] { return std::make_unique<ChorusProcessor>(); }, "Chorus");
    registry.registerType ("CE2StyleChorus", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<CE2StyleChorusProcessor>(), 407000.0), 1.29f); }, "Chorus");
    registry.registerType ("SmallCloneStyleChorus", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<SmallCloneStyleChorusProcessor>(), 220000.0), -1.74f); }, "Chorus");
    registry.registerType ("CE1StyleChorus", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<CE1StyleChorusProcessor>(), 50000.0), 6.12f); }, "Chorus");
    registry.registerType ("DC2StyleChorus", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<DC2StyleChorusProcessor>(), 1000000.0), -0.22f); }, "Chorus");
    registry.registerType ("SCH1StyleChorus", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<SCH1StyleChorusProcessor>(), 470000.0), 1.76f); }, "Chorus");
    registry.registerType ("TriChorus", EffectRegistry::Category::modulation, [] { return trimmed (std::make_unique<TriChorusProcessor>(), 0.45f); }, "Chorus");
    registry.registerType ("StringEnsemble", EffectRegistry::Category::modulation, [] { return trimmed (std::make_unique<StringEnsembleProcessor>(), 0.18f); }, "Chorus");
    registry.registerType ("Vibrato", EffectRegistry::Category::modulation, [] { return std::make_unique<VibratoProcessor>(); }, "Vibrato");
    // Vibratos from real hardware (Source/Effects/Modulation/Vibrato, docs/circuits/*Vibrato*.md) and algorithms.
    registry.registerType ("VB2StyleVibrato", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<VibratoPedalProcessor> (VibratoModel::vb2), 1000000.0), 0.0f); }, "Vibrato");
    registry.registerType ("MagnatoneStyleVibrato", EffectRegistry::Category::modulation, [] { return trimmed (std::make_unique<VibratoPedalProcessor> (VibratoModel::magnatone), 0.0f); }, "Vibrato");
    registry.registerType ("CloneTheoryStyleVibrato", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<VibratoPedalProcessor> (VibratoModel::cloneTheory), 100000.0), -3.30f); }, "Vibrato");
    registry.registerType ("ScannerVibrato", EffectRegistry::Category::modulation, [] { return trimmed (std::make_unique<VibratoPedalProcessor> (VibratoModel::hammondScanner), 0.0f); }, "Vibrato");
    registry.registerType ("TapeWarbleVibrato", EffectRegistry::Category::modulation, [] { return std::make_unique<AlgorithmicVibratoProcessor> (AlgorithmicVibrato::tapeWarble); }, "Vibrato");
    registry.registerType ("StereoVibrato", EffectRegistry::Category::modulation, [] { return std::make_unique<AlgorithmicVibratoProcessor> (AlgorithmicVibrato::stereo); }, "Vibrato");
    registry.registerType ("RandomVibrato", EffectRegistry::Category::modulation, [] { return std::make_unique<AlgorithmicVibratoProcessor> (AlgorithmicVibrato::random); }, "Vibrato");
    registry.registerType ("Flanger", EffectRegistry::Category::modulation, [] { return std::make_unique<FlangerProcessor>(); }, "Flanger");
    // BBD flanger pedals (Source/Effects/Modulation/Flanger, docs/circuits/*Flanger*.md) and the algorithmic ones.
    registry.registerType ("MXR117StyleFlanger", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<BbdFlangerProcessor> (FlangerModel::mxr117), 470000.0), 1.56f); }, "Flanger");
    registry.registerType ("ElectricMistressStyleFlanger", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<BbdFlangerProcessor> (FlangerModel::electricMistress), 130000.0), 6.65f); }, "Flanger");
    registry.registerType ("BF2StyleFlanger", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<BbdFlangerProcessor> (FlangerModel::bf2), 407000.0), -2.48f); }, "Flanger");
    registry.registerType ("ADAStyleFlanger", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<BbdFlangerProcessor> (FlangerModel::ada), 500000.0), -0.15f); }, "Flanger");
    registry.registerType ("TycobraheStyleFlanger", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<BbdFlangerProcessor> (FlangerModel::tycobrahe), 377000.0), -2.75f); }, "Flanger");
    registry.registerType ("EchoFlangerStyleFlanger", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<BbdFlangerProcessor> (FlangerModel::echoFlanger), 100000.0), 0.15f); }, "Flanger");
    registry.registerType ("FX75StyleFlanger", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<BbdFlangerProcessor> (FlangerModel::fx75), 470000.0), -0.54f); }, "Flanger");
    registry.registerType ("FL301StyleFlanger", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<BbdFlangerProcessor> (FlangerModel::fl301), 510000.0), -2.66f); }, "Flanger");
    registry.registerType ("ThroughZeroFlanger", EffectRegistry::Category::modulation, [] { return trimmed (std::make_unique<AlgorithmicFlangerProcessor> (AlgorithmicFlanger::throughZero), 0.0f); }, "Flanger");
    registry.registerType ("BarberpoleFlanger", EffectRegistry::Category::modulation, [] { return trimmed (std::make_unique<AlgorithmicFlangerProcessor> (AlgorithmicFlanger::barberpole), 0.0f); }, "Flanger");
    registry.registerType ("InstantFlanger", EffectRegistry::Category::modulation, [] { return trimmed (std::make_unique<AlgorithmicFlangerProcessor> (AlgorithmicFlanger::instant), 0.0f); }, "Flanger");
    registry.registerType ("EnvelopeFlanger", EffectRegistry::Category::modulation, [] { return trimmed (std::make_unique<AlgorithmicFlangerProcessor> (AlgorithmicFlanger::envelope), 0.0f); }, "Flanger");
    registry.registerType ("Phaser", EffectRegistry::Category::modulation, [] { return std::make_unique<PhaserProcessor>(); }, "Phase/Vibe");
    registry.registerType ("Rotary", EffectRegistry::Category::modulation, [] { return std::make_unique<RotaryProcessor>(); }, "Phase/Vibe");
    registry.registerType ("UniVibe", EffectRegistry::Category::modulation, [] { return std::make_unique<UniVibeProcessor>(); }, "Phase/Vibe");
    // Phaser pedals modelled from their schematics (Source/Effects/Modulation/Phaser, docs/circuits/*Phaser*.md) and algorithms.
    registry.registerType ("Phase90StylePhaser", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<PhaserPedalProcessor> (PhaserModel::phase90), 480000.0), 1.01f); }, "Phase/Vibe");
    registry.registerType ("Phase45StylePhaser", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<PhaserPedalProcessor> (PhaserModel::phase45), 470000.0), 0.21f); }, "Phase/Vibe");
    registry.registerType ("SmallStoneStylePhaser", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<PhaserPedalProcessor> (PhaserModel::smallStone), 100000.0), 2.87f); }, "Phase/Vibe");
    registry.registerType ("PS1StylePhaser", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<PhaserPedalProcessor> (PhaserModel::ps1), 33000.0), 2.25f); }, "Phase/Vibe");
    registry.registerType ("BiPhaseStylePhaser", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<PhaserPedalProcessor> (PhaserModel::biPhase), 680000.0), 4.02f); }, "Phase/Vibe");
    registry.registerType ("UniVibe905StylePhaser", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<PhaserPedalProcessor> (PhaserModel::uniVibe), 47000.0), 5.65f); }, "Phase/Vibe");
    registry.registerType ("PT909StylePhaser", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<PhaserPedalProcessor> (PhaserModel::pt909), 510000.0), 0.21f); }, "Phase/Vibe");
    registry.registerType ("MicroFazerStylePhaser", EffectRegistry::Category::modulation, [] { return trimmed (pickupLoaded (std::make_unique<PhaserPedalProcessor> (PhaserModel::microFazer), 220000.0), 1.38f); }, "Phase/Vibe");
    registry.registerType ("BarberpolePhaser", EffectRegistry::Category::modulation, [] { return std::make_unique<AlgorithmicPhaserProcessor> (AlgorithmicPhaser::barberpole); }, "Phase/Vibe");
    registry.registerType ("EnvelopePhaser", EffectRegistry::Category::modulation, [] { return std::make_unique<AlgorithmicPhaserProcessor> (AlgorithmicPhaser::envelope); }, "Phase/Vibe");
    registry.registerType ("QuadraturePhaser", EffectRegistry::Category::modulation, [] { return std::make_unique<AlgorithmicPhaserProcessor> (AlgorithmicPhaser::quadrature); }, "Phase/Vibe");
    registry.registerType ("StepPhaser", EffectRegistry::Category::modulation, [] { return std::make_unique<AlgorithmicPhaserProcessor> (AlgorithmicPhaser::step); }, "Phase/Vibe");
    registry.registerType ("PitchMod", EffectRegistry::Category::pitch, [] { return std::make_unique<PitchModProcessor>(); }, "Detune");

    // Phase 4: Pitch.
    registry.registerType ("PitchShift", EffectRegistry::Category::pitch, [] { return std::make_unique<PitchShiftProcessor>(); }, "Pitch");
    registry.registerType ("Octaver", EffectRegistry::Category::pitch, [] { return std::make_unique<OctaverProcessor>(); }, "Pitch");
    registry.registerType ("Harmonizer", EffectRegistry::Category::pitch, [] { return std::make_unique<HarmonizerProcessor>(); }, "Pitch");
    // Octave and synth effects (Source/Effects/Pitch, docs/circuits/OctaveFuzzes.md, DividerOctavers.md, GuitarSynths.md,
    // AlgorithmicPitch.md). The octave-up fuzzes run their rectifier netlists oversampled (rectification doubles the band);
    // tiers from the alias table in OctaveFuzzes.md: none passes -40 dB at 1x; the Super-Fuzz and Tone Machine clip into
    // germanium diodes like the Tone Bender clips, so they step 2x / 4x / 8x.
    registry.markQualityDependent ("OctaviaStyleFuzz");
    registry.registerType ("OctaviaStyleFuzz", EffectRegistry::Category::pitch, [] { return trimmed (pickupLoaded (oversampled<OctaveFuzzProcessor> (Orders { 1, 1, 2 }, OctaveFuzzModel::octavia), 1000000.0), 3.09f); }, "Octave");
    registry.markQualityDependent ("GreenRingerStyleFuzz");
    registry.registerType ("GreenRingerStyleFuzz", EffectRegistry::Category::pitch, [] { return trimmed (pickupLoaded (oversampled<OctaveFuzzProcessor> (Orders { 1, 1, 2 }, OctaveFuzzModel::greenRinger), 120000.0), 13.35f); }, "Octave");
    registry.markQualityDependent ("SuperFuzzStyleFuzz");
    registry.registerType ("SuperFuzzStyleFuzz", EffectRegistry::Category::pitch, [] { return trimmed (pickupLoaded (oversampled<OctaveFuzzProcessor> (Orders { 1, 2, 3 }, OctaveFuzzModel::superFuzz), 100000.0), 9.70f); }, "Octave");
    registry.markQualityDependent ("ToneMachineStyleFuzz");
    registry.registerType ("ToneMachineStyleFuzz", EffectRegistry::Category::pitch, [] { return trimmed (pickupLoaded (oversampled<OctaveFuzzProcessor> (Orders { 1, 2, 3 }, OctaveFuzzModel::toneMachine), 100000.0), 18.71f); }, "Octave");
    registry.registerType ("OctaveMultiplexerStyleOctaver", EffectRegistry::Category::pitch, [] { return trimmed (pickupLoaded (std::make_unique<DividerOctaverProcessor> (DividerOctaverModel::octaveMultiplexer), 1000000.0), -4.89f); }, "Octave");
    registry.registerType ("FX35StyleOctaver", EffectRegistry::Category::pitch, [] { return trimmed (pickupLoaded (std::make_unique<DividerOctaverProcessor> (DividerOctaverModel::fx35), 470000.0), -3.92f); }, "Octave");
    registry.registerType ("OCT1StyleOctaver", EffectRegistry::Category::pitch, [] { return trimmed (pickupLoaded (std::make_unique<DividerOctaverProcessor> (DividerOctaverModel::oct1), 1000000.0), -8.33f); }, "Octave");
    registry.registerType ("MicroSynthStyleSynth", EffectRegistry::Category::pitch, [] { return trimmed (pickupLoaded (std::make_unique<GuitarSynthProcessor> (GuitarSynthModel::microSynth), 68000.0), -12.11f); }, "Synth");
    registry.registerType ("BassMicroSynthStyleSynth", EffectRegistry::Category::pitch, [] { return trimmed (pickupLoaded (std::make_unique<GuitarSynthProcessor> (GuitarSynthModel::bassMicroSynth), 68000.0), -8.63f); }, "Synth");
    registry.registerType ("GuitarSynthStyleSynth", EffectRegistry::Category::pitch, [] { return trimmed (pickupLoaded (std::make_unique<GuitarSynthProcessor> (GuitarSynthModel::guitarSynth), 68000.0), -14.00f); }, "Synth");
    registry.markQualityDependent ("BrassmasterStyleSynth");
    registry.registerType ("BrassmasterStyleSynth", EffectRegistry::Category::pitch, [] { return trimmed (pickupLoaded (oversampled<GuitarSynthProcessor> (Orders { 1, 2, 3 }, GuitarSynthModel::brassmaster), 75000.0), -2.51f); }, "Synth");
    registry.registerType ("PolyOctave", EffectRegistry::Category::pitch, [] { return std::make_unique<AlgorithmicPitchProcessor> (AlgorithmicPitch::pog); }, "Pitch");
    registry.registerType ("Whammy", EffectRegistry::Category::pitch, [] { return std::make_unique<AlgorithmicPitchProcessor> (AlgorithmicPitch::whammy); }, "Pitch");
    registry.registerType ("OrganMachine", EffectRegistry::Category::pitch, [] { return std::make_unique<AlgorithmicPitchProcessor> (AlgorithmicPitch::organ); }, "Synth");
    registry.registerType ("MonoSynth", EffectRegistry::Category::pitch, [] { return std::make_unique<AlgorithmicPitchProcessor> (AlgorithmicPitch::monoSynth); }, "Synth");

    // Phase 5 (partial): Looper. Sits in the Delay category per the
    // reference sheet, not alongside the other Phase 4 Pitch effects.
    registry.registerType ("Looper", EffectRegistry::Category::delay, [] { return std::make_unique<LooperProcessor>(); }, "Special");

    // Utility: blocks that reach past their row to the physical device (EffectProcessor::DeviceIo). Registered
    // unwrapped on purpose -- a wrapper would hide usesDeviceIo() from SignalGraph.
    registry.registerType ("OutputSend", EffectRegistry::Category::utility, [] { return std::make_unique<OutputSendProcessor>(); });
    registry.registerType ("InputSource", EffectRegistry::Category::utility, [] { return std::make_unique<InputSourceProcessor>(); });
    registry.registerType ("Ambient", EffectRegistry::Category::reverb, [] { return std::make_unique<ReverbProcessor>(); }, "Ambient");
    registry.registerType ("Spring", EffectRegistry::Category::reverb, [] { return std::make_unique<SpringReverbProcessor>(); }, "Spring");
    registry.registerType ("Hall", EffectRegistry::Category::reverb, [] { return std::make_unique<HallReverbProcessor>(); }, "Room/Hall");
    registry.registerType ("Plate", EffectRegistry::Category::reverb, [] { return std::make_unique<PlateReverbProcessor>(); }, "Plate");
    registry.registerType ("Room", EffectRegistry::Category::reverb, [] { return std::make_unique<RoomReverbProcessor>(); }, "Room/Hall");
    registry.registerType ("Shimmer", EffectRegistry::Category::reverb, [] { return std::make_unique<ShimmerReverbProcessor>(); }, "Ambient");
    registry.registerType ("GatedReverb", EffectRegistry::Category::reverb, [] { return std::make_unique<GatedReverbProcessor>(); }, "Special");
    registry.registerType ("GuitarPedalSTM32", EffectRegistry::Category::reverb, [] { return std::make_unique<GuitarPedalSTM32Processor>(); }, "Special");
    registry.registerType ("PingPong", EffectRegistry::Category::delay, [] { return std::make_unique<PingPongDelayProcessor>(); }, "Digital");
    registry.registerType ("ReverseDelay", EffectRegistry::Category::delay, [] { return std::make_unique<ReverseDelayProcessor>(); }, "Special");
    registry.registerType ("Hold", EffectRegistry::Category::delay, [] { return std::make_unique<HoldProcessor>(); }, "Special");
    // Multi-type blocks: one engine per category, "types" are presets of it; each type is also its own block.
    registry.registerType ("MultiTypeCompressor", EffectRegistry::Category::dynamics, [] { return std::make_unique<MultiTypeCompressorProcessor>(); }, "Multi-Type");
    for (int i = 0; i < (int) MultiTypeCompressorProcessor::types().size(); ++i)
    {
        const auto key = "MtCmp_" + juce::String (i);
        registry.registerType (key, EffectRegistry::Category::dynamics, [i] { return std::make_unique<MultiTypeCompressorProcessor> (i); }, "Multi-Type");
    }

    registry.registerType ("MultiTypeChorus", EffectRegistry::Category::modulation, [] { return std::make_unique<MultiTypeChorusProcessor>(); }, "Multi-Type");
    for (int i = 0; i < (int) MultiTypeChorusProcessor::types().size(); ++i)
    {
        const auto key = "MtChr_" + juce::String (i);
        registry.registerType (key, EffectRegistry::Category::modulation, [i] { return std::make_unique<MultiTypeChorusProcessor> (i); }, "Multi-Type");
    }

    registry.registerType ("MultiTypeFlanger", EffectRegistry::Category::modulation, [] { return std::make_unique<MultiTypeFlangerProcessor>(); }, "Multi-Type");
    for (int i = 0; i < (int) MultiTypeFlangerProcessor::types().size(); ++i)
    {
        const auto key = "MtFln_" + juce::String (i);
        registry.registerType (key, EffectRegistry::Category::modulation, [i] { return std::make_unique<MultiTypeFlangerProcessor> (i); }, "Multi-Type");
    }

    registry.registerType ("MultiTypePhaser", EffectRegistry::Category::modulation, [] { return std::make_unique<MultiTypePhaserProcessor>(); }, "Multi-Type");
    for (int i = 0; i < (int) MultiTypePhaserProcessor::types().size(); ++i)
    {
        const auto key = "MtPhs_" + juce::String (i);
        registry.registerType (key, EffectRegistry::Category::modulation, [i] { return std::make_unique<MultiTypePhaserProcessor> (i); }, "Multi-Type");
    }

    registry.registerType ("MultiTypeDelay", EffectRegistry::Category::delay, [] { return std::make_unique<MultiTypeDelayProcessor>(); }, "Multi-Type");
    for (int i = 0; i < (int) MultiTypeDelayProcessor::types().size(); ++i)
    {
        const auto key = "MtDly_" + juce::String (i);
        registry.registerType (key, EffectRegistry::Category::delay, [i] { return std::make_unique<MultiTypeDelayProcessor> (i); }, "Multi-Type");
    }

    registry.registerType ("MultiTypeReverb", EffectRegistry::Category::reverb, [] { return std::make_unique<MultiTypeReverbProcessor>(); }, "Multi-Type");
    for (int i = 0; i < (int) MultiTypeReverbProcessor::types().size(); ++i)
    {
        const auto key = "MtRvb_" + juce::String (i);
        registry.registerType (key, EffectRegistry::Category::reverb, [i] { return std::make_unique<MultiTypeReverbProcessor> (i); }, "Multi-Type");
    }


    {
        // One block per type, grouped by what it does.
        static const char* const family[] { "Detune", "Detune", "Interval", "Interval", "Harmony", "Harmony", "Whammy", "Whammy",
                                            "Octave", "Octave", "Detune", "Interval" };
        for (int i = 0; i < (int) MultiTypePitchProcessor::types().size(); ++i)
        {
            const auto key = "MtPit_" + juce::String (i);
            registry.registerType (key, EffectRegistry::Category::pitch, [i] { return std::make_unique<MultiTypePitchProcessor> (i); }, family[i]);
        }
    }

    // --- Guitar synth family: tracker-free, tracked, cross-synthesis and the bass converter ---
    registry.registerType ("GuitarToBass", EffectRegistry::Category::pitch, [] { return std::make_unique<GuitarToBassProcessor>(); }, "Synth");
    registry.registerType ("SubOctaveSynth", EffectRegistry::Category::pitch, [] { return std::make_unique<SubOctaveSynthProcessor>(); }, "Synth");
    registry.registerType ("TrackedSynth", EffectRegistry::Category::pitch, [] { return std::make_unique<TrackedSynthProcessor>(); }, "Synth");
    registry.registerType ("SpectralMorph", EffectRegistry::Category::pitch, [] { return std::make_unique<SpectralMorphProcessor>(); }, "Synth");
}

const std::vector<EffectRegistry::Category>& EffectRegistry::categoriesInDisplayOrder()
{
    static const std::vector<Category> order {
        Category::amps,
        Category::overdriveBoost, Category::distortion, Category::fuzz,
        Category::dynamics, Category::modulation, Category::delay,
        Category::reverb, Category::pitch, Category::pitchFilter,
        Category::neural, Category::cabs, Category::utility
    };
    return order;
}

juce::String EffectRegistry::categoryDisplayName (Category category)
{
    switch (category)
    {
        case Category::amps:            return "Amps";
        case Category::overdriveBoost:  return "Overdrive/Boost";
        case Category::distortion:      return "Distortion";
        case Category::fuzz:            return "Fuzz";
        case Category::dynamics:        return "Dynamics";
        case Category::modulation:      return "Modulation";
        case Category::delay:           return "Delay";
        case Category::reverb:          return "Reverb";
        case Category::pitch:           return "Pitch";
        case Category::pitchFilter:     return "Filter/FX";
        case Category::neural:          return "Neural";
        case Category::cabs:            return "Cabs";
        case Category::utility:         return "Utility";
    }
    return {};
}

juce::Colour EffectRegistry::categoryColour (Category category) noexcept
{
    switch (category)
    {
        case Category::amps:            return juce::Colour (0xffff6a3d);
        case Category::overdriveBoost:  return juce::Colour (0xfff6c343);
        case Category::distortion:      return juce::Colour (0xffff9a2e);
        case Category::fuzz:            return juce::Colour (0xffff7a59);
        case Category::dynamics:        return juce::Colour (0xffff4d6a);
        case Category::modulation:      return juce::Colour (0xffa77bff);
        case Category::delay:           return juce::Colour (0xff4c8dff);
        case Category::reverb:          return juce::Colour (0xff2cc6e3);
        case Category::pitch:           return juce::Colour (0xff3bd68a);
        case Category::pitchFilter:     return juce::Colour (0xff8bd93b);
        case Category::neural:          return juce::Colour (0xffe35bff);
        case Category::cabs:            return juce::Colour (0xffff8e5e);
        case Category::utility:         return juce::Colour (0xff8d94a5);
    }
    return juce::Colour (0xff8d94a5);
}

EffectRegistry::Category EffectRegistry::categoryForKey (const juce::String& key) const
{
    const auto it = categoriesByKey.find (key);
    jassert (it != categoriesByKey.end());
    return it != categoriesByKey.end() ? it->second : Category::utility;
}

juce::String EffectRegistry::subcategoryForKey (const juce::String& key) const
{
    const auto it = subcategoriesByKey.find (key);
    return it != subcategoriesByKey.end() ? it->second : juce::String();
}

juce::StringArray EffectRegistry::subcategoriesForCategory (Category category) const
{
    // The browser's chip order per category -- voicing class order, not
    // registration order. Any subcategory a registration uses that isn't
    // listed here still shows up, appended after the canonical ones.
    static const std::map<Category, std::vector<juce::String>> canonicalOrder {
        { Category::amps,           { "Clean", "Crunch", "High-Gain", "Bass" } },
        { Category::overdriveBoost, { "Overdrive", "Booster", "Bass" } },
        { Category::fuzz,           { "Big Muff", "Fuzz Face", "Tone Bender" } },
        { Category::dynamics,       { "Compressor", "Gate" } },
        { Category::modulation,     { "Chorus", "Flanger", "Vibrato", "Phase/Vibe", "Tremolo", "Pitch" } },
        { Category::delay,          { "Digital", "Analog", "Tape", "Multi-Tap", "Special" } },
        { Category::reverb,         { "Spring", "Plate", "Room/Hall", "Ambient", "Special" } },
        { Category::pitch,          { "Detune", "Interval", "Harmony", "Whammy", "Octave", "Synth", "Pitch" } },
        { Category::pitchFilter,    { "EQ", "Filter" } },
    };

    std::set<juce::String> present;
    for (const auto& [key, sub] : subcategoriesByKey)
        if (categoryForKey (key) == category)
            present.insert (sub);

    juce::StringArray result;
    const auto orderIt = canonicalOrder.find (category);
    if (orderIt != canonicalOrder.end())
        for (const auto& label : orderIt->second)
            if (present.erase (label) > 0)
                result.add (label);

    for (const auto& leftover : present)
        result.add (leftover);
    return result;
}

void EffectRegistry::registerType (const juce::String& key, Category category, Creator creator,
                                   const juce::String& subcategory)
{
    categoriesByKey[key] = category;
    if (subcategory.isNotEmpty())
        subcategoriesByKey[key] = subcategory;
    else
        subcategoriesByKey.erase (key);
    // Probing with a real (immediately discarded) instance instead of
    // asking the call site to also type the display name by hand: that
    // second string would have no way to stay in sync if a processor's
    // constructor default ever changes, and preset save/load's reverse
    // lookup (keyForDisplayName) needs this to always exactly match what
    // getName() really returns at runtime.
    if (auto probe = creator())
    {
        const juce::String displayName (probe->getName());
        displayNamesByKey[key] = displayName;
        keysByDisplayName[displayName] = key;
    }

    creators[key] = std::move (creator);
}

std::unique_ptr<EffectProcessor> EffectRegistry::create (const juce::String& key) const
{
    const auto it = creators.find (key);
    return it != creators.end() ? it->second() : nullptr;
}

juce::String EffectRegistry::displayNameForKey (const juce::String& key) const
{
    const auto it = displayNamesByKey.find (key);
    return it != displayNamesByKey.end() ? it->second : key;
}

juce::String EffectRegistry::keyForDisplayName (const juce::String& displayName) const
{
    const auto it = keysByDisplayName.find (displayName);
    return it != keysByDisplayName.end() ? it->second : juce::String();
}

juce::StringArray EffectRegistry::getRegisteredNames() const
{
    juce::StringArray names;
    for (const auto& [name, creator] : creators)
        names.add (name);
    return names;
}

} // namespace openguitarmultifx
