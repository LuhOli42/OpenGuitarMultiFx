#include "Effects/TrainwreckExpressStyleAmplifierProcessor.h"

#include <juce_core/juce_core.h>

#include <cmath>

namespace openguitarmultifx
{

/** The Trainwreck Express-style amplifier (docs/circuits/TrainwreckExpress.md). */
class TrainwreckExpressStyleAmplifierProcessorTests : public juce::UnitTest
{
public:
    TrainwreckExpressStyleAmplifierProcessorTests() : juce::UnitTest ("TrainwreckExpressStyleAmplifier", "Effects") {}

    using Amp = TrainwreckExpressStyleAmplifierProcessor;
    using P = Amp::Probe;
    static constexpr double sr = 48000.0;
    static constexpr const char* px = "twx_";

    static void setParam (Amp& amp, const juce::String& id, float v)
    {
        for (auto* p : amp.getParameters()->getParameters (true))
            if (auto* f = dynamic_cast<juce::AudioParameterFloat*> (p))
                if (f->paramID == id)
                    *f = v;
    }

    static bool hasParam (Amp& amp, const juce::String& id)
    {
        for (auto* p : amp.getParameters()->getParameters (true))
            if (auto* f = dynamic_cast<juce::AudioParameterFloat*> (p))
                if (f->paramID == id)
                    return true;
        return false;
    }

    /** RMS of the output over the last second of a 1.5 s sine burst (mono). */
    static double sineRms (Amp& amp, double hz, double amplitude)
    {
        amp.prepare (sr, 256, 1);
        juce::AudioBuffer<float> buf (1, 256);
        const int blocks = (int) (1.5 * sr) / 256, skip = (int) (0.5 * sr) / 256;
        double sumSq = 0.0;
        long long n = 0, t = 0;
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < 256; ++i, ++t)
                buf.setSample (0, i, (float) (amplitude * std::sin (2.0 * juce::MathConstants<double>::pi * hz * (double) t / sr)));
            amp.process (buf);
            if (b >= skip)
                for (int i = 0; i < 256; ++i, ++n)
                    sumSq += (double) buf.getSample (0, i) * buf.getSample (0, i);
        }
        return std::sqrt (sumSq / (double) juce::jmax (1LL, n));
    }

    void runTest() override
    {
        Amp::reducedOrder = false;

        if (juce::SystemStats::getEnvironmentVariable ("TWX_POWERCAL", {}).isNotEmpty())
        {
            // Calibration sweep for the reduced-order power stage (same methodology as Bassman's
            // BM_POWERCAL): drive the full reference model with a slow settled sine at a range of
            // levels and print (power-input peak, speaker peak/rms, plate rail) per level.
            beginTest ("power-stage calibration sweep (dev only)");
            Amp::reducedOrder = juce::SystemStats::getEnvironmentVariable ("TWX_POWERCAL_RED", {}).isNotEmpty();
            Amp amp;
            setParam (amp, juce::String (px) + "volume", 0.8f);
            setParam (amp, juce::String (px) + "power", 1.0f);
            amp.prepare (sr, 128, 2);
            const double twoPi = 2.0 * juce::MathConstants<double>::pi;
            for (double level : { 1.0e-4, 2.0e-4, 4.0e-4, 7.0e-4, 1.0e-3, 1.5e-3, 2.0e-3, 3.0e-3,
                                  4.0e-3, 5.5e-3, 7.0e-3, 9.0e-3, 0.012, 0.016, 0.02, 0.03,
                                  0.05, 0.08, 0.12, 0.18, 0.28, 0.4 })
            {
                const long long total = (long long) (1.5 * sr);
                const long long measureFrom = total - (long long) (0.1 * sr);
                double drivePeak = 0.0, outPeak = 0.0, outSumSq = 0.0, gridSum = 0.0, gridMin = 0.0, gridMax = -1.0e9, outAbs = 0.0, iaSum = 0.0, ibSum = 0.0;
                long long n2 = 0;
                juce::AudioBuffer<float> one (2, 1);
                for (long long n = 0; n < total; ++n)
                {
                    const float v = (float) (level * std::sin (twoPi * 100.0 * (double) n / sr));
                    one.setSample (0, 0, v);
                    one.setSample (1, 0, v);
                    amp.process (one);
                    if (n >= measureFrom)
                    {
                        drivePeak = juce::jmax (drivePeak, std::abs (amp.debugVoltage (P::powerInput)));
                        const double y = amp.debugVoltage (P::speaker);
                        outPeak = juce::jmax (outPeak, std::abs (y));
                        outSumSq += y * y;
                        outAbs += std::abs (y);
                        iaSum += amp.supplyCurrentPlates();
                        ibSum += amp.supplyCurrentScreens();
                        const double vg = amp.debugVoltage (P::powerGridA);
                        gridSum += vg;
                        gridMin = juce::jmin (gridMin, vg);
                        gridMax = juce::jmax (gridMax, vg);
                        ++n2;
                    }
                }
                logMessage ("powercal drive_pk=" + juce::String (drivePeak, 6) + " out_pk=" + juce::String (outPeak, 4)
                            + " out_rms=" + juce::String (std::sqrt (outSumSq / (double) juce::jmax (1LL, n2)), 4)
                            + " rail=" + juce::String (amp.railPlates(), 2)
                            + " grid_mean=" + juce::String (gridSum / (double) juce::jmax (1LL, n2), 2)
                            + " grid_max=" + juce::String (gridMax, 2)
                            + " ipA=" + juce::String (amp.plateCurrentA() * 1000.0, 1)
                            + " out_mabs=" + juce::String (outAbs / (double) juce::jmax (1LL, n2), 4)
                            + " Ia=" + juce::String (iaSum / (double) juce::jmax (1LL, n2) * 1000.0, 2)
                            + " Ib=" + juce::String (ibSum / (double) juce::jmax (1LL, n2) * 1000.0, 2)
                            + " scr=" + juce::String (amp.railScreens(), 1) + " pi=" + juce::String (amp.railPi(), 1)
                            + " pre=" + juce::String (amp.railPre(), 1)
                            + " fails=" + juce::String (amp.getSolveFailureRate(), 6));
            }
            Amp::reducedOrder = false;
        }

        if (juce::SystemStats::getEnvironmentVariable ("TWX_FREQRESP", {}).isNotEmpty())
        {
            // Small-signal speaker-volt response, full netlist vs reducedOrder, across Presence (fitting the reduced
            // path's feedback-loop presence shelf). Logs only.
            beginTest ("presence frequency response (dev only)");
            const double twoPi = 2.0 * juce::MathConstants<double>::pi;
            for (float pres : { 0.0f, 0.5f, 1.0f })
                for (double hz : { 60.0, 120.0, 250.0, 500.0, 1000.0, 2000.0, 3000.0, 4500.0, 6000.0, 8000.0 })
                {
                    double g[2] = {};
                    for (int red = 0; red < 2; ++red)
                    {
                        Amp::reducedOrder = red == 1;
                        Amp amp;
                        setParam (amp, juce::String (px) + "volume", 0.8f);
                        setParam (amp, juce::String (px) + "presence", pres);
                        amp.prepare (sr, 128, 1);
                        juce::AudioBuffer<float> one (1, 1);
                        const long long total = (long long) (0.6 * sr), from = (long long) (0.4 * sr);
                        double sumSq = 0.0;
                        for (long long n = 0; n < total; ++n)
                        {
                            one.setSample (0, 0, (float) (0.002 * std::sin (twoPi * hz * (double) n / sr)));
                            amp.process (one);
                            if (n >= from)
                                sumSq += juce::square (amp.debugVoltage (P::speaker));
                        }
                        g[red] = 10.0 * std::log10 (sumSq / (double) (total - from) + 1.0e-30);
                    }
                    Amp::reducedOrder = false;
                    logMessage ("freqresp pres=" + juce::String (pres, 1) + " hz=" + juce::String (hz, 0)
                                + " full=" + juce::String (g[0], 2) + " red=" + juce::String (g[1], 2));
                }
        }

        beginTest ("the model converges to a sane DC operating point");
        {
            Amp amp;
            amp.prepare (sr, 128, 2);
            expect (amp.dcConverged());
            logMessage ("rails: plates " + juce::String (amp.railPlates(), 1) + ", screens " + juce::String (amp.railScreens(), 1)
                        + ", PI " + juce::String (amp.railPhaseInverter(), 1) + ", preamp " + juce::String (amp.railPreamp(), 1));
            logMessage ("V1B " + juce::String (amp.debugVoltage (P::stage1Plate), 1) + " / " + juce::String (amp.debugVoltage (P::stage1Cathode), 2)
                        + ", V1A " + juce::String (amp.debugVoltage (P::stage2Plate), 1) + " / " + juce::String (amp.debugVoltage (P::stage2Cathode), 2)
                        + ", V2A " + juce::String (amp.debugVoltage (P::stage3Plate), 1) + " / " + juce::String (amp.debugVoltage (P::stage3Cathode), 2)
                        + ", PI " + juce::String (amp.debugVoltage (P::piPlateA), 1) + " / " + juce::String (amp.debugVoltage (P::piPlateB), 1)
                        + " k " + juce::String (amp.debugVoltage (P::piCathode), 1)
                        + ", EL34 plates " + juce::String (amp.debugVoltage (P::powerPlateA), 1)
                        + ", grid " + juce::String (amp.debugVoltage (P::powerGridA), 1)
                        + ", Ip " + juce::String (amp.plateCurrentA() * 1000.0, 1) + " / " + juce::String (amp.plateCurrentB() * 1000.0, 1) + " mA");
            // the Express drawings: 395 V plates, 380 V screens, ~295 V PI, 267-282 V preamp; builders read ~175-203 / ~257 / ~223-232 V plates
            expect (amp.railPlates() > 370.0 && amp.railPlates() < 420.0);
            expect (amp.railScreens() > 350.0 && amp.railScreens() < 400.0);
            expect (amp.railPhaseInverter() > 260.0 && amp.railPhaseInverter() < 320.0);
            expect (amp.debugVoltage (P::stage1Plate) > 140.0 && amp.debugVoltage (P::stage1Plate) < 230.0, "V1B plate");
            expect (amp.debugVoltage (P::stage1Cathode) > 0.8 && amp.debugVoltage (P::stage1Cathode) < 2.2, "V1B cathode");
            expect (amp.debugVoltage (P::stage2Cathode) > 1.0 && amp.debugVoltage (P::stage2Cathode) < 3.0, "V1A cathode");
            expect (amp.debugVoltage (P::stage3Plate) > 220.0 && amp.debugVoltage (P::stage3Plate) < 285.0, "V2A plate");
            expect (amp.debugVoltage (P::stage3Cathode) > 1.5 && amp.debugVoltage (P::stage3Cathode) < 4.5, "V2A cathode");
            expect (amp.debugVoltage (P::piPlateA) > 150.0 && amp.debugVoltage (P::piPlateA) < 260.0, "PI plate");
            expect (amp.debugVoltage (P::powerGridA) < -30.0 && amp.debugVoltage (P::powerGridA) > -50.0, "fixed-bias EL34 grid");
            expect (amp.plateCurrentA() > 0.015 && amp.plateCurrentA() < 0.065, "EL34 idle current");
            expect (std::abs (amp.plateCurrentA() - amp.plateCurrentB()) < 0.002, "matched pair at idle");
        }

        beginTest ("silence stays silent: no self-oscillation (the NFB loop and the power stage must be stable)");
        {
            Amp amp;
            amp.prepare (sr, 512, 1);
            juce::AudioBuffer<float> buf (1, 512);
            double sum = 0.0, sumSq = 0.0;
            long long n = 0;
            const int warm = (int) (1.5 * sr) / 512, meas = (int) (1.5 * sr) / 512;
            for (int b = 0; b < warm + meas; ++b)
            {
                buf.clear();
                amp.process (buf);
                if (b >= warm)
                    for (int i = 0; i < 512; ++i, ++n)
                    {
                        sum += buf.getSample (0, i);
                        sumSq += (double) buf.getSample (0, i) * buf.getSample (0, i);
                    }
            }
            const double mean = sum / (double) n;
            const double acRms = std::sqrt (juce::jmax (0.0, sumSq / (double) n - mean * mean));
            logMessage ("silence AC RMS " + juce::String (acRms, 8));
            expectLessThan (acRms, 0.01);
            expectEquals (amp.getSolveFailureRate(), 0.0);
        }

        beginTest ("a hot guitar-level signal stays finite, bounded and solved");
        {
            Amp amp;
            setParam (amp, juce::String (px) + "volume", 1.0f);
            const double rms = sineRms (amp, 196.0, 0.5);
            logMessage ("full volume, 0.5 V 196 Hz: out RMS " + juce::String (rms, 4) + ", failure rate "
                        + juce::String (amp.getSolveFailureRate(), 6) + ", recoveries " + juce::String (amp.debugRecoveries()));
            expect (std::isfinite (rms) && rms > 0.05 && rms < 1.5);
            expectLessThan (amp.getSolveFailureRate(), 0.001);
        }

        beginTest ("parameters exist and reach the circuit");
        {
            Amp probe;
            for (auto* id : { "volume", "treble", "middle", "bass", "presence", "power", "bias", "tube_feel", "speaker", "output" })
                expect (hasParam (probe, juce::String (px) + id), juce::String (id));

            // small signals at a low Volume so the cascaded stages stay out of clipping and the controls' linear effect shows
            auto level = [] (const char* id, float v, double hz, double amplitude)
            {
                Amp amp;
                setParam (amp, juce::String (px) + "volume", 0.25f);
                setParam (amp, juce::String (px) + id, v);
                return sineRms (amp, hz, amplitude);
            };
            const double volLo = level ("volume", 0.1f, 440.0, 0.001), volHi = level ("volume", 0.5f, 440.0, 0.001);
            logMessage ("volume 0.1 / 0.5: " + juce::String (volLo, 5) + " / " + juce::String (volHi, 5));
            expectGreaterThan (volHi, volLo * 1.5);

            const double trLo = level ("treble", 0.0f, 3000.0, 0.002), trHi = level ("treble", 1.0f, 3000.0, 0.002);
            logMessage ("treble 0 / 1 at 3 kHz: " + juce::String (trLo, 5) + " / " + juce::String (trHi, 5));
            expectGreaterThan (trHi, trLo * 1.3);

            const double bLo = level ("bass", 0.0f, 100.0, 0.002), bHi = level ("bass", 1.0f, 100.0, 0.002);
            logMessage ("bass 0 / 1 at 100 Hz: " + juce::String (bLo, 5) + " / " + juce::String (bHi, 5));
            expectGreaterThan (bHi, bLo * 1.3);

            const double pLo = level ("presence", 0.0f, 6000.0, 0.002), pHi = level ("presence", 1.0f, 6000.0, 0.002);
            logMessage ("presence 0 / 1 at 6 kHz: " + juce::String (pLo, 5) + " / " + juce::String (pHi, 5));
            expectGreaterThan (pHi, pLo * 1.2);

            Amp speakerAmp;
            setParam (speakerAmp, juce::String (px) + "volume", 0.25f);
            const double at16Ohm = sineRms (speakerAmp, 85.0, 0.002);
            setParam (speakerAmp, juce::String (px) + "speaker", 0.0f);
            const double at4Ohm = sineRms (speakerAmp, 85.0, 0.002);
            logMessage ("speaker 16 / 4 ohm at 85 Hz: " + juce::String (at16Ohm, 5) + " / " + juce::String (at4Ohm, 5));
            expect (std::abs (at4Ohm - at16Ohm) > juce::jmax (at4Ohm, at16Ohm) * 0.01,
                    "changing the speaker selector changes the output");

            Amp hot, cold;
            setParam (hot, juce::String (px) + "bias", 1.0f);
            setParam (cold, juce::String (px) + "bias", 0.0f);
            hot.prepare (sr, 128, 1);
            cold.prepare (sr, 128, 1);
            expectGreaterThan (hot.plateCurrentA(), cold.plateCurrentA() * 1.3);
        }
    }
};

static TrainwreckExpressStyleAmplifierProcessorTests trainwreckExpressStyleAmplifierProcessorTests;

} // namespace openguitarmultifx
