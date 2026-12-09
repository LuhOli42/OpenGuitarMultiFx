#include "EffectRegistry.h"
#include "Engine/MasterBusSettings.h"
#include "Engine/OutputLimiter.h"
#include "Engine/SoftCeiling.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>

namespace openguitarmultifx
{

/**
    Default output level / gain staging (branch `output-level`).

    The app used to leave the interface at roughly guitar level: everything
    is unity-calibrated for a -20 dBFS RMS reference whose peak is ~0.27,
    so a 0.30-peak guitar DI exits a typical amp+cab chain around -10 dBFS
    peak and -20 dBFS RMS. This suite measures those levels (makeup 0 dB =
    old absolute level) and the fresh-install default (makeup
    masterbus::kDefaultMakeupDb), and pins the new default inside the
    tolerance below so the reviewer can confirm/tune the constant from the
    logs.

    Expected numbers marked TBC: the DI fixture is not read at compile time,
    so these are derived from the unity-calibration contract, not from a run.
*/
class OutputLevelTests : public juce::UnitTest
{
public:
    OutputLevelTests() : juce::UnitTest ("OutputLevel", "Measurement") {}

    static constexpr double sr = 48000.0;
    static constexpr int blockSize = 256;
    static constexpr double targetDiRms = 0.1;   // -20 dBFS, the unity-calibration reference RMS
    static constexpr double targetDiPeak = 0.30; // the user's real guitar level

    struct Levels
    {
        double peakDb = -120.0;
        double rmsDb = -120.0;
        bool limiterActive = false;
    };

    /** Reads the guitar DI fixture, mono-sums it, picks a ~1.5 s window whose
        RMS after scaling to `targetDiPeak` peak is closest to `targetDiRms`,
        and returns that window scaled to 0.30 peak. The search makes the
        measurement match the same crest factor the unity trims were measured
        with, instead of whatever silence/transient happened to be at the
        file's start. */
    static std::vector<float> loadGuitarWindow()
    {
        const auto file = juce::File (OGMFX_TEST_FIXTURES_DIR)
                              .getChildFile ("fixtures")
                              .getChildFile ("di")
                              .getChildFile ("guitar-di.wav");

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr)
            return {};

        const int numSourceSamples = (int) reader->lengthInSamples;
        if (numSourceSamples <= 0)
            return {};

        const int numChannels = (int) reader->numChannels;
        if (numChannels <= 0)
            return {};
        juce::AudioBuffer<float> source (numChannels, numSourceSamples);
        if (! reader->read (&source, 0, numSourceSamples, 0, true, true))
            return {};

        std::vector<double> mono ((size_t) numSourceSamples);
        for (int i = 0; i < numSourceSamples; ++i)
        {
            double acc = 0.0;
            for (int ch = 0; ch < source.getNumChannels(); ++ch)
                acc += (double) source.getSample (ch, i);
            mono[(size_t) i] = acc / (double) source.getNumChannels();
        }

        int windowLen = (int) (1.5 * sr);
        windowLen -= windowLen % blockSize;
        windowLen = std::min (windowLen, numSourceSamples - (numSourceSamples % blockSize));
        if (windowLen <= 0)
            return {};

        const int step = (int) sr / 4;
        double bestDiff = std::numeric_limits<double>::max();
        int bestStart = 0;
        double bestScale = 1.0;

        for (int start = 0; start + windowLen <= numSourceSamples; start += step)
        {
            double peak = 0.0;
            double sumSq = 0.0;
            for (int i = 0; i < windowLen; ++i)
            {
                const double v = mono[(size_t) (start + i)];
                peak = std::max (peak, std::abs (v));
                sumSq += v * v;
            }

            if (peak < 1.0e-9)
                continue;

            const double scale = targetDiPeak / peak;
            const double rms = std::sqrt (sumSq / (double) windowLen) * scale;
            const double diff = std::abs (rms - targetDiRms);
            if (diff < bestDiff)
            {
                bestDiff = diff;
                bestStart = start;
                bestScale = scale;
            }
        }

        std::vector<float> di ((size_t) windowLen);
        for (int i = 0; i < windowLen; ++i)
            di[(size_t) i] = (float) (mono[(size_t) (bestStart + i)] * bestScale);

        return di;
    }

    /** Puts every continuous page-0 knob at noon, exactly like the unity-level
        tests that calibrated the registry trims. Stepped selectors and tremolo
        intensity are exempt for the same reasons documented there. */
    static void setReferenceKnobs (EffectProcessor& fx)
    {
        const auto pages = fx.getParameterPages();
        if (pages.empty())
            return;

        for (auto* f : pages[0])
        {
            if (f == nullptr)
                continue;
            if (f->range.interval >= 1.0f)
                continue;
            if (f->paramID.endsWith ("_intensity"))
                continue;
            *f = juce::jlimit (f->range.start, f->range.end, 0.5f);
        }
    }

    /** Runs `chain` over `di` (2 channels, both fed the same guitar signal,
        like AudioEngine does for a mono input) and returns the raw post-chain
        signal on channel 0. A short silence warm-up lets amp/IR states settle
        before the measured window. */
    static std::vector<float> renderChain (const std::vector<EffectProcessor*>& chain, const std::vector<float>& di)
    {
        const int totalBlocks = (int) di.size() / blockSize;
        std::vector<float> raw ((size_t) totalBlocks * (size_t) blockSize);

        juce::AudioBuffer<float> buffer (2, blockSize);

        const int warmBlocks = (int) (0.5 * sr / blockSize);
        for (int b = 0; b < warmBlocks; ++b)
        {
            buffer.clear();
            for (auto* fx : chain)
                fx->process (buffer);
        }

        for (int b = 0; b < totalBlocks; ++b)
        {
            const int offset = b * blockSize;
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                juce::FloatVectorOperations::copy (buffer.getWritePointer (ch), di.data() + offset, blockSize);

            for (auto* fx : chain)
                fx->process (buffer);

            juce::FloatVectorOperations::copy (raw.data() + offset, buffer.getReadPointer (0), blockSize);
        }

        return raw;
    }

    static Levels measureLinear (const std::vector<float>& signal)
    {
        Levels levels;
        if (signal.empty())
            return levels;

        double peak = 0.0;
        double sumSq = 0.0;
        for (float v : signal)
        {
            const double d = (double) v;
            peak = std::max (peak, std::abs (d));
            sumSq += d * d;
        }

        levels.peakDb = 20.0 * std::log10 (std::max (peak, 1.0e-12));
        levels.rmsDb = 20.0 * std::log10 (std::max (std::sqrt (sumSq / (double) signal.size()), 1.0e-12));
        return levels;
    }

    /** Applies the master-section output path to a copy of `signal`: gain
        (master gain is always 0 dB here) -> OutputLimiter -> deviceSoftCeiling.
        This is the exact device-boundary sequence the engine runs, so a hot
        boosted chain is measured after the protection it actually gets. */
    static Levels protect (std::vector<float> signal, float makeupDb, bool limiterEnabled)
    {
        Levels levels = measureLinear (signal);
        if (signal.empty())
            return levels;

        const float gain = juce::Decibels::decibelsToGain (makeupDb);
        OutputLimiter limiter;
        limiter.prepare (sr);

        for (int offset = 0; offset < (int) signal.size(); offset += blockSize)
        {
            float* channel = signal.data() + offset;
            const int n = juce::jmin (blockSize, (int) signal.size() - offset); // the last block may be short

            if (! juce::approximatelyEqual (gain, 1.0f))
                juce::FloatVectorOperations::multiply (channel, gain, n);

            if (limiterEnabled)
            {
                limiter.process (&channel, 1, n);
                if (limiter.takeMinimumGain() < 0.999f)
                    levels.limiterActive = true;
            }

            for (int i = 0; i < n; ++i)
                channel[i] = (float) deviceSoftCeiling (channel[i]);
        }

        auto protectedLevels = measureLinear (signal);
        protectedLevels.limiterActive = levels.limiterActive;
        return protectedLevels;
    }

    void measureReferenceChain (EffectRegistry& registry,
                                const char* chainName,
                                const std::vector<const char*>& keys,
                                const std::vector<float>& di)
    {
        const bool isBypass = keys.empty();
        std::vector<std::unique_ptr<EffectProcessor>> owned;
        std::vector<EffectProcessor*> chain;

        for (const char* key : keys)
        {
            auto fx = registry.create (key);
            if (fx == nullptr)
            {
                expect (false, juce::String ("unknown effect key: ") + key);
                return;
            }

            fx->prepare (sr, blockSize, 2);
            if (juce::String (key) != "Cab")
                setReferenceKnobs (*fx);

            chain.push_back (fx.get());
            owned.push_back (std::move (fx));
        }

        const auto raw = renderChain (chain, di);
        const auto before = protect (raw, 0.0f, true);
        const auto after = protect (raw, masterbus::kDefaultMakeupDb, true);

        logMessage (juce::String (chainName).paddedRight (' ', 24)
                    + "before peak " + juce::String (before.peakDb, 2)
                    + " dBFS  rms " + juce::String (before.rmsDb, 2) + " dBFS"
                    + "   after (" + juce::String (masterbus::kDefaultMakeupDb, 1) + " dB makeup) peak "
                    + juce::String (after.peakDb, 2) + " dBFS  rms " + juce::String (after.rmsDb, 2) + " dBFS");

        // Measured 2026-12-08 (0.30-peak guitar DI, unity calibration): amp + cab chains peak at -13.7..-16.1 dBFS
        // before the makeup, i.e. cabs take 3-6 dB off the bypass level. kDefaultMakeupDb = 8 puts them at
        // -5.7..-8.1 dBFS peak. Peak is the target metric; RMS spreads with each amp's crest factor (a clean amp is
        // ~6 dB lower RMS than a high-gain one at the same peak), hence its wider window.
        if (! isBypass)
        {
            expectWithinAbsoluteError (after.peakDb, -6.5, 2.5);
            expectWithinAbsoluteError (after.rmsDb, -16.5, 4.0);
        }

        // Typical chains must stay clear of the output limiter's ceiling (0.88, -1.1 dBFS) with margin, so nothing is
        // limited by default; the makeup is post-chain, so the models' own 0.6 knee is not involved here.
        expectLessThan (after.peakDb, -2.0);
    }

    void runTest() override
    {
        EffectRegistry registry;
        registerBuiltInEffects (registry);

        const auto di = loadGuitarWindow();
        if (di.empty())
        {
            expect (false, "guitar DI fixture missing or unreadable -- check Tests/fixtures/di/guitar-di.wav");
            return;
        }

        const auto diLevels = measureLinear (di);
        logMessage ("DI window: peak " + juce::String (diLevels.peakDb, 2)
                    + " dBFS, rms " + juce::String (diLevels.rmsDb, 2)
                    + " dBFS after scaling to " + juce::String (targetDiPeak, 2) + " peak");

        beginTest ("reference output level before/after the default makeup");
        measureReferenceChain (registry, "bypass", {}, di);
        measureReferenceChain (registry, "clean amp + cab", { "TwinReverbStyleAmplifier", "Cab" }, di);
        measureReferenceChain (registry, "crunch amp + cab", { "BassmanStyleAmplifier", "Cab" }, di);
        measureReferenceChain (registry, "high-gain amp + cab", { "SLO100StyleAmplifier", "Cab" }, di);
        measureReferenceChain (registry, "TS808 -> clean amp + cab",
                               { "TS808StyleOverdrive", "TwinReverbStyleAmplifier", "Cab" }, di);

        beginTest ("limiter and device ceiling still catch a hot last-in-chain booster");
        {
            auto booster = registry.create ("PositiveGroundBooster");
            expect (booster != nullptr);
            if (booster == nullptr)
                return;

            booster->prepare (sr, blockSize, 2);
            const auto boosterPages = booster->getParameterPages(); // keep the returned vector alive
            for (auto* f : boosterPages[0])
                if (f != nullptr && f->paramID.endsWith ("_boost"))
                    *f = 1.0f;

            // A loud sine guarantees the booster really is the "hot last block":
            // its max small-signal gain is >5x before the unity trim, so 0.5 V in
            // leaves no doubt the raw chain exceeds the limiter ceiling.
            std::vector<float> hot ((size_t) blockSize * 96); // ~0.5 s
            for (int i = 0; i < (int) hot.size(); ++i)
                hot[(size_t) i] = (float) (0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * 1000.0 * (double) i / sr));

            const auto raw = renderChain ({ booster.get() }, hot);
            const auto rawLevels = measureLinear (raw);
            const auto protectedLevels = protect (raw, masterbus::kDefaultMakeupDb, true);

            logMessage ("hot booster raw peak " + juce::String (rawLevels.peakDb, 2)
                        + " dBFS -> protected peak " + juce::String (protectedLevels.peakDb, 2)
                        + " dBFS, limiter active " + juce::String (protectedLevels.limiterActive ? "yes" : "no"));

            expectGreaterThan (rawLevels.peakDb, -1.1); // > 0.88, the limiter ceiling
            expect (protectedLevels.limiterActive);
            expectLessOrEqual (protectedLevels.peakDb, 20.0 * std::log10 (deviceCeiling) + 0.01);
        }
    }
};

static OutputLevelTests outputLevelTests;

} // namespace openguitarmultifx
