#include "GibsonEH150StyleAmplifierProcessor.h"
#include "PotTaper.h"
#include "DualMono.h"
#include "IconKit.h"
#include "TubeAmpCommon.h"
#include "KneeAdaa.h"

#include <IconData.h>

namespace openguitarmultifx
{

namespace
{
    using namespace tubeamp;

    /** The 6SQ7 is the octal high-mu triode (mu ~ 100) the 12AX7/ECC83 descends from, so Koren's ECC83 curve family
        with the perveance scaled down to the 6SQ7's published point (0.9 mA at 250 V / -2 V, rp ~ 91k -- the 12AX7
        draws ~1.2 mA there with rp ~ 62k). */
    KorenTriode::Parameters triode6SQ7()
    {
        KorenTriode::Parameters p;
        p.kg1 = 1410.0;
        return p;
    }

    /** The 6N7 is a twin triode with mu ~ 35, much beefier than a 12AX7: lower mu, higher perveance. Fitted to its
        published operating region (~9 mA at 250 V / -5 V) rather than copied from a datasheet set. */
    KorenTriode::Parameters triode6N7()
    {
        KorenTriode::Parameters p;
        p.mu = 35.0;
        p.kg1 = 1500.0;
        return p;
    }

    /** ONE 6L6 (the original 19 W 6L6G/GA; Koren's 6L6GC defaults are the same curve family). */
    KorenPentode::Parameters pentode6L6()
    {
        KorenPentode::Parameters p; // Koren's 6L6GC defaults
        return p;
    }

    constexpr double cgp = 1.7e-12;

    // Supply, from the factory "EH-150 LATER" drawing (docs/circuits/GibsonEH150.md): 5U4 -> 10 uF -> the 750 ohm
    // speaker FIELD COIL as the choke -> 10 uF + 20k 20 W bleeder = the node that feeds BOTH the output transformer
    // centre tap and the 6L6 screens -> 10k -> 10 uF (6N7 plates) -> 100k -> 10 uF (6SQ7 plates). The transformer
    // voltage is not on the drawing: the open-circuit peak below is estimated for ~330 V at the plates.
    constexpr double transformerPeak = 470.0;
    constexpr double rectifierR = 150.0;
    constexpr double reservoir = 10.0e-6;
    constexpr double fieldCoilR = 750.0;
    constexpr double plateNodeCap = 10.0e-6;
    constexpr double bleeder = 20.0e3;
    constexpr double piDropR = 10.0e3, preDropR = 100.0e3, decouplingCap = 10.0e-6;
    constexpr double platesNominal = 330.0;      // initial guess only
    constexpr double idlePlateCurrent = 0.045;   // per output tube, plate + screen (initial guess; prepare() iterates)
    // Small-signal stage currents through the decoupling resistors, measured on the full model at idle (the mic
    // channel's first 6SQ7, not in the guitar path, still draws its ~0.4 mA through the 100k).
    constexpr double piCurrent = 0.0030;
    constexpr double preCurrent = 0.0011;

    constexpr double otPrimary = 5000.0;
    constexpr double primaryHalfL = 7.0;
    constexpr double couplingHalves = 0.9995;
    constexpr double couplingSecondary = 0.999;
    constexpr double primaryHalfResistance = 80.0;
    constexpr double secondaryResistance = 0.2;
    constexpr double speakerEddyLoss = 150.0;
    constexpr double speakerNominal[3] = { 4.0, 8.0, 16.0 };
    constexpr int matchedSpeaker = 1; // the 8 ohm tap

    // ---- reduced-order power stage: calibration data, EH150_POWERCAL in the test file ----
    // Plate rail vs. the preamp-signal drive PEAK (Volume 1, Power Drive max, 8 ohm), fitted against the full
    // reference model. The cathode-biased pair draws a near-constant current, so the field-coil node sags only
    // ~25 V at full drive.
    constexpr int bmSagPoints = 9;
    constexpr double bmSagDrive[bmSagPoints] = { 0.05, 0.15, 0.40, 0.90, 1.80, 3.60, 7.00, 12.0, 18.0 };
    constexpr double bmSagRail[bmSagPoints] = { 325.0, 324.5, 323.4, 321.2, 317.4, 312.0, 306.6, 302.9, 300.7 };

    double sagRailLookup (double drivePeak) noexcept
    {
        if (drivePeak <= bmSagDrive[0])
            return bmSagRail[0];
        if (drivePeak >= bmSagDrive[bmSagPoints - 1])
            return bmSagRail[bmSagPoints - 1];
        int i = 0;
        while (i < bmSagPoints - 2 && bmSagDrive[i + 1] < drivePeak)
            ++i;
        const double t = (drivePeak - bmSagDrive[i]) / (bmSagDrive[i + 1] - bmSagDrive[i]);
        return bmSagRail[i] + t * (bmSagRail[i + 1] - bmSagRail[i]);
    }
}

namespace
{
// Alternates this amp's page-2 Cab selector offers -- the option ORDER must match
// between makeCabParam() (names) and the tails' setCabChoices() (profiles).
const tubeamp::CabOption* const cabAlts[] = { &tubeamp::cabs::greenback412, &tubeamp::cabs::v30_412, &tubeamp::cabs::jensen212 };
}

GibsonEH150StyleAmplifierProcessor::GibsonEH150StyleAmplifierProcessor()
{
    const juce::String px ("eh150_");
    auto make = [&] (const char* id, const char* name, float def)
    {
        return std::make_unique<juce::AudioParameterFloat> (px + id, name, juce::NormalisableRange<float> (0.0f, 1.0f), def);
    };
    auto volume = make ("volume", "Volume", 0.5f);
    auto tone = make ("tone", "Tone", 0.5f);
    auto power = make ("power", "Power Drive", 1.0f);
    auto bias = make ("bias", "Bias", 0.5f);
    auto feel = make ("tube_feel", "Tube Feel", 1.0f);
    auto output = make ("output", "Output", 0.5f);
    auto speaker = std::make_unique<juce::AudioParameterFloat> (
        px + "speaker", "Speaker", juce::NormalisableRange<float> (0.0f, 2.0f, 1.0f), (float) matchedSpeaker,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
        {
            return juce::String (speakerNominal[juce::jlimit (0, 2, juce::roundToInt (v))], 0) + " ohm";
        }));

    volumeParam = volume.get();
    toneParam = tone.get();
    powerParam = power.get();
    biasParam = bias.get();
    tubeFeelParam = feel.get();
    speakerParam = speaker.get();
    outputParam = output.get();

    auto group = std::make_unique<juce::AudioProcessorParameterGroup> ("gibson_eh150", "Gibson EH-150", "|", std::move (volume));
    group->addChild (std::move (tone));
    auto page2 = std::make_unique<juce::AudioProcessorParameterGroup> ("gibson_eh150_page2", "Page 2", "|", std::move (power));
    page2->addChild (std::move (bias));
    page2->addChild (std::move (feel));
    page2->addChild (std::move (speaker));
    page2->addChild (std::move (output));
    auto cab = tubeamp::makeCabParam ("gibson_eh150_cab", "1x12 Field", cabAlts);
    cabParam = cab.get();
    page2->addChild (std::move (cab));
    group->addChild (std::move (page2));
    parameters = std::move (group);
}

void GibsonEH150StyleAmplifierProcessor::buildChannel (Channel& ch)
{
    const auto gnd = NodalCircuit::ground;
    const double piNominal = platesNominal - piDropR * (piCurrent + preCurrent);
    const double preNominal = piNominal - preDropR * preCurrent;

    // ================================================================ supply: 5U4 -> 10 uF -> field coil -> plates + screens
    {
        auto& c = ch.supply;
        c.setIntegrationTheta (0.5);
        const auto vo = c.addNode();
        ch.sA = c.addNode();
        ch.sB = c.addNode();
        ch.srcVoc = c.addSource (vo, transformerPeak);
        ch.rRect = c.addResistor (vo, ch.sA, rectifierR);
        c.addCapacitor (ch.sA, gnd, reservoir);
        c.addResistor (ch.sA, ch.sB, fieldCoilR); // the speaker field coil is the filter choke
        c.addCapacitor (ch.sB, gnd, plateNodeCap);
        c.addResistor (ch.sB, gnd, bleeder);
        ch.iA = c.addCurrentSource (ch.sB, -2.0 * idlePlateCurrent);         // 6L6 plates AND screens: same node
        ch.iB = c.addCurrentSource (ch.sB, -(piCurrent + preCurrent));      // through the 10k to the 6N7 / 6SQ7 rails
        c.setInitialGuess (ch.sA, platesNominal + fieldCoilR * 0.11);
        c.setInitialGuess (ch.sB, platesNominal);
    }

    // ================================================================ preamp: Volume -> 6SQ7 (paralleled) -> Tone coupling
    {
        auto& c = ch.pre;
        const auto in = c.addNode();
        ch.pSrcIn = c.addSource (in, 0.0);
        const auto rail = c.addNode();
        ch.pSrcRail = c.addSource (rail, preNominal);

        // Instrument jack -> 100k -> 500k Volume, the wiper straight onto the 6SQ7 grid (no first stage: the guitar
        // gets ONE 6SQ7 before the phase inverter; the two-stage path is the microphone channel's).
        const auto top = c.addNode();
        c.addResistor (in, top, 100.0e3);
        const auto w = c.addNode();
        ch.rVolTop = c.addResistor (top, w, 250.0e3);
        ch.rVolBot = c.addResistor (w, gnd, 250.0e3);

        // The instrument 6SQ7 and the mic channel's second 6SQ7 share the 100k plate load and the 1k + 20 uF cathode.
        // The mic stage's grid sits on its Volume wiper (taken as fully down = grounded): it idles, so it still
        // halves the plate's source impedance and shares the cathode current.
        ch.pPlate2 = c.addNode();
        ch.pK2 = c.addNode();
        c.addTriode (ch.pPlate2, w, ch.pK2, triode6SQ7());
        c.addCapacitor (w, ch.pPlate2, cgp);
        c.addTriode (ch.pPlate2, gnd, ch.pK2, triode6SQ7());
        c.addCapacitor (ch.pPlate2, gnd, cgp);
        c.addResistor (rail, ch.pPlate2, 100.0e3);
        c.addResistor (ch.pK2, gnd, 1.0e3);
        c.addCapacitor (ch.pK2, gnd, 20.0e-6);
        c.setInitialGuess (ch.pPlate2, 0.55 * preNominal);
        c.setInitialGuess (ch.pK2, 1.0);
        ch.pPlate1 = ch.pPlate2;
        ch.pK1 = ch.pK2;

        // Tone: .1 in series with the 1 MEG Tone rheostat, bypassed by .00075, into the 6N7's 100k grid leak. At zero
        // R the coupling is flat; turning the R in starves the lows through the 100k while the .00075 keeps the top
        // (~2 kHz corner) -- a bass cut that reads as "treble".
        const auto t = c.addNode();
        ch.pOut = c.addNode();
        c.addCapacitor (ch.pPlate2, t, 0.1e-6);
        ch.rTone = c.addResistor (t, ch.pOut, 1.0e3);
        c.addCapacitor (ch.pPlate2, ch.pOut, 750.0e-12);
        c.addResistor (ch.pOut, gnd, 100.0e3);
        c.setInitialGuess (ch.pOut, 0.0);
    }

    // ================================================================ power: 6N7 paraphase -> 2x 6L6 cathode-biased PP, no NFB
    // the FULL reference netlist only (reducedOrder replaces all of this with behavioralPowerStage())
    if (! reducedOrder)
    {
        auto& c = ch.power;
        const auto rail = c.addNode(), piRail = c.addNode(), in = c.addNode();
        ch.wSrcRail = c.addSource (rail, platesNominal);
        ch.wSrcPi = c.addSource (piRail, piNominal);
        ch.wSrcIn = c.addSource (in, 0.0);

        // The preamp already carries the 100k grid leak; this is the tone network's source impedance (~ the paralleled
        // 6SQ7 plate, 100k || rp/2, in the coupling) that the 6N7 grid sees when it draws current on peaks.
        ch.wPiGrid = c.addNode();
        c.addResistor (in, ch.wPiGrid, 22.0e3);

        // Paraphase: both 6N7 halves on one UNBYPASSED 1k cathode, 100k plates. Plate A -> .1 -> upper 6L6 grid, whose
        // leak is 250k + 12,500 to ground; the 12,500 tap (1/21) is half B's grid, and plate B -> .1 -> the lower
        // 6L6 grid (250k leak).
        ch.wPiK = c.addNode();
        ch.wPiPlateA = c.addNode();
        ch.wPiPlateB = c.addNode();
        const auto tap = c.addNode();
        c.addTriode (ch.wPiPlateA, ch.wPiGrid, ch.wPiK, triode6N7());
        c.addTriode (ch.wPiPlateB, tap, ch.wPiK, triode6N7());
        c.addResistor (piRail, ch.wPiPlateA, 100.0e3);
        c.addResistor (piRail, ch.wPiPlateB, 100.0e3);
        c.addResistor (ch.wPiK, gnd, 1.0e3);
        c.setInitialGuess (ch.wPiPlateA, 0.6 * piNominal);
        c.setInitialGuess (ch.wPiPlateB, 0.6 * piNominal);
        c.setInitialGuess (ch.wPiK, 4.0);
        c.setInitialGuess (ch.wPiGrid, 0.0);
        c.setInitialGuess (tap, 0.0);

        ch.wGridA = c.addNode();
        ch.wGridB = c.addNode();
        c.addCapacitor (ch.wPiPlateA, ch.wGridA, 0.1e-6);
        c.addCapacitor (ch.wPiPlateB, ch.wGridB, 0.1e-6);
        c.addResistor (ch.wGridA, tap, 250.0e3);
        c.addResistor (tap, gnd, 12.5e3);
        c.addResistor (ch.wGridB, gnd, 250.0e3);
        c.setInitialGuess (ch.wGridA, 0.0);
        c.setInitialGuess (ch.wGridB, 0.0);

        // 6L6 cathodes tied together onto ONE unbypassed 200 ohm resistor (the Bias knob sweeps it); screens straight on
        // the plate node.
        ch.wPP1 = c.addNode();
        ch.wPP2 = c.addNode();
        ch.wK = c.addNode();
        ch.penA = c.addPentode (ch.wPP1, ch.wGridA, ch.wK, pentode6L6(), platesNominal);
        ch.penB = c.addPentode (ch.wPP2, ch.wGridB, ch.wK, pentode6L6(), platesNominal);
        ch.rBias = c.addResistor (ch.wK, gnd, 200.0);
        c.setInitialGuess (ch.wPP1, platesNominal - 2.0);
        c.setInitialGuess (ch.wPP2, platesNominal - 2.0);
        c.setInitialGuess (ch.wK, 18.0);

        // Winding capacitance / losses, same treatment as the other models.
        c.addCapacitor (ch.wPP1, ch.wPP2, 400.0e-12);
        c.addResistor (ch.wPP1, ch.wPP2, 4.0 * otPrimary);
        c.addCapacitor (ch.wPP1, gnd, 400.0e-12);
        c.addCapacitor (ch.wPP2, gnd, 400.0e-12);

        // Output transformer, centre tap on the plate rail, 8 ohm tap.
        const auto a1 = c.addNode(), a2 = c.addNode(), sw = c.addNode();
        c.addResistor (rail, a1, primaryHalfResistance);
        c.addResistor (rail, a2, primaryHalfResistance);
        const double turns = std::sqrt (otPrimary / speakerNominal[matchedSpeaker]) / 2.0;
        const double lh = primaryHalfL;
        const double ls = lh / (turns * turns);
        const double m12 = -couplingHalves * lh;
        const double mps = couplingSecondary * std::sqrt (lh * ls);
        c.addCoupledInductors ({ { a1, ch.wPP1 }, { a2, ch.wPP2 }, { sw, gnd } },
                               { lh,  m12, -mps,
                                 m12, lh,   mps,
                                 -mps, mps, ls });
        ch.wOut = c.addNode();
        c.addResistor (sw, ch.wOut, secondaryResistance);
        {
            const auto sm = speakerModel (speakerNominal[matchedSpeaker]);
            const auto na = c.addNode(), nbb = c.addNode();
            ch.rSpkRe = c.addResistor (ch.wOut, na, sm.re);
            ch.grpSpkLe = c.addCoupledInductors ({ { na, nbb } }, { sm.le });
            ch.rSpkEddy = c.addResistor (na, nbb, speakerEddyLoss);
            ch.rSpkRp = c.addResistor (nbb, gnd, sm.rp);
            ch.grpSpkLp = c.addCoupledInductors ({ { nbb, gnd } }, { sm.lp });
            ch.capSpkCp = c.addCapacitor (nbb, gnd, sm.cp);
        }
        c.setInitialGuess (a1, platesNominal);
        c.setInitialGuess (a2, platesNominal);
    }
}

void GibsonEH150StyleAmplifierProcessor::updatePots (const Knobs& k)
{
    lastKnobs = k;
    const double volBottom = juce::jmax (1.0, 500.0e3 * pots::audio (k.volume));
    // Tone up = brighter = more of the 1 MEG rheostat in series with the .1 (the .00075 then carries the top alone).
    const double toneR = 1.0e3 + 1.0e6 * pots::audio (k.tone);
    // Bias knob sweeps the shared, unbypassed 6L6 cathode resistor around the drawing's 200 ohm (knob up = smaller R =
    // hotter idle, matching the fixed-bias amps' "up = hotter" convention).
    const double cathodeR = 300.0 - 200.0 * k.bias;
    const double rectifier = rectifierR * (0.05 + 0.95 * k.tubeFeel);

    for (auto& ch : channels)
    {
        ch.pre.setResistance (ch.rVolTop, juce::jmax (1.0, 500.0e3 - volBottom));
        ch.pre.setResistance (ch.rVolBot, volBottom);
        ch.pre.setResistance (ch.rTone, toneR);
        if (! reducedOrder)
            ch.power.setResistance (ch.rBias, cathodeR);
        ch.supply.setResistance (ch.rRect, rectifier);
    }
    if (appliedSpeaker != k.speaker && ! resistiveLoadForced && ! reducedOrder)
    {
        for (auto& ch : channels)
            applySpeaker (ch, k.speaker);
        appliedSpeaker = k.speaker;
    }

    // reducedOrder: the fitted speaker response is baked into the behavioural stage at the matched tap; the
    // loudness-vs-load approximation stands in for the load sweep, same as the Bassman model.
    speakerGain = std::pow (speakerNominal[juce::jlimit (0, 2, k.speaker)] / speakerNominal[matchedSpeaker], -0.8);
}

void GibsonEH150StyleAmplifierProcessor::applySpeaker (Channel& ch, int index) const
{
    if (resistiveLoadForced || reducedOrder)
        return;
    const double nominal = speakerNominal[juce::jlimit (0, 2, index)];
    const auto sm = speakerModel (nominal);
    ch.power.setResistance (ch.rSpkRe, sm.re);
    ch.power.setResistance (ch.rSpkRp, sm.rp);
    ch.power.setResistance (ch.rSpkEddy, speakerEddyLoss * nominal / speakerNominal[matchedSpeaker]);
    ch.power.setCapacitance (ch.capSpkCp, sm.cp);
    ch.power.setInductorInverse (ch.grpSpkLe, 1.0 / sm.le);
    ch.power.setInductorInverse (ch.grpSpkLp, 1.0 / sm.lp);
}

void GibsonEH150StyleAmplifierProcessor::debugSetResistiveLoad (double ohms)
{
    if (reducedOrder)
        return;
    for (auto& ch : channels)
    {
        ch.power.setResistance (ch.rSpkRe, ohms);
        ch.power.setResistance (ch.rSpkRp, 1.0e-3);
        ch.power.setResistance (ch.rSpkEddy, 1.0e9);
        ch.power.setInductorInverse (ch.grpSpkLe, { 1.0e6 });
        ch.power.setInductorInverse (ch.grpSpkLp, { 1.0 });
        ch.power.setCapacitance (ch.capSpkCp, 1.0e-9);
    }
    appliedSpeaker = -2;
    resistiveLoadForced = true;
}

void GibsonEH150StyleAmplifierProcessor::recover (Channel& ch) const
{
    ++recoveries;
    ch.pre.restoreDynamicState (ch.preRest);
    ch.power.restoreDynamicState (ch.powerRest);
    ch.supply.restoreDynamicState (ch.supplyRest);
    ch.sumPlate = 0.0;
    ch.sumScreen = 0.0;
    ch.sumCount = 0;
    ch.failStreak = 0;
    ch.alignOutput = true;
}

void GibsonEH150StyleAmplifierProcessor::updateSupply (Channel& ch) const
{
    const double n = (double) juce::jmax (1, ch.sumCount);
    if (ch.sumCount > 0)
        ch.supply.setCurrentSource (ch.iA, -juce::jlimit (0.0, 0.6, (ch.sumPlate + ch.sumScreen) / n));
    ch.supply.solveSample();
    ch.sumPlate = 0.0;
    ch.sumScreen = 0.0;
    ch.sumCount = 0;

    // Plates and screens share the node after the field coil.
    const double plates = juce::jlimit (0.0, 600.0, ch.supply.voltage (ch.sB));
    if (! reducedOrder)
    {
        ch.power.setSource (ch.wSrcRail, plates);
        ch.power.setPentodeScreen (ch.penA, plates);
        ch.power.setPentodeScreen (ch.penB, plates);
    }
    // 10k / 10 uF to the 6N7 plates, then 100k / 10 uF to the 6SQ7s: fixed idle drops, filtered at the RC rates.
    const double piTarget = plates - piDropR * (piCurrent + preCurrent);
    const double dt = (double) supplyInterval / juce::jmax (1.0, sampleRate);
    ch.piRail += (1.0 - std::exp (-dt / (piDropR * decouplingCap))) * (piTarget - ch.piRail);
    ch.preRail += (1.0 - std::exp (-dt / (preDropR * decouplingCap))) * (ch.piRail - preDropR * preCurrent - ch.preRail);
    if (! reducedOrder)
        ch.power.setSource (ch.wSrcPi, ch.piRail);
    ch.pre.setSource (ch.pSrcRail, ch.preRail);
}

double GibsonEH150StyleAmplifierProcessor::preampOutput (const Channel& ch) const noexcept
{
    return ch.pre.voltage (ch.pOut) - ch.outDc;
}

double GibsonEH150StyleAmplifierProcessor::behavioralPowerStage (Channel& ch, double driveVoltage) const noexcept
{
    constexpr double attackMs = 10.0, releaseMs = 80.0; // 5U4G sag is slow both ways
    const double absDrive = std::abs (driveVoltage);
    const double tauMs = absDrive > ch.bmEnvelope ? attackMs : releaseMs;
    const double coeff = 1.0 - std::exp (-1.0 / (0.001 * tauMs * juce::jmax (1.0, sampleRate)));
    ch.bmEnvelope += coeff * (absDrive - ch.bmEnvelope);
    // reducedOrder folds the power-only controls into the fit (same recipe as the
    // big-iron amps): tube feel scales sag depth, bias shifts the knee's operating
    // point, presence scales the HF shelf, focus tightens the low-end sag — all
    // centred on the shipped defaults so the calibrated noon response is unchanged.
    const double feel = juce::jlimit (0.0, 1.0, (double) lastKnobs.tubeFeel);
    ch.bmRail = bmSagRail[0] - feel * (bmSagRail[0] - sagRailLookup (ch.bmEnvelope));

    const double asym = 0.3 * (juce::jlimit (0.0, 1.0, (double) lastKnobs.bias) - 0.5) * bmYmax;
    const double drive = driveVoltage + asym;
    const double k = ch.bmRail * bmYmax / bmGain0;
    const auto knee = [&] (double x) { return bmYmax * x / std::pow (1.0 + std::pow (x, bmKneeN), 1.0 / bmKneeN); };
    // signed odd saturator: copysign(knee(|x|), x) — the unsigned knee difference would
    // reverse the waveform near zero for off-centre bias (review BUG_0001).
    const auto f = [&] (double x) { const double ux = std::abs (x) / juce::jmax (1.0e-9, k);
                                    return std::copysign (knee (ux), x); };
    // E02.1: first-order ADAA on the static knee for the signal term (KneeAdaa.h, docs/circuits/Oversampling.md);
    // the constant bias term stays a plain evaluation. kneeAdaa = false keeps the direct curve for A/B tests.
    double fDrive;
    if (kneeAdaa)
    {
        const double u = drive / juce::jmax (1.0e-9, k);
        fDrive = bmYmax * tubeamp::KneeAdaa::forKnee<(int) (bmKneeN * 10.0 + 0.5)>().step (ch.bmPrevU, u);
        ch.bmPrevU = u;
    }
    else
        fDrive = f (drive);
    const double raw = (fDrive - f (drive - driveVoltage)) * ch.bmRail;

    const double shelfCoeff = 1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * bmShelfHz / juce::jmax (1.0, sampleRate));
    ch.bmToneState += shelfCoeff * (raw - ch.bmToneState);
    const double hfGain = bmShelfHfGain;
    ch.bmOutput = ch.bmTail.process (ch.bmToneState + hfGain * (raw - ch.bmToneState));
    return ch.bmOutput;
}

double GibsonEH150StyleAmplifierProcessor::debugVoltage (Probe p) const noexcept
{
    const auto& ch = channels[0];
    switch (p)
    {
        case Probe::stage1Plate: return ch.pre.voltage (ch.pPlate1);
        case Probe::stage1Cathode: return ch.pre.voltage (ch.pK1);
        case Probe::stage2Plate: return ch.pre.voltage (ch.pPlate2);
        case Probe::stage2Cathode: return ch.pre.voltage (ch.pK2);
        case Probe::toneOut: return ch.pre.voltage (ch.pOut);
        case Probe::piPlateA: return reducedOrder ? 0.0 : ch.power.voltage (ch.wPiPlateA);
        case Probe::piPlateB: return reducedOrder ? 0.0 : ch.power.voltage (ch.wPiPlateB);
        case Probe::piCathode: return reducedOrder ? 0.0 : ch.power.voltage (ch.wPiK);
        case Probe::powerGridA: return reducedOrder ? 0.0 : ch.power.voltage (ch.wGridA);
        case Probe::powerGridB: return reducedOrder ? 0.0 : ch.power.voltage (ch.wGridB);
        case Probe::powerPlateA: return reducedOrder ? 0.0 : ch.power.voltage (ch.wPP1);
        case Probe::powerPlateB: return reducedOrder ? 0.0 : ch.power.voltage (ch.wPP2);
        case Probe::powerCathode: return reducedOrder ? 0.0 : ch.power.voltage (ch.wK);
        case Probe::speaker: return reducedOrder ? ch.bmOutput : ch.power.voltage (ch.wOut);
        case Probe::biasNode: return reducedOrder ? 0.0 : ch.power.voltage (ch.wK);
    }
    return 0.0;
}

double GibsonEH150StyleAmplifierProcessor::plateCurrentA() const noexcept
{
    return reducedOrder ? 0.0 : channels[0].power.pentodePlateCurrent (channels[0].penA);
}

double GibsonEH150StyleAmplifierProcessor::plateCurrentB() const noexcept
{
    return reducedOrder ? 0.0 : channels[0].power.pentodePlateCurrent (channels[0].penB);
}

void GibsonEH150StyleAmplifierProcessor::prepare (double newSampleRate, int, int)
{
    if (juce::exactlyEqual (sampleRate, newSampleRate) && sampleRate > 0.0)
        return;
    sampleRate = newSampleRate;
    tubeamp::KneeAdaa::forKnee<(int) (bmKneeN * 10.0 + 0.5)>(); // build the knee table here, never on the audio thread

    resistiveLoadForced = false;
    for (auto& ch : channels)
    {
        ch = Channel {};
        buildChannel (ch);
        ch.bmTail.setCabChoices (cabParam, cabAlts);
        ch.bmTail.prepare (sampleRate, voicings::classAChime, 1.0 / outputScale);
    }

    auto setup = [&] (juce::SmoothedValue<float>& sv, juce::AudioParameterFloat* p, double seconds)
    {
        sv.reset (newSampleRate, seconds);
        sv.setCurrentAndTargetValue (p != nullptr ? p->get() : 0.0f);
    };
    setup (smoothedVolume, volumeParam, 0.02);
    setup (smoothedTone, toneParam, 0.02);
    setup (smoothedPower, powerParam, 0.02);
    setup (smoothedBias, biasParam, 0.05);
    setup (smoothedFeel, tubeFeelParam, 0.05);
    setup (smoothedOutput, outputParam, 0.02);

    appliedSpeaker = -1;
    updatePots ({ volumeParam->get(), toneParam->get(), powerParam->get(), biasParam->get(), tubeFeelParam->get(),
                  juce::roundToInt (speakerParam->get()) });

    dcOk = true;
    for (auto& ch : channels)
    {
        const double supplyRate = newSampleRate / (double) supplyInterval;
        bool passOk = true;
        double ipRun = 2.0 * idlePlateCurrent, isRun = 0.0;
        for (int pass = 0; pass < 10; ++pass)
        {
            ch.supply.setCurrentSource (ch.iA, -(ipRun + isRun));
            ch.supply.setCurrentSource (ch.iB, -(piCurrent + preCurrent));
            ch.supply.setSource (ch.srcVoc, transformerPeak);
            passOk = ch.supply.prepare (supplyRate);
            const double plates = ch.supply.voltage (ch.sB);
            const double screens = plates;
            ch.piRail = plates - piDropR * (piCurrent + preCurrent);
            ch.preRail = ch.piRail - preDropR * preCurrent;

            ch.pre.setSource (ch.pSrcRail, ch.preRail);
            passOk = ch.pre.prepare (newSampleRate) && passOk;

            if (! reducedOrder)
            {
                ch.power.setSource (ch.wSrcIn, 0.0);
                ch.power.setSource (ch.wSrcRail, plates);
                ch.power.setSource (ch.wSrcPi, ch.piRail);
                ch.power.setPentodeScreen (ch.penA, screens);
                ch.power.setPentodeScreen (ch.penB, screens);
                passOk = ch.power.prepare (newSampleRate) && passOk;
                ch.power.solveSample();
                double ipA = 0.0, ipB = 0.0, isA = 0.0, isB = 0.0;
                ch.power.pentodeCurrents (ch.penA, ipA, isA);
                ch.power.pentodeCurrents (ch.penB, ipB, isB);
                ipRun += 0.5 * ((ipA + ipB) - ipRun);
                isRun += 0.5 * ((isA + isB) - isRun);
            }
            else
            {
                ch.power.prepare (newSampleRate); // empty circuit in reducedOrder -- prepared so saveDynamicState() is well-defined
            }
        }
        dcOk = passOk && dcOk;
        ch.outDc = ch.pre.voltage (ch.pOut);
        ch.pre.saveDynamicState (ch.preRest);
        ch.power.saveDynamicState (ch.powerRest);
        ch.supply.saveDynamicState (ch.supplyRest);
        ch.failStreak = 0;
    }
    updatePots (lastKnobs);

    controlCounter = 0;
    sampleCount = 0;
    failureCount = 0;
    shortcut.reset();
}

void GibsonEH150StyleAmplifierProcessor::process (juce::AudioBuffer<float>& buffer)
{
    if (sampleRate <= 0.0)
        return;

    const int numSamples = buffer.getNumSamples();
    const int solveChannels = shortcut.begin (channels, buffer, sampleRate);

    smoothedVolume.setTargetValue (volumeParam->get());
    smoothedTone.setTargetValue (toneParam->get());
    smoothedPower.setTargetValue (powerParam->get());
    smoothedBias.setTargetValue (biasParam->get());
    smoothedFeel.setTargetValue (tubeFeelParam->get());
    smoothedOutput.setTargetValue (outputParam->get());
    const int speakerChoice = juce::roundToInt (speakerParam->get());

    for (int i = 0; i < numSamples; ++i)
    {
        const float vo = smoothedVolume.getNextValue();
        const float tn = smoothedTone.getNextValue();
        const float pw = smoothedPower.getNextValue();
        const float bi = smoothedBias.getNextValue();
        const float fe = smoothedFeel.getNextValue();
        const float ou = smoothedOutput.getNextValue();

        if (++controlCounter >= controlInterval)
        {
            controlCounter = 0;
            updatePots ({ vo, tn, pw, bi, fe, speakerChoice });
        }

        const double masterGain = juce::jmax (0.002, pots::audio ((double) pw));
        const double outDb = ou < 0.5f ? ((double) ou - 0.5) * 60.0 : ((double) ou - 0.5) * 24.0;
        const double outGain = std::pow (10.0, outDb / 20.0);

        for (int chIdx = 0; chIdx < solveChannels; ++chIdx)
        {
            auto& ch = channels[(size_t) chIdx];
            auto* data = buffer.getWritePointer (chIdx);

            const double x = std::isfinite (data[i]) ? inputLimit ((double) data[i]) : 0.0;
            ch.pre.setSource (ch.pSrcIn, x);
            const bool okPre = ch.pre.solveSample();

            // reducedOrder: ch.power is empty, nothing to solve; the behavioural stage takes the drive directly.
            const double drive = masterGain * preampOutput (ch);
            bool okPower = true;
            if (! reducedOrder)
            {
                ch.power.setSource (ch.wSrcIn, drive);
                okPower = ch.power.solveSample();
                double ipA, ipB, isA, isB;
                ch.power.pentodeCurrents (ch.penA, ipA, isA);
                ch.power.pentodeCurrents (ch.penB, ipB, isB);
                ch.sumPlate += ipA + ipB;
                ch.sumScreen += isA + isB;
                ++ch.sumCount;
            }
            bool ok = okPre && okPower;
            if (chIdx == 0)
            {
                failuresPre += okPre ? 0 : 1;
                failuresPower += okPower ? 0 : 1;
            }

            if (++ch.supplyCounter >= supplyInterval)
            {
                ch.supplyCounter = 0;
                updateSupply (ch);
            }

            const double speakerVolts = reducedOrder ? behavioralPowerStage (ch, drive) : ch.power.voltage (ch.wOut);
            constexpr double saneLimit = 60.0;
            const bool sane = std::isfinite (speakerVolts) && std::abs (speakerVolts) < saneLimit;
            ok = ok && sane;

            if (ok)
            {
                ch.failStreak = 0;
                if (++ch.restRefreshCounter >= restRefreshInterval)
                {
                    ch.restRefreshCounter = 0;
                    ch.pre.saveDynamicState (ch.preRest);
                    ch.power.saveDynamicState (ch.powerRest);
                    ch.supply.saveDynamicState (ch.supplyRest);
                }
            }
            else if (++ch.failStreak >= 4)
            {
                recover (ch);
                ch.restRefreshCounter = 0;
            }

            double out = ch.lastEmitted;
            if (sane)
            {
                out = speakerVolts * (reducedOrder ? outputScale : fullOutputScale) * outGain * speakerGain;
                if (ch.alignOutput)
                {
                    ch.declick = ch.lastEmitted - out;
                    ch.alignOutput = false;
                }
                out += ch.declick;
                ch.declick *= declickDecay;
            }
            ch.lastEmitted = out;
            data[i] = (float) out;

            if (chIdx == 0)
            {
                ++sampleCount;
                lastSampleOk = ok;
                if (! ok)
                    ++failureCount;
            }
        }
    }

    shortcut.end (buffer);
}

void GibsonEH150StyleAmplifierProcessor::drawIcon (juce::Graphics& g, juce::Rectangle<float> b) const
{
    static const std::unique_ptr<juce::Drawable> svg = icon::loadSvg (IconData::amp_svg, IconData::amp_svgSize);
    icon::drawSvg (g, b, svg.get());
}

} // namespace openguitarmultifx
