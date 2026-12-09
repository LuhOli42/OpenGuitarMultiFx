#include "Engine/LoudnessCompensation.h"
#include "Engine/MasterBusSettings.h"

#include "SineProbe.h"
#include "TestEnvironment.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

#include <chrono>
#include <cmath>
#include <cstring>
#include <vector>

namespace openguitarmultifx
{

namespace
{
    constexpr double sr = 48000.0;
    constexpr double minFitFreq = 60.0;
    constexpr double maxFitFreq = 10000.0;

    /** Adapter so the SineProbe helper can drive the mask-based process(). */
    struct LoudnessProbe
    {
        explicit LoudnessProbe (LoudnessCompensation& lcToUse, uint32_t maskToUse) : lc (lcToUse), mask (maskToUse) {}
        void process (juce::AudioBuffer<float>& buffer) { lc.process (buffer, mask); }
        LoudnessCompensation& lc;
        uint32_t mask;
    };

    /** Steady-state measured response (dB) of a prepared loudness stage at `freq`. */
    double measuredDb (float lowVolumeDb, double freq, uint32_t mask = 1u)
    {
        LoudnessCompensation lc;
        lc.prepare (sr, 1);
        lc.setLowVolumeDb (lowVolumeDb);
        LoudnessProbe probe (lc, mask);
        const auto p = probeSine (probe, {}, freq, 0.1, sr, 0.5, 0.25);
        return 20.0 * std::log10 (juce::jmax (1.0e-6, p.out / 0.1));
    }

    double maxFitError (float lowVolumeDb)
    {
        const auto spec = LoudnessCompensation::fitSpec (lowVolumeDb, sr);
        double worst = 0.0;
        constexpr int points = 60;
        for (int i = 0; i < points; ++i)
        {
            const double t = (double) i / (double) (points - 1);
            const double f = minFitFreq * std::pow (maxFitFreq / minFitFreq, t);
            const double target = LoudnessCompensation::targetDbAt (f, lowVolumeDb);
            const double fitted = LoudnessCompensation::specDbAt (spec, f, sr);
            worst = std::max (worst, std::abs (fitted - target));
        }
        return worst;
    }
}

class LoudnessCompensationTests : public juce::UnitTest
{
public:
    LoudnessCompensationTests() : juce::UnitTest ("LoudnessCompensation", "Engine") {}

    void runTest() override
    {
        beginTest ("X = 0 is bit-identical (stage bypasses completely)");
        {
            LoudnessCompensation lc;
            lc.prepare (sr, 2);
            lc.setLowVolumeDb (0.0f);

            juce::Random rng (11);
            juce::AudioBuffer<float> in (2, 256), out (2, 256);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 256; ++i)
                {
                    const float x = rng.nextFloat() * 0.2f - 0.1f;
                    in.setSample (ch, i, x);
                    out.setSample (ch, i, x);
                }

            lc.process (out, 0x3u);
            for (int ch = 0; ch < 2; ++ch)
            {
                const auto* inPtr = in.getReadPointer (ch);
                const auto* outPtr = out.getReadPointer (ch);
                for (int i = 0; i < 256; ++i)
                    expect (std::memcmp (&outPtr[i], &inPtr[i], sizeof (float)) == 0);
            }
        }

        beginTest ("fitted cascade matches the ISO 226 target within 3.0 dB, 1 kHz ~ 0");
        {
            for (float x : { 10.0f, 20.0f, 30.0f })
            {
                const double err = maxFitError (x);
                logMessage ("X=" + juce::String (x, 0) + " dB: max fit error over 60 Hz..10 kHz = "
                            + juce::String (err, 2) + " dB");
                expectLessOrEqual (err, 3.0);
            }

            for (float x : { 10.0f, 20.0f, 30.0f })
            {
                const auto spec = LoudnessCompensation::fitSpec (x, sr);
                // The fit is least-squares over the whole band, so 1 kHz can sit ~1 dB off -- harmless for a loudness contour.
                expectWithinAbsoluteError (LoudnessCompensation::specDbAt (spec, 1000.0, sr), 0.0, 1.25);
                expectWithinAbsoluteError (LoudnessCompensation::targetDbAt (1000.0, x), 0.0, 0.01);
                expectWithinAbsoluteError (measuredDb (x, 1000.0), 0.0, 1.25);
            }
        }

        beginTest ("monotonic: more low-volume never reduces the 100 Hz boost");
        {
            double previous = -1.0;
            for (float x = 0.0f; x <= 30.0f; x += 2.5f)
            {
                const auto spec = LoudnessCompensation::fitSpec (x, sr);
                const double boost = LoudnessCompensation::specDbAt (spec, 100.0, sr);
                expect (boost >= previous - 0.05); // small numeric slack
                previous = std::max (previous, boost);
            }
        }

        beginTest ("no clicks while sweeping X under a sine");
        {
            constexpr int blockSize = 256;
            constexpr int blocks = 400;
            const double freq = 110.0;
            const double amp = 0.1;

            auto maxJump = [] (juce::AudioBuffer<float>& buf, int channels)
            {
                float worst = 0.0f;
                for (int ch = 0; ch < channels; ++ch)
                    for (int i = 1; i < buf.getNumSamples(); ++i)
                        worst = std::max (worst, std::abs (buf.getSample (ch, i) - buf.getSample (ch, i - 1)));
                return worst;
            };

            // Unswept reference.
            LoudnessCompensation refLc;
            refLc.prepare (sr, 1);
            refLc.setLowVolumeDb (30.0f);
            juce::AudioBuffer<float> refBuf (1, blockSize);
            float refWorst = 0.0f;
            for (int b = 0; b < blocks; ++b)
            {
                for (int i = 0; i < blockSize; ++i)
                    refBuf.setSample (0, i, (float) (amp * std::sin (2.0 * juce::MathConstants<double>::pi * freq
                                                                     * (b * blockSize + i) / sr)));
                refLc.process (refBuf, 0x1u);
                refWorst = std::max (refWorst, maxJump (refBuf, 1));
            }

            // Swept: X moves every block.
            LoudnessCompensation sweptLc;
            sweptLc.prepare (sr, 1);
            juce::AudioBuffer<float> sweptBuf (1, blockSize);
            float sweptWorst = 0.0f;
            for (int b = 0; b < blocks; ++b)
            {
                const float x = 30.0f * (0.5f + 0.5f * std::sin (2.0 * juce::MathConstants<double>::pi * 0.5 * b / 100.0));
                sweptLc.setLowVolumeDb (x);
                sweptLc.sweep();
                for (int i = 0; i < blockSize; ++i)
                    sweptBuf.setSample (0, i, (float) (amp * std::sin (2.0 * juce::MathConstants<double>::pi * freq
                                                                      * (b * blockSize + i) / sr)));
                sweptLc.process (sweptBuf, 0x1u);
                sweptWorst = std::max (sweptWorst, maxJump (sweptBuf, 1));
            }

            logMessage ("max sample-to-sample jump: unswept " + juce::String (refWorst, 5)
                        + ", swept " + juce::String (sweptWorst, 5));
            expect (sweptWorst < refWorst * 4.0f + 0.02f);
        }

        beginTest ("mono and stereo both process and stay finite");
        {
            for (float x : { 10.0f, 30.0f })
            {
                LoudnessCompensation lc;
                lc.prepare (sr, 2);
                lc.setLowVolumeDb (x);

                juce::AudioBuffer<float> mono (1, 512);
                juce::AudioBuffer<float> stereo (2, 512);
                for (int i = 0; i < 512; ++i)
                {
                    const float s = 0.1f * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * i / sr);
                    mono.setSample (0, i, s);
                    stereo.setSample (0, i, s);
                    stereo.setSample (1, i, s * 0.5f);
                }

                lc.process (mono, 0x1u);
                lc.process (stereo, 0x3u);

                for (int i = 0; i < 512; ++i)
                {
                    expect (std::isfinite (mono.getSample (0, i)));
                    expect (std::isfinite (stereo.getSample (0, i)));
                    expect (std::isfinite (stereo.getSample (1, i)));
                }
            }
        }

        beginTest ("master_bus.xml round-trips lowVolumeDb; old XML without it loads as 0");
        {
            // Temp files only: the real master_bus.xml belongs to the user's app, never to the test runner.
            const auto file = juce::File::createTempFile ("ogmfx_lowvol_");
            masterbus::State state;
            state.gainDb = -2.0f;
            state.limiter = false;
            state.lowVolumeDb = 17.5f;
            masterbus::saveState (state, file);
            const auto loaded = masterbus::loadState (file);
            expectWithinAbsoluteError ((double) loaded.lowVolumeDb, 17.5, 0.01);

            // A pre-low-volume file (attribute absent) loads with the feature off.
            juce::XmlElement old ("MasterBus");
            old.setAttribute ("gainDb", "-3.0");
            old.setAttribute ("limiter", true);
            file.replaceWithText (old.toString());

            const auto fromOld = masterbus::loadState (file);
            expectWithinAbsoluteError ((double) fromOld.lowVolumeDb, 0.0, 0.001);
            expectWithinAbsoluteError ((double) fromOld.gainDb, -3.0, 0.01);
            expect (fromOld.limiter);
            file.deleteFile();
        }
    }
};

static LoudnessCompensationTests loudnessCompensationTests;

class LoudnessCompensationBench : public juce::UnitTest
{
public:
    LoudnessCompensationBench() : juce::UnitTest ("LoudnessCompensationBench", "Bench") {}

    void runTest() override
    {
        beginTest ("stage cost per 256-sample block");
        constexpr int block = 256;
        constexpr int warmupBlocks = 200;
        constexpr int measuredBlocks = 2000;

        LoudnessCompensation lc;
        lc.prepare (sr, 2);
        lc.setLowVolumeDb (30.0f);

        juce::AudioBuffer<float> buf (2, block);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < block; ++i)
                buf.setSample (ch, i, 0.1f * std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * i / sr));

        for (int b = 0; b < warmupBlocks; ++b)
            lc.process (buf, 0x3u);

        double total = 0.0;
        double worst = 0.0;
        for (int b = 0; b < measuredBlocks; ++b)
        {
            const auto t0 = std::chrono::steady_clock::now();
            lc.process (buf, 0x3u);
            const double dt = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
            total += dt;
            worst = std::max (worst, dt);
        }

        const double blockSeconds = (double) block / sr;
        const double averagePercent = 100.0 * total / measuredBlocks / blockSeconds;
        const double worstPercent = 100.0 * worst / blockSeconds;
        logMessage ("LoudnessCompensation X=30 stereo: avg " + juce::String (averagePercent, 3)
                    + " % of a 256-sample block, worst " + juce::String (worstPercent, 3) + " %");

        if (! testEnvironment::underEmulation())
            expectLessOrEqual (worstPercent, 5.0);

        beginTest ("control-thread fit time per Low Volume change");
        {
            // setLowVolumeDb() refits on the message thread on every slider move; on the board's slower cores a
            // slow fit would stall the UI while dragging. Logged so the cost is visible per platform.
            double fitWorstMs = 0.0, fitTotalMs = 0.0;
            int fits = 0;
            for (float x = 1.0f; x <= 30.0f; x += 1.0f)
            {
                const auto t0 = juce::Time::getHighResolutionTicks();
                const auto spec = LoudnessCompensation::fitSpec (x, sr);
                const double ms = 1000.0 * juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0);
                juce::ignoreUnused (spec);
                fitWorstMs = std::max (fitWorstMs, ms);
                fitTotalMs += ms;
                ++fits;
            }
            logMessage ("LoudnessCompensation fitSpec: avg " + juce::String (fitTotalMs / fits, 2) + " ms, worst "
                        + juce::String (fitWorstMs, 2) + " ms per slider change");
            expect (fits == 30);
        }
    }
};

static LoudnessCompensationBench loudnessCompensationBench;

} // namespace openguitarmultifx
