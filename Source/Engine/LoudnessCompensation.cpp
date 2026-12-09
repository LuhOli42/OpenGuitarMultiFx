#include "LoudnessCompensation.h"

#include <cmath>

namespace openguitarmultifx
{

namespace
{
    // ISO 226:2003 equal-loudness contours, Table 1. The 29 third-octave
    // frequencies 20 Hz .. 12.5 kHz with the standard's per-frequency
    // parameters alpha_f, L_U and T_f, and the formula:
    //
    //   A_f  = 4.47e-3 * (10^(0.025 * L_N) - 1.15)
    //          + (0.4 * 10^((T_f + L_U)/10 - 9))^alpha_f
    //   L_p  = (10 / alpha_f) * log10(A_f) - L_U + 94
    //
    // where L_N is the loudness level in phon and L_p the sound pressure
    // level in dB SPL. At 1 kHz L_p == L_N, so subtracting each contour's
    // own 1 kHz value makes the correction 0 dB at 1 kHz by construction.
    // Citation: ISO 226:2003, "Acoustics -- Normal equal-loudness-level
    // contours", Table 1.
    constexpr double isoFreqHz[29] = { 20.0, 25.0, 31.5, 40.0, 50.0, 63.0, 80.0, 100.0, 125.0, 160.0,
                                       200.0, 250.0, 315.0, 400.0, 500.0, 630.0, 800.0, 1000.0, 1250.0,
                                       1600.0, 2000.0, 2500.0, 3150.0, 4000.0, 5000.0, 6300.0, 8000.0,
                                       10000.0, 12500.0 };
    constexpr double isoAlpha[29] = { 0.532, 0.506, 0.480, 0.455, 0.432, 0.409, 0.387, 0.367, 0.349,
                                      0.330, 0.315, 0.301, 0.288, 0.276, 0.267, 0.259, 0.253, 0.250,
                                      0.246, 0.244, 0.243, 0.243, 0.243, 0.242, 0.242, 0.245, 0.254,
                                      0.271, 0.301 };
    constexpr double isoLu[29] = { -31.6, -27.2, -23.0, -19.1, -15.9, -13.0, -10.3, -8.1, -6.2,
                                   -4.5, -3.1, -2.0, -1.1, -0.4, 0.0, 0.3, 0.5, 0.0, -2.7, -4.1,
                                   -1.0, 1.7, 2.9, 1.2, -2.2, -7.6, -11.4, -11.7, -6.2 };
    constexpr double isoTf[29] = { 78.5, 68.7, 59.5, 51.1, 44.0, 37.5, 31.5, 26.5, 22.1, 17.9,
                                   14.4, 11.4, 8.6, 6.2, 4.4, 3.0, 2.2, 2.4, 3.5, 1.7, -1.3, -4.2,
                                   -6.0, -5.4, -1.5, 6.0, 12.6, 11.4, 11.8 };

    constexpr int isoCount = 29;
    constexpr int iso1kIndex = 17;

    double log10Clamped (double x) noexcept
    {
        return std::log10 (x > 0.0 ? x : 1.0e-30);
    }

    /** ISO 226:2003 SPL (dB) for one of the 29 table frequencies. */
    double loudnessSpl (int index, double phon) noexcept
    {
        const double a = 4.47e-3 * (std::pow (10.0, 0.025 * phon) - 1.15);
        const double b = std::pow (0.4 * std::pow (10.0, (isoTf[index] + isoLu[index]) / 10.0 - 9.0),
                                   isoAlpha[index]);
        return (10.0 / isoAlpha[index]) * log10Clamped (a + b) - isoLu[index] + 94.0;
    }

    /** ISO target at the 29 table frequencies for a given X (dB). */
    void targetTable (float lowVolumeDb, double (&out)[isoCount]) noexcept
    {
        const float x = juce::jlimit (0.0f, 30.0f, lowVolumeDb);
        const double refPhon = 85.0;
        const double lowPhon = refPhon - x;
        const double ref1k = loudnessSpl (iso1kIndex, refPhon);
        const double low1k = loudnessSpl (iso1kIndex, lowPhon);
        for (int i = 0; i < isoCount; ++i)
        {
            const double refRel = loudnessSpl (i, refPhon) - ref1k;
            const double lowRel = loudnessSpl (i, lowPhon) - low1k;
            // The lower-level contour is steeper below ~1 kHz (and above
            // ~8 kHz), so lowRel - refRel is positive where the ear loses
            // sensitivity at the lower level.
            out[i] = lowRel - refRel;
        }
    }

    /** Log-frequency interpolation into the ISO table, band-restricted:
        no correction below 60 Hz, capped at the 10 kHz value above 10 kHz,
        total boost capped at +12 dB. */
    double interpolateTarget (const double (&table)[isoCount], double freqHz) noexcept
    {
        constexpr double minFreq = 60.0;
        constexpr double maxFreq = 10000.0;
        if (freqHz < minFreq)
            return 0.0;
        freqHz = juce::jlimit (minFreq, maxFreq, freqHz);

        if (freqHz <= isoFreqHz[0])
            return juce::jlimit (0.0, 12.0, table[0]);
        if (freqHz >= isoFreqHz[isoCount - 1])
            return juce::jlimit (0.0, 12.0, table[isoCount - 1]);

        int i = 0;
        while (i + 1 < isoCount && isoFreqHz[i + 1] < freqHz)
            ++i;

        const double t = std::log (freqHz / isoFreqHz[i]) / std::log (isoFreqHz[i + 1] / isoFreqHz[i]);
        return juce::jlimit (0.0, 12.0, table[i] + t * (table[i + 1] - table[i]));
    }

    constexpr double twoPi = 6.28318530717958647692;

    /** One section's magnitude (dB) at a grid point whose trig values are
        precomputed, avoiding the repeated trig of Biquad::magnitude. */
    double sectionDbAtPoint (const Biquad& s, double c1, double s1, double c2, double s2) noexcept
    {
        const double nr = s.b0 + s.b1 * c1 + s.b2 * c2;
        const double ni = -(s.b1 * s1 + s.b2 * s2);
        const double dr = 1.0 + s.a1 * c1 + s.a2 * c2;
        const double di = -(s.a1 * s1 + s.a2 * s2);
        const double mag = std::sqrt ((nr * nr + ni * ni) / (dr * dr + di * di));
        return 20.0 * log10Clamped (mag);
    }
}

void LoudnessCompensation::buildSections (const Spec& spec, double sr, std::array<Biquad, sectionCount>& out) noexcept
{
    out[0].makeLowShelf (sr, spec.lowFreqHz, spec.lowGainDb, 1.0);
    out[1].makePeak (sr, spec.peakFreqHz, spec.peakQ, spec.peakGainDb);
    out[2].makeHighShelf (sr, spec.highFreqHz, spec.highGainDb, 1.0);

    // A 2nd-order Butterworth high-pass keeps the low-shelf boost from
    // driving sub-bass into monitors/subs. Its corner tracks the normalised
    // amount: at amount == 0 the corner is 0 Hz and makeHighPass()
    // degenerates to identity, so the rumble guard ramps in and out with the
    // control instead of switching on/off.
    // At 0 Hz the RBJ high-pass is identity only on paper: its double pole sits ON the unit circle at z = 1 and
    // rounding error integrates (twice) until the output blows up. So amount == 0 is an explicit pass-through, and
    // any non-zero amount keeps the corner at >= 5 Hz (inaudible, poles safely inside the circle).
    const float amount = juce::jlimit (0.0f, 1.0f, spec.amount);
    if (amount <= 0.0f)
        out[3].set (1.0, 0.0, 0.0, 1.0, 0.0, 0.0);
    else
        out[3].makeHighPass (sr, juce::jmax (5.0, 50.0 * (double) amount), 0.7071067811865476);
}

double LoudnessCompensation::specDbAt (const Spec& spec, double freqHz, double sr) noexcept
{
    std::array<Biquad, sectionCount> sections;
    buildSections (spec, sr, sections);

    double db = 0.0;
    for (const auto& s : sections)
        db += 20.0 * log10Clamped (s.magnitude (freqHz, sr));
    return db;
}

double LoudnessCompensation::targetDbAt (double freqHz, float lowVolumeDb) noexcept
{
    double table[isoCount];
    targetTable (lowVolumeDb, table);
    return interpolateTarget (table, freqHz);
}

bool LoudnessCompensation::isZeroSpec (const Spec& spec) noexcept
{
    return spec.amount <= 0.0f
        && std::abs (spec.lowGainDb) < 0.001f
        && std::abs (spec.peakGainDb) < 0.001f
        && std::abs (spec.highGainDb) < 0.001f;
}

LoudnessCompensation::Spec LoudnessCompensation::fitSpec (float lowVolumeDb, double sr)
{
    const float x = juce::jlimit (0.0f, 30.0f, lowVolumeDb);
    Spec out;
    if (x <= 0.001f)
        return out;

    out.amount = x / 30.0f;

    constexpr int points = 80;
    double freq[points], target[points], c1[points], s1[points], c2[points], s2[points];

    double table[isoCount];
    targetTable (x, table);

    for (int i = 0; i < points; ++i)
    {
        const double t = (double) i / (double) (points - 1);
        freq[i] = 60.0 * std::pow (10000.0 / 60.0, t);
        target[i] = interpolateTarget (table, freq[i]);
        const double w = twoPi * freq[i] / sr;
        c1[i] = std::cos (w);
        s1[i] = std::sin (w);
        c2[i] = std::cos (2.0 * w);
        s2[i] = std::sin (2.0 * w);
    }

    auto sectionDb = [&c1, &s1, &c2, &s2] (const Biquad& s, int i)
    {
        return sectionDbAtPoint (s, c1[i], s1[i], c2[i], s2[i]);
    };

    // Candidate evaluation: build the whole cascade and return the maximum
    // absolute dB error over the grid (optionally only over a sub-band).
    auto evaluate = [&] (const Spec& spec, int first, int last)
    {
        std::array<Biquad, sectionCount> sections;
        buildSections (spec, sr, sections);
        double worst = 0.0;
        for (int i = first; i < last; ++i)
        {
            double magDb = 0.0;
            for (const auto& s : sections)
                magDb += sectionDb (s, i);
            worst = std::max (worst, std::abs (magDb - target[i]));
        }
        return worst;
    };

    // The low shelf owns the 60..1200 Hz region, the high shelf owns
    // 3k..10k, the peak the remaining midrange -- each fitted sequentially
    // against the residual left by the previous sections, then one joint
    // coordinate-descent pass. The initial values are grid-search minima,
    // not a gradient iteration, so the fit is deterministic and stays inside
    // the bounded, realisable parameter space.
    constexpr double lowGainMax = 14.0;
    constexpr double highGainMax = 6.0;

    // -- low shelf ---------------------------------------------------------
    {
        double best = 1.0e30;
        for (double gain = 0.0; gain <= lowGainMax + 0.001; gain += 0.5)
        {
            for (double f = 40.0; f <= 500.001; f *= 1.15)
            {
                Spec cand = out;
                cand.lowGainDb = (float) gain;
                cand.lowFreqHz = (float) f;
                const double err = evaluate (cand, 0, points); // high residual is shared, fine for comparison
                if (err < best)
                {
                    best = err;
                    out.lowGainDb = cand.lowGainDb;
                    out.lowFreqHz = cand.lowFreqHz;
                }
            }
        }
    }

    // -- high shelf on the residual ---------------------------------------
    {
        double best = 1.0e30;
        for (double gain = 0.0; gain <= highGainMax + 0.001; gain += 0.25)
        {
            for (double f = 5000.0; f <= 10000.001; f *= 1.08)
            {
                Spec cand = out;
                cand.highGainDb = (float) gain;
                cand.highFreqHz = (float) f;
                const double err = evaluate (cand, 0, points);
                if (err < best)
                {
                    best = err;
                    out.highGainDb = cand.highGainDb;
                    out.highFreqHz = cand.highFreqHz;
                }
            }
        }
    }

    // -- gentle peak on the residual --------------------------------------
    // Precompute the low+high shelf + rumble HP contribution once: the peak
    // search then only rebuilds the single peak biquad per candidate.
    {
        double baseDb[points];
        {
            std::array<Biquad, sectionCount> baseSections;
            buildSections (out, sr, baseSections); // out.peakGainDb is still 0
            for (int i = 0; i < points; ++i)
            {
                double magDb = 0.0;
                for (const auto& s : baseSections)
                    magDb += sectionDb (s, i);
                baseDb[i] = magDb;
            }
        }

        double best = evaluate (out, 0, points);
        for (double gain = -3.0; gain <= 2.001; gain += 0.5)
        {
            for (double f = 300.0; f <= 6000.001; f *= 1.15)
            {
                for (double q = 0.5; q <= 3.001; q += 0.25)
                {
                    Biquad peak;
                    peak.makePeak (sr, f, q, gain);
                    double worst = 0.0;
                    for (int i = 0; i < points; ++i)
                    {
                        const double magDb = baseDb[i] + sectionDb (peak, i);
                        worst = std::max (worst, std::abs (magDb - target[i]));
                    }

                    if (worst < best)
                    {
                        best = worst;
                        out.peakGainDb = (float) gain;
                        out.peakFreqHz = (float) f;
                        out.peakQ = (float) q;
                    }
                }
            }
        }
    }

    // -- joint coordinate-descent refinement ------------------------------
    // Each step edits the real field on `out`, evaluates the full grid, and
    // keeps the better of {original, -step, +step}. Bounded for gains, and
    // frequencies/Q are only moved when the move lowers the max error, so
    // the search cannot leave the realisable parameter space.
    auto refineField = [&] (float Spec::*field, double step, double minVal, double maxVal)
    {
        const double original = out.*field;
        double bestVal = original;
        double bestErr = evaluate (out, 0, points);

        for (double delta : { -step, step })
        {
            const double candVal = juce::jlimit (minVal, maxVal, original + delta);

            out.*field = (float) candVal;
            const double err = evaluate (out, 0, points);
            if (err < bestErr)
            {
                bestErr = err;
                bestVal = candVal;
            }
            out.*field = (float) original;
        }

        out.*field = (float) bestVal;
    };

    for (int pass = 0; pass < 2; ++pass)
    {
        refineField (&Spec::lowGainDb, 0.5, 0.0, lowGainMax);
        refineField (&Spec::lowFreqHz, out.lowFreqHz * 0.15, 20.0, 1000.0);
        refineField (&Spec::peakGainDb, 0.5, -4.0, 4.0);
        refineField (&Spec::peakFreqHz, out.peakFreqHz * 0.15, 150.0, 8000.0);
        refineField (&Spec::peakQ, 0.25, 0.3, 6.0);
        refineField (&Spec::highGainDb, 0.25, 0.0, highGainMax);
        refineField (&Spec::highFreqHz, out.highFreqHz * 0.08, 3000.0, 12000.0);
    }

    // Hard guarantee: the realised cascade never boosts more than +12 dB in
    // the guitar band. If the fitted sections overshoot, scale the two shelf
    // gains (the only positive-gain sections) until the cap holds.
    for (int iter = 0; iter < 8; ++iter)
    {
        std::array<Biquad, sectionCount> sections;
        buildSections (out, sr, sections);
        double maxDb = 0.0;
        for (int i = 0; i < points; ++i)
        {
            double magDb = 0.0;
            for (const auto& s : sections)
                magDb += sectionDb (s, i);
            maxDb = std::max (maxDb, magDb);
        }
        if (maxDb <= 12.05)
            break;
        out.lowGainDb = (float) (out.lowGainDb * 12.05 / maxDb);
        out.highGainDb = (float) (out.highGainDb * 12.05 / maxDb);
    }

    return out;
}

void LoudnessCompensation::prepare (double newSampleRate, int numChannels) noexcept
{
    juce::ignoreUnused (numChannels); // the mask-based process() needs no channel count
    sampleRate = newSampleRate;

    auto spec = std::make_unique<Spec> (cachedFit (lowVolumeDb, newSampleRate));
    coeffSlot.publish (std::move (spec));

    reset();
}

void LoudnessCompensation::reset() noexcept
{
    for (auto& channelSections : live)
        for (auto& biquad : channelSections)
            biquad.reset();

    // Re-arm smoothing from the NEUTRAL spec (gains 0, but valid corner frequencies and Q): starting every field at
    // 0 built 0 Hz / Q 0 sections for the first ~20 ms after a prepare -- degenerate coefficients that silenced or
    // blew up the output. The published Spec is picked up next block and ramps in from here.
    const Spec neutral;
    const std::array<float, 8> start { neutral.amount, neutral.lowGainDb, neutral.lowFreqHz, neutral.peakGainDb,
                                       neutral.peakFreqHz, neutral.peakQ, neutral.highGainDb, neutral.highFreqHz };
    for (size_t i = 0; i < smoothed.size(); ++i)
    {
        smoothed[i].reset (sampleRate > 0.0 ? sampleRate : 48000.0, 0.02);
        smoothed[i].setCurrentAndTargetValue (start[i]);
    }

    applied = nullptr;
    lastChannelMask = 0;
}

LoudnessCompensation::Spec LoudnessCompensation::cachedFit (float x, double sr)
{
    const float clamped = juce::jlimit (0.0f, 30.0f, x);
    const int index = juce::roundToInt (clamped * 2.0f);
    if (std::abs (clamped * 2.0f - (float) index) > 1.0e-3f)
        return fitSpec (clamped, sr); // off the slider grid (e.g. a hand-edited file): fit exactly, no memo

    if (std::abs (sr - fitCacheRate) > 1.0e-6)
    {
        fitCached.fill (false);
        fitCacheRate = sr;
    }
    if (! fitCached[(size_t) index])
    {
        fitCache[(size_t) index] = fitSpec (clamped, sr);
        fitCached[(size_t) index] = true;
    }
    return fitCache[(size_t) index];
}

void LoudnessCompensation::setLowVolumeDb (float newLowVolumeDb)
{
    newLowVolumeDb = juce::jlimit (0.0f, 30.0f, newLowVolumeDb);
    if (std::abs (lowVolumeDb - newLowVolumeDb) < 0.0001f)
        return;

    lowVolumeDb = newLowVolumeDb;

    // Before a device is open the fit still runs at 48 kHz; prepare() refits
    // at the device's real rate when the stream starts.
    const double sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    coeffSlot.publish (std::make_unique<Spec> (cachedFit (lowVolumeDb, sr)));
}

void LoudnessCompensation::process (juce::AudioBuffer<float>& buffer, uint32_t channelMask) noexcept
{
    const auto* spec = coeffSlot.currentRaw();
    if (spec == nullptr)
        return;

    if (spec != applied)
    {
        applied = spec;
        const Spec& s = *spec;
        std::array<float, 8> target { s.amount, s.lowGainDb, s.lowFreqHz, s.peakGainDb,
                                      s.peakFreqHz, s.peakQ, s.highGainDb, s.highFreqHz };
        for (size_t i = 0; i < smoothed.size(); ++i)
            smoothed[i].setTargetValue (target[i]);
    }

    bool smoothing = false;
    for (auto& smoother : smoothed)
        smoothing = smoothing || smoother.isSmoothing();

    const int numChannels = juce::jmin (buffer.getNumChannels(), maxChannels);
    const uint32_t fresh = channelMask & ~lastChannelMask;
    lastChannelMask = channelMask;

    if (! smoothing && isZeroSpec (*spec))
        return;

    const int numSamples = buffer.getNumSamples();

    // Use the smoothed values at the START of this block, so a spec change
    // ramps in over the following blocks instead of jumping part-way through
    // the ramp on the first block.
    Spec cur;
    cur.amount = smoothed[0].getCurrentValue();
    cur.lowGainDb = smoothed[1].getCurrentValue();
    cur.lowFreqHz = smoothed[2].getCurrentValue();
    cur.peakGainDb = smoothed[3].getCurrentValue();
    cur.peakFreqHz = smoothed[4].getCurrentValue();
    cur.peakQ = smoothed[5].getCurrentValue();
    cur.highGainDb = smoothed[6].getCurrentValue();
    cur.highFreqHz = smoothed[7].getCurrentValue();

    std::array<Biquad, sectionCount> sections;
    buildSections (cur, sampleRate, sections);

    for (int ch = 0; ch < numChannels; ++ch)
    {
        if ((channelMask & (1u << ch)) == 0)
            continue;

        auto& liveSections = live[(size_t) ch];
        if ((fresh & (1u << ch)) != 0)
            for (auto& biquad : liveSections)
                biquad.reset();

        for (int s = 0; s < sectionCount; ++s)
        {
            liveSections[(size_t) s].b0 = sections[(size_t) s].b0;
            liveSections[(size_t) s].b1 = sections[(size_t) s].b1;
            liveSections[(size_t) s].b2 = sections[(size_t) s].b2;
            liveSections[(size_t) s].a1 = sections[(size_t) s].a1;
            liveSections[(size_t) s].a2 = sections[(size_t) s].a2;
        }

        auto* data = buffer.getWritePointer (ch);
        for (int i = 0; i < numSamples; ++i)
        {
            double v = data[i];
            for (auto& biquad : liveSections)
                v = biquad.process (v);
            data[i] = (float) v;
        }
    }

    // Advance the ramp for the next block.
    for (int i = 0; i < numSamples; ++i)
        for (auto& smoother : smoothed)
            (void) smoother.getNextValue();
}

} // namespace openguitarmultifx
