// Bench for the full two-junction BJT port's Newton budget (pipeline::BjtPortBudget): the HM-2 and Tone Bender pilots
// compared against their full netlists, with the budget from the environment. BJT_BENCH=1 to run; BJT_STEPS (cap),
// BJT_TOL (early-exit step, volts; 0 = fixed count), BJT_VERBOSE=1 (every setting, not just the worst).
// BJT_VS_SHIPPED=1 also times the compiled HM-2 against its shipped reducedOrder netlist. docs/PerformancePipeline.md.

#include "PipelineEngineEquivalence.h"
#include "../Source/Effects/HM2StyleDistortionProcessor.h"
#include "../Source/Effects/ToneBenderStyleFuzzProcessor.h"
#include "../Source/Effects/Pipeline/LinearPortNetwork.h"

#include <juce_core/juce_core.h>

namespace openguitarmultifx
{

class BjtPortBudgetBench : public juce::UnitTest
{
public:
    BjtPortBudgetBench() : juce::UnitTest ("BjtPortBudgetBench", "Bench") {}

    void runTest() override
    {
        if (juce::SystemStats::getEnvironmentVariable ("BJT_BENCH", {}).isEmpty())
            return;
        using B = pipeline::BjtPortBudget;
        const juce::ScopedValueSetter<int> steps (B::maxSteps, juce::SystemStats::getEnvironmentVariable ("BJT_STEPS", juce::String (B::maxSteps)).getIntValue());
        const juce::ScopedValueSetter<double> tol (B::tolerance, juce::SystemStats::getEnvironmentVariable ("BJT_TOL", juce::String (B::tolerance)).getDoubleValue());
        const juce::ScopedValueSetter<bool> fullHm2 (HM2StyleDistortionProcessor::reducedOrder, false);
        const juce::ScopedValueSetter<bool> fullTb (ToneBenderStyleFuzzProcessor::reducedOrder, false);
        logMessage ("budget: steps " + juce::String (B::maxSteps) + ", tol " + juce::String (B::tolerance));
        const auto only = juce::SystemStats::getEnvironmentVariable ("BJT_ONLY", {});
        auto log = [this] (const juce::String& s) { if (s.contains ("worst") || juce::SystemStats::getEnvironmentVariable ("BJT_VERBOSE", {}).isNotEmpty()) logMessage (s); };

        if (only.isEmpty() || only.contains ("hm2"))
        {
            beginTest ("HM-2");
            (void) pipelinetest::compare (
                [] (bool pipe) { auto p = std::make_unique<HM2StyleDistortionProcessor>(); p->setPipelineEngine (pipe); return std::unique_ptr<EffectProcessor> (std::move (p)); },
                { { { "hm2_dist", 0.2f }, { "hm2_low", 0.5f }, { "hm2_high", 0.5f }, { "hm2_level", 0.5f } },
                  { { "hm2_dist", 1.0f }, { "hm2_low", 1.0f }, { "hm2_high", 1.0f }, { "hm2_level", 0.5f } },
                  { { "hm2_dist", 0.6f }, { "hm2_low", 0.2f }, { "hm2_high", 0.8f }, { "hm2_level", 0.5f } } },
                log);
            if (juce::SystemStats::getEnvironmentVariable ("BJT_VS_SHIPPED", {}).isNotEmpty())
            {
                beginTest ("HM-2 compiled vs the shipped reducedOrder netlist (speed; the shape numbers are vs the reduced model)");
                (void) pipelinetest::compare (
                    [] (bool pipe)
                    {
                        HM2StyleDistortionProcessor::reducedOrder = ! pipe;
                        auto p = std::make_unique<HM2StyleDistortionProcessor>();
                        p->setPipelineEngine (pipe);
                        HM2StyleDistortionProcessor::reducedOrder = false;
                        return std::unique_ptr<EffectProcessor> (std::move (p));
                    },
                    { { { "hm2_dist", 0.6f }, { "hm2_low", 0.5f }, { "hm2_high", 0.5f }, { "hm2_level", 0.5f } } }, log);
            }
        }
        for (auto model : { ToneBenderStyleFuzzProcessor::Model::germanium, ToneBenderStyleFuzzProcessor::Model::silicon })
        {
            const juce::String pre = model == ToneBenderStyleFuzzProcessor::Model::germanium ? "tb" : "tbsi";
            if (only.isNotEmpty() && ! only.contains (pre + ","))
                continue;
            beginTest ("Tone Bender " + pre);
            (void) pipelinetest::compare (
                [model] (bool pipe) { auto p = std::make_unique<ToneBenderStyleFuzzProcessor> (model); p->setPipelineEngine (pipe); return std::unique_ptr<EffectProcessor> (std::move (p)); },
                { { { pre + "_attack", 0.3f }, { pre + "_volume", 0.5f } },
                  { { pre + "_attack", 1.0f }, { pre + "_volume", 0.5f } },
                  { { pre + "_attack", 0.6f }, { pre + "_volume", 0.7f } } }, log);
        }
    }
};

static BjtPortBudgetBench bjtPortBudgetBench;

} // namespace openguitarmultifx
