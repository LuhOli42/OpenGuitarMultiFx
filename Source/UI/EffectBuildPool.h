#pragma once

#include <juce_core/juce_core.h>

#include <cstddef>

namespace openguitarmultifx
{

/** The one background thread that constructs and prepares an effect before it joins the chain.

    Its stack size is explicit because the circuit models' prepare() keeps whole NodalCircuits in its frames (up to
    ~900 KB for one amp) while a secondary thread gets only 512 KB by default on macOS and 1 MB on Windows: adding one
    of those amps overflowed the stack and took the DAW down with it. Linux defaults to 8 MB, which hid it. */
class EffectBuildPool final : public juce::ThreadPool
{
public:
    static constexpr std::size_t defaultStackBytes = 8 * 1024 * 1024; // the size of the main thread's stack

    explicit EffectBuildPool (std::size_t stackBytes = defaultStackBytes) : juce::ThreadPool (1, stackBytes) {}
};

} // namespace openguitarmultifx
