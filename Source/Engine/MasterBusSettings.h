#pragma once

#include "MasterEq.h"

#include <juce_core/juce_core.h>

namespace openguitarmultifx::masterbus
{

/** The calibrated output makeup (dB) applied at the device boundary for a FRESH
    install -- a linear, tone-neutral gain folded into the master-gain reference
    so that a nominal guitar (0.30 peak, i.e. the -20 dBFS-RMS reference the
    unity calibration uses) leaves the app at a healthy level for the interface.
    Measured (Tests/OutputLevelTests.cpp, 2026-12-08): amp + cab chains peak at
    -13.7..-16.1 dBFS at unity (cabs take 3-6 dB off the bypass level), so +8 dB
    lands them at -5.7..-8.1 dBFS -- clear of the limiter's -1.1 dBFS ceiling. It is a
    reference, not a user knob: master-bus gain stays dB-relative-to-reference,
    so the FooterBar master knob keeps the exact meaning it always had. */
constexpr float kDefaultMakeupDb = 8.0f;

/** The master bus state (output gain + the free-form EQ band list + the
    output makeup reference), remembered across launches in one small XML file
    under the same `userApplicationDataDirectory/OpenGuitarMultiFx` base as
    inputgain.txt / the tuning file -- app-level, NOT inside a preset: the
    master section trims the room/monitoring chain the whole rig plays through,
    so it must survive a preset switch the same way the interface's input gain
    does. See InputGainSettings.h / TuningSettings.h for the convention.

    Migration rule for `makeupDb` (see loadState): the attribute only exists in
    files written by this version or later. A file WITHOUT it predates the
    makeup reference and ADOPTS kDefaultMakeupDb, exactly like a fresh install
    (decided 2026-12-08: existing rigs were the ones sending too little level to
    the interface). Its saved gainDb, limiter and bands are kept untouched, so
    the only audible change is kDefaultMakeupDb more output level. Once
    saveState writes the attribute, the value is pinned: a later retune of
    kDefaultMakeupDb does not move a user who already has one. */
struct State
{
    float gainDb = 0.0f;
    std::vector<MasterEqBand> bands;
    bool limiter = true; // output peak limiter (OutputLimiter.h)
    float makeupDb = kDefaultMakeupDb;
    float lowVolumeDb = 0.0f; // low-volume loudness compensation amount, 0..30, 0 = off
};

inline juce::File settingsFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("OpenGuitarMultiFx")
               .getChildFile ("master_bus.xml");
}

inline MasterEqBand::Type typeFromName (const juce::String& name)
{
    for (int i = 0; i < 6; ++i)
        if (name == MasterEq::displayName (MasterEq::typeForIndex (i)))
            return MasterEq::typeForIndex (i);
    return MasterEqBand::Type::peak;
}

inline const char* typeName (MasterEqBand::Type type) { return MasterEq::displayName (type); }

inline State loadState (const juce::File& file)
{
    State state;
    if (! file.existsAsFile())
        return state; // fresh install: the default makeup reference applies

    const auto xml = juce::XmlDocument::parse (file.loadFileAsString());
    if (xml == nullptr || ! xml->hasTagName ("MasterBus"))
        return state;

    state.gainDb = juce::jlimit (-60.0f, 12.0f, (float) xml->getDoubleAttribute ("gainDb", 0.0));
    state.limiter = xml->getBoolAttribute ("limiter", true);
    // A pre-makeup file adopts the calibrated reference (see State's migration rule); its gainDb/bands/limiter are
    // kept as saved, so the user hears the same tone, kDefaultMakeupDb louder.
    state.makeupDb = xml->hasAttribute ("makeupDb")
                         ? juce::jlimit (-24.0f, 24.0f, (float) xml->getDoubleAttribute ("makeupDb", 0.0))
                         : kDefaultMakeupDb;
    state.lowVolumeDb = juce::jlimit (0.0f, 30.0f, (float) xml->getDoubleAttribute ("lowVolumeDb", 0.0));

    for (auto* bandXml : xml->getChildIterator())
    {
        if (! bandXml->hasTagName ("Band"))
            continue;
        MasterEqBand band;
        band.type = typeFromName (bandXml->getStringAttribute ("type"));
        band.freqHz = juce::jlimit (10.0f, 22000.0f, (float) bandXml->getDoubleAttribute ("freq", 1000.0));
        band.gainDb = juce::jlimit (-24.0f, 24.0f, (float) bandXml->getDoubleAttribute ("gain", 0.0));
        band.q = juce::jlimit (0.1f, 24.0f, (float) bandXml->getDoubleAttribute ("q", 1.0));
        band.slopeDbOct = bandXml->getIntAttribute ("slope", 12);
        band.enabled = bandXml->getBoolAttribute ("enabled", true);
        state.bands.push_back (band);
        if (state.bands.size() >= MasterEq::maxBands)
            break;
    }
    return state;
}

inline State loadState() { return loadState (settingsFile()); }

inline void saveState (const State& state, const juce::File& file)
{
    juce::XmlElement xml ("MasterBus");
    xml.setAttribute ("gainDb", juce::String (state.gainDb, 2));
    xml.setAttribute ("limiter", state.limiter);
    xml.setAttribute ("makeupDb", juce::String (state.makeupDb, 2));
    xml.setAttribute ("lowVolumeDb", juce::String (state.lowVolumeDb, 2));

    for (const auto& band : state.bands)
    {
        auto* bandXml = xml.createNewChildElement ("Band");
        bandXml->setAttribute ("type", typeName (band.type));
        bandXml->setAttribute ("freq", juce::String (band.freqHz, 2));
        bandXml->setAttribute ("gain", juce::String (band.gainDb, 2));
        bandXml->setAttribute ("q", juce::String (band.q, 3));
        bandXml->setAttribute ("slope", band.slopeDbOct);
        bandXml->setAttribute ("enabled", band.enabled);
    }

    file.getParentDirectory().createDirectory();
    file.replaceWithText (xml.toString());
}

inline void saveState (const State& state) { saveState (state, settingsFile()); }

} // namespace openguitarmultifx::masterbus
