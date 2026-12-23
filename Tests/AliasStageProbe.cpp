// Where in a high-gain amp does the inharmonic ("digital") content start? ALIAS_STAGES=1 runs each amp at the
// AmpAliasSurvey drive (page-1 gain/volume/drive/master knobs at 1), at 48 kHz with no oversampling, one sample per
// block, and measures the same inharmonic share at every probed node. The first node where it jumps is the stage
// that folds; the ones after it can only filter or add to it. E02 (Notion), docs/circuits/Oversampling.md.

#include "../Source/Effects/MarkIICPlusStyleAmplifierProcessor.h"
#include "../Source/Effects/DiezelStyleAmplifierProcessor.h"
#include "../Source/Effects/BognerUberschallStyleAmplifierProcessor.h"
#include "../Source/Effects/ENGLPowerballStyleAmplifierProcessor.h"
#include "../Source/Effects/EVH5150StyleAmplifierProcessor.h"

#include <juce_core/juce_core.h>
#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <functional>
#include <vector>

namespace openguitarmultifx
{

class AliasStageProbe : public juce::UnitTest
{
public:
    AliasStageProbe() : juce::UnitTest ("AliasStageProbe", "Bench") {}

    using Tap = std::pair<juce::String, std::function<double()>>;
    bool verbose = false;

    static inline double lastPeakHz = 0.0, lastLowDb = 0.0;
    static inline juce::String topPeaks;
    static inline bool wantTopPeaks = false;

    static double inharmonicDb (std::vector<float>& x, int order, int bin, double sr)
    {
        const int n = 1 << order;
        double mean = 0.0;
        for (int i = 0; i < n; ++i)
            mean += x[(size_t) i];
        mean /= n;
        for (int i = 0; i < n; ++i)
            x[(size_t) i] -= (float) mean;
        juce::dsp::FFT fft (order);
        fft.performFrequencyOnlyForwardTransform (x.data());
        double all = 0.0, harm = 0.0, low = 0.0, peak = 0.0;
        int peakBin = 0;
        // audible band only, so runs at 96/192 kHz compare like for like: sub-audio drift (rail breathing, DC) and
        // anything above 20 kHz the host would filter out are both ignored
        const int lowStart = (int) std::ceil (20.0 * n / sr), highEnd = juce::jmin (n / 2, (int) (20000.0 * n / sr));
        for (int k = lowStart; k < highEnd; ++k)
        {
            const double e = juce::square ((double) x[(size_t) k]);
            all += e;
            if (k % bin == 0)
                harm += e;
            else
            {
                if (k < bin)
                    low += e;
                if (e > peak)
                    peak = e, peakBin = k;
            }
        }
        lastPeakHz = peakBin * sr / n;
        topPeaks.clear();
        if (wantTopPeaks)
        {
            // five largest inharmonic bins (local maxima), level relative to the total
            std::vector<std::pair<double, int>> cand;
            for (int k = lowStart + 1; k < highEnd - 1; ++k)
                if (k % bin != 0 && x[(size_t) k] > x[(size_t) k - 1] && x[(size_t) k] >= x[(size_t) k + 1])
                    cand.push_back ({ juce::square ((double) x[(size_t) k]), k });
            std::sort (cand.begin(), cand.end(), [] (auto& a, auto& b) { return a.first > b.first; });
            for (size_t c = 0; c < cand.size() && c < 5; ++c)
                topPeaks << " " << juce::String (cand[c].second * sr / n, 0) << "Hz/" << juce::String (10.0 * std::log10 (cand[c].first / all), 0);
        }
        lastLowDb = 10.0 * std::log10 (low / juce::jmax (1.0e-30, all) + 1.0e-12);
        return 10.0 * std::log10 ((all - harm) / juce::jmax (1.0e-30, all) + 1.0e-12);
    }

    void maxDrive (EffectProcessor& fx)
    {
        const auto pages = fx.getParameterPages();
        for (auto* p : pages[0])
        {
            const auto name = p->getName (64).toLowerCase();
            if (p->getNormalisableRange().interval < 1.0f
                && (name.contains ("gain") || name.contains ("volume") || name.contains ("drive")
                    || name.contains ("master") || name.contains ("loud")))
                *p = p->getNormalisableRange().end;
        }
    }

    void probe (const juce::String& title, EffectProcessor& fx, const std::vector<Tap>& taps, int bin, double amp)
    {
        // PROBE_SR=96000/192000: same f0 and frequency resolution at a higher rate -- if the inharmonic share does
        // not fall with the rate, it is not aliasing (solver error, oscillation).
        const double sr = juce::jmax (48000.0, juce::SystemStats::getEnvironmentVariable ("PROBE_SR", "48000").getDoubleValue());
        const int mult = juce::roundToInt (sr / 48000.0);
        const int order = 15 + (mult >= 4 ? 2 : (mult >= 2 ? 1 : 0)), n = 1 << order;
        const double f0 = bin * sr / n;
        maxDrive (fx);
        // PROBE_SET="Name=value;Name=value": override parameters by name (any page), normalised 0..1, for A/B runs
        for (auto& kv : juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("PROBE_SET", {}), ";", ""))
            for (auto& page : fx.getParameterPages())
                for (auto* p : page)
                    if (p->getName (64) == kv.upToFirstOccurrenceOf ("=", false, false))
                        p->setValueNotifyingHost (kv.fromFirstOccurrenceOf ("=", false, false).getFloatValue());
        fx.prepare (sr, 256, 1);
        const int warm = (int) sr;
        std::vector<std::vector<float>> rec (taps.size(), std::vector<float> ((size_t) n * 2, 0.0f));
        // PROBE_BLOCK > 1: process in blocks of that size like the engine does; only the output can be recorded then
        // (one tap, "out"), because internal nodes are only readable between process() calls
        const int block = juce::jmax (1, juce::SystemStats::getEnvironmentVariable ("PROBE_BLOCK", "1").getIntValue());
        std::vector<Tap> blockTaps { { "out", [] { return 0.0; } } };
        const auto& useTaps = block > 1 ? blockTaps : taps;
        if (block > 1)
            rec.assign (1, std::vector<float> ((size_t) n * 2, 0.0f));
        juce::AudioBuffer<float> buf (1, block);
        for (int base = 0; base < warm + n; base += block)
        {
            for (int j = 0; j < block; ++j)
                buf.setSample (0, j, (float) (amp * std::sin (2.0 * juce::MathConstants<double>::pi * f0 * (base + j) / sr)));
            fx.process (buf);
            for (int j = 0; j < block; ++j)
            {
                const int i = base + j;
                if (i < warm || i - warm >= n)
                    continue;
                if (block > 1)
                    rec[0][(size_t) (i - warm)] = buf.getSample (0, j);
                else
                    for (size_t t = 0; t < taps.size(); ++t)
                        rec[t][(size_t) (i - warm)] = (float) taps[t].second();
            }
        }
        // PROBE_DUMP=<dir>: the first 4096 recorded samples of every tap, one text file per tap, for waveform checks
        if (const auto dir = juce::SystemStats::getEnvironmentVariable ("PROBE_DUMP", {}); dir.isNotEmpty())
            for (size_t t = 0; t < useTaps.size(); ++t)
            {
                juce::String txt;
                for (int i = 0; i < 4096; ++i)
                    txt << juce::String (rec[t][(size_t) i], 6) << "\n";
                juce::File (dir).getChildFile (title + "_" + useTaps[t].first + "_" + juce::String ((int) sr) + ".txt").replaceWithText (txt);
            }
        juce::String line = title + "  " + juce::String (f0, 0) + " Hz @" + juce::String (amp, 2) + ":";
        for (size_t t = 0; t < useTaps.size(); ++t)
        {
            line << "  " << useTaps[t].first << " " << juce::String (inharmonicDb (rec[t], order, bin, sr), 1);
            if (verbose)
                line << " (pk " << juce::String (lastPeakHz, 0) << " Hz, <f0 " << juce::String (lastLowDb, 1) << ")" << (wantTopPeaks ? " [" + topPeaks + " ]" : juce::String());
        }
        logMessage (line);
    }

    void runTest() override
    {
        if (juce::SystemStats::getEnvironmentVariable ("ALIAS_STAGES", {}).isEmpty())
            return;
        // PROBE_BRANCH=<iterations>: NodalCircuit's branch-restart fallback budget (0 = off) for A/B runs
        const auto branchEnv = juce::SystemStats::getEnvironmentVariable ("PROBE_BRANCH", {});
        const juce::ScopedValueSetter<int> branchIt (NodalCircuit::branchRestartIterations,
                                                     branchEnv.isNotEmpty() ? branchEnv.getIntValue() : NodalCircuit::branchRestartIterations);
        if (juce::SystemStats::getEnvironmentVariable ("ALIAS_STAGES", {}) == "fails")
        {
            // Where in the cycle does the ENGL preamp netlist fail? 1318 Hz at 0.1 V, max drive, first failures listed
            // with the sine phase and the four preamp plates (the last converged values).
            beginTest ("ENGL preamp failures");
            ENGLPowerballStyleAmplifierProcessor::reducedOrder = true;
            ENGLPowerballStyleAmplifierProcessor e;
            using P = ENGLPowerballStyleAmplifierProcessor::Probe;
            maxDrive (e);
            constexpr double sr = 48000.0, f0 = 900 * sr / 32768.0;
            e.prepare (sr, 256, 1);
            juce::AudioBuffer<float> one (1, 1);
            NodalCircuit::FailureTrace trace;
            const juce::ScopedValueSetter<NodalCircuit::FailureTrace*> tracing (NodalCircuit::failureTrace, &trace, nullptr);
            long long lastFails = 0;
            int shown = 0, firstFail = -1;
            for (int i = 0; i < 2 * (int) sr && shown < 12; ++i)
            {
                const double ph = std::fmod (f0 * i / sr, 1.0);
                one.setSample (0, 0, (float) (0.1 * std::sin (2.0 * juce::MathConstants<double>::pi * f0 * i / sr)));
                const double p5a = e.debugVoltage (P::u5aPlate), p5b = e.debugVoltage (P::u5bPlate),
                             p6a = e.debugVoltage (P::u6aPlate), p6b = e.debugVoltage (P::u6bPlate);
                e.process (one);
                const auto f = e.debugFailedSamples (0);
                if (f != lastFails)
                {
                    if (firstFail < 0)
                        firstFail = i;
                    ++shown;
                    logMessage ("  sample " + juce::String (i) + " phase " + juce::String (ph, 3) + "  prev plates "
                                + juce::String (p5a, 1) + " " + juce::String (p5b, 1) + " " + juce::String (p6a, 1) + " " + juce::String (p6b, 1)
                                + "  -> " + juce::String (e.debugVoltage (P::u5aPlate), 1) + " " + juce::String (e.debugVoltage (P::u5bPlate), 1) + " "
                                + juce::String (e.debugVoltage (P::u6aPlate), 1) + " " + juce::String (e.debugVoltage (P::u6bPlate), 1));
                    juce::String t ("      branch rescues so far " + juce::String (e.debugBranchRescues()) + ", mode " + juce::String (trace.mode) + ", " + juce::String (trace.iterations) + " it, residual "
                                    + juce::String (trace.merit, 4) + " V, last step " + juce::String (trace.lastStep, 4) + " V, worst port "
                                    + juce::String (trace.worstPort) + " (kind " + juce::String (trace.worstKind) + " #" + juce::String (trace.worstDevice) + ")  u0/u:");
                    for (int j = 0; j < trace.nv && j < 16; ++j)
                        t << " " << juce::String (trace.u0[j], 2) << "/" << juce::String (trace.u[j], 2);
                    logMessage (t);
                }
                lastFails = f;
            }
            logMessage ("first failure at sample " + juce::String (firstFail));
            return;
        }
        if (juce::SystemStats::getEnvironmentVariable ("ALIAS_STAGES", {}) == "resp")
        {
            // Small-signal response (1 mV, default knobs) at a few frequencies, for A/B of integration rules: dB re 1 kHz
            beginTest ("small-signal response");
            for (int which = 0; which < 2; ++which)
            {
                juce::String line = which == 0 ? "MarkIIC+" : "5150";
                double ref = 0.0;
                for (double f : { 1000.0, 4000.0, 8000.0, 12000.0, 16000.0 })
                {
                    std::unique_ptr<EffectProcessor> fx;
                    MarkIICPlusStyleAmplifierProcessor::reducedOrder = true;
                    EVH5150StyleAmplifierProcessor::reducedOrder = true;
                    const juce::ScopedValueSetter<double> gt (MarkIICPlusStyleAmplifierProcessor::gainBlockTheta,
                                                              juce::SystemStats::getEnvironmentVariable ("PROBE_GAIN_THETA", "0").getDoubleValue());
                    if (which == 0) fx = std::make_unique<MarkIICPlusStyleAmplifierProcessor>();
                    else fx = std::make_unique<EVH5150StyleAmplifierProcessor>();
                    const double sr = juce::jmax (48000.0, juce::SystemStats::getEnvironmentVariable ("PROBE_SR", "48000").getDoubleValue());
                    fx->prepare (sr, 256, 1);
                    juce::AudioBuffer<float> buf (1, 256);
                    double acc = 0.0; int cnt = 0;
                    for (int base = 0; base < (int) sr; base += 256)
                    {
                        for (int j = 0; j < 256; ++j)
                            buf.setSample (0, j, (float) (0.001 * std::sin (2.0 * juce::MathConstants<double>::pi * f * (base + j) / sr)));
                        fx->process (buf);
                        if (base > (int) sr / 2)
                            for (int j = 0; j < 256; ++j) { acc += juce::square ((double) buf.getSample (0, j)); ++cnt; }
                    }
                    const double db = 10.0 * std::log10 (acc / cnt + 1e-30);
                    if (f == 1000.0) ref = db;
                    line << "  " << juce::String (f / 1000.0, 0) << "k " << juce::String (db - ref, 2);
                }
                logMessage (line);
            }
            return;
        }
        beginTest ("alias by stage");
        // PROBE_THETA: the netlists' default integration rule (blocks that set their own keep it) -- an experiment knob
        const double thetaOverride = juce::SystemStats::getEnvironmentVariable ("PROBE_THETA", "0").getDoubleValue();
        const double savedTheta = NodalCircuit::defaultTheta;
        if (thetaOverride > 0.0)
            NodalCircuit::defaultTheta = thetaOverride;
        const juce::ScopedValueSetter<double> restoreTheta (NodalCircuit::defaultTheta, NodalCircuit::defaultTheta, savedTheta);
        verbose = juce::SystemStats::getEnvironmentVariable ("ALIAS_STAGES", {}).startsWith ("peaks");
        wantTopPeaks = juce::SystemStats::getEnvironmentVariable ("ALIAS_STAGES", {}) == "peaks5";
        const auto only = juce::SystemStats::getEnvironmentVariable ("AMPS", {});

        // PROBE_AMPS / PROBE_BINS (comma lists; bin k = k * 48000 / 32768 Hz) replace the default 0.1, 0.3 V x 330, 1318 Hz
        std::vector<double> amps { 0.1, 0.3 };
        std::vector<int> bins { 225, 900 };
        if (const auto a = juce::SystemStats::getEnvironmentVariable ("PROBE_AMPS", {}); a.isNotEmpty())
        {
            amps.clear();
            for (auto& t : juce::StringArray::fromTokens (a, ",", ""))
                amps.push_back (t.getDoubleValue());
        }
        if (const auto b = juce::SystemStats::getEnvironmentVariable ("PROBE_BINS", {}); b.isNotEmpty())
        {
            bins.clear();
            for (auto& t : juce::StringArray::fromTokens (b, ",", ""))
                bins.push_back (t.getIntValue());
        }
        for (double amp : amps)
            for (int bin : bins)
            {
                if (only.isEmpty() || only.contains ("Mark"))
                {
                    MarkIICPlusStyleAmplifierProcessor::reducedOrder = true;
                    MarkIICPlusStyleAmplifierProcessor::kneeAdaa = juce::SystemStats::getEnvironmentVariable ("KNEE_ADAA", "1") != "0";
                    const juce::ScopedValueSetter<double> gt (MarkIICPlusStyleAmplifierProcessor::gainBlockTheta,
                                                              juce::SystemStats::getEnvironmentVariable ("PROBE_GAIN_THETA", "0").getDoubleValue());
                    MarkIICPlusStyleAmplifierProcessor m;
                    using P = MarkIICPlusStyleAmplifierProcessor::Probe;
                    probe ("MarkIIC+", m, { { "v1a", [&] { return m.debugVoltage (P::v1aPlate); } },
                                            { "v1b", [&] { return m.debugVoltage (P::v1bPlate); } },
                                            { "v2a", [&] { return m.debugVoltage (P::v2aPlate); } },
                                            { "v2b", [&] { return m.debugVoltage (P::v2bPlate); } },
                                            { "v3a", [&] { return m.debugVoltage (P::v3aPlate); } },
                                            { "foll", [&] { return m.debugVoltage (P::followerOut); } },
                                            { "spk", [&] { return m.debugVoltage (P::speaker); } } }, bin, amp);
                    logMessage ("    solver failures " + juce::String (m.getSolveFailureRate() * 100.0, 3) + " %" + ", recoveries " + juce::String (m.debugRecoveries()));
                }
                if (only.isEmpty() || only.contains ("Diezel"))
                {
                    DiezelStyleAmplifierProcessor::reducedOrder = true;
                    DiezelStyleAmplifierProcessor d;
                    using P = DiezelStyleAmplifierProcessor::Probe;
                    std::vector<Tap> taps;
                    for (int s = 1; s <= 4; ++s)
                        taps.push_back ({ "st" + juce::String (s), [&d, s] { return d.debugVoltage (P::chanPlate, s); } });
                    taps.push_back ({ "out", [&] { return d.debugVoltage (P::chanOut, 4); } });
                    taps.push_back ({ "spk", [&] { return d.debugVoltage (P::speaker); } });
                    probe ("Diezel", d, taps, bin, amp);
                    logMessage ("    solver failures " + juce::String (d.getSolveFailureRate() * 100.0, 3) + " %" + ", recoveries " + juce::String (d.debugRecoveries()));
                }
                if (only.isEmpty() || only.contains ("ENGL"))
                {
                    ENGLPowerballStyleAmplifierProcessor::reducedOrder = true;
                    ENGLPowerballStyleAmplifierProcessor e;
                    using P = ENGLPowerballStyleAmplifierProcessor::Probe;
                    probe ("ENGL", e, { { "v5a", [&] { return e.debugVoltage (P::u5aPlate); } },
                                        { "v6a", [&] { return e.debugVoltage (P::u6aPlate); } },
                                        { "v7a", [&] { return e.debugVoltage (P::u7aPlate); } },
                                        { "v7b", [&] { return e.debugVoltage (P::u7bPlate); } },
                                        { "tone", [&] { return e.debugVoltage (P::toneStackOut); } },
                                        { "spk", [&] { return e.debugVoltage (P::speaker); } } }, bin, amp);
                    logMessage ("    solver failures " + juce::String (e.getSolveFailureRate() * 100.0, 3) + " %" + ", recoveries " + juce::String (e.debugRecoveries())
                                + "; failed pre/tone/post " + juce::String (e.debugFailedSamples (0)) + "/" + juce::String (e.debugFailedSamples (1)) + "/" + juce::String (e.debugFailedSamples (2))
                                + ", worst iterations " + juce::String (e.debugWorstIterations (0)) + "/" + juce::String (e.debugWorstIterations (1)) + "/" + juce::String (e.debugWorstIterations (2)));
                }
                if (only.isEmpty() || only.contains ("5150"))
                {
                    EVH5150StyleAmplifierProcessor::reducedOrder = true;
                    EVH5150StyleAmplifierProcessor::kneeAdaa = juce::SystemStats::getEnvironmentVariable ("KNEE_ADAA", "1") != "0";
                    EVH5150StyleAmplifierProcessor v;
                    using P = EVH5150StyleAmplifierProcessor::Probe;
                    probe ("5150", v, { { "v1a", [&] { return v.debugVoltage (P::v1aPlate); } },
                                        { "v1b", [&] { return v.debugVoltage (P::v1bPlate); } },
                                        { "v2a", [&] { return v.debugVoltage (P::v2aPlate); } },
                                        { "v2b", [&] { return v.debugVoltage (P::v2bPlate); } },
                                        { "v5b", [&] { return v.debugVoltage (P::v5bPlate); } },
                                        { "v5a", [&] { return v.debugVoltage (P::v5aPlate); } },
                                        { "tone", [&] { return v.debugVoltage (P::toneStackOut); } },
                                        { "rec", [&] { return v.debugVoltage (P::recoveryPlate); } },
                                        { "spk", [&] { return v.debugVoltage (P::speaker); } } }, bin, amp);
                    logMessage ("    solver failures " + juce::String (v.getSolveFailureRate() * 100.0, 3) + " %");
                }
                if (only.isEmpty() || only.contains ("Bogner"))
                {
                    BognerUberschallStyleAmplifierProcessor::reducedOrder = true;
                    BognerUberschallStyleAmplifierProcessor b;
                    using P = BognerUberschallStyleAmplifierProcessor::Probe;
                    probe ("Bogner", b, { { "v1a", [&] { return b.debugVoltage (P::v1aPlate); } },
                                          { "v1b", [&] { return b.debugVoltage (P::v1bPlate); } },
                                          { "v2b", [&] { return b.debugVoltage (P::v2bPlate); } },
                                          { "v3a", [&] { return b.debugVoltage (P::v3aPlate); } },
                                          { "foll", [&] { return b.debugVoltage (P::followerOut); } },
                                          { "spk", [&] { return b.debugVoltage (P::speaker); } } }, bin, amp);
                    logMessage ("    solver failures " + juce::String (b.getSolveFailureRate() * 100.0, 3) + " %, recoveries " + juce::String (b.debugRecoveries())
                                + "; failed pre " + juce::String (b.debugFailedSamples()) + ", worst iterations " + juce::String (b.debugWorstIterations()));
                }
            }
    }
};

static AliasStageProbe aliasStageProbe;

} // namespace openguitarmultifx

namespace openguitarmultifx
{
// Test-binary-only A/B switch for the whole suite: OGMFX_BRANCH_RESTART=0 runs every netlist with the E02.2 branch restart
// off (NodalCircuit::restartOnConductingBranch), i.e. exactly the solver as it was before it.
static const bool branchRestartEnvApplied = []
{
    if (juce::SystemStats::getEnvironmentVariable ("OGMFX_BRANCH_RESTART", {}) == "0")
        NodalCircuit::branchRestartIterations = 0;
    return true;
}();
} // namespace openguitarmultifx
