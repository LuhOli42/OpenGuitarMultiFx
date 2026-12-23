#include <juce_core/juce_core.h>

#include <algorithm>
#include <cstdlib>
#include <vector>

// Each test file registers its juce::UnitTest classes through a static
// global instance (the pattern JUCE's own test framework expects). This
// main() just needs to trigger the runner.
// Usage: OpenGuitarMultiFx_Tests [--skip-category <cat>...] [--shard i/n] [name-substring]...
//
//   (no args)                    run every registered suite (takes minutes)
//   <name-substring>...          run only suites whose name contains any of
//                                the given substrings (repeatable, OR match —
//                                used by CI's smoke job to run a fast subset)
//   --skip-category <cat>        skip all suites in a juce::UnitTest category;
//                                repeatable. Added for W2's CI: the wall-clock
//                                perf suites (categories "Bench" and "Probe")
//                                cannot hold their real-time bounds under
//                                qemu-aarch64 emulation, so the aarch64 CI job
//                                runs the suite with them skipped.
//   --shard <i>/<n>              run only the i-th slice of n roughly-equal
//                                shards over the name-sorted suite list — the
//                                runner is serial, so CI parallelizes by
//                                launching one process per shard (ctest
//                                --parallel or parallel qemu invocations).
int main (int argc, char* argv[])
{
    // The registry reads the user's saved defaults from the app-data folder (cab_voicing.txt, render_quality.txt) the
    // first time any suite builds it. A developer who saved "Cab off" got every later amp built with its Cab off, so the
    // suites' results depended on test order and on the machine (CI has no such files). Pin the shipped defaults unless
    // the caller sets these on purpose.
    setenv ("OGMFX_CAB", "on", 0);
    setenv ("OGMFX_QUALITY", "eco", 0);

    juce::UnitTestRunner runner;
    runner.setPassesAreLogged (false);

    juce::StringArray skipCategories, nameFilters;
    int shardIndex = 0, numShards = 1;
    bool listOnly = false;
    const juce::int64 seed = 0x4f474d46;

    for (int i = 1; i < argc; ++i)
    {
        if (juce::String (argv[i]) == "--list")
        {
            listOnly = true;
        }
        else if (juce::String (argv[i]) == "--skip-category" && i + 1 < argc)
        {
            const juce::String category (argv[++i]);
            if (category.isEmpty() || category.startsWithChar ('-'))
                return 2;
            skipCategories.add (category);
        }
        else if (juce::String (argv[i]) == "--shard" && i + 1 < argc)
        {
            const auto parts = juce::StringArray::fromTokens (juce::String (argv[++i]), "/", "");
            if (parts.size() == 2 && parts[0].isNotEmpty() && parts[1].isNotEmpty()
                && parts[0].containsOnly ("0123456789") && parts[1].containsOnly ("0123456789")
                && parts[0].length() < 9 && parts[1].length() < 9)
            {
                shardIndex = parts[0].getIntValue();
                numShards = parts[1].getIntValue();
            }
            else
            {
                numShards = 0; // malformed value: fail the range check below
            }
        }
        else
        {
            if (juce::String (argv[i]).startsWithChar ('-') || juce::String (argv[i]).isEmpty())
            {
                juce::Logger::writeToLog ("Unknown or incomplete argument: " + juce::String (argv[i]));
                return 2;
            }
            nameFilters.add (argv[i]);
        }
    }

    if (shardIndex < 0 || numShards < 1 || shardIndex >= numShards)
    {
        juce::Logger::writeToLog ("Invalid --shard value (expected <i>/<n> with 0 <= i < n).");
        return 2;
    }

    juce::Array<juce::UnitTest*> selected;
    for (auto* test : juce::UnitTest::getAllTests())
    {
        if (skipCategories.contains (test->getCategory()))
            continue;
        bool matches = nameFilters.isEmpty();
        for (const auto& f : nameFilters)
            if (test->getName().containsIgnoreCase (f))
                matches = true;
        if (! matches)
            continue;
        selected.add (test);
    }

    // Always sort, so a filtered run and its shard have the same relative order.
    {
        // Sort by name first: registration order is link-order dependent,
        // so a fixed ordering is the only way to keep a suite on the same
        // shard across builds.
        std::vector<juce::UnitTest*> sorted (selected.begin(), selected.end());
        std::sort (sorted.begin(), sorted.end(),
                   [] (const juce::UnitTest* a, const juce::UnitTest* b)
                   { return a->getName() < b->getName(); });
        selected.clearQuick();
        for (size_t i = (size_t) shardIndex; i < sorted.size(); i += (size_t) numShards)
            selected.add (sorted[i]);
    }

    if (selected.isEmpty())
    {
        juce::Logger::writeToLog ("No test suites selected; refusing a false green result.");
        return 2;
    }
    juce::Logger::writeToLog ("Selected " + juce::String (selected.size()) + " suite(s); seed " + juce::String (seed));
    for (auto* test : selected)
        juce::Logger::writeToLog ("SUITE " + test->getName() + " [" + test->getCategory() + "]");
    if (listOnly)
        return 0;

    runner.runTests (selected, seed);

    int numFailures = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
        numFailures += runner.getResult (i)->failures;

    if (numFailures > 0)
    {
        juce::Logger::writeToLog (juce::String (numFailures) + " test failure(s).");
        return 1;
    }

    juce::Logger::writeToLog ("All tests passed.");
    return 0;
}
