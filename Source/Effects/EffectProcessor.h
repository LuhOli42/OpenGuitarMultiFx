#pragma once

#include "DelayLine.h"

#include "TempoSync.h"

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace openguitarmultifx
{

/** One AudioParameterFloat an effect has opted into BPM-synced control (see
    EffectProcessor::registerTempoSyncParam()). The audio thread never sees
    this struct or knows sync exists at all -- it only ever reads the
    underlying parameter's current ms value, exactly as before; `synced`/
    `subdivisionIndex` are purely a control-thread convenience for computing
    what value to push into that parameter next (see
    EffectProcessor::updateTempoSyncedParams()). */
struct TempoSyncBinding
{
    juce::AudioParameterFloat* param = nullptr;
    bool synced = false;
    int subdivisionIndex = tempoSync::defaultSubdivisionIndex;
};

/**
    The contract every stage of the signal chain implements (see
    ARCHITECTURE.md, section C).

    process() runs exclusively on the audio thread: it never allocates,
    never blocks, never does I/O. prepare()/reset()/getState()/setState()
    run on the control thread, before the processor enters a SignalGraph
    that gets published (see Engine/DeferredReclaimer.h).
*/
class EffectProcessor
{
public:
    virtual ~EffectProcessor() = default;

    virtual void prepare (double sampleRate, int maxBlockSize, int numChannels) = 0;

    /** prepare(), unless this processor is already prepared with exactly these arguments. SignalGraph::prepare() uses it:
        every change to the chain (moving, adding or removing ONE block) builds a new graph and prepares all of it, including
        the processors that are playing right now, and a prepare() clears delay lines, reverb tails, filter and envelope
        state -- an audible pop on every block the user did not even touch (`Tests/RePrepareTransparencyTests.cpp` lists
        the ones that did it). Control thread only. */
    bool prepareIfNeeded (double sampleRate, int maxBlockSize, int numChannels)
    {
        if (isPrepared && preparedRate == sampleRate && preparedBlockSize == maxBlockSize && preparedChannels == numChannels)
            return false;

        prepare (sampleRate, maxBlockSize, numChannels);
        bypassDry.setSize (numChannels, maxBlockSize, false, true, true);
        bypassDelay.prepare (numChannels, algorithmicLatencySamples());
        isPrepared = true;
        preparedRate = sampleRate;
        preparedBlockSize = maxBlockSize;
        preparedChannels = numChannels;
        return true;
    }
    virtual void process (juce::AudioBuffer<float>& buffer) = 0;

    /** Fixed processing latency at the prepared base rate, excluding musical
        delay/reverb time. Wrappers forward this so the graph can align lanes. */
    virtual double algorithmicLatencySamples() const noexcept { return 0.0; }

    void resetBypassLatency() noexcept { bypassDelay.clear(); }

    /** What SignalGraph calls instead of process(): process() plus the bypass switch. Audio thread only.

        Bypass used to be a hard cut (process() simply stopped being called), which clicks -- and snapshots
        (docs/PresetsAndSnapshots.md) toggle bypass mid-note. Now the switch is a bypassRampSeconds crossfade between
        the dry input and the processed output. A processor with hasTrails() is instead faded at its INPUT and keeps
        running while bypassed, so its repeats/reverb tail die away naturally on top of the dry signal; once that tail
        has been silent for trailsSilenceSeconds it stops being processed, so a bypassed block costs nothing again.
        A processor first heard while already bypassed starts silent, with no ramp. */
    void processWithBypass (juce::AudioBuffer<float>& buffer)
    {
        const float target = isBypassed() ? 0.0f : 1.0f;
        const int numSamples = buffer.getNumSamples();
        const int numChannels = buffer.getNumChannels();

        if (wetAmount < 0.0f) // first block ever heard
            wetAmount = target;

        const bool fits = numChannels <= bypassDry.getNumChannels() && numSamples <= bypassDry.getNumSamples();
        const bool delayedDry = fits && bypassDelay.active();
        if (delayedDry)
        {
            for (int ch = 0; ch < numChannels; ++ch)
                bypassDry.copyFrom (ch, 0, buffer, ch, 0, numSamples);
            bypassDelay.processInPlace (bypassDry, numSamples);
        }

        if (wetAmount == target && target == 1.0f)
        {
            process (buffer);
            return;
        }

        if (! fits) // never prepared at this size -- fall back to the old hard switch rather than allocate here
        {
            wetAmount = target;
            if (target == 1.0f)
                process (buffer);
            return;
        }

        if (wetAmount == target) // fully bypassed
        {
            if (! (hasTrails() && tailRunning))
            {
                if (delayedDry)
                    for (int ch = 0; ch < numChannels; ++ch)
                        buffer.copyFrom (ch, 0, bypassDry, ch, 0, numSamples);
                return;
            }

            if (! delayedDry)
                for (int ch = 0; ch < numChannels; ++ch)
                    bypassDry.copyFrom (ch, 0, buffer, ch, 0, numSamples);
            buffer.clear();
            process (buffer);

            const bool silent = buffer.getMagnitude (0, numSamples) < trailsSilenceThreshold;
            silentSamples = silent ? silentSamples + numSamples : 0;
            if (silentSamples >= (int) ((trailsSilenceSeconds + trailLatencySeconds()) * preparedRate))
                tailRunning = false;

            for (int ch = 0; ch < numChannels; ++ch)
                buffer.addFrom (ch, 0, bypassDry, ch, 0, numSamples);
            return;
        }

        // Ramping, either way.
        if (target == 0.0f && hasTrails())
        {
            tailRunning = true;
            silentSamples = 0;
        }

        const float step = (target > wetAmount ? 1.0f : -1.0f) / (float) juce::jmax (1.0, bypassRampSeconds * preparedRate);
        const float start = wetAmount;
        auto gainAt = [start, step, target] (int i)
        {
            const float g = start + step * (float) (i + 1);
            return step > 0.0f ? juce::jmin (g, target) : juce::jmax (g, target);
        };

        if (! delayedDry)
            for (int ch = 0; ch < numChannels; ++ch)
                bypassDry.copyFrom (ch, 0, buffer, ch, 0, numSamples);

        if (hasTrails())
        {
            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto* data = buffer.getWritePointer (ch);
                for (int i = 0; i < numSamples; ++i)
                    data[i] *= gainAt (i);
            }
            process (buffer);
            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto* out = buffer.getWritePointer (ch);
                const auto* dry = bypassDry.getReadPointer (ch);
                for (int i = 0; i < numSamples; ++i)
                    out[i] += dry[i] * (1.0f - gainAt (i));
            }
        }
        else
        {
            process (buffer);
            for (int ch = 0; ch < numChannels; ++ch)
            {
                auto* out = buffer.getWritePointer (ch);
                const auto* dry = bypassDry.getReadPointer (ch);
                for (int i = 0; i < numSamples; ++i)
                {
                    const float g = gainAt (i);
                    out[i] = out[i] * g + dry[i] * (1.0f - g);
                }
            }
        }

        wetAmount = gainAt (numSamples - 1);
    }

    /** True for delays and reverbs: bypassing them lets the repeats/tail ring out (see processWithBypass()). */
    virtual bool hasTrails() const { return false; }

    /** True when the output is "dry at unity + wet * level" (the Wet / Kill Dry law the delays and reverbs use), so the
        wet part alone is `process(x) - x`. Only such an effect can be moved to a parallel send (SignalGraph): an effect
        with a crossfading Mix would leave a ghost of the delayed dry. */
    bool isWetOverDryEffect() const noexcept { return ! legacyMixes.empty(); }

    /** The physical device I/O a block can reach past its own lane (the Utility blocks Output Send and Input Source).
        SignalGraph owns one per lane: `inputs` are the device's raw input channels for this block (a block scales
        them by `inputGain`, the app's input gain), `outputs` is the lane's device-wide send bus -- every
        channel a block writes must be marked in `outputMask`, and only marked channels are cleared and played.
        The other lanes ("Line 1".."Line 4") are reachable too, forward-only like a row link: `lineSends[t]` is summed
        into lane t's input (only t > `lane` -- mark it in `lineSendMask`), `lineOutputs[s]` is lane s's finished output
        this block (only s < `lane`). SignalGraph runs such a graph in plain lane order so both hold. */
    struct DeviceIo
    {
        static constexpr int maxChannels = 16;
        static constexpr int maxLines = 4;
        const float* const* inputs = nullptr;
        int numInputs = 0;
        float inputGain = 1.0f;
        juce::AudioBuffer<float>* outputs = nullptr;
        uint32_t outputMask = 0;
        int lane = -1;
        std::array<juce::AudioBuffer<float>*, maxLines> lineSends {};
        uint32_t lineSendMask = 0;
        std::array<const juce::AudioBuffer<float>*, maxLines> lineOutputs {};

        /** How many input / output channels the OPEN interface has, as AudioEngine last saw it when a device started
            (-1 = no device yet). The editor reads it to list only channels that exist; any thread may read it. */
        static void setAvailableChannels (int numInputs, int numOutputs) noexcept
        {
            availableInputs.store (numInputs, std::memory_order_relaxed);
            availableOutputs.store (numOutputs, std::memory_order_relaxed);
        }
        static int getAvailableInputs() noexcept { return availableInputs.load (std::memory_order_relaxed); }
        static int getAvailableOutputs() noexcept { return availableOutputs.load (std::memory_order_relaxed); }

    private:
        static inline std::atomic<int> availableInputs { -1 }, availableOutputs { -1 };
    };

    /** True for a block that reads or writes DeviceIo. SignalGraph then hands it its lane's DeviceIo around each
        process() call (setDeviceIo) and keeps the graph off the pipeline/send worker, which runs a block late, after
        the callback's input pointers are gone. Without a DeviceIo (tests, offline renders) such a block sends nothing
        and reads silence. A wrapper (OversampledEffect, ...) does not forward this, so register these unwrapped. */
    virtual bool usesDeviceIo() const { return false; }
    void setDeviceIo (DeviceIo* io) noexcept { deviceIo = io; }

    /** A guitar-synth block: it tracks the pitch of its input and builds its own voices, so as the first block of a
        chain (clean guitar in) it can run as a send on the second fast core. */
    virtual bool isParallelSynth() const { return false; }

    /** Can sit in the trailing part of a chain that runs as a send (SignalGraph): its output is dry * parallelDryGain()
        plus a wet part, per channel, so the wet part can arrive late. Delays/reverbs on the Wet-over-dry law by default. */
    virtual bool canRunAsSendTail() const { return hasTrails() && isWetOverDryEffect(); }

    /** Send mode: how much of this block's INPUT reaches its output as it is (the rest is wet and may arrive late). */
    virtual float parallelDryGain() const { return dryIsKilled() ? 0.0f : 1.0f; }

    /** Kill Dry is on: the output is the wet signal alone (no dry at unity inside it). */
    bool dryIsKilled() const noexcept
    {
        for (const auto& legacy : legacyMixes)
            if (legacy.killDry != nullptr && legacy.killDry->get() >= 0.5f)
                return true;
        return false;
    }

    /** For a trails processor: how long its output may sit silent while a
        repeat is still pending inside -- a delay emits nothing between
        repeats, so a 1 s delay legitimately goes quiet for 1 s mid-tail.
        0 for tails that decay continuously (every reverb, which never
        goes silent before it's done). The tail-dead check counts
        trailsSilenceSeconds + trailLatencySeconds() of quiet output, not
        trailsSilenceSeconds alone -- otherwise a delay longer than 0.5 s
        would be killed before its next repeat could play (Devin Review
        finding on the preset-spillover PR). Overrides return the
        processor's CURRENT latency (its delay-time knob), not the max
        possible -- a short-set delay retires early like a short tail. */
    virtual double trailLatencySeconds() const { return 0.0; }

    static constexpr double bypassRampSeconds = 0.010;
    /** Ramp every smoothed float parameter applies on the audio thread:
        a knob or snapshot jump reaches the target over this many seconds
        instead of stepping in one block (zipper noise). ~10 ms is short
        enough to feel instant at the knob and long enough to make a
        0->1 gain jump inaudible; matching the bypass crossfade keeps the
        two transitions feeling identical. Parameters that must act
        immediately (triggers, selectors) read param->get() directly. */
    static constexpr double paramRampSeconds = 0.010;
    static constexpr double trailsSilenceSeconds = 0.5;
    static constexpr float trailsSilenceThreshold = 1.0e-5f; // -100 dBFS
    virtual void reset() = 0;

    void setBypassed (bool shouldBypass) noexcept { bypassed.store (shouldBypass, std::memory_order_relaxed); }
    bool isBypassed() const noexcept { return bypassed.load (std::memory_order_relaxed); }

    virtual juce::AudioProcessorParameterGroup* getParameters() = 0;

    /** Editor hint: false hides this control because, at the current settings, it does nothing -- a vibrato's Speed on
        an amp's Normal channel, the JC-120's Distortion on CH-1. Presets, MIDI Learn and automation still see it. The
        editor polls this on its refresh timer (message thread), so it must be cheap and read only parameter values. */
    virtual bool isParameterActive (const juce::AudioParameterFloat&) const { return true; }

    /** Editor hint: draw this stepped parameter as a knob that clicks through its positions, not as a row of buttons
        (a rotary switch with many positions, like the Steel String's 7-way filters). */
    virtual bool prefersSteppedKnob (const juce::AudioParameterFloat&) const { return false; }

    /** Editor hint: draw this stepped parameter as a row of buttons even past 8 positions, in a strip that scrolls
        sideways (SelectorSwitch) -- a list of device channels, where every name should be readable at a glance. */
    virtual bool prefersScrollingSelector (const juce::AudioParameterFloat&) const { return false; }

    /** Editor hint: false leaves position `step` of a stepped parameter out of its selector -- a device channel the
        interface open right now does not have. Polled by the editor (message thread), so it can change live. */
    virtual bool isSelectorOptionAvailable (const juce::AudioParameterFloat&, int /*step*/) const { return true; }

    /** Editor hint for a scrolling selector: which tab(s) position `step` is listed under -- bit 0 = "Stereo", bit 1 =
        "Mono", bit 2 = "Line" (several bits = shown in several tabs). 0 for every step (the default) = no tabs. */
    virtual int getSelectorOptionGroups (const juce::AudioParameterFloat&, int /*step*/) const { return 0; }

    /** Editor hint: draw this control as a vertical fader, not a knob -- a graphic EQ's band sliders. */
    virtual bool prefersFader (const juce::AudioParameterFloat&) const { return false; }

    /** An explicit panel layout, for effects whose controls don't map onto pages by group: the pages in display order,
        page 0 the front (the pedal's own knobs), page 1 "More" (secondary controls). A control not listed is hidden; it
        keeps its value and stays in presets, snapshots and MIDI Learn. Empty (the default) = pages by group. */
    virtual std::vector<std::vector<juce::AudioParameterFloat*>> getPanelLayout() const { return {}; }

    /** The pages the panel shows: getPanelLayout() when the effect has one, else getParameterPages(). */
    std::vector<std::vector<juce::AudioParameterFloat*>> getPanelPages()
    {
        auto layout = getPanelLayout();
        if (layout.empty())
            return getParameterPages();
        std::vector<std::vector<juce::AudioParameterFloat*>> pages;
        for (auto& page : layout)
            if (pages.empty() || ! page.empty())
                pages.push_back (std::move (page));
        return pages;
    }

    /** The editor's pages of knobs. Page 0 is the float parameters that are direct children of getParameters(); every
        sub-group of it is a further page (its float parameters, in order). Almost every effect has one page; the
        amplifiers keep their "second page" controls (power drive, bias, ...) in a sub-group. All of them stay in
        getParameters(true), so presets, MIDI Learn and automation see every parameter regardless of the page. */
    std::vector<std::vector<juce::AudioParameterFloat*>> getParameterPages()
    {
        std::vector<std::vector<juce::AudioParameterFloat*>> pages (1);
        if (auto* group = getParameters())
            for (auto* node : *group)
            {
                if (auto* param = node->getParameter())
                {
                    if (auto* f = dynamic_cast<juce::AudioParameterFloat*> (param))
                        pages[0].push_back (f);
                }
                else if (auto* sub = node->getGroup())
                {
                    std::vector<juce::AudioParameterFloat*> page;
                    for (auto* p : sub->getParameters (true))
                        if (auto* f = dynamic_cast<juce::AudioParameterFloat*> (p))
                            page.push_back (f);
                    if (! page.empty())
                        pages.push_back (std::move (page));
                }
            }
        return pages;
    }

    /**
        Default implementation: walks getParameters() and serializes every
        juce::AudioParameterFloat by its paramID. Covers every processor
        whose state is fully described by its float parameters (true for
        all the Phase 1 pedals) -- override only if a processor needs more
        than that (e.g. a loaded model reference).
    */
    virtual std::unique_ptr<juce::XmlElement> getState() const
    {
        auto xml = std::make_unique<juce::XmlElement> ("EffectState");

        if (auto* group = const_cast<EffectProcessor*> (this)->getParameters())
            for (auto* param : group->getParameters (true))
                if (auto* floatParam = dynamic_cast<juce::AudioParameterFloat*> (param))
                    xml->setAttribute (floatParam->paramID, (double) floatParam->get());

        // Only written when actually synced -- an unsynced binding is
        // indistinguishable from a processor with no tempo-sync bindings at
        // all, so there's nothing worth persisting for it.
        for (auto& binding : tempoSyncBindings)
            if (binding.synced && binding.param != nullptr)
            {
                xml->setAttribute (juce::String (binding.param->paramID) + "_synced", true);
                xml->setAttribute (juce::String (binding.param->paramID) + "_subdiv", binding.subdivisionIndex);
            }

        return xml;
    }

    /** Legacy-format migration hook for snapshot recall: `snapshotxml::applyBlock` writes
        saved (paramID, value) pairs straight onto parameters, bypassing setState(). A processor
        that changed a parameter's MEANING between preset formats (e.g. a selector that grew
        positions) overrides this to remap the pairs before they're applied. Default: untouched. */
    virtual void migrateLegacySnapshotParams (std::vector<std::pair<juce::String, float>>& params) const
    {
        migrateLegacyMixParams (params);
    }

    /** Delays and reverbs replaced a crossfading Mix (dry * (1 - mix) + wet * mix: raising it lowered the guitar) with
        a Wet level over a dry signal that stays at unity, plus Kill Dry (2026-10-27). A preset or snapshot that still
        carries the old Mix id gets the same wet : dry ratio back -- Wet = mix / (1 - mix), capped at 1 -- and Mix = 1
        (wet only) becomes Wet 1 with Kill Dry on. */
    /** How the old Mix blended: `crossfade` = dry * (1 - mix) + wet * mix; `centreFull` = both at full at 50 % (dry
        fades above it, wet below it -- the Multi-Type blocks). */
    enum class LegacyMixLaw { crossfade, centreFull };

    /** `mix` and `wet` as fractions 0..1. */
    static void legacyMixToWet (double mix, float& wet, float& killDry, LegacyMixLaw law = LegacyMixLaw::crossfade) noexcept
    {
        killDry = mix >= 0.99 ? 1.0f : 0.0f;
        if (mix >= 0.99)
            wet = 1.0f;
        else if (law == LegacyMixLaw::centreFull)
            wet = (float) juce::jlimit (0.0, 1.0, 2.0 * mix);
        else
            wet = (float) juce::jlimit (0.0, 1.0, mix / (1.0 - mix));
    }

    virtual void setState (const juce::XmlElement& state)
    {
        if (auto* group = getParameters())
            for (auto* param : group->getParameters (true))
                if (auto* floatParam = dynamic_cast<juce::AudioParameterFloat*> (param))
                    if (state.hasAttribute (floatParam->paramID))
                        *floatParam = (float) state.getDoubleAttribute (floatParam->paramID);

        for (auto& legacy : legacyMixes)
            if (! state.hasAttribute (legacy.wet->paramID) && state.hasAttribute (legacy.oldMixId))
            {
                float wet = 0.0f, killDry = 0.0f;
                legacyMixToWet (state.getDoubleAttribute (legacy.oldMixId) / legacy.scale, wet, killDry, legacy.law);
                *legacy.wet = wet * (float) legacy.scale;
                *legacy.killDry = killDry;
            }

        for (auto& binding : tempoSyncBindings)
        {
            if (binding.param == nullptr)
                continue;

            const auto syncedKey = juce::String (binding.param->paramID) + "_synced";
            binding.synced = state.getBoolAttribute (syncedKey, false);
            binding.subdivisionIndex = state.getIntAttribute (
                juce::String (binding.param->paramID) + "_subdiv", tempoSync::defaultSubdivisionIndex);
        }
    }

    virtual const char* getName() const = 0;

    /**
        Lets generic UI code offer a "Load model..." action without
        needing to know concrete processor types (no dynamic_cast, no
        per-effect UI code). False/no-op for every processor except the
        NAM ones.
    */
    virtual bool wantsModelFile() const { return false; }
    virtual void loadModelFile (const juce::File&, int /*slotIndex*/ = 0) {}

    /** How many independent model/IR slots this processor exposes -- 1 for
        every existing single-file processor (NAM, IRLoader), >1 lets
        generic UI code (ParameterPanel) offer a slot picker before opening
        the file browser instead of assuming there's only ever one target. */
    virtual int getModelSlotCount() const { return 1; }
    /** Display name for slot `index` (0-based). Only consulted when
        getModelSlotCount() > 1. */
    virtual juce::String getModelSlotName (int /*index*/) const { return {}; }

    /** Free-form one-line status for generic UI display (e.g. "Loaded: foo.nam"). Empty if nothing to show. */
    virtual juce::String getStatusText() const { return {}; }

    /** Per-type accent colour for the chain block UI -- lets the UI tell effect
        categories apart at a glance without knowing concrete types. */
    virtual juce::Colour getAccentColour() const { return juce::Colour (0xff2d5c56); }

    /** Draws a small representative glyph into `bounds` (already positioned/sized
        by the caller). Default: nothing -- override for anything shown in the chain UI. */
    virtual void drawIcon (juce::Graphics&, juce::Rectangle<float>) const {}

    /** Which of this processor's params (if any) offer the ms/BPM-
        subdivision toggle -- ParameterPanel checks this by pointer against
        each knob it builds. Empty for the vast majority of processors. */
    const std::vector<TempoSyncBinding>& getTempoSyncBindings() const { return tempoSyncBindings; }

    void setTempoSyncEnabled (juce::AudioParameterFloat* param, bool enabled)
    {
        if (auto* binding = findTempoSyncBinding (param))
            binding->synced = enabled;
    }

    void setTempoSyncSubdivision (juce::AudioParameterFloat* param, int subdivisionIndex)
    {
        if (auto* binding = findTempoSyncBinding (param))
            binding->subdivisionIndex = juce::jlimit (0, tempoSync::numSubdivisions - 1, subdivisionIndex);
    }

    /** Control-thread only (MainComponent's UI timer, fed FooterBar's
        tap-tempo BPM). Recomputes ms from (bpm, subdivision) for every
        synced binding and pushes it into the parameter exactly like a UI-
        driven knob change would -- never touches the audio thread, which
        stays completely unaware sync mode exists. Clamped into the
        parameter's own range: a whole note at a slow BPM can exceed a
        short delay's max time, and silently misbehaving is worse than
        clamping to what the knob could reach by hand anyway. */
    void updateTempoSyncedParams (double bpm)
    {
        for (auto& binding : tempoSyncBindings)
        {
            if (! binding.synced || binding.param == nullptr)
                continue;

            const auto range = binding.param->getNormalisableRange();
            const float ms = juce::jlimit (range.start, range.end,
                tempoSync::msForSubdivision (binding.subdivisionIndex, bpm));

            if (! juce::exactlyEqual (ms, binding.param->get()))
                *binding.param = ms;
        }
    }

protected:
    DeviceIo* deviceIo = nullptr;   // see usesDeviceIo(); set by SignalGraph only around process()

    /** Called by a subclass's constructor, after the parameter itself is
        constructed, to mark it as eligible for BPM-synced note-subdivision
        control instead of a raw ms drag -- e.g. a Delay's "Time" param.
        Registration order is display order for the inline toggle. */
    /** A delay / reverb whose Wet parameter replaced an older crossfading Mix: setState() and snapshot recall convert a
        saved `oldMixId` into Wet + Kill Dry (see legacyMixToWet). */
    void registerLegacyMix (juce::AudioParameterFloat* wet, juce::AudioParameterFloat* killDry, const juce::String& oldMixId,
                            LegacyMixLaw law = LegacyMixLaw::crossfade, double scale = 1.0)
    {
        legacyMixes.push_back ({ wet, killDry, oldMixId, law, scale });
    }

    void migrateLegacyMixParams (std::vector<std::pair<juce::String, float>>& params) const
    {
        for (auto& legacy : legacyMixes)
        {
            bool hasWet = false;
            for (auto& [id, value] : params)
                hasWet = hasWet || id == legacy.wet->paramID;
            if (hasWet)
                continue;
            for (auto& [id, value] : params)
                if (id == legacy.oldMixId)
                {
                    float wet = 0.0f, killDry = 0.0f;
                    legacyMixToWet (value / legacy.scale, wet, killDry, legacy.law);
                    id = legacy.wet->paramID;
                    value = wet * (float) legacy.scale;
                    params.emplace_back (legacy.killDry->paramID, killDry);
                    break;
                }
        }
    }

    void registerTempoSyncParam (juce::AudioParameterFloat* param)
    {
        tempoSyncBindings.push_back ({ param, false, tempoSync::defaultSubdivisionIndex });
    }

private:
    TempoSyncBinding* findTempoSyncBinding (juce::AudioParameterFloat* param)
    {
        for (auto& binding : tempoSyncBindings)
            if (binding.param == param)
                return &binding;
        return nullptr;
    }

    std::atomic<bool> bypassed { false };
    std::vector<TempoSyncBinding> tempoSyncBindings;
    struct LegacyMix
    {
        juce::AudioParameterFloat* wet;
        juce::AudioParameterFloat* killDry;
        juce::String oldMixId;
        LegacyMixLaw law;
        double scale; // the parameters' full scale (1, or 100 for percent)
    };
    std::vector<LegacyMix> legacyMixes;

    // Audio-thread state of processWithBypass(). wetAmount < 0 = not heard yet.
    juce::AudioBuffer<float> bypassDry; // sized in prepareIfNeeded(), never on the audio thread
    CompensationDelay bypassDelay;
    float wetAmount = -1.0f;
    bool tailRunning = false;
    int silentSamples = 0;

    bool isPrepared = false; // control thread only, see prepareIfNeeded()
    double preparedRate = 0.0;
    int preparedBlockSize = 0, preparedChannels = 0;
};

} // namespace openguitarmultifx
