// E02.1: first-order ADAA on the behavioural power stage's knee (Source/Effects/KneeAdaa.h). The table must reproduce
// the curve, stay finite at the awkward inputs (silence, near-equal steps, sign changes, far past the table), leave a slow
// signal unchanged, and -- on the Mark IIC+, its first user -- measurably cut the inharmonic content the knee folds back.

#include "../Source/Effects/KneeAdaa.h"
#include "../Source/Effects/MarkIICPlusStyleAmplifierProcessor.h"

#include <juce_core/juce_core.h>
#include <juce_dsp/juce_dsp.h>

namespace openguitarmultifx
{

class KneeAdaaTests : public juce::UnitTest
{
public:
    KneeAdaaTests() : juce::UnitTest ("KneeAdaa", "Circuit") {}

    // share of the speaker voltage that is not on a harmonic of f0 (dB), audible band, as in AliasStageProbe
    static double speakerInharmonicDb (bool adaa, double amp, int bin)
    {
        constexpr double sr = 48000.0;
        constexpr int order = 15, n = 1 << order;
        MarkIICPlusStyleAmplifierProcessor::reducedOrder = true;
        const juce::ScopedValueSetter<bool> knee (MarkIICPlusStyleAmplifierProcessor::kneeAdaa, adaa);
        MarkIICPlusStyleAmplifierProcessor m;
        const auto pages = m.getParameterPages(); // keep the temporary alive: indexing it inside the range-for dangles
        for (auto* p : pages[0])
        {
            const auto name = p->getName (64).toLowerCase();
            if (p->getNormalisableRange().interval < 1.0f
                && (name.contains ("gain") || name.contains ("volume") || name.contains ("drive") || name.contains ("master")))
                *p = p->getNormalisableRange().end;
        }
        m.prepare (sr, 256, 1);
        const double f0 = bin * sr / n;
        std::vector<float> rec ((size_t) n * 2, 0.0f);
        juce::AudioBuffer<float> buf (1, 256);
        const int warm = (int) sr;
        for (int base = 0; base < warm + n; base += 256)
        {
            for (int i = 0; i < 256; ++i)
                buf.setSample (0, i, (float) (amp * std::sin (2.0 * juce::MathConstants<double>::pi * f0 * (base + i) / sr)));
            m.process (buf);
            for (int i = 0; i < 256; ++i)
                if (base + i >= warm && base + i - warm < n) // per sample: warm is not a multiple of the block
                    rec[(size_t) (base + i - warm)] = buf.getSample (0, i);
        }
        juce::dsp::FFT fft (order);
        fft.performFrequencyOnlyForwardTransform (rec.data());
        double all = 0.0, harm = 0.0;
        for (int k = (int) std::ceil (20.0 * n / sr); k < (int) (20000.0 * n / sr); ++k)
        {
            const double e = juce::square ((double) rec[(size_t) k]);
            all += e;
            if (k % bin == 0)
                harm += e;
        }
        return 10.0 * std::log10 ((all - harm) / juce::jmax (1.0e-30, all) + 1.0e-12);
    }

    void runTest() override
    {
        const auto& knee = tubeamp::KneeAdaa::forKnee<60>();

        beginTest ("table value and integral match the curve");
        {
            double worstValue = 0.0, worstSlope = 0.0;
            for (double u = -20.0; u <= 20.0; u += 0.0137)
            {
                worstValue = std::max (worstValue, std::abs (knee.value (u) - tubeamp::KneeAdaa::shape (u, 6.0)));
                const double h = 1.0e-4;
                const double slope = (knee.integral (u + h) - knee.integral (u - h)) / (2.0 * h);
                worstSlope = std::max (worstSlope, std::abs (slope - tubeamp::KneeAdaa::shape (u, 6.0)));
            }
            logMessage ("worst |g table - g| " + juce::String (worstValue, 8) + ", worst |G' - g| " + juce::String (worstSlope, 8));
            expectLessThan (worstValue, 1.0e-4);
            expectLessThan (worstSlope, 1.0e-4);
        }

        beginTest ("finite and continuous at silence, near-equal steps, sign changes and far past the table");
        {
            bool finite = true;
            double worstJump = 0.0;
            const double cases[][2] = { { 0.0, 0.0 }, { 1.0, 1.0 }, { 1.0, 1.0 + 1.0e-12 }, { 1.0, 1.0 + 1.0e-7 }, { -0.3, 0.3 },
                                        { -1.0e-9, 1.0e-9 }, { 15.9, 16.1 }, { 40.0, -40.0 }, { 1.0e6, 1.0e6 + 1.0 }, { -2.0, 2.0 } };
            for (const auto& c : cases)
            {
                const double y = knee.step (c[0], c[1]);
                finite = finite && std::isfinite (y);
                // the average of g over [a, b] lies between g's extremes there (g is monotonic)
                const double lo = std::min (knee.value (c[0]), knee.value (c[1])), hi = std::max (knee.value (c[0]), knee.value (c[1]));
                expect (y >= lo - 1.0e-6 && y <= hi + 1.0e-6, "step stays between g(a) and g(b) for " + juce::String (c[0]) + ", " + juce::String (c[1]));
            }
            // across the near-equal fallback threshold the result must not jump
            for (double a : { -3.0, -0.5, 0.0, 0.7, 2.0, 9.0 })
            {
                const double y1 = knee.step (a, a + 0.9e-6), y2 = knee.step (a, a + 1.1e-6);
                worstJump = std::max (worstJump, std::abs (y1 - y2));
            }
            expect (finite, "no NaN / Inf");
            logMessage ("worst jump across the fallback threshold " + juce::String (worstJump, 10));
            expectLessThan (worstJump, 1.0e-5);
        }

        beginTest ("a slow signal comes out as the plain curve");
        {
            double worst = 0.0, prev = 0.0;
            for (int i = 1; i < 48000; ++i)
            {
                const double u = 3.0 * std::sin (2.0 * juce::MathConstants<double>::pi * 20.0 * i / 48000.0);
                const double y = knee.step (prev, u);
                worst = std::max (worst, std::abs (y - tubeamp::KneeAdaa::shape (0.5 * (u + prev), 6.0)));
                prev = u;
            }
            logMessage ("20 Hz, 3x the knee: worst difference from g(midpoint) " + juce::String (worst, 8));
            expectLessThan (worst, 1.0e-4);
        }

        beginTest ("Mark IIC+: the knee's ADAA cuts the folded content at low drive into the power stage");
        {
            const double off = speakerInharmonicDb (false, 0.001, 900), on = speakerInharmonicDb (true, 0.001, 900);
            logMessage ("1318 Hz at 1 mV, max drive: inharmonic " + juce::String (off, 1) + " dB without, " + juce::String (on, 1) + " dB with ADAA");
            expectLessThan (on, off - 15.0); // measured -27 -> -50 dB (2026-12-13)
        }
    }
};

static KneeAdaaTests kneeAdaaTests;

} // namespace openguitarmultifx
