#include "EffectRegistry.h"
#include "UI/EffectBuildPool.h"

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#include <iostream>

namespace openguitarmultifx
{

/**
    Builds and prepares every registered effect on a thread with a quarter of EffectBuildPool's stack, so a model whose
    prepare() grows towards the real limit is caught here, on any OS, long before it can crash a DAW. An overflow
    cannot be reported as a failed expectation (it kills the process): the last key printed is the culprit.
*/
class EffectBuildStackTests : public juce::UnitTest
{
public:
    EffectBuildStackTests() : juce::UnitTest ("EffectBuildStack", "Registry") {}

    void runTest() override
    {
        beginTest ("every effect prepares within a quarter of the build thread's stack");

        EffectRegistry registry;
        registerBuiltInEffects (registry);
        const auto keys = registry.getRegisteredNames();
        std::unique_ptr<EffectProcessor> processor;
        juce::WaitableEvent done;
        EffectBuildPool pool (EffectBuildPool::defaultStackBytes / 4); // last: joined before what its jobs use

        for (auto& key : keys)
        {
            std::cout << "EffectBuildStack: " << key << std::endl; // flushed: must survive the crash it is there to name

            processor = nullptr;
            pool.addJob ([&, key]
            {
                processor = registry.create (key);
                if (processor != nullptr)
                    processor->prepareIfNeeded (48000.0, 128, 2);
                done.signal();
            });
            done.wait();
            expect (processor != nullptr, key + " was not built");
        }
    }
};

static EffectBuildStackTests effectBuildStackTests;

} // namespace openguitarmultifx
