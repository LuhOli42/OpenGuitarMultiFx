#pragma once

#include "Biquad.h"
#include "DeferredReclaimer.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <array>

namespace openguitarmultifx
{

/**
    "Low Volume" loudness compensation for the master bus.

    The control is how many dB quieter than stage volume the player is
    listening (0..30, 0 = off). For that value X the target correction curve
    is the difference between the ISO 226:2003 equal-loudness contour at the
    reference level (85 phon) and the contour at (85 - X) phon, each contour
    expressed relative to its own 1 kHz value. At low frequencies the lower
    contour is steeper (the ear loses more sensitivity below a few hundred Hz
    when the level drops), so the difference is positive there -- the "full"
    low end the user misses at low volume. The correction is 0 dB at 1 kHz by
    construction.

    Realisation: a small fixed cascade of minimum-phase biquads fitted to that
    target over 60 Hz .. 10 kHz (low shelf + gentle peak + high shelf, preceded
    by a fixed rumble high-pass that tracks the amount so the correction cannot
    drive sub-bass into monitors/subs). The fit runs on the CONTROL thread; the
    published Spec is picked up by the audio thread through DeferredReclaimer,
    exactly like MasterEq. The audio thread smooths every Spec field over ~20 ms
    and rebuilds the biquad coefficients from the smoothed fields without
    resetting filter state, so dragging the control never clicks.
*/
class LoudnessCompensation
{
public:
    static constexpr int maxChannels = 16;   // AudioEngine's maxSaneChannelCount

    /** The physical parameters of the fitted cascade (control-thread output,
        audio-thread input). All gains are in dB. `amount` is the normalised
        low-volume control (X / 30) and drives the rumble high-pass corner. */
    struct Spec
    {
        float amount = 0.0f;
        float lowGainDb = 0.0f;
        float lowFreqHz = 120.0f;
        float peakGainDb = 0.0f;
        float peakFreqHz = 2500.0f;
        float peakQ = 1.0f;
        float highGainDb = 0.0f;
        float highFreqHz = 8000.0f;
    };

    /** Control thread. Rebuilds the fitted Spec for `lowVolumeDb` and
        publishes it; changing to 0 publishes the zero Spec (bypass). */
    void setLowVolumeDb (float lowVolumeDb);

    float getLowVolumeDb() const noexcept { return lowVolumeDb; }

    /** Control thread. (Re)fits for the current setting at `sampleRate`,
        publishes and resets smoothing/filter state. Called from
        audioDeviceAboutToStart (sample rate changes). */
    void prepare (double sampleRate, int numChannels) noexcept;

    /** Audio thread. Clears filter state (device restart). */
    void reset() noexcept;

    /** Audio thread. Filters the audible channels (bit n = channel n). */
    void process (juce::AudioBuffer<float>& buffer, uint32_t channelMask) noexcept;

    /** Control thread. Frees retired Specs (the usual DeferredReclaimer sweep). */
    void sweep() { coeffSlot.sweep(); }

    /** The fitted Spec for `lowVolumeDb` at `sampleRate`, for tests/UI. */
    static Spec fitSpec (float lowVolumeDb, double sampleRate);

    /** ISO 226:2003 equal-loudness correction in dB for a given low-volume
        amount, restricted to the guitar band (0 below 60 Hz, capped at the
        10 kHz value above 10 kHz, total boost capped at +12 dB). */
    static double targetDbAt (double freqHz, float lowVolumeDb) noexcept;

    /** Magnitude (dB) of a fitted Spec at `freqHz`, using the exact biquad
        cascade the audio thread runs. */
    static double specDbAt (const Spec& spec, double freqHz, double sampleRate) noexcept;

private:
    static constexpr int sectionCount = 4; // low shelf, peak, high shelf, rumble high-pass

    /** Fills `out` with the cascade for `spec` at `sampleRate` (the same
        sections specDbAt uses, so tests measure the real filter). */
    static void buildSections (const Spec& spec, double sampleRate, std::array<Biquad, sectionCount>& out) noexcept;

    static bool isZeroSpec (const Spec& spec) noexcept;

    /** fitSpec with a per-step memo (control thread). A fit is ~13 ms on a desktop core, several times that on the
        board, and the UI refits on every slider move; the slider steps 0.5 dB over 0..30, so each of the 61 steps
        is fitted once per sample rate and dragging is free afterwards. Off-grid values are fitted directly. */
    Spec cachedFit (float lowVolumeDb, double sampleRate);

    // Control-thread state.
    double sampleRate = 0.0;
    float lowVolumeDb = 0.0f;
    DeferredReclaimer<Spec> coeffSlot;
    static constexpr int fitCacheSize = 61; // 0..30 dB in 0.5 dB steps
    std::array<Spec, fitCacheSize> fitCache {};
    std::array<bool, fitCacheSize> fitCached {};
    double fitCacheRate = 0.0;

    // Audio-thread state.
    std::array<juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear>, 8> smoothed;
    std::array<std::array<Biquad, sectionCount>, maxChannels> live;
    uint32_t lastChannelMask = 0;
    const Spec* applied = nullptr;
};

} // namespace openguitarmultifx
