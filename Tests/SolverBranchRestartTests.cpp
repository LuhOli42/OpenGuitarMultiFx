// E02.2: NodalCircuit::restartOnConductingBranch(). At max drive and a high note the ENGL / Bogner preamp netlists carry a
// triode from cut-off to grid conduction within one 48 kHz sample; before the branch restart 3-6 % of those samples failed
// (bursts of four -> recover() -> a periodic step). This locks the fix in: no failures, no recoveries, finite output, and the
// restart actually being what rescued them (it is off under branchRestartIterations = 0, where the failures come back).

#include "../Source/Effects/ENGLPowerballStyleAmplifierProcessor.h"
#include "../Source/Effects/BognerUberschallStyleAmplifierProcessor.h"

#include <juce_core/juce_core.h>

namespace openguitarmultifx
{

class SolverBranchRestartTests : public juce::UnitTest
{
public:
    SolverBranchRestartTests() : juce::UnitTest ("SolverBranchRestart", "Circuit") {}

    template <typename Amp>
    void drive (Amp& amp, double volts, bool& finite)
    {
        const auto pages = amp.getParameterPages(); // keep the temporary alive across the loop
        for (auto* p : pages[0])
        {
            const auto name = p->getName (64).toLowerCase();
            if (p->getNormalisableRange().interval < 1.0f
                && (name.contains ("gain") || name.contains ("volume") || name.contains ("drive") || name.contains ("master")))
                *p = p->getNormalisableRange().end;
        }
        constexpr double sr = 48000.0, f0 = 900.0 * sr / 32768.0; // 1318 Hz, the note that broke them
        amp.prepare (sr, 128, 1);
        juce::AudioBuffer<float> buf (1, 128);
        finite = true;
        for (int base = 0; base < (int) (0.75 * sr); base += 128)
        {
            for (int i = 0; i < 128; ++i)
                buf.setSample (0, i, (float) (volts * std::sin (2.0 * juce::MathConstants<double>::pi * f0 * (base + i) / sr)));
            amp.process (buf);
            for (int i = 0; i < 128; ++i)
                finite = finite && std::isfinite (buf.getSample (0, i));
        }
    }

    void runTest() override
    {
        beginTest ("ENGL Powerball, max drive, 1318 Hz: no failed preamp solves, no recoveries");
        {
            ENGLPowerballStyleAmplifierProcessor::reducedOrder = true;
            ENGLPowerballStyleAmplifierProcessor amp;
            bool finite = false;
            drive (amp, 0.3, finite);
            logMessage ("failure rate " + juce::String (amp.getSolveFailureRate() * 100.0, 3) + " %, recoveries "
                        + juce::String (amp.debugRecoveries()) + ", branch rescues " + juce::String (amp.debugBranchRescues()));
            expect (finite);
            expectEquals (amp.debugRecoveries(), 0);
            expectLessThan (amp.getSolveFailureRate(), 1.0e-4); // was 5.7 %
            expectGreaterThan ((int) amp.debugBranchRescues(), 0, "the branch restart is what rescues these samples");
        }

        beginTest ("Bogner Uberschall, max drive, 1318 Hz: no failed preamp solves, no recoveries");
        {
            BognerUberschallStyleAmplifierProcessor::reducedOrder = true;
            BognerUberschallStyleAmplifierProcessor amp;
            bool finite = false;
            drive (amp, 0.3, finite);
            logMessage ("failure rate " + juce::String (amp.getSolveFailureRate() * 100.0, 3) + " %, recoveries "
                        + juce::String (amp.debugRecoveries()));
            expect (finite);
            expectEquals (amp.debugRecoveries(), 0);
            expectLessThan (amp.getSolveFailureRate(), 1.0e-4); // was 5.2 %
        }

        beginTest ("with the restart off the failures come back (the test above is not vacuous)");
        {
            const juce::ScopedValueSetter<int> off (NodalCircuit::branchRestartIterations, 0);
            ENGLPowerballStyleAmplifierProcessor::reducedOrder = true;
            ENGLPowerballStyleAmplifierProcessor amp;
            bool finite = false;
            drive (amp, 0.3, finite);
            logMessage ("restart off: failure rate " + juce::String (amp.getSolveFailureRate() * 100.0, 3) + " %");
            expectGreaterThan (amp.getSolveFailureRate(), 0.01);
        }
    }
};

static SolverBranchRestartTests solverBranchRestartTests;

} // namespace openguitarmultifx
