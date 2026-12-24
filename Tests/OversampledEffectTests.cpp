#include "Effects/OversampledEffect.h"
#include "Effects/PickupLoadEffect.h"
#include "Effects/OutputTrimEffect.h"
#include "EffectRegistry.h"

#include "Effects/BD2StyleOverdriveProcessor.h"
#include "Effects/CentaurStyleOverdriveProcessor.h"
#include "Effects/DS1StyleDistortionProcessor.h"
#include "Effects/BigMuffStyleFuzzProcessor.h"
#include "Effects/DT1StyleDistortionProcessor.h"
#include "Effects/ODR1StyleOverdriveProcessor.h"
#include "Effects/OverdriverStyleOverdriveProcessor.h"
#include "Effects/EPStyleBoosterProcessor.h"
#include "Effects/TubeDriverStyleOverdriveProcessor.h"
#include "Effects/MetalZoneStyleDistortionProcessor.h"
#include "Effects/RatStyleDistortionProcessor.h"
#include "Effects/CrunchBoxStyleDistortionProcessor.h"
#include "Effects/ZendriveStyleOverdriveProcessor.h"
#include "Effects/OCDStyleOverdriveProcessor.h"
#include "Effects/FuzzFaceStyleFuzzProcessor.h"
#include "Effects/ToneBenderStyleFuzzProcessor.h"
#include "Effects/HM2StyleDistortionProcessor.h"
#include "Effects/TubeScreamerStyleOverdriveProcessor.h"
#include "Effects/DS1StyleDistortionProcessor.h"
#include "Effects/SansAmpBDDIStyleOverdriveProcessor.h"
#include "Effects/DarkglassB7KStyleOverdriveProcessor.h"
#include "Effects/BassBigMuffStyleFuzzProcessor.h"
#include "Effects/Pitch/OctaveFuzzProcessor.h"

#include <juce_core/juce_core.h>

#include <cmath>
#include <functional>
#include <cstdlib>
#include <vector>

namespace openguitarmultifx
{

namespace
{
    /** A memoryless hard clipper: the simplest thing that generates harmonics far above Nyquist. */
    class HardClipper : public EffectProcessor
    {
    public:
        HardClipper()
        {
            parameters = std::make_unique<juce::AudioProcessorParameterGroup> ("clip", "Clip", "|");
        }

        void prepare (double sr, int maxBlock, int channels) override
        {
            ++prepareCalls;
            preparedRate = sr;
            preparedBlock = maxBlock;
            preparedChannels = channels;
        }

        void process (juce::AudioBuffer<float>& buffer) override
        {
            largestBlock = juce::jmax (largestBlock, buffer.getNumSamples());
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                for (int i = 0; i < buffer.getNumSamples(); ++i)
                    buffer.setSample (ch, i, juce::jlimit (-clipLevel, clipLevel, gain * buffer.getSample (ch, i)));
        }

        void reset() override {}
        juce::AudioProcessorParameterGroup* getParameters() override { return parameters.get(); }
        const char* getName() const override { return "Hard Clipper"; }

        float gain = 1.0f, clipLevel = 1.0f;
        double preparedRate = 0.0;
        int preparedBlock = 0, preparedChannels = 0, largestBlock = 0, prepareCalls = 0;

    private:
        std::unique_ptr<juce::AudioProcessorParameterGroup> parameters;
    };
}

class OversampledEffectTests : public juce::UnitTest
{
public:
    OversampledEffectTests() : juce::UnitTest ("OversampledEffect", "Effects") {}

    static constexpr double sr = 48000.0;
    static constexpr int N = 16384, bin0 = 535; // input sine sits exactly on FFT bin 535, so every harmonic is bin-exact

    /** Renders N samples (after a warmup) of a bin-exact sine through the processor. */
    static std::vector<float> render (EffectProcessor& p, double amp, int warmupSamples = 96000, int totalToKeep = N)
    {
        const double twoPi = 2.0 * juce::MathConstants<double>::pi;
        juce::AudioBuffer<float> buf (1, 512);
        std::vector<float> out;
        out.reserve ((size_t) totalToKeep);
        long long n = 0;
        while ((int) out.size() < totalToKeep)
        {
            for (int i = 0; i < 512; ++i, ++n)
                buf.setSample (0, i, (float) (amp * std::sin (twoPi * bin0 * (double) n / N)));
            p.process (buf);
            if (n > warmupSamples)
                for (int i = 0; i < 512 && (int) out.size() < totalToKeep; ++i)
                    out.push_back (buf.getSample (0, i));
        }
        return out;
    }

    /** Non-harmonic / harmonic energy in dB: aliasing shows up as energy at bins that are not multiples of the input's. */
    static double aliasDb (const std::vector<float>& x)
    {
        std::vector<float> data (2 * N, 0.0f);
        for (int i = 0; i < N; ++i)
            data[(size_t) i] = x[(size_t) i];
        juce::dsp::FFT fft (14);
        fft.performRealOnlyForwardTransform (data.data(), true);

        double harmonic = 0.0, other = 0.0;
        for (int k = 40; k < N / 2; ++k)
        {
            const double e = (double) data[(size_t) (2 * k)] * data[(size_t) (2 * k)]
                           + (double) data[(size_t) (2 * k + 1)] * data[(size_t) (2 * k + 1)];
            if (k % bin0 == 0 && k / bin0 <= 15)
                harmonic += e;
            else
                other += e;
        }
        return 10.0 * std::log10 (juce::jmax (other, 1.0e-30) / juce::jmax (harmonic, 1.0e-30));
    }

    /** Largest difference between the output and itself one input period later, relative to the output's RMS (dB).
        A steady periodic input must give a periodic output whatever aliasing does (aliased components are periodic
        too), so anything left is noise or instability in the solver itself -- the "hiss" this guards against. */
    static double nonPeriodicDb (EffectProcessor& p, double amp)
    {
        constexpr int period = 96; // 500 Hz at 48 kHz
        const double twoPi = 2.0 * juce::MathConstants<double>::pi;
        juce::AudioBuffer<float> buf (1, 96);
        std::vector<float> y;
        for (int block = 0; block < 4 * 48000 / period + 200; ++block)
        {
            for (int i = 0; i < period; ++i)
                buf.setSample (0, i, (float) (amp * std::sin (twoPi * i / (double) period)));
            p.process (buf);
            if (block >= 4 * 48000 / period)
                for (int i = 0; i < period; ++i)
                    y.push_back (buf.getSample (0, i));
        }
        double err = 0.0, energy = 0.0;
        for (size_t i = 0; i + (size_t) period < y.size(); ++i)
        {
            const double d = (double) y[i + (size_t) period] - (double) y[i];
            err += d * d;
            energy += (double) y[i] * (double) y[i];
        }
        return 10.0 * std::log10 (juce::jmax (err, 1.0e-40) / juce::jmax (energy, 1.0e-40));
    }

    static void setKnobs (EffectProcessor& p, float v)
    {
        for (auto* prm : p.getParameters()->getParameters (true))
            if (auto* f = dynamic_cast<juce::AudioParameterFloat*> (prm))
                *f = juce::jlimit (f->range.start, f->range.end, v);
    }

    void runTest() override
    {
        beginTest ("oversampling latency reaches the graph through pedal wrappers");
        {
            auto oversampled = std::make_unique<OversampledEffect> (std::make_unique<HardClipper>(), 2);
            auto* oversampler = oversampled.get();
            OutputTrimEffect pedal (std::make_unique<PickupLoadEffect> (std::move (oversampled), 500.0e3), 0.0f);
            pedal.prepareIfNeeded (sr, 128, 1);
            expectGreaterThan (oversampler->algorithmicLatencySamples(), 0.0);
            expectWithinAbsoluteError (pedal.algorithmicLatencySamples(), oversampler->algorithmicLatencySamples(), 1.0e-6);
        }

        beginTest ("the inner processor is prepared at the oversampled rate and sees the longer blocks");
        {
            auto* clipper = new HardClipper();
            OversampledEffect wrapped (std::unique_ptr<EffectProcessor> (clipper), 2); // 4x
            wrapped.prepare (sr, 512, 2);
            expectEquals (clipper->preparedRate, sr * 4.0);
            expectEquals (clipper->preparedBlock, 512 * 4);
            expectEquals (clipper->preparedChannels, 2);

            juce::AudioBuffer<float> buf (2, 128);
            buf.clear();
            wrapped.process (buf);
            expectEquals (clipper->largestBlock, 128 * 4);
        }

        beginTest ("preparing again with identical arguments (the engine does it whenever a block is dragged) is a no-op");
        {
            auto* clipper = new HardClipper();
            OversampledEffect wrapped (std::unique_ptr<EffectProcessor> (clipper), 1);
            wrapped.prepare (sr, 512, 1);
            wrapped.prepare (sr, 512, 1);
            expectEquals (clipper->prepareCalls, 1);
            wrapped.prepare (44100.0, 512, 1);
            expectEquals (clipper->prepareCalls, 2);
        }

        beginTest ("the registry builds the distortion pedals according to the rendering quality (eco = no oversampling)");
        {
            using Q = EffectRegistry::OversamplingQuality;
            const auto original = EffectRegistry::getOversamplingQuality();
            EffectRegistry registry;
            registerBuiltInEffects (registry);
            expect (registry.dependsOnOversamplingQuality ("DS1StyleDistortion"));
            expect (registry.dependsOnOversamplingQuality ("BD2StyleOverdrive"));
            expect (! registry.dependsOnOversamplingQuality ("CentaurStyleOverdrive"));

            auto orderOf = [&] (const char* key, Q quality) -> int
            {
                EffectRegistry::setOversamplingQuality (quality);
                auto pedal = registry.create (key);
                auto* trimmed = dynamic_cast<OutputTrimEffect*> (pedal.get());
                if (trimmed == nullptr)
                    return -1;
                // Since 2026-09-27 every drive/distortion/fuzz pedal also carries a PickupLoadEffect (the guitar's own
                // R + L reacting with this pedal's input impedance, EffectRegistry.cpp): OversampledEffect is one level
                // further in now, wrapped INSIDE it, not directly inside OutputTrimEffect.
                EffectProcessor* inner = &trimmed->getInner();
                if (auto* pickup = dynamic_cast<PickupLoadEffect*> (inner))
                    inner = &pickup->getInner();
                return dynamic_cast<OversampledEffect*> (inner) != nullptr ? 1 : 0; // wrapped or not
            };
            expectEquals (orderOf ("DS1StyleDistortion", Q::eco), 1);  // since 2026-09-26 the hardest clippers are 2x even in Eco (docs/circuits/HarshnessDiagnosis.md)
            expectEquals (orderOf ("BD2StyleOverdrive", Q::eco), 1);   // since 2026-09-27 every hard-clipping pedal that measurably aliased at 1x is 2x even in Eco
            expectEquals (orderOf ("DS1StyleDistortion", Q::balanced), 1);
            expectEquals (orderOf ("DS1StyleDistortion", Q::high), 1);
            expectEquals (orderOf ("OD1StyleOverdrive", Q::balanced), 0); // the OD-1 only oversamples in High
            expectEquals (orderOf ("OD1StyleOverdrive", Q::high), 1);
            EffectRegistry::setOversamplingQuality (original);
        }

        beginTest ("name, parameters and accent colour are the inner processor's");
        {
            OversampledEffect wrapped (std::make_unique<DS1StyleDistortionProcessor>(), 1);
            DS1StyleDistortionProcessor reference;
            expectEquals (juce::String (wrapped.getName()), juce::String (reference.getName()));
            expect (wrapped.getParameters() != nullptr);
            expectEquals (wrapped.getParameters()->getParameters (true).size(), reference.getParameters()->getParameters (true).size());
            expect (wrapped.getAccentColour() == reference.getAccentColour());
        }

        beginTest ("a small signal through a linear inner stage comes out at the same level (the half-band filters are flat)");
        {
            for (int order : { 1, 2 })
            {
                auto* unity = new HardClipper();
                OversampledEffect wrapped (std::unique_ptr<EffectProcessor> (unity), order);
                wrapped.prepare (sr, 512, 1);
                const auto out = render (wrapped, 0.2);
                double rmsIn = 0.0, rmsOut = 0.0;
                for (int i = 0; i < N; ++i)
                    rmsOut += (double) out[(size_t) i] * out[(size_t) i];
                rmsIn = 0.2 * 0.2 * 0.5 * N;
                const double db = 10.0 * std::log10 (rmsOut / rmsIn);
                logMessage ("order " + juce::String (order) + ": level " + juce::String (db, 3) + " dB");
                expectWithinAbsoluteError (db, 0.0, 0.2);
            }
        }

        beginTest ("oversampling a hard clipper cuts its aliasing (non-harmonic energy) with every doubling");
        {
            double previous = 1.0e9;
            const int orders[] = { 0, 1, 2 };
            for (int order : orders)
            {
                auto* clipper = new HardClipper();
                clipper->gain = 20.0f;
                clipper->clipLevel = 0.3f;
                std::unique_ptr<EffectProcessor> chain (clipper);
                if (order > 0)
                    chain = std::make_unique<OversampledEffect> (std::move (chain), order);
                chain->prepare (sr, 512, 1);
                const double db = aliasDb (render (*chain, 0.5));
                logMessage ("hard clipper, " + juce::String (1 << order) + "x: non-harmonic/harmonic = " + juce::String (db, 1) + " dB");
                // A hard clip's spectrum falls ~12 dB per octave, so each doubling can buy about that much.
                if (order > 0)
                    expectLessThan (db, previous - 8.0);
                previous = db;
            }
        }

        if (std::getenv ("PEDAL_ALIAS") != nullptr)
        {
            // Dev only: non-harmonic/harmonic energy at 1x/2x/4x/8x for the pedals listed here, to pick a pedal's
            // oversampling tiers from data (docs/circuits/Oversampling.md). Add a row when a new clipper is built.
            using Make = std::function<std::unique_ptr<EffectProcessor>()>;
            const std::vector<std::pair<const char*, Make>> pedals {
                { "Big Muff USA", [] { return std::make_unique<BigMuffStyleFuzzProcessor> (BigMuffStyleFuzzProcessor::Model::usV3); } },
                { "Big Muff Russian", [] { return std::make_unique<BigMuffStyleFuzzProcessor> (BigMuffStyleFuzzProcessor::Model::russianGreen); } },
                { "Fuzz Face Ge", [] { return std::make_unique<FuzzFaceStyleFuzzProcessor> (FuzzFaceStyleFuzzProcessor::Model::germanium); } },
                { "Fuzz Face Si", [] { return std::make_unique<FuzzFaceStyleFuzzProcessor> (FuzzFaceStyleFuzzProcessor::Model::silicon); } },
                { "Tone Bender Ge", [] { return std::make_unique<ToneBenderStyleFuzzProcessor> (ToneBenderStyleFuzzProcessor::Model::germanium); } },
                { "Tone Bender Si", [] { return std::make_unique<ToneBenderStyleFuzzProcessor> (ToneBenderStyleFuzzProcessor::Model::silicon); } },
                { "DT-1", [] { return std::make_unique<DT1StyleDistortionProcessor>(); } },
                { "ODR-1", [] { ODR1StyleOverdriveProcessor::reducedOrder = true; // shipped eco path
                                 return std::make_unique<ODR1StyleOverdriveProcessor>(); } },
                { "Overdriver", [] { return std::make_unique<OverdriverStyleOverdriveProcessor>(); } },
                { "EP Booster", [] { return std::make_unique<EPStyleBoosterProcessor>(); } },
                { "Tube Driver", [] { TubeDriverStyleOverdriveProcessor::reducedOrder = true; // shipped eco path
                                      return std::make_unique<TubeDriverStyleOverdriveProcessor>(); } },
                { "Metal Zone", [] { return std::make_unique<MetalZoneStyleDistortionProcessor>(); } },
                { "RAT (original)", [] { return std::make_unique<RatStyleDistortionProcessor> (RatStyleDistortionProcessor::Model::original); } },
                { "RAT 2", [] { return std::make_unique<RatStyleDistortionProcessor> (RatStyleDistortionProcessor::Model::rat2); } },
                { "Turbo RAT", [] { return std::make_unique<RatStyleDistortionProcessor> (RatStyleDistortionProcessor::Model::turbo); } },
                { "Crunch Box", [] { return std::make_unique<CrunchBoxStyleDistortionProcessor>(); } },
                { "Zendrive", [] { return std::make_unique<ZendriveStyleOverdriveProcessor>(); } },
                { "OCD", [] { return std::make_unique<OCDStyleOverdriveProcessor>(); } },
                { "DS-1", [] { return std::make_unique<DS1StyleDistortionProcessor>(); } },
                { "HM-2", [] { HM2StyleDistortionProcessor::reducedOrder = true; // shipped eco path (PR #85)
                              return std::make_unique<HM2StyleDistortionProcessor>(); } },
                { "BD-2", [] { return std::make_unique<BD2StyleOverdriveProcessor>(); } },
                { "Big Muff Sovtek", [] { return std::make_unique<BigMuffStyleFuzzProcessor> (BigMuffStyleFuzzProcessor::Model::sovtekFirstEdition); } },
                { "Tone Machine", [] { return std::make_unique<OctaveFuzzProcessor> (OctaveFuzzModel::toneMachine); } },
                { "Bass Big Muff", [] { BassBigMuffStyleFuzzProcessor::reducedOrder = true; // shipped eco path
                                        return std::make_unique<BassBigMuffStyleFuzzProcessor>(); } },
                { "SansAmp BDDI", [] { return std::make_unique<SansAmpBDDIStyleOverdriveProcessor>(); } },
                { "Darkglass B7K", [] { return std::make_unique<DarkglassB7KStyleOverdriveProcessor>(); } },
            };
            beginTest ("alias measurement (dev only, PEDAL_ALIAS=1)");
            const juce::String only = juce::SystemStats::getEnvironmentVariable ("PEDAL_ALIAS_ONLY", {});
            for (const auto& [name, make] : pedals)
            {
                if (only.isNotEmpty() && ! juce::String (name).containsIgnoreCase (only))
                    continue;
                for (int order : { 0, 1, 2, 3 })
                {
                    std::unique_ptr<EffectProcessor> chain = make();
                    setKnobs (*chain, 0.7f);
                    for (auto* prm : chain->getParameters()->getParameters (true)) // a selector at 0.7 would snap to its last position
                    {
                        const auto name = prm->getName (32);
                        if (name == "Clipping" || name == "Dry") // Dry on would dilute the clipper's alias with clean signal
                            dynamic_cast<juce::AudioParameterFloat&> (*prm) = 0.0f;
                        else if (name == "Blend") // worst case for alias: fully wet
                            dynamic_cast<juce::AudioParameterFloat&> (*prm) = 1.0f;
                    }
                    if (order > 0)
                        chain = std::make_unique<OversampledEffect> (std::move (chain), order);
                    chain->prepare (sr, 512, 1);
                    logMessage (juce::String (name) + ", " + juce::String (1 << order) + "x: non-harmonic/harmonic = "
                                + juce::String (aliasDb (render (*chain, 0.5)), 1) + " dB");
                }
            }

            // HM-2 eco gate (Orders{0,1,2} candidate): worst case = every knob maxed on the shipped
            // reduced model. Ship only if 1x stays under the -40 dB bar (docs/circuits/Oversampling.md).
            if (only.isEmpty() || juce::String ("HM-2").containsIgnoreCase (only))
            {
                HM2StyleDistortionProcessor::reducedOrder = true;
                HM2StyleDistortionProcessor::satBcDiode6 = 0.25;
                for (int order : { 0, 1, 2 })
                {
                    std::unique_ptr<EffectProcessor> chain = std::make_unique<HM2StyleDistortionProcessor>();
                    setKnobs (*chain, 1.0f);
                    if (order > 0)
                        chain = std::make_unique<OversampledEffect> (std::move (chain), order);
                    chain->prepare (sr, 512, 1);
                    logMessage ("HM-2 worst (knobs 1.0, reducedOrder), " + juce::String (1 << order)
                                + "x: non-harmonic/harmonic = " + juce::String (aliasDb (render (*chain, 0.5)), 1) + " dB");
                }
                HM2StyleDistortionProcessor::reducedOrder = false;
                HM2StyleDistortionProcessor::satBcDiode6 = 0.25;
            }
        }

        beginTest ("circuit pedals are steady-state clean: no solver glitches, no noise floor (output repeats exactly with the input)");
        {
            struct Case { const char* name; std::unique_ptr<EffectProcessor> proc; };
            Case cases[] = {
                { "DS-1", std::make_unique<DS1StyleDistortionProcessor>() },
                { "TS808", std::make_unique<TubeScreamerStyleOverdriveProcessor> (TubeScreamerStyleOverdriveProcessor::Model::ts808) },
                { "Centaur", std::make_unique<CentaurStyleOverdriveProcessor>() },
                { "BD-2", std::make_unique<BD2StyleOverdriveProcessor>() },
                { "HM-2", std::make_unique<HM2StyleDistortionProcessor>() },
                { "Big Muff (USA)", std::make_unique<BigMuffStyleFuzzProcessor> (BigMuffStyleFuzzProcessor::Model::usV3) },
                { "Big Muff (Russian)", std::make_unique<BigMuffStyleFuzzProcessor> (BigMuffStyleFuzzProcessor::Model::russianGreen) },
                { "Fuzz Face (germanium)", std::make_unique<FuzzFaceStyleFuzzProcessor> (FuzzFaceStyleFuzzProcessor::Model::germanium) },
                { "Fuzz Face (silicon)", std::make_unique<FuzzFaceStyleFuzzProcessor> (FuzzFaceStyleFuzzProcessor::Model::silicon) },
                { "Tone Bender (germanium)", std::make_unique<ToneBenderStyleFuzzProcessor> (ToneBenderStyleFuzzProcessor::Model::germanium) },
                { "Tone Bender (silicon)", std::make_unique<ToneBenderStyleFuzzProcessor> (ToneBenderStyleFuzzProcessor::Model::silicon) },
                { "DT-1", std::make_unique<DT1StyleDistortionProcessor>() },
                { "ODR-1", std::make_unique<ODR1StyleOverdriveProcessor>() },
                { "Overdriver", std::make_unique<OverdriverStyleOverdriveProcessor>() },
                { "EP Booster", std::make_unique<EPStyleBoosterProcessor>() },
                { "Tube Driver", std::make_unique<TubeDriverStyleOverdriveProcessor>() },
                { "Metal Zone", std::make_unique<MetalZoneStyleDistortionProcessor>() },
            };
            for (auto& c : cases)
            {
                setKnobs (*c.proc, 0.7f);
                c.proc->prepare (sr, 96, 1);
                const double db = nonPeriodicDb (*c.proc, 0.3);
                logMessage (juce::String (c.name) + ": non-periodic error " + juce::String (db, 1) + " dB");
                // The HM-2's IC1B stage used to sit at about -5 dB here (a one-sample-predicted node amplified ~840x).
                expectLessThan (db, -80.0);
            }
        }
    }
};

static OversampledEffectTests oversampledEffectTests;

} // namespace openguitarmultifx
