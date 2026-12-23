// Pins the two E02 follow-up fixes for the "digital" Mark IIC+ / 5150 at max drive (docs/circuits/Oversampling.md,
// "Mark IIC+ and 5150: grids behind ideal sources, ringing plates"):
//   - the 5150's V3A grid network (C11 + the Post wiper's source resistance) lives in V3A's own block, so its grid
//     current can clamp: 1x speaker inharmonic share at max drive, 1318 Hz, went -16.6 -> -23 dB;
//   - the Mark's gain blocks run theta 0.9 at the 2x tiers, so oversampling works on it at all: 2x went -20.4 -> -26.5 dB.
// The bounds leave ~2 dB of margin under the measured values.

#include "../Source/Effects/MarkIICPlusStyleAmplifierProcessor.h"
#include "../Source/Effects/EVH5150StyleAmplifierProcessor.h"
#include "../Source/Effects/OversampledEffect.h"

#include <juce_core/juce_core.h>
#include <juce_dsp/juce_dsp.h>

#include <memory>
#include <vector>

namespace openguitarmultifx
{

class HighGainAliasRegressionTests : public juce::UnitTest
{
public:
    HighGainAliasRegressionTests() : juce::UnitTest ("HighGainAliasRegression", "Amps") {}

    /** AmpAliasSurvey's quantity: the page-1 gain/volume/drive/master knobs at 1, a 1318 Hz sine at 0.1 V, inharmonic
        energy share of the 48 kHz output (dB). */
    static double inharmonicDb (EffectProcessor& fx)
    {
        constexpr double sr = 48000.0;
        constexpr int order = 15, n = 1 << order, bin = 900;
        const double f0 = bin * sr / n;
        const auto pages = fx.getParameterPages(); // keep the temporary alive: [0] of it would dangle in a range-for
        for (auto* p : pages[0])
        {
            const auto name = p->getName (64).toLowerCase();
            if (p->getNormalisableRange().interval < 1.0f
                && (name.contains ("gain") || name.contains ("volume") || name.contains ("drive")
                    || name.contains ("master") || name.contains ("loud")))
                *p = p->getNormalisableRange().end;
        }
        fx.prepare (sr, 256, 1);
        const int warm = (int) sr, total = warm + n;
        juce::AudioBuffer<float> buf (1, 256);
        std::vector<float> out ((size_t) n * 2, 0.0f);
        for (int base = 0; base < total; base += 256)
        {
            const int len = juce::jmin (256, total - base);
            for (int i = 0; i < len; ++i)
                buf.setSample (0, i, (float) (0.1 * std::sin (2.0 * juce::MathConstants<double>::pi * f0 * (base + i) / sr)));
            juce::AudioBuffer<float> view (buf.getArrayOfWritePointers(), 1, len);
            fx.process (view);
            for (int i = 0; i < len; ++i)
                if (base + i >= warm)
                    out[(size_t) (base + i - warm)] = buf.getSample (0, i);
        }
        juce::dsp::FFT fft (order);
        fft.performFrequencyOnlyForwardTransform (out.data());
        double all = 0.0, harm = 0.0;
        for (int k = 1; k < n / 2; ++k)
        {
            const double e = juce::square ((double) out[(size_t) k]);
            all += e;
            if (k % bin == 0)
                harm += e;
        }
        return 10.0 * std::log10 ((all - harm) / juce::jmax (1.0e-30, all) + 1.0e-12);
    }

    void runTest() override
    {
        // the registry flips these process-wide; pin them (circuit-reducedorder-static-flag-bug)
        const juce::ScopedValueSetter<bool> markReduced (MarkIICPlusStyleAmplifierProcessor::reducedOrder, true);
        const juce::ScopedValueSetter<bool> evhReduced (EVH5150StyleAmplifierProcessor::reducedOrder, true);
        const juce::ScopedValueSetter<bool> markKnee (MarkIICPlusStyleAmplifierProcessor::kneeAdaa, true);
        const juce::ScopedValueSetter<bool> evhKnee (EVH5150StyleAmplifierProcessor::kneeAdaa, true);
        const juce::ScopedValueSetter<double> markTheta (MarkIICPlusStyleAmplifierProcessor::gainBlockTheta, 0.0);

        beginTest ("5150 at 1x: V3A's grid can clamp (no ideal-source drive)");
        {
            EVH5150StyleAmplifierProcessor amp;
            const double db = inharmonicDb (amp);
            logMessage ("5150 1x inharmonic " + juce::String (db, 1) + " dB (was -16.6 before the fix)");
            expectLessThan (db, -21.0);
        }

        beginTest ("Mark IIC+ at 2x: the gain blocks do not ring, so oversampling pays");
        {
            OversampledEffect amp (std::make_unique<MarkIICPlusStyleAmplifierProcessor>(), 1);
            const double db = inharmonicDb (amp);
            logMessage ("Mark IIC+ 2x inharmonic " + juce::String (db, 1) + " dB (was -20.4 before the fix)");
            expectLessThan (db, -24.5);
        }
    }
};

static HighGainAliasRegressionTests highGainAliasRegressionTests;

} // namespace openguitarmultifx
