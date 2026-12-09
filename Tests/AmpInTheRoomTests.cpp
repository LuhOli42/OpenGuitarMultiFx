#include "Effects/AmpInTheRoomProcessor.h"

#include <juce_core/juce_core.h>
#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace openguitarmultifx
{

class AmpInTheRoomTests : public juce::UnitTest
{
public:
    AmpInTheRoomTests() : juce::UnitTest ("AmpInTheRoom", "Effects") {}

    static juce::AudioParameterFloat* paramById (EffectProcessor& fx, const juce::String& id)
    {
        if (fx.getParameters() == nullptr)
            return nullptr;

        for (auto* prm : fx.getParameters()->getParameters (true))
            if (auto* f = dynamic_cast<juce::AudioParameterFloat*> (prm))
                if (f->paramID == id)
                    return f;
        return nullptr;
    }

    static std::vector<float> pluckedNotes (double seconds, double sr)
    {
        const double twoPi = 2.0 * juce::MathConstants<double>::pi;
        std::vector<float> x ((size_t) (seconds * sr), 0.0f);
        const double notes[] = { 82.41, 110.0, 146.83, 196.0, 164.81, 123.47 };
        for (size_t n = 0; n < x.size(); ++n)
        {
            const double t = (double) n / sr;
            const int index = (int) (t / 0.6);
            const double local = t - 0.6 * index;
            const double f0 = notes[index % 6];
            double v = 0.0;
            for (int k = 1; k <= 6; ++k)
                v += std::sin (twoPi * f0 * k * local) / (double) k;
            x[n] = (float) (0.2 * v * std::exp (-local / 0.35));
        }
        return x;
    }

    void runTest() override
    {
        beginTest ("Mix 0 is a bit-identical passthrough");
        {
            AmpInTheRoomProcessor fx;
            auto* mix = paramById (fx, "air_mix");
            expect (mix != nullptr);
            *mix = 0.0f;
            fx.prepare (48000.0, 512, 2);

            juce::Random rng (1234);
            juce::AudioBuffer<float> input (2, 512);
            juce::AudioBuffer<float> expected (2, 512);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 512; ++i)
                {
                    const float v = rng.nextFloat() * 2.0f - 1.0f;
                    input.setSample (ch, i, v);
                    expected.setSample (ch, i, v);
                }

            fx.process (input);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 512; ++i)
                    expectEquals (input.getSample (ch, i), expected.getSample (ch, i));

            AmpInTheRoomProcessor monoFx;
            auto* monoMix = paramById (monoFx, "air_mix");
            expect (monoMix != nullptr);
            *monoMix = 0.0f;
            monoFx.prepare (48000.0, 512, 1);
            juce::AudioBuffer<float> monoIn (1, 512);
            juce::AudioBuffer<float> monoExpected (1, 512);
            for (int i = 0; i < 512; ++i)
            {
                const float v = rng.nextFloat() * 2.0f - 1.0f;
                monoIn.setSample (0, i, v);
                monoExpected.setSample (0, i, v);
            }
            monoFx.process (monoIn);
            for (int i = 0; i < 512; ++i)
                expectEquals (monoIn.getSample (0, i), monoExpected.getSample (0, i));
        }

        beginTest ("silence in stays exactly silent");
        {
            AmpInTheRoomProcessor fx;
            fx.prepare (48000.0, 512, 2);
            juce::AudioBuffer<float> silence (2, 512);
            silence.clear();
            fx.process (silence);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 512; ++i)
                    expectEquals (silence.getSample (ch, i), 0.0f);
        }

        beginTest ("impulse response energy is below -60 dB after 150 ms");
        {
            AmpInTheRoomProcessor fx;
            auto* mix = paramById (fx, "air_mix");
            expect (mix != nullptr);
            *mix = 1.0f;
            fx.prepare (48000.0, 256, 2);

            juce::AudioBuffer<float> block (2, 256);
            block.clear();
            block.setSample (0, 0, 1.0f);
            block.setSample (1, 0, 1.0f);
            fx.process (block);

            constexpr int sr = 48000;
            constexpr int measureFrom = (int) (0.150 * sr);
            constexpr int totalSamples = (int) (0.6 * sr);
            double tailEnergy = 0.0;

            juce::AudioBuffer<float> silence (2, 256);
            for (int base = 256; base < totalSamples; base += 256)
            {
                silence.clear();
                fx.process (silence);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < 256; ++i)
                    {
                        const int globalIndex = base + i;
                        if (globalIndex >= measureFrom)
                        {
                            const float s = silence.getSample (ch, i);
                            tailEnergy += (double) s * s;
                        }
                    }
            }

            expectLessThan (tailEnergy, 1.0e-6); // -60 dB relative to the unit impulse
        }

        beginTest ("Mix 100 is as loud as the dry guitar DI (MixLaw convention)");
        {
            constexpr double sr = 48000.0;
            AmpInTheRoomProcessor fx;
            auto* mix = paramById (fx, "air_mix");
            expect (mix != nullptr);
            *mix = 1.0f;
            fx.prepare (sr, 512, 2);

            const auto in = pluckedNotes (40.0, sr);
            juce::AudioBuffer<float> buf (2, 512);
            double eIn = 0.0, eOut = 0.0;
            const size_t measureFrom = in.size() / 2;
            for (size_t base = 0; base + 512 <= in.size(); base += 512)
            {
                for (int i = 0; i < 512; ++i)
                {
                    const float v = in[base + (size_t) i];
                    buf.setSample (0, i, v);
                    buf.setSample (1, i, v);
                }
                fx.process (buf);
                if (base >= measureFrom)
                    for (int i = 0; i < 512; ++i)
                    {
                        const float v = in[base + (size_t) i];
                        eIn += (double) v * v;
                        eOut += (double) buf.getSample (0, i) * buf.getSample (0, i);
                    }
            }
            const double gainDb = 10.0 * std::log10 (juce::jmax (1.0e-20, eOut) / juce::jmax (1.0e-20, eIn));
            logMessage ("Amp in the Room Mix 100 vs dry: " + juce::String (gainDb, 2) + " dB");
            expectWithinAbsoluteError (gainDb, 0.0, 1.0);
        }

        beginTest ("L+R mono sum has no deep comb notches in 100 Hz..5 kHz at default settings");
        {
            constexpr double sr = 48000.0;
            constexpr int N = 8192; // 170 ms -- the IR is long gone by then
            AmpInTheRoomProcessor fx;
            fx.prepare (sr, 256, 2);

            std::vector<float> mid ((size_t) N, 0.0f);
            juce::AudioBuffer<float> block (2, 256);
            block.clear();
            block.setSample (0, 0, 1.0f);
            block.setSample (1, 0, 1.0f);
            fx.process (block);
            for (int i = 0; i < 256; ++i)
                mid[(size_t) i] = 0.5f * (block.getSample (0, i) + block.getSample (1, i));

            juce::AudioBuffer<float> silence (2, 256);
            int copied = 256;
            while (copied < N)
            {
                silence.clear();
                fx.process (silence);
                const int toCopy = juce::jmin (256, N - copied);
                for (int i = 0; i < toCopy; ++i)
                    mid[(size_t) (copied + i)] = 0.5f * (silence.getSample (0, i) + silence.getSample (1, i));
                copied += toCopy;
            }

            std::vector<float> spectrum (2 * N, 0.0f);
            for (int i = 0; i < N; ++i)
                spectrum[(size_t) i] = mid[(size_t) i];

            juce::dsp::FFT fft (13); // 2^13 == 8192
            fft.performRealOnlyForwardTransform (spectrum.data(), true);

            const int binLow = juce::jmax (1, (int) (100.0 * N / sr));
            const int binHigh = juce::jmin (N / 2 - 1, (int) (5000.0 * N / sr));
            std::vector<double> magnitudes;
            magnitudes.reserve ((size_t) (binHigh - binLow + 1));
            double minMag = 1.0e30;
            for (int k = binLow; k <= binHigh; ++k)
            {
                const double re = spectrum[(size_t) (2 * k)];
                const double im = spectrum[(size_t) (2 * k + 1)];
                const double mag = std::sqrt (re * re + im * im);
                minMag = juce::jmin (minMag, mag);
                magnitudes.push_back (mag);
            }
            std::sort (magnitudes.begin(), magnitudes.end());
            const double medianMag = magnitudes[magnitudes.size() / 2];
            // A comb notch is a dip below the surrounding response; compare the
            // deepest point to the band median rather than to the tallest peak,
            // so an allpass's narrow boost is not mistaken for a deep notch.
            const double notchDepthDb = 20.0 * std::log10 (juce::jmax (minMag, 1.0e-30) / juce::jmax (medianMag, 1.0e-30));
            logMessage ("Amp in the Room mono-sum notch depth 100 Hz..5 kHz: " + juce::String (notchDepthDb, 2) + " dB");
            expectGreaterThan (notchDepthDb, -6.0);
        }

        beginTest ("dry + wet at the default Mix does not comb against the dry (direct tap aligned with the dry)");
        {
            // The dry input IS the direct sound. If the wet's direct tap were delayed (absolute path delay) or
            // phase-smeared by the diffusers, Mix would sum two copies of the guitar a few ms apart: a comb with
            // notches every ~220 Hz. Only the reflections may ripple the response (the floor bounce is the deepest, ~-4.5 dB at the defaults).
            constexpr double sr = 48000.0;
            constexpr int N = 8192;
            AmpInTheRoomProcessor fx;
            fx.prepare (sr, 256, 2);

            std::vector<float> left ((size_t) N, 0.0f);
            juce::AudioBuffer<float> block (2, 256);
            int done = 0;
            while (done < N)
            {
                block.clear();
                if (done == 0)
                {
                    block.setSample (0, 0, 1.0f);
                    block.setSample (1, 0, 1.0f);
                }
                fx.process (block);
                const int toCopy = juce::jmin (256, N - done);
                for (int i = 0; i < toCopy; ++i)
                    left[(size_t) (done + i)] = block.getSample (0, i);
                done += toCopy;
            }

            std::vector<float> spectrum (2 * N, 0.0f);
            std::copy (left.begin(), left.end(), spectrum.begin());
            juce::dsp::FFT fft (13);
            fft.performRealOnlyForwardTransform (spectrum.data(), true);

            const int binLow = juce::jmax (1, (int) (100.0 * N / sr));
            const int binHigh = juce::jmin (N / 2 - 1, (int) (5000.0 * N / sr));
            std::vector<double> magnitudes;
            double minMag = 1.0e30;
            for (int k = binLow; k <= binHigh; ++k)
            {
                const double re = spectrum[(size_t) (2 * k)];
                const double im = spectrum[(size_t) (2 * k + 1)];
                const double mag = std::sqrt (re * re + im * im);
                minMag = juce::jmin (minMag, mag);
                magnitudes.push_back (mag);
            }
            std::sort (magnitudes.begin(), magnitudes.end());
            const double medianMag = magnitudes[magnitudes.size() / 2];
            const double notchDb = 20.0 * std::log10 (juce::jmax (minMag, 1.0e-30) / juce::jmax (medianMag, 1.0e-30));
            logMessage ("Amp in the Room dry+wet (default Mix) deepest dip vs median 100 Hz..5 kHz: "
                        + juce::String (notchDb, 2) + " dB");
            expectGreaterThan (notchDb, -6.0); // what remains is the physical floor/wall comb of a real room

            // The direct tap carries no delay at all.
            expectWithinAbsoluteError (fx.getTapDelayTimesMs()[0], 0.0f, 1.0e-6f);
        }

        beginTest ("reflection times in ms are independent of sample rate");
        {
            std::array<float, AmpInTheRoomProcessor::numTaps> reference {};
            bool haveReference = false;
            for (const double sr : { 44100.0, 48000.0, 96000.0 })
            {
                AmpInTheRoomProcessor fx;
                fx.prepare (sr, 256, 2);
                const auto times = fx.getTapDelayTimesMs();
                if (! haveReference)
                {
                    reference = times;
                    haveReference = true;
                }
                else
                {
                    for (int t = 0; t < AmpInTheRoomProcessor::numTaps; ++t)
                        expectWithinAbsoluteError (times[(size_t) t], reference[(size_t) t], 0.0005f);
                }
            }
        }

        beginTest ("parameter sweeps never produce NaN/inf or a click");
        {
            constexpr double sr = 48000.0;
            constexpr double twoPi = 2.0 * juce::MathConstants<double>::pi;
            AmpInTheRoomProcessor fx;
            fx.prepare (sr, 256, 2);

            auto* room = paramById (fx, "air_room");
            auto* distance = paramById (fx, "air_distance");
            auto* mix = paramById (fx, "air_mix");
            auto* width = paramById (fx, "air_width");
            expect (room != nullptr && distance != nullptr && mix != nullptr && width != nullptr);

            juce::AudioBuffer<float> buffer (2, 256);
            float previousLastL = 0.0f, previousLastR = 0.0f;
            bool havePrevious = false;
            double maxJump = 0.0;

            for (int block = 0; block < 240; ++block)
            {
                *room = (float) (block % 3) * 0.5f;
                *distance = 0.5f + (float) (block % 5) * 0.875f;
                *mix = (float) (block % 4) / 3.0f;
                *width = (float) (block % 2);

                for (int i = 0; i < 256; ++i)
                {
                    const double t = (double) (block * 256 + i) / sr;
                    const float v = (float) (0.15 * std::sin (twoPi * 220.0 * t));
                    buffer.setSample (0, i, v);
                    buffer.setSample (1, i, v);
                }

                fx.process (buffer);

                for (int ch = 0; ch < 2; ++ch)
                {
                    const float* data = buffer.getReadPointer (ch);
                    for (int i = 0; i < 256; ++i)
                        expect (std::isfinite (data[i]));

                    for (int i = 1; i < 256; ++i)
                        maxJump = juce::jmax (maxJump, (double) std::abs (data[i] - data[i - 1]));

                    if (havePrevious)
                    {
                        const float boundaryJump = (ch == 0 ? data[0] - previousLastL : data[0] - previousLastR);
                        maxJump = juce::jmax (maxJump, (double) std::abs (boundaryJump));
                    }
                }
                previousLastL = buffer.getSample (0, 255);
                previousLastR = buffer.getSample (1, 255);
                havePrevious = true;
            }

            logMessage ("Amp in the Room max sample-to-sample jump during sweeps: " + juce::String (maxJump, 5));
            expectLessThan (maxJump, 0.1);
        }

        beginTest ("state save/load round trip");
        {
            AmpInTheRoomProcessor fx;
            auto* room = paramById (fx, "air_room");
            auto* distance = paramById (fx, "air_distance");
            auto* mix = paramById (fx, "air_mix");
            auto* width = paramById (fx, "air_width");
            expect (room != nullptr && distance != nullptr && mix != nullptr && width != nullptr);

            *room = 0.2f;
            *distance = 2.75f;
            *mix = 0.61f;
            *width = 0.25f;

            const auto state = fx.getState();
            AmpInTheRoomProcessor restored;
            restored.setState (*state);

            expectWithinAbsoluteError (paramById (restored, "air_room")->get(), 0.2f, 0.0001f);
            expectWithinAbsoluteError (paramById (restored, "air_distance")->get(), 2.75f, 0.0001f);
            expectWithinAbsoluteError (paramById (restored, "air_mix")->get(), 0.61f, 0.0001f);
            expectWithinAbsoluteError (paramById (restored, "air_width")->get(), 0.25f, 0.0001f);
        }
    }
};

static AmpInTheRoomTests ampInTheRoomTests;

} // namespace openguitarmultifx
