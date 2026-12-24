#include "Engine/SignalGraph.h"
#include "Effects/DelayLine.h"

#include <juce_core/juce_core.h>

namespace openguitarmultifx
{

namespace
{
    /** Minimal test-only processor: applies a fixed gain and counts calls. */
    class TestGainProcessor : public EffectProcessor
    {
    public:
        explicit TestGainProcessor (float gainToApply) : gain (gainToApply) {}

        void prepare (double, int, int) override { ++prepareCalls; }

        void process (juce::AudioBuffer<float>& buffer) override
        {
            ++processCalls;
            buffer.applyGain (gain);
        }

        void reset() override { ++resetCalls; }

        juce::AudioProcessorParameterGroup* getParameters() override { return nullptr; }
        std::unique_ptr<juce::XmlElement> getState() const override { return nullptr; }
        void setState (const juce::XmlElement&) override {}
        const char* getName() const override { return "TestGain"; }

        float gain;
        int prepareCalls = 0, processCalls = 0, resetCalls = 0;
    };

    class TestFixedDelayProcessor : public TestGainProcessor
    {
    public:
        explicit TestFixedDelayProcessor (int samples) : TestGainProcessor (1.0f), latency (samples) {}

        void prepare (double, int, int channels) override
        {
            history.setSize (channels, latency, false, true, true);
            history.clear();
            pos = 0;
        }
        void process (juce::AudioBuffer<float>& buffer) override
        {
            for (int i = 0; i < buffer.getNumSamples(); ++i)
            {
                for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                {
                    auto* line = history.getWritePointer (ch);
                    auto* data = buffer.getWritePointer (ch);
                    const float old = line[pos];
                    line[pos] = data[i];
                    data[i] = old;
                }
                if (++pos >= latency)
                    pos = 0;
            }
        }
        void reset() override { history.clear(); pos = 0; }
        double algorithmicLatencySamples() const noexcept override { return (double) latency; }

    private:
        int latency, pos = 0;
        juce::AudioBuffer<float> history;
    };

    /** Stand-in for a delay/reverb on the Wet-over-dry law: dry stays at unity, wet is added on top. */
    class TestSendTailProcessor : public TestGainProcessor
    {
    public:
        TestSendTailProcessor() : TestGainProcessor (1.3f)
        {
            registerLegacyMix (&wet, &killDry, "mix");
        }

        bool hasTrails() const override { return true; }

        juce::AudioParameterFloat wet { juce::ParameterID { "wet", 1 }, "Wet", 0.0f, 1.0f, 0.3f };
        juce::AudioParameterFloat killDry { juce::ParameterID { "kill", 1 }, "Kill Dry", 0.0f, 1.0f, 0.0f };
    };

    /** Stand-in for a guitar synth: passes 0.6 of its input and adds a wet part worth 0.4 of it. */
    class TestSynthProcessor : public TestGainProcessor
    {
    public:
        TestSynthProcessor() : TestGainProcessor (1.0f) {}
        bool isParallelSynth() const override { return true; }
        float parallelDryGain() const override { return 0.6f; }
    };

    /** Gain processor that burns a fixed amount of CPU per block, so a
        worker thread reliably gets to its job before the audio thread
        could ever finish the other lane and claim it back. */
    class SlowGainProcessor : public TestGainProcessor
    {
    public:
        SlowGainProcessor (float gainToApply, double busyMs) : TestGainProcessor (gainToApply), ms (busyMs) {}

        void process (juce::AudioBuffer<float>& buffer) override
        {
            const auto deadline = juce::Time::getMillisecondCounterHiRes() + ms;
            volatile float sink = 0.0f; // NOLINT -- deliberate busy work, this is a test double
            while (juce::Time::getMillisecondCounterHiRes() < deadline)
                sink += 1.0e-7f;
            (void) sink;
            TestGainProcessor::process (buffer);
        }

        double ms;
    };

    /** Records the first sample of every block it sees, so a test can tell
        in which order the same instance ran on different lanes. */
    class EntrySamplerProcessor : public EffectProcessor
    {
    public:
        void prepare (double, int, int) override {}

        void process (juce::AudioBuffer<float>& buffer) override
        {
            if (buffer.getNumSamples() > 0)
                seen.push_back (buffer.getSample (0, 0));
        }

        void reset() override {}

        juce::AudioProcessorParameterGroup* getParameters() override { return nullptr; }
        std::unique_ptr<juce::XmlElement> getState() const override { return nullptr; }
        void setState (const juce::XmlElement&) override {}
        const char* getName() const override { return "EntrySampler"; }

        std::vector<float> seen;
    };
}

class SignalGraphTests : public juce::UnitTest
{
public:
    SignalGraphTests() : juce::UnitTest ("SignalGraph", "Engine") {}

    void runTest() override
    {
        beginTest ("fractional compensation delays an impulse across channels without moving the block boundary");
        {
            CompensationDelay delay;
            delay.prepare (2, 1.5);
            juce::AudioBuffer<float> buffer (2, 4);
            buffer.clear();
            buffer.setSample (0, 0, 1.0f);
            buffer.setSample (1, 0, -1.0f);
            delay.processInPlace (buffer, 4);
            for (int ch = 0; ch < 2; ++ch)
            {
                const float sign = ch == 0 ? 1.0f : -1.0f;
                expectWithinAbsoluteError (buffer.getSample (ch, 0), 0.0f, 1.0e-6f);
                expectWithinAbsoluteError (buffer.getSample (ch, 1), 0.5f * sign, 1.0e-6f);
                expectWithinAbsoluteError (buffer.getSample (ch, 2), 0.5f * sign, 1.0e-6f);
            }
        }

        beginTest ("a delayed lane and a direct lane sum in phase at the device across unequal blocks");
        {
            TestFixedDelayProcessor late (5);
            SignalGraph graph;
            graph.setLaneProcessors (0, { &late });
            graph.setLaneReadsDeviceInput (0, true);
            graph.setLaneReadsDeviceInput (1, true);
            graph.setLaneWritesDeviceOutput (0, true);
            graph.setLaneWritesDeviceOutput (1, true);
            graph.prepare (48000.0, 8, 1);
            expectWithinAbsoluteError (graph.getOutputLatencySamples(), 5.0, 1.0e-6);

            juce::AudioBuffer<float> first (1, 4), second (1, 7);
            first.clear(); first.setSample (0, 0, 1.0f);
            second.clear();
            graph.process (first);
            graph.process (second);
            expectWithinAbsoluteError (first.getMagnitude (0, 4), 0.0f, 1.0e-6f);
            expectWithinAbsoluteError (second.getSample (0, 1), 2.0f, 1.0e-6f);
            for (int i = 0; i < 7; ++i)
                if (i != 1)
                    expectWithinAbsoluteError (second.getSample (0, i), 0.0f, 1.0e-6f);
        }

        beginTest ("a delayed source and direct input align before a downstream merge");
        {
            TestFixedDelayProcessor late (5);
            SignalGraph graph;
            graph.setLaneProcessors (0, { &late });
            graph.setLaneReadsDeviceInput (0, true);
            graph.addLaneConnection (0, 1);
            graph.setLaneReadsDeviceInput (1, true);
            graph.setLaneWritesDeviceOutput (1, true);
            graph.prepare (48000.0, 8, 1);

            juce::AudioBuffer<float> first (1, 4), second (1, 7);
            first.clear(); first.setSample (0, 0, 1.0f);
            second.clear();
            graph.process (first);
            graph.process (second);
            expectWithinAbsoluteError (first.getMagnitude (0, 4), 0.0f, 1.0e-6f);
            expectWithinAbsoluteError (second.getSample (0, 1), 2.0f, 1.0e-6f);
        }

        beginTest ("a bypassed effect keeps its reported latency");
        {
            TestFixedDelayProcessor delayed (5);
            delayed.setBypassed (true);
            SignalGraph graph;
            graph.setLaneProcessors (0, { &delayed });
            graph.setLaneReadsDeviceInput (0, true);
            graph.setLaneWritesDeviceOutput (0, true);
            graph.prepare (48000.0, 8, 1);
            juce::AudioBuffer<float> first (1, 4), second (1, 7);
            first.clear(); first.setSample (0, 0, 1.0f);
            second.clear();
            graph.process (first);
            graph.process (second);
            expectWithinAbsoluteError (first.getMagnitude (0, 4), 0.0f, 1.0e-6f);
            expectWithinAbsoluteError (second.getSample (0, 1), 1.0f, 1.0e-6f);
        }

        beginTest ("a single lane, reading input and writing output, runs its processors in series");
        {
            TestGainProcessor a (0.5f), b (0.5f);
            SignalGraph graph;
            graph.setLaneProcessors (0, { &a, &b });
            graph.setLaneReadsDeviceInput (0, true);
            graph.setLaneWritesDeviceOutput (0, true);
            graph.prepare (48000.0, 128, 1);

            juce::AudioBuffer<float> buffer (1, 4);
            buffer.clear();
            buffer.setSample (0, 0, 1.0f);

            graph.process (buffer);

            expectWithinAbsoluteError (buffer.getSample (0, 0), 0.25f, 1.0e-6f);
        }

        beginTest ("each lane reads its own physical input channel (guitar on 1, bass on 3), times the input gain");
        {
            EntrySamplerProcessor guitar, bass;
            SignalGraph graph;
            graph.setLaneProcessors (0, { &guitar });
            graph.setLaneProcessors (2, { &bass });
            graph.setLaneReadsDeviceInput (0, true);
            graph.setLaneReadsDeviceInput (2, true);
            graph.setLaneDeviceInputChannel (0, 0);
            graph.setLaneDeviceInputChannel (2, 2);
            graph.setLaneWritesDeviceOutput (0, true);
            graph.setLaneWritesDeviceOutput (2, true);
            graph.prepare (48000.0, 4, 2);

            float in0[4] = { 0.1f, 0, 0, 0 }, in1[4] = { 0.7f, 0, 0, 0 }, in2[4] = { 0.3f, 0, 0, 0 };
            const float* inputs[3] = { in0, in1, in2 };

            juce::AudioBuffer<float> buffer (2, 4);
            buffer.clear();
            graph.process (buffer, inputs, 3, 2.0f);

            expect (guitar.seen.size() == 1 && bass.seen.size() == 1);
            expectWithinAbsoluteError (guitar.seen.front(), 0.2f, 1.0e-6f); // channel 0 x gain 2, not channel 1's 0.7
            expectWithinAbsoluteError (bass.seen.front(), 0.6f, 1.0e-6f);   // channel 2 x gain 2
            expectWithinAbsoluteError (buffer.getSample (0, 0), 0.8f, 1.0e-6f); // both lanes summed to the shared out
            expectWithinAbsoluteError (buffer.getSample (1, 0), 0.8f, 1.0e-6f);

            // A pinned channel the device doesn't have falls back to the shared buffer instead of reading past the array.
            juce::AudioBuffer<float> shared (2, 4);
            shared.clear();
            shared.setSample (0, 0, 0.5f);
            shared.setSample (1, 0, 0.5f);
            graph.process (shared, inputs, 1, 1.0f);
            expectWithinAbsoluteError (bass.seen.back(), 0.5f, 1.0e-6f);
        }

        beginTest ("a bypassed processor does not run process()");
        {
            TestGainProcessor p (0.0f);
            p.setBypassed (true);
            SignalGraph graph;
            graph.setLaneProcessors (0, { &p });
            graph.setLaneReadsDeviceInput (0, true);
            graph.setLaneWritesDeviceOutput (0, true);
            graph.prepare (48000.0, 128, 1);

            juce::AudioBuffer<float> buffer (1, 4);
            buffer.clear();
            buffer.setSample (0, 0, 1.0f);

            graph.process (buffer);

            expectEquals (p.processCalls, 0);
            expectWithinAbsoluteError (buffer.getSample (0, 0), 1.0f, 1.0e-6f);
        }

        beginTest ("an empty graph (nothing reads input or writes output) leaves the buffer untouched (passthrough)");
        {
            SignalGraph graph;
            graph.prepare (48000.0, 128, 1);

            juce::AudioBuffer<float> buffer (1, 4);
            buffer.clear();
            buffer.setSample (0, 0, 0.75f);

            graph.process (buffer);

            expectWithinAbsoluteError (buffer.getSample (0, 0), 0.75f, 1.0e-6f);
        }

        beginTest ("a lane that reads input but writes nowhere still leaves the buffer untouched (passthrough)");
        {
            // Regression case for the "only overwrite the buffer if SOMETHING
            // writes to device output" rule -- a lane silently running with
            // nowhere for its output to go must not still clear the buffer.
            TestGainProcessor p (0.5f);
            SignalGraph graph;
            graph.setLaneProcessors (0, { &p });
            graph.setLaneReadsDeviceInput (0, true);
            graph.setLaneWritesDeviceOutput (0, false);
            graph.prepare (48000.0, 128, 1);

            juce::AudioBuffer<float> buffer (1, 4);
            buffer.clear();
            buffer.setSample (0, 0, 0.75f);

            graph.process (buffer);

            expect (p.processCalls > 0); // the lane DID run...
            expectWithinAbsoluteError (buffer.getSample (0, 0), 0.75f, 1.0e-6f); // ...but the buffer is untouched
        }

        beginTest ("a split: one lane's output reaches two downstream lanes identically");
        {
            TestGainProcessor half (0.5f);
            SignalGraph graph;
            graph.setLaneReadsDeviceInput (0, true);
            graph.setLaneProcessors (0, { &half });
            graph.addLaneConnection (0, 1);
            graph.addLaneConnection (0, 2);
            graph.setLaneWritesDeviceOutput (1, true);
            graph.setLaneWritesDeviceOutput (2, true);
            graph.prepare (48000.0, 128, 1);

            juce::AudioBuffer<float> buffer (1, 4);
            buffer.clear();
            buffer.setSample (0, 0, 1.0f);

            graph.process (buffer);

            // Lane 0 halves the input (0.5), lanes 1 and 2 each receive that
            // same 0.5 and pass it through unmodified, both summed into the
            // output -- 0.5 + 0.5 = 1.0.
            expectWithinAbsoluteError (buffer.getSample (0, 0), 1.0f, 1.0e-6f);
        }

        beginTest ("a merge: two lanes' outputs are summed into a downstream lane");
        {
            TestGainProcessor quarterA (0.25f), quarterB (0.25f);
            SignalGraph graph;
            graph.setLaneReadsDeviceInput (0, true);
            graph.setLaneReadsDeviceInput (1, true);
            graph.setLaneProcessors (0, { &quarterA });
            graph.setLaneProcessors (1, { &quarterB });
            graph.addLaneConnection (0, 2);
            graph.addLaneConnection (1, 2);
            graph.setLaneWritesDeviceOutput (2, true);
            graph.prepare (48000.0, 128, 1);

            juce::AudioBuffer<float> buffer (1, 4);
            buffer.clear();
            buffer.setSample (0, 0, 1.0f);

            graph.process (buffer);

            // Lane 0 and lane 1 each independently reduce the SAME input to
            // 0.25; lane 2 receives and sums both -- 0.25 + 0.25 = 0.5, not
            // a serial 1.0 * 0.25 * 0.25 = 0.0625 (which is what the old
            // "flatten every branch into one serial chain" approximation
            // would have produced).
            expectWithinAbsoluteError (buffer.getSample (0, 0), 0.5f, 1.0e-6f);
        }

        beginTest ("reset() resets every lane's processors, not just one");
        {
            TestGainProcessor a (1.0f), b (1.0f);
            SignalGraph graph;
            graph.setLaneProcessors (0, { &a });
            graph.setLaneProcessors (2, { &b });
            graph.prepare (48000.0, 128, 1);

            graph.reset();

            expectEquals (a.resetCalls, 1);
            expectEquals (b.resetCalls, 1);
        }

        beginTest ("two independent lanes run in parallel and produce the serial result");
        {
            // Lane 0 is deliberately slow so the worker wakes and claims
            // lane 1 long before the audio thread could take it back. Several
            // blocks, not one: a worker's own thread startup can outlast a
            // single block under load -- claim-back covers it (that's its
            // job), later blocks are still run by the worker.
            SlowGainProcessor a (0.5f, 20.0);
            TestGainProcessor b (0.25f);
            SignalGraph graph;
            graph.setLaneReadsDeviceInput (0, true);
            graph.setLaneReadsDeviceInput (1, true);
            graph.setLaneProcessors (0, { &a });
            graph.setLaneProcessors (1, { &b });
            graph.setLaneWritesDeviceOutput (0, true);
            graph.setLaneWritesDeviceOutput (1, true);
            graph.prepare (48000.0, 128, 1);

            juce::AudioBuffer<float> buffer (1, 4);
            for (int block = 0; block < 32; ++block)
            {
                buffer.clear();
                buffer.setSample (0, 0, 1.0f);
                graph.process (buffer);

                // 1.0 * 0.5 + 1.0 * 0.25 -- identical to the serial order.
                expectWithinAbsoluteError (buffer.getSample (0, 0), 0.75f, 1.0e-6f);
            }
            expect (graph.getJobsRunByWorkers() > 0, "expected a worker to have run a lane");
        }

        beginTest ("parallel stages: a 2-lane merge feeding a downstream lane matches the serial result");
        {
            SlowGainProcessor quarterA (0.25f, 20.0);
            TestGainProcessor quarterB (0.25f);
            SignalGraph graph;
            graph.setLaneReadsDeviceInput (0, true);
            graph.setLaneReadsDeviceInput (1, true);
            graph.setLaneProcessors (0, { &quarterA });
            graph.setLaneProcessors (1, { &quarterB });
            graph.addLaneConnection (0, 2);
            graph.addLaneConnection (1, 2);
            graph.setLaneWritesDeviceOutput (2, true);
            graph.prepare (48000.0, 128, 1);

            juce::AudioBuffer<float> buffer (1, 4);
            for (int block = 0; block < 32; ++block)
            {
                buffer.clear();
                buffer.setSample (0, 0, 1.0f);
                graph.process (buffer);

                // Same merge math as the serial test above: 0.25 + 0.25 = 0.5.
                expectWithinAbsoluteError (buffer.getSample (0, 0), 0.5f, 1.0e-6f);
            }
            expect (graph.getJobsRunByWorkers() > 0, "expected a worker to have run a lane");
        }

        beginTest ("a processor instance shared across a stage's lanes forces that stage serial");
        {
            TestGainProcessor shared (0.5f);
            SignalGraph graph;
            graph.setLaneReadsDeviceInput (0, true);
            graph.setLaneReadsDeviceInput (1, true);
            graph.setLaneProcessors (0, { &shared });
            graph.setLaneProcessors (1, { &shared });
            graph.setLaneWritesDeviceOutput (0, true);
            graph.setLaneWritesDeviceOutput (1, true);
            graph.prepare (48000.0, 128, 1);

            juce::AudioBuffer<float> buffer (1, 4);
            buffer.clear();
            buffer.setSample (0, 0, 1.0f);

            graph.process (buffer);

            expectEquals (shared.processCalls, 2); // both lanes ran it, serially
            expectEquals (graph.getJobsRunByWorkers(), 0); // never dispatched to a worker
        }

        beginTest ("a processor shared across lanes at different levels keeps the legacy call order");
        {
            // rec sits on lane 1 (level 1, fed by lane 0's gain-1 output)
            // and lane 2 (level 0, after a gain-2). Stage scheduling alone
            // would run lane 2's call first; the shared-instance guard must
            // keep the old index order so rec sees [1.0, 2.0], not [2.0, 1.0].
            TestGainProcessor one (1.0f), two (2.0f);
            EntrySamplerProcessor rec;
            SignalGraph graph;
            graph.setLaneReadsDeviceInput (0, true);
            graph.setLaneProcessors (0, { &one });
            graph.addLaneConnection (0, 1);
            graph.setLaneProcessors (1, { &rec });
            graph.setLaneReadsDeviceInput (2, true);
            graph.setLaneProcessors (2, { &two, &rec });
            graph.setLaneWritesDeviceOutput (1, true);
            graph.setLaneWritesDeviceOutput (2, true);
            graph.prepare (48000.0, 128, 1);

            juce::AudioBuffer<float> buffer (1, 4);
            buffer.clear();
            buffer.setSample (0, 0, 1.0f);

            graph.process (buffer);

            expectEquals ((int) rec.seen.size(), 2);
            if (rec.seen.size() == 2)
            {
                expectWithinAbsoluteError (rec.seen[0], 1.0f, 1.0e-6f); // lane 1's call still first
                expectWithinAbsoluteError (rec.seen[1], 2.0f, 1.0e-6f); // then lane 2's
            }
            expectEquals (graph.getJobsRunByWorkers(), 0); // whole graph forced legacy serial
        }

        beginTest ("performance mode: a single serial lane is cut in two and plays the same audio, two blocks late");
        {
            // Position-dependent processors (different gains, each counting calls) so a wrong order or a lost block shows.
            TestGainProcessor a (0.5f), b (0.8f), c (2.0f);
            SignalGraph pipelined;
            pipelined.setPipelineEnabled (true);
            pipelined.setLaneProcessors (0, { &a, &b, &c });
            pipelined.setLaneReadsDeviceInput (0, true);
            pipelined.setLaneWritesDeviceOutput (0, true);
            pipelined.prepare (48000.0, 64, 1);
            expect (pipelined.isPipelineActive());

            constexpr int blockSize = 64, numBlocks = 40;
            std::vector<float> input ((size_t) (blockSize * numBlocks)), output (input.size());
            for (size_t i = 0; i < input.size(); ++i)
                input[i] = std::sin ((float) i * 0.05f);

            for (int blk = 0; blk < numBlocks; ++blk)
            {
                juce::AudioBuffer<float> buffer (1, blockSize);
                for (int i = 0; i < blockSize; ++i)
                    buffer.setSample (0, i, input[(size_t) (blk * blockSize + i)]);
                pipelined.process (buffer);
                for (int i = 0; i < blockSize; ++i)
                    output[(size_t) (blk * blockSize + i)] = buffer.getSample (0, i);

                // The worker runs concurrently; give it its turn the way a real callback period would.
                juce::Thread::sleep (3);
            }

            const int latency = SignalGraph::pipelineLatencyBlocks * blockSize;
            const float totalGain = 0.5f * 0.8f * 2.0f;
            for (int i = 0; i < latency; ++i)
                expectWithinAbsoluteError (output[(size_t) i], 0.0f, 1.0e-6f); // nothing has come through yet

            int mismatches = 0;
            for (size_t i = (size_t) latency; i < output.size(); ++i)
                if (std::abs (output[i] - input[i - (size_t) latency] * totalGain) > 1.0e-5f)
                    ++mismatches;
            expectEquals (mismatches, 0);
            expectEquals (pipelined.takePipelineLateBlocks(), 0);
            expectEquals (a.processCalls + 0, numBlocks); // every block ran through every stage exactly once
            expectEquals (b.processCalls, numBlocks);
            expectEquals (c.processCalls, numBlocks);
        }

        beginTest ("parallel send: the dry part is instant, only the trailing delay/reverb tail arrives two blocks late");
        {
            TestGainProcessor pre (0.5f);
            TestSendTailProcessor tail;
            SignalGraph graph;
            graph.setSendEnabled (true);
            graph.setLaneProcessors (0, { &pre, &tail });
            graph.setLaneReadsDeviceInput (0, true);
            graph.setLaneWritesDeviceOutput (0, true);
            graph.prepare (48000.0, 64, 1);
            expect (graph.isSendActive());
            expect (! graph.isPipelineActive());

            constexpr int blockSize = 64, numBlocks = 40;
            std::vector<float> input ((size_t) (blockSize * numBlocks)), output (input.size());
            for (size_t i = 0; i < input.size(); ++i)
                input[i] = std::sin ((float) i * 0.05f);

            for (int blk = 0; blk < numBlocks; ++blk)
            {
                juce::AudioBuffer<float> buffer (1, blockSize);
                for (int i = 0; i < blockSize; ++i)
                    buffer.setSample (0, i, input[(size_t) (blk * blockSize + i)]);
                graph.process (buffer);
                for (int i = 0; i < blockSize; ++i)
                    output[(size_t) (blk * blockSize + i)] = buffer.getSample (0, i);
                juce::Thread::sleep (3);
            }

            const int latency = SignalGraph::pipelineLatencyBlocks * blockSize;
            int mismatches = 0;
            for (size_t i = 0; i < output.size(); ++i)
            {
                const float dry = input[i] * 0.5f;
                const float wet = i >= (size_t) latency ? input[i - (size_t) latency] * 0.5f * 0.3f : 0.0f;
                if (std::abs (output[i] - (dry + wet)) > 1.0e-5f)
                    ++mismatches;
            }
            expectEquals (mismatches, 0);
        }

        beginTest ("parallel send: a leading synth runs on the worker, its wet part two blocks late, the rest of the chain stays here");
        {
            TestSynthProcessor synth;
            TestGainProcessor post (0.5f);
            SignalGraph graph;
            graph.setSendEnabled (true);
            graph.setLaneProcessors (0, { &synth, &post });
            graph.setLaneReadsDeviceInput (0, true);
            graph.setLaneWritesDeviceOutput (0, true);
            graph.prepare (48000.0, 64, 1);
            expect (graph.isSendActive());

            constexpr int blockSize = 64, numBlocks = 40;
            std::vector<float> input ((size_t) (blockSize * numBlocks)), output (input.size());
            for (size_t i = 0; i < input.size(); ++i)
                input[i] = std::sin ((float) i * 0.05f);

            for (int blk = 0; blk < numBlocks; ++blk)
            {
                juce::AudioBuffer<float> buffer (1, blockSize);
                for (int i = 0; i < blockSize; ++i)
                    buffer.setSample (0, i, input[(size_t) (blk * blockSize + i)]);
                graph.process (buffer);
                for (int i = 0; i < blockSize; ++i)
                    output[(size_t) (blk * blockSize + i)] = buffer.getSample (0, i);
                juce::Thread::sleep (3);
            }

            const int latency = SignalGraph::pipelineLatencyBlocks * blockSize;
            int mismatches = 0;
            for (size_t i = 0; i < output.size(); ++i)
            {
                const float wet = i >= (size_t) latency ? input[i - (size_t) latency] * 0.4f : 0.0f;
                if (std::abs (output[i] - 0.5f * (input[i] * 0.6f + wet)) > 1.0e-5f)
                    ++mismatches;
            }
            expectEquals (mismatches, 0);
        }

        beginTest ("performance mode stays off for graphs it cannot cut (two lanes, a lone processor, a split)");
        {
            TestGainProcessor a (1.0f), b (1.0f);

            SignalGraph twoLanes;
            twoLanes.setPipelineEnabled (true);
            twoLanes.setLaneProcessors (0, { &a, &b });
            twoLanes.setLaneProcessors (1, { &a });
            twoLanes.setLaneReadsDeviceInput (0, true);
            twoLanes.setLaneWritesDeviceOutput (1, true);
            twoLanes.addLaneConnection (0, 1);
            twoLanes.prepare (48000.0, 64, 1);
            expect (! twoLanes.isPipelineActive());

            SignalGraph lone;
            lone.setPipelineEnabled (true);
            lone.setLaneProcessors (0, { &a });
            lone.setLaneReadsDeviceInput (0, true);
            lone.setLaneWritesDeviceOutput (0, true);
            lone.prepare (48000.0, 64, 1);
            expect (! lone.isPipelineActive());

            SignalGraph off; // not requested
            off.setLaneProcessors (0, { &a, &b });
            off.setLaneReadsDeviceInput (0, true);
            off.setLaneWritesDeviceOutput (0, true);
            off.prepare (48000.0, 64, 1);
            expect (! off.isPipelineActive());
        }
    }
};

static SignalGraphTests signalGraphTests;

} // namespace openguitarmultifx
