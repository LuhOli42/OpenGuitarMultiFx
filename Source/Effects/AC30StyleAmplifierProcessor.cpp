#include "AC30StyleAmplifierProcessor.h"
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

    // ---- supply (docs/circuits/AC30TopBoost.md, "Power supply"). 5AR4 rectifier, 20H/100mA choke (both printed);
    // the main B+ voltage itself is NOT printed on this sheet. A real AC30's EL84 plates sit ~315-340 V,
    // not 400 V (the commonly-published figure the doc assumed -- too much clean headroom, part of the
    // "too much gain" report). The preamp's own decoupled tap (290 V) IS printed. ----
    constexpr double railPlatesNominal = 330.0;
    constexpr double preampTapFraction = 290.0 / 330.0; // the printed +290 V preamp tap
    constexpr double rectifierResistance = 130.0; // assumed: a 5AR4 is lower-drop than an EZ81
    constexpr double chokeResistance = 120.0;     // assumed (not printed)
    constexpr double chokeInductance = 20.0;      // H, printed

    // ---- reduced-order power stage: calibration data, A30_POWERCAL in the test file ----
    constexpr int bmSagPoints = 14;
    constexpr double bmSagDrive[bmSagPoints] = { 0.02, 0.05, 0.1, 0.2, 0.4, 0.7, 1.1, 1.6, 2.2, 3.0, 4.0, 5.2, 6.6, 8.2 };
    constexpr double bmSagRail[bmSagPoints]  = { 330.0, 330.0, 330.0, 329.8, 329.5, 328.8, 327.7, 325.9, 323.2, 319.4, 314.1, 306.9, 297.8, 287.1 };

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

    // ---- tubes ----
    KorenTriode::Parameters triode12AX7() { return {}; } // Koren's ECC83 set

    /** The PI's own 12AX7. History, so nobody re-derives it: an earlier reference had kg1 softened 6x, first
        (2026-09-29) to quench a silent-input oscillation that turned out to be two real bugs (a plate shunt +
        missing preamp decoupling), then kept because the model then delivered ~42 V rms (~110 W) at full
        drive -- but that was with the WRONG 400 V B+. With the rail corrected to the real ~330 V the physical
        published set is used again; the 6x softening made the PI/power section compress far too early, which
        was the audible "high input is super higain" report. */
    KorenTriode::Parameters triode12AX7Pi()
    {
        return triode12AX7();
    }

    /** EL84 (6BQ5), same published Koren SPICE fit as the AC15's own (mu 16, Kg1 570, Kg2 4200, Kp 50, Kvb 24,
        Ex 1.35) with `kg1` corrected to the datasheet (below). A PAIR (two tubes in
        parallel on the same nodes -- confirmed on the drawing: this amp uses FOUR EL84s as two parallel pairs, not
        two singles) is one tube with twice the current (kg1/kg2 halved, grid conductance doubled, arc resistance
        halved) -- same trick as the Marshall amps' own EL34 pairs. */
    KorenPentode::Parameters pentodeEL84Pair()
    {
        KorenPentode::Parameters p;
        p.mu = 16.0;
        p.ex = 1.35;
        // kg1 1140, not the published fit's 570: with 570 the model draws ~103 mA at the datasheet point (Va = Vg2 =
        // 250 V, Vg1 = -7.3 V, 48 mA), twice a real EL84 -- the AC30 then idled each tube at ~75 mA (24 W, double
        // the rating) with 14.7 V on the cathode, where a real one sits near 10-11 V. 1140 gives ~51 mA there; the
        // screen current (kg2) already matched.
        p.kg1 = 1140.0 / 2.0;
        p.kg2 = 4200.0 / 2.0;
        p.kp = 50.0;
        p.kvb = 24.0;
        p.grid.Gg *= 2.0;
        p.arcResistance /= 2.0;
        return p;
    }

    constexpr double cgp = 1.7e-12; // grid-plate (Miller) capacitance of a 12AX7 section

    // Output transformer: the real amp's own three secondary taps are printed directly (15 / 8 / 0 ohm) -- this
    // project's own 4/8/16 Speaker convention rounds 15 to 16. Plate-to-plate impedance/inductance are assumed (not
    // printed): four EL84s (two parallel pairs) want roughly half the single-pair AC15's own impedance.
    constexpr double primaryHalfInductance = 4.0;         // H per half (16 H plate to plate)
    constexpr double halfToSecondaryTurns = 7.906;        // (4000/16)^0.5 / 2
    constexpr double couplingHalves = 0.999;
    constexpr double couplingSecondary = 0.998;
    constexpr double primaryHalfResistance = 40.0;
    constexpr double secondaryResistance = 0.15;

    constexpr double speakerEddyLoss = 150.0;

    constexpr double speakerNominal[3] = { 4.0, 8.0, 16.0 };
    constexpr int matchedSpeaker = 2; // the real amp's own ~15 ohm tap, rounded to this project's 16 ohm

    constexpr double powerTheta = 0.9;
}

namespace
{
// Alternates this amp's page-2 Cab selector offers -- the option ORDER must match
// between makeCabParam() (names) and the tails' setCabChoices() (profiles).
const tubeamp::CabOption* const cabAlts[] = { &tubeamp::cabs::greenback412, &tubeamp::cabs::v30_412, &tubeamp::cabs::jensen212 };
}

AC30StyleAmplifierProcessor::AC30StyleAmplifierProcessor()
{
    auto input = std::make_unique<juce::AudioParameterFloat> (
        "a30_input", "Input", juce::NormalisableRange<float> (0.0f, 1.0f, 1.0f), 0.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
        { return juce::roundToInt (v) == 0 ? juce::String ("High") : juce::String ("Low"); }));
    auto make = [] (const char* id, const char* name, float def)
    {
        return std::make_unique<juce::AudioParameterFloat> (id, name, juce::NormalisableRange<float> (0.0f, 1.0f), def);
    };
    auto volume = make ("a30_volume", "Volume", 0.4f);
    auto treble = make ("a30_treble", "Treble", 0.5f);
    auto bass = make ("a30_bass", "Bass", 0.5f);
    auto cut = make ("a30_cut", "Cut", 0.5f);
    auto output = make ("a30_output", "Output", 0.5f);
    auto power = make ("a30_power", "Power Drive", 1.0f);
    auto bias = make ("a30_bias", "Bias", 0.5f);
    auto feel = make ("a30_tube_feel", "Tube Feel", 1.0f);
    auto speaker = std::make_unique<juce::AudioParameterFloat> (
        "a30_speaker", "Speaker", juce::NormalisableRange<float> (0.0f, 2.0f, 1.0f), (float) matchedSpeaker,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
        {
            return juce::String (speakerNominal[juce::jlimit (0, 2, juce::roundToInt (v))], 0) + " ohm";
        }));

    inputParam = input.get();
    volumeParam = volume.get();
    trebleParam = treble.get();
    bassParam = bass.get();
    cutParam = cut.get();
    outputParam = output.get();
    powerParam = power.get();
    biasParam = bias.get();
    tubeFeelParam = feel.get();
    speakerParam = speaker.get();

    auto group = std::make_unique<juce::AudioProcessorParameterGroup> (
        "ac30", "AC30", "|", std::move (input));
    group->addChild (std::move (volume));
    group->addChild (std::move (treble));
    group->addChild (std::move (bass));
    group->addChild (std::move (cut));
    auto page2 = std::make_unique<juce::AudioProcessorParameterGroup> ("ac30_page2", "Page 2", "|", std::move (power));
    page2->addChild (std::move (bias));
    page2->addChild (std::move (feel));
    page2->addChild (std::move (speaker));
    page2->addChild (std::move (output));
    auto cab = tubeamp::makeCabParam ("ac30_cab", "2x12 Alnico", cabAlts);
    cabParam = cab.get();
    page2->addChild (std::move (cab));
    group->addChild (std::move (page2));
    parameters = std::move (group);
}

namespace
{
    struct PreampBuild
    {
        int srcIn = 0, srcRail = 0, rVolTop = 0, rVolBot = 0;
        NodalCircuit::Node plate = 0, volOut = 0, follower = 0;
    };

    /** V1a (input gain stage) -> Volume -> V2a (second gain stage) -> V2b (cathode follower, DIRECT-COUPLED from
        V2a's own plate -- a plain wire on the real drawing, no capacitor). `followerDrop` is V2b's real DC drop
        (computed by the caller from a first pass with drop=0, then rebuilt -- same two-pass pattern the JCM800's
        own follower uses). */
    PreampBuild buildPreamp (NodalCircuit& c, double followerDrop)
    {
        const auto gnd = NodalCircuit::ground;
        PreampBuild b;
        const auto in = c.addNode();
        b.srcIn = c.addSource (in, 0.0);
        const auto rail = c.addNode();
        b.srcRail = c.addSource (rail, railPlatesNominal * preampTapFraction); // the printed +290 V preamp tap

        // V1a: 68k grid stopper (both High/Low jacks share this one grid), 1k5 cathode + 25 uF bypass, 220k plate.
        const auto g1 = c.addNode(), k1 = c.addNode();
        b.plate = c.addNode();
        c.addResistor (in, g1, 68.0e3);
        c.addResistor (g1, gnd, 1.0e6);
        c.addTriode (b.plate, g1, k1, triode12AX7());
        c.addCapacitor (g1, b.plate, cgp); // grid-plate (Miller) capacitance -- see V2a
        c.addResistor (k1, gnd, 1.5e3);
        c.addCapacitor (k1, gnd, 25.0e-6);
        c.addResistor (rail, b.plate, 220.0e3);
        c.setInitialGuess (b.plate, 250.0);
        c.setInitialGuess (k1, 1.2);

        // Coupling into Volume (500k log): 500 pF into the track top; the 100 pF is the pot's own
        // bright cap, track-top to WIPER on the drawing (it bridges the attenuating top segment, so
        // highs keep reaching V2a when the knob is down) -- it is NOT a shunt to ground.
        const auto volIn = c.addNode();
        c.addCapacitor (b.plate, volIn, 500.0e-12);
        b.volOut = c.addNode();
        b.rVolTop = c.addResistor (volIn, b.volOut, 500.0e3);
        b.rVolBot = c.addResistor (b.volOut, gnd, 500.0e3);
        c.addCapacitor (volIn, b.volOut, 100.0e-12);

        // V2a: 100k plate, 1k5 cathode + 25 uF bypass. The Volume wiper runs straight to this grid
        // (a plain wire on the drawing) -- the pot's own track is the grid leak, no series resistor.
        // DIRECT-COUPLED (a plain wire, confirmed on the drawing, no capacitor) into V2b's grid.
        const auto k2 = c.addNode();
        const auto plate2a = c.addNode();
        c.addTriode (plate2a, b.volOut, k2, triode12AX7());
        // Grid-plate (Miller) capacitance, ~100 pF effective at this stage's gain. It was missing from both preamp
        // stages (only the PI had it), so a clipping V2a switched between cutoff and saturation within one sample at
        // full Volume -- a sputtering square the real tube cannot make (2026-11-02, "fuzz falhando").
        c.addCapacitor (b.volOut, plate2a, cgp);
        c.addResistor (rail, plate2a, 100.0e3);
        c.addResistor (k2, gnd, 1.5e3);
        c.addCapacitor (k2, gnd, 25.0e-6);
        c.setInitialGuess (plate2a, 200.0);
        c.setInitialGuess (k2, 1.2);

        // V2b: cathode follower, direct-coupled from V2a's own plate (an ideal follower here, with the DC drop of
        // the real one) -- 56k cathode, unbypassed, confirmed on the drawing.
        b.follower = c.addNode();
        c.addFollower (plate2a, b.follower, followerDrop);
        return b;
    }
}

void AC30StyleAmplifierProcessor::buildChannel (Channel& ch)
{
    const auto gnd = NodalCircuit::ground;

    // ================================================================ supply
    {
        auto& c = ch.supply;
        c.setIntegrationTheta (0.5);
        const auto vo = c.addNode();
        ch.sA = c.addNode();
        const auto nl = c.addNode();
        ch.sB = c.addNode();

        ch.srcVoc = c.addSource (vo, railPlatesNominal);
        ch.rRect = c.addResistor (vo, ch.sA, rectifierResistance);
        c.addCapacitor (ch.sA, gnd, 16.0e-6);
        c.addResistor (ch.sA, nl, chokeResistance);
        c.addCoupledInductors ({ { nl, ch.sB } }, { chokeInductance });
        c.addCapacitor (ch.sB, gnd, 16.0e-6);

        ch.iA = c.addCurrentSource (ch.sA, -0.15);
        c.setInitialGuess (ch.sA, railPlatesNominal);
        c.setInitialGuess (nl, railPlatesNominal);
        c.setInitialGuess (ch.sB, railPlatesNominal);
    }

    // ================================================================ preamp: V1a -> Volume -> V2a -> V2b follower
    // The follower's DC drop needs V2a's own DC plate voltage, which doesn't depend on the follower: build once with
    // a placeholder drop, read the plate, solve the follower, build again (same two-pass pattern the JCM800 uses).
    {
        auto probe = buildPreamp (ch.pre, 0.0);
        ch.pre.prepare (48000.0);
        // V2a's own plate is not separately exposed on PreampBuild (only the follower's DC matters downstream), so
        // read it via the follower's own input side voltage before the ideal-follower stamp: the follower's own
        // node IS an ideal copy (minus drop) of V2a's plate, so at drop=0 it reads V2a's plate directly.
        const double plate = ch.pre.voltage (probe.follower);
        const double drop = plate - cathodeFollowerDc (400.0, plate);
        ch.pre = NodalCircuit {};
        auto b = buildPreamp (ch.pre, drop);
        ch.pSrcIn = b.srcIn;
        ch.pSrcRail = b.srcRail;
        ch.pPlate = b.plate;
        ch.pVolOut = b.volOut;
        ch.rVolTop = b.rVolTop;
        ch.rVolBot = b.rVolBot;
        ch.pFollower = b.follower;
    }

    // ================================================================ tone stack (ALWAYS built and solved: a real linear
    // circuit either way, so it costs nothing extra in reducedOrder mode)
    {
        auto& c = ch.power;
        c.setIntegrationTheta (powerTheta);
        const auto cf = c.addNode();
        ch.wSrcCf = c.addSource (cf, 0.0);

        // Top Boost tone stack (a bridged RC network, not a simple TMB ladder -- confirmed on the drawing):
        // IN -(50pF)-> A -(1M Treble, wiper=out)-> D; IN -(100k)-> B; B -(.022uF)-> D; B -(.022uF)-> E -> Bass
        // pot's wiper; Bass pot (1M) spans D..ground; E -(10k)-> ground. (Re-read at 400 dpi 2026-11-01: the 10k
        // hangs off the wiper node, and the pot's bottom end runs straight to the ground bus.)
        ch.wToneIn = cf;
        const auto a = c.addNode(), b = c.addNode(), d = c.addNode(), e = c.addNode();
        c.addCapacitor (cf, a, 50.0e-12);
        c.addResistor (cf, b, 100.0e3);
        c.addCapacitor (b, d, 0.022e-6);
        c.addCapacitor (b, e, 0.022e-6);
        ch.wTone = c.addNode();
        ch.rTrebleTop = c.addResistor (a, ch.wTone, 1.0e6);
        ch.rTrebleBottom = c.addResistor (ch.wTone, d, 1.0e6);
        ch.rBass = c.addResistor (d, e, 1.0e6);
        ch.rBassBottom = c.addResistor (e, gnd, 1.0e6);
        c.addResistor (e, gnd, 10.0e3);
    }

    // ================================================================ phase inverter, power amp -- full reference
    // netlist only (reducedOrder replaces this with behavioralPowerStage())
    if (! reducedOrder)
    {
        auto& c = ch.power;
        const auto rail = c.addNode();
        ch.wSrcRail = c.addSource (rail, railPlatesNominal);
        // Long-tailed-pair phase inverter, as drawn (re-read at 400 dpi 2026-11-01): both cathodes are joined and
        // reach the tap T through ONE 1k2; T goes to ground through 47k, and BOTH 1M grid leaks return to T, so the
        // grids sit only the 1k2 drop below the cathodes. The second grid is AC-grounded by its .01 uF. The model
        // used to return the leaks to ground (and give each cathode its own 1k2), which biased the PI tens of volts
        // cold and made it distort at any level.
        const auto g1 = c.addNode(), g2 = c.addNode(), k = c.addNode(), tail = c.addNode();
        ch.wPiGridA = g1;
        ch.wPiPlateA = c.addNode();
        ch.wPiPlateB = c.addNode();
        c.addCapacitor (ch.wTone, g1, 0.01e-6);
        c.addResistor (g1, tail, 1.0e6);
        c.addTriode (ch.wPiPlateA, g1, k, triode12AX7Pi());
        c.addTriode (ch.wPiPlateB, g2, k, triode12AX7Pi());
        c.addCapacitor (g1, ch.wPiPlateA, cgp);
        c.addCapacitor (g2, ch.wPiPlateB, cgp);
        c.addResistor (rail, ch.wPiPlateA, 100.0e3);
        c.addResistor (rail, ch.wPiPlateB, 100.0e3);
        c.addResistor (k, tail, 1.2e3);
        c.addResistor (tail, gnd, 47.0e3);
        c.addResistor (g2, tail, 1.0e6);
        c.addCapacitor (g2, gnd, 0.01e-6);
        c.setInitialGuess (ch.wPiPlateA, 280.0);
        c.setInitialGuess (ch.wPiPlateB, 280.0);
        c.setInitialGuess (tail, 90.0);
        c.setInitialGuess (k, 92.0);

        ch.wGridA = c.addNode();
        ch.wGridB = c.addNode();
        c.addCapacitor (ch.wPiPlateA, ch.wGridA, 0.047e-6);
        c.addResistor (ch.wGridA, gnd, 220.0e3);
        c.addCapacitor (ch.wPiPlateB, ch.wGridB, 0.047e-6);
        c.addResistor (ch.wGridB, gnd, 220.0e3);

        // Top Cut: the real control is NOT a post-power low-pass -- it's a 4.7 nF cap in series with the
        // 250k Cut pot wired BETWEEN the two power-tube grids, so opposite-phase high frequencies cancel
        // (more knob = less series R = more cancellation). Implemented at the grid nodes after the .047 uF
        // couplers; the reduced-order path keeps a first-order output LPF approximation instead.
        const auto cutN = c.addNode();
        c.addCapacitor (ch.wGridA, cutN, 0.0047e-6);
        ch.rCut = c.addResistor (cutN, ch.wGridB, 250.0e3);

        // Shared cathode bias: 50 ohm + 250 uF on the drawing (all four EL84 cathodes on one resistor).
        ch.wCathodeBias = c.addNode();
        ch.rCathodeBias = c.addResistor (ch.wCathodeBias, gnd, 50.0);
        c.addCapacitor (ch.wCathodeBias, gnd, 250.0e-6);

        ch.wPP1 = c.addNode();
        ch.wPP2 = c.addNode();
        // Each pair's screens reach the rail through a shared 1k5 dropper (on the drawing) -- modelled as
        // a fixed screen voltage just under the plate rail.
        ch.penA = c.addPentode (ch.wPP1, ch.wGridA, ch.wCathodeBias, pentodeEL84Pair(), railPlatesNominal * 0.97);
        ch.penB = c.addPentode (ch.wPP2, ch.wGridB, ch.wCathodeBias, pentodeEL84Pair(), railPlatesNominal * 0.97);
        c.setInitialGuess (ch.wPP1, 300.0);
        c.setInitialGuess (ch.wPP2, 295.0);
        c.setInitialGuess (ch.wCathodeBias, 10.0);

        c.addCapacitor (ch.wPP1, ch.wPP2, 400.0e-12);
        c.addResistor (ch.wPP1, ch.wPP2, 20.0e3);
        c.addCapacitor (ch.wPP1, gnd, 400.0e-12);
        c.addCapacitor (ch.wPP2, gnd, 400.0e-12);
        // Each pair's plates go straight to their half of the primary. The drawing's 50 ohm is the shared cathode
        // resistor (rCathodeBias above), not a plate resistor -- the model once had it as a shunt across each
        // half-primary, then as a series plate resistor; neither is on the drawing.
        const auto a1 = c.addNode(), a2 = c.addNode(), sw = c.addNode();
        const auto t1 = ch.wPP1, t2 = ch.wPP2;
        c.addResistor (rail, a1, primaryHalfResistance);
        c.addResistor (rail, a2, primaryHalfResistance);
        const double lh = primaryHalfInductance;
        const double ls = lh / (halfToSecondaryTurns * halfToSecondaryTurns);
        const double m12 = -couplingHalves * lh;
        const double mps = couplingSecondary * std::sqrt (lh * ls);
        c.addCoupledInductors ({ { a1, t1 }, { a2, t2 }, { sw, gnd } },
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
        c.setInitialGuess (t1, railPlatesNominal);
        c.setInitialGuess (t2, railPlatesNominal);
        c.setInitialGuess (a1, railPlatesNominal);
        c.setInitialGuess (a2, railPlatesNominal);
    }
}

void AC30StyleAmplifierProcessor::updatePots (const Knobs& k)
{
    lastKnobs = k;
    // Treble and Bass are 1M LOG pots ("1M LOG TREB" / "1M LOG BASS" on the 1978 factory drawing; they were modelled
    // linear until 2026-11-02, which at noon left the treble wiper half-way up the track instead of ~15 % -- a much
    // brighter, hotter stack than the real amp, the "badly configured" fizz the user heard). Treble's wiper is the
    // stage output; more knob moves it toward the A (50 pF-fed) lug. More Bass moves E toward D.
    const double trebleBottom = juce::jmax (1.0, 1.0e6 * pots::audio (k.treble));
    const double trebleTop = juce::jmax (1.0, 1.0e6 - trebleBottom);
    const double bassBottom = juce::jmax (1.0, 1.0e6 * pots::audio (k.bass));
    const double bassTop = juce::jmax (1.0, 1.0e6 - bassBottom);
    // Volume: 500k audio taper.
    const double volBottom = juce::jmax (1.0, 500.0e3 * pots::audio (k.volume));

    const double cathodeR = cathodeResistanceOverride > 0.0 ? cathodeResistanceOverride : 50.0 * (0.7 + 0.6 * k.bias);
    // Cut: 250k series resistance; knob up = less R = more phase cancellation between the two grids.
    const double cutR = 1.0e3 + 249.0e3 * (1.0 - k.cut);
    const double rectifier = rectifierResistance * (0.05 + 0.95 * k.tubeFeel);

    for (auto& ch : channels)
    {
        ch.pre.setResistance (ch.rVolTop, juce::jmax (1.0, 500.0e3 - volBottom));
        ch.pre.setResistance (ch.rVolBot, volBottom);
        ch.power.setResistance (ch.rTrebleTop, trebleTop);
        ch.power.setResistance (ch.rTrebleBottom, trebleBottom);
        ch.power.setResistance (ch.rBass, bassTop);
        ch.power.setResistance (ch.rBassBottom, bassBottom);
        if (! reducedOrder)
        {
            ch.power.setResistance (ch.rCathodeBias, cathodeR);
            ch.power.setResistance (ch.rCut, cutR);
            ch.supply.setResistance (ch.rRect, rectifier);
        }
        applySpeaker (ch, k.speaker);
    }
    if (appliedSpeaker != k.speaker && ! resistiveLoadForced)
        appliedSpeaker = k.speaker;

    // reducedOrder now couples the PI through its real input cap, so the knee sits centered instead of
    // biased ~3 dB hot by the leaked follower DC; the level constant absorbs that calibration shift.
    speakerGain = reducedOrder ? 1.36 : std::pow (speakerNominal[juce::jlimit (0, 2, k.speaker)] / speakerNominal[matchedSpeaker], -0.8);
}

void AC30StyleAmplifierProcessor::applySpeaker (Channel& ch, int index) const
{
    if (reducedOrder)
        return;
    const double nominal = speakerNominal[juce::jlimit (0, 2, index)];
    const auto sm = speakerModel (nominal);
    ch.power.setResistance (ch.rSpkRe, sm.re);
    ch.power.setResistance (ch.rSpkRp, sm.rp);
    ch.power.setResistance (ch.rSpkEddy, speakerEddyLoss * nominal / speakerNominal[matchedSpeaker]);
    ch.power.setCapacitance (ch.capSpkCp, sm.cp);
    ch.power.setInductorInverse (ch.grpSpkLe, { 1.0 / sm.le });
    ch.power.setInductorInverse (ch.grpSpkLp, { 1.0 / sm.lp });
}

void AC30StyleAmplifierProcessor::debugSetResistiveLoad (double ohms)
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

void AC30StyleAmplifierProcessor::debugSetCathodeResistance (double ohms)
{
    cathodeResistanceOverride = ohms;
    if (reducedOrder)
        return;
    for (auto& ch : channels)
        ch.power.setResistance (ch.rCathodeBias, ohms);
}

void AC30StyleAmplifierProcessor::recover (Channel& ch) const
{
    ++recoveries;
    ch.pre.restoreDynamicState (ch.preRest);
    ch.power.restoreDynamicState (ch.powerRest);
    ch.supply.restoreDynamicState (ch.supplyRest);
    ch.sumPlate = 0.0;
    ch.sumCount = 0;
    ch.failStreak = 0;
    ch.alignOutput = true;
}

void AC30StyleAmplifierProcessor::updateSupply (Channel& ch) const
{
    const double n = (double) juce::jmax (1, ch.sumCount);
    if (! supplyCurrentFrozen)
        ch.supply.setCurrentSource (ch.iA, -juce::jlimit (0.0, 0.5, ch.sumPlate / n));
    ch.supply.solveSample();
    ch.sumPlate = 0.0;
    ch.sumCount = 0;

    const auto rail = [&] (NodalCircuit::Node node, double maxVolts) { return juce::jlimit (0.0, maxVolts, ch.supply.voltage (node)); };
    if (! reducedOrder)
        ch.power.setSource (ch.wSrcRail, rail (ch.sB, 450.0));
    // The preamp tap is decoupled on the real amp (a dropping resistor + filter cap; the 290 V is printed, the parts are
    // not legible -- 22k + 16 uF assumed, a typical Vox value). Without it every bit of output-stage ripple on the main
    // B+ reached the preamp unfiltered and closed a loop the real amp doesn't have: a ~235 Hz oscillation that grew
    // without bound in silence once the output stage had its full gain.
    // The preamp tap's own filter on the sheet is 22k + 8 uF (the earlier 16 uF was the assumption).
    constexpr double decouplingTau = 22.0e3 * 8.0e-6;
    const double dt = (double) supplyInterval / juce::jmax (1.0, sampleRate);
    ch.preRail += (1.0 - std::exp (-dt / decouplingTau)) * (rail (ch.sB, 400.0) * preampTapFraction - ch.preRail);
    ch.pre.setSource (ch.pSrcRail, ch.preRail);
}

double AC30StyleAmplifierProcessor::behavioralPowerStage (Channel& ch, double toneVoltage) const noexcept
{
    constexpr double attackMs = 8.0, releaseMs = 45.0;
    const double absDrive = std::abs (toneVoltage);
    const double tauMs = absDrive > ch.bmEnvelope ? attackMs : releaseMs;
    const double coeff = 1.0 - std::exp (-1.0 / (0.001 * tauMs * juce::jmax (1.0, sampleRate)));
    ch.bmEnvelope += coeff * (absDrive - ch.bmEnvelope);
    // reducedOrder folds the page-2 controls that only exist in the full power netlist into the
    // behavioural stage: Tube Feel scales the available sag depth, Bias shifts the saturator's
    // operating point the way the full model's bias trim does.
    const double feel = juce::jlimit (0.0, 1.0, (double) lastKnobs.tubeFeel);
    const double bias = juce::jlimit (0.0, 1.0, (double) lastKnobs.bias);
    ch.bmRail = bmSagRail[0] - feel * (bmSagRail[0] - sagRailLookup (ch.bmEnvelope));

    const double k = ch.bmRail * bmYmax / bmGain0;
    const double shift = 0.6 * (bias - 0.5) * k;
    // E02.1: first-order ADAA on the static knee (KneeAdaa.h, measured on the Mark IIC+ pilot:
    // docs/circuits/Oversampling.md); kneeAdaa = false keeps the direct curve for A/B tests
    double kneeOut;
    if (kneeAdaa)
    {
        const auto& table = tubeamp::KneeAdaa::forKnee<(int) (bmKneeN * 10.0 + 0.5)>();
        const double invK = 1.0 / juce::jmax (1.0e-9, k);
        const double u = (toneVoltage + shift) * invK;
        kneeOut = (table.step (ch.bmPrevU, u) - table.value (shift * invK)) * bmYmax * ch.bmRail;
        ch.bmPrevU = u;
    }
    else
    {
        const auto sat = [k, rail = ch.bmRail] (double xx)
        {
            const double ux = std::abs (xx) / juce::jmax (1.0e-9, k);
            const double yx = bmYmax * ux / std::pow (1.0 + std::pow (ux, bmKneeN), 1.0 / bmKneeN);
            return std::copysign (yx * rail, xx);
        };
        kneeOut = sat (toneVoltage + shift) - sat (shift);
    }
    const double raw = kneeOut;

    const double shelfCoeff = 1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * bmShelfHz / juce::jmax (1.0, sampleRate));
    ch.bmToneState += shelfCoeff * (raw - ch.bmToneState);
    double y = ch.bmToneState + bmShelfHfGain * (raw - ch.bmToneState);
    // The full netlist's PI + output transformer dip the mids against the tone stack's own output: a peaking cut
    // stands for it (without it the reduced path ran ~7 dB hot in the mids).
    const double o = midB0 * y + midB1 * ch.mx1 + midB2 * ch.mx2 - midA1 * ch.my1 - midA2 * ch.my2;
    ch.mx2 = ch.mx1; ch.mx1 = y; ch.my2 = ch.my1; ch.my1 = o;
    ch.bmOutput = ch.bmTail.process (o * bmLevelTrim);
    return ch.bmOutput;
}

double AC30StyleAmplifierProcessor::debugVoltage (Probe p) const noexcept
{
    const auto& ch = channels[0];
    switch (p)
    {
        case Probe::preampPlate: return ch.pre.voltage (ch.pPlate);
        case Probe::followerOut: return ch.pre.voltage (ch.pFollower);
        case Probe::toneOut: return ch.power.voltage (ch.wTone);
        case Probe::piGridA: return ch.power.voltage (ch.wPiGridA);
        case Probe::piPlateA: return ch.power.voltage (ch.wPiPlateA);
        case Probe::piPlateB: return ch.power.voltage (ch.wPiPlateB);
        case Probe::powerGridA: return ch.power.voltage (ch.wGridA);
        case Probe::powerPlateA: return ch.power.voltage (ch.wPP1);
        case Probe::powerPlateB: return ch.power.voltage (ch.wPP2);
        case Probe::speaker: return reducedOrder ? ch.bmOutput : ch.power.voltage (ch.wOut);
        case Probe::cathodeBias: return ch.power.voltage (ch.wCathodeBias);
    }
    return 0.0;
}

double AC30StyleAmplifierProcessor::plateCurrentTotal() const noexcept
{
    if (reducedOrder)
        return 0.0;
    double a = 0.0, b = 0.0, sa = 0.0, sb = 0.0;
    channels[0].power.pentodeCurrents (channels[0].penA, a, sa);
    channels[0].power.pentodeCurrents (channels[0].penB, b, sb);
    return a + b;
}

void AC30StyleAmplifierProcessor::prepare (double newSampleRate, int, int)
{
    if (juce::exactlyEqual (sampleRate, newSampleRate) && sampleRate > 0.0)
        return;
    sampleRate = newSampleRate;
    tubeamp::KneeAdaa::forKnee<(int) (bmKneeN * 10.0 + 0.5)>(); // build the knee table here, never on the audio thread

    for (auto& ch : channels)
    {
        ch = Channel {};
        buildChannel (ch);
        ch.bmTail.setCabChoices (cabParam, cabAlts);
        ch.bmTail.prepare (sampleRate, voicings::classAChime, 1.0 / outputScale);
    }

    auto setup = [&] (juce::SmoothedValue<float>& s, juce::AudioParameterFloat* p, double seconds)
    {
        s.reset (newSampleRate, seconds);
        s.setCurrentAndTargetValue (p->get());
    };
    setup (smoothedVolume, volumeParam, 0.02);
    setup (smoothedTreble, trebleParam, 0.02);
    setup (smoothedBass, bassParam, 0.02);
    setup (smoothedCut, cutParam, 0.02);
    setup (smoothedOutput, outputParam, 0.02);
    setup (smoothedPower, powerParam, 0.02);
    setup (smoothedBias, biasParam, 0.05);
    setup (smoothedFeel, tubeFeelParam, 0.05);

    idleSupplyCurrent = 0.08;
    appliedSpeaker = matchedSpeaker;
    updatePots ({ volumeParam->get(), trebleParam->get(), bassParam->get(), cutParam->get(), powerParam->get(), biasParam->get(), tubeFeelParam->get(),
                  juce::roundToInt (speakerParam->get()) });

    dcOk = true;
    for (auto& ch : channels)
    {
        const double supplyRate = newSampleRate / (double) supplyInterval;
        bool passOk = true;
        double ipRun = 0.08;
        for (int pass = 0; pass < 10; ++pass)
        {
            passOk = ch.supply.prepare (supplyRate);

            ch.pre.setSource (ch.pSrcRail, ch.supply.voltage (ch.sB) * preampTapFraction);
            passOk = ch.pre.prepare (newSampleRate) && passOk;

            ch.followerDc = ch.pre.voltage (ch.pFollower);
            ch.power.setSource (ch.wSrcCf, ch.followerDc);
            if (! reducedOrder)
                ch.power.setSource (ch.wSrcRail, ch.supply.voltage (ch.sB));
            passOk = ch.power.prepare (newSampleRate) && passOk;

            double ipA = 0.0, ipB = 0.0, isA = 0.0, isB = 0.0;
            if (! reducedOrder)
            {
                ch.power.solveSample();
                ch.power.pentodeCurrents (ch.penA, ipA, isA);
                ch.power.pentodeCurrents (ch.penB, ipB, isB);
            }
            ipRun += 0.5 * ((ipA + ipB + isA + isB) - ipRun);
            ch.supply.setCurrentSource (ch.iA, -ipRun);
            idleSupplyCurrent = ipRun;
            ch.supply.setSource (ch.srcVoc, railPlatesNominal + rectifierResistance * idleSupplyCurrent);
        }
        dcOk = passOk && ch.supply.prepare (supplyRate) && dcOk;
        if (! reducedOrder)
            ch.power.setSource (ch.wSrcRail, ch.supply.voltage (ch.sB));
        ch.preRail = ch.supply.voltage (ch.sB) * preampTapFraction;
        ch.pre.setSource (ch.pSrcRail, ch.preRail);
        ch.followerDc = ch.pre.voltage (ch.pFollower);
        ch.pre.saveDynamicState (ch.preRest);
        ch.power.saveDynamicState (ch.powerRest);
        ch.supply.saveDynamicState (ch.supplyRest);
        ch.failStreak = 0;
        ch.bmRail = railPlatesNominal;
        ch.bmEnvelope = 0.0;
        ch.bmPrevU = 0.0;
        ch.bmOutput = 0.0;
        ch.bmToneState = 0.0;
        ch.mx1 = ch.mx2 = ch.my1 = ch.my2 = 0.0;
        ch.cutFilterState = 0.0;
        ch.piCoupling.prepare (newSampleRate, 0.01e-6, 1.0e6, ch.power.voltage (ch.wTone)); // the real 0.01uF into the PI grid
    }
    {   // RBJ peaking cut for the reduced stage
        const double A = std::pow (10.0, bmMidDb / 40.0), w0 = 2.0 * juce::MathConstants<double>::pi * bmMidHz / newSampleRate;
        const double al = std::sin (w0) / (2.0 * bmMidQ), cs = std::cos (w0), a0 = 1.0 + al / A;
        midB0 = (1.0 + al * A) / a0; midB1 = -2.0 * cs / a0; midB2 = (1.0 - al * A) / a0;
        midA1 = midB1; midA2 = (1.0 - al / A) / a0;
    }
    updatePots (lastKnobs);

    controlCounter = 0;
    sampleCount = 0;
    failureCount = 0;
    shortcut.reset();
}

void AC30StyleAmplifierProcessor::process (juce::AudioBuffer<float>& buffer)
{
    if (sampleRate <= 0.0)
        return;

    const int numSamples = buffer.getNumSamples();
    const int solveChannels = shortcut.begin (channels, buffer, sampleRate);

    smoothedVolume.setTargetValue (volumeParam->get());
    smoothedTreble.setTargetValue (trebleParam->get());
    smoothedBass.setTargetValue (bassParam->get());
    smoothedCut.setTargetValue (cutParam->get());
    smoothedOutput.setTargetValue (outputParam->get());
    smoothedPower.setTargetValue (powerParam->get());
    smoothedBias.setTargetValue (biasParam->get());
    smoothedFeel.setTargetValue (tubeFeelParam->get());
    const int speakerChoice = juce::roundToInt (speakerParam->get());
    const int inputChoice = juce::roundToInt (inputParam->get());
    // The real amp's Low jack drops through the second 68k of the switched input network: -6 dB, not -12.
    const double inputGain = inputChoice == 0 ? 1.0 : 0.5;

    for (int i = 0; i < numSamples; ++i)
    {
        const float vo = smoothedVolume.getNextValue();
        const float tr = smoothedTreble.getNextValue();
        const float ba = smoothedBass.getNextValue();
        const float cu = smoothedCut.getNextValue();
        const float ou = smoothedOutput.getNextValue();
        const float pw = smoothedPower.getNextValue();
        const float bi = smoothedBias.getNextValue();
        const float fe = smoothedFeel.getNextValue();

        if (++controlCounter >= controlInterval)
        {
            controlCounter = 0;
            updatePots ({ vo, tr, ba, cu, pw, bi, fe, speakerChoice });
        }

        const double masterGain = juce::jmax (0.002, pots::audio ((double) pw));
        const double outDb = ou < 0.5f ? ((double) ou - 0.5) * 60.0 : ((double) ou - 0.5) * 24.0;
        const double outGain = std::pow (10.0, outDb / 20.0);

        for (int chIdx = 0; chIdx < solveChannels; ++chIdx)
        {
            auto& ch = channels[(size_t) chIdx];
            auto* data = buffer.getWritePointer (chIdx);

            const double x = std::isfinite (data[i]) ? inputLimit (inputGain * (double) data[i]) : 0.0;
            ch.pre.setSource (ch.pSrcIn, x);
            const bool okPre = ch.pre.solveSample();
            bool ok = okPre;

            ch.power.setSource (ch.wSrcCf, ch.followerDc + masterGain * cathodeFollowerGain * (ch.pre.voltage (ch.pFollower) - ch.followerDc));
            const bool ok2 = ch.power.solveSample();
            ok = ok && ok2;
            if (! reducedOrder)
            {
                double ipA, ipB, isA, isB;
                ch.power.pentodeCurrents (ch.penA, ipA, isA);
                ch.power.pentodeCurrents (ch.penB, ipB, isB);
                ch.sumPlate += ipA + ipB + isA + isB;
                ++ch.sumCount;
            }
            if (chIdx == 0)
            {
                failuresPre += okPre ? 0 : 1;
                failuresPower += ok2 ? 0 : 1;
            }

            if (++ch.supplyCounter >= supplyInterval)
            {
                ch.supplyCounter = 0;
                updateSupply (ch);
            }

            double speakerVolts = reducedOrder ? behavioralPowerStage (ch, ch.piCoupling.process (ch.power.voltage (ch.wTone)))
                                                       : ch.power.voltage (ch.wOut);
            if (reducedOrder)
            {
                // reducedOrder skips the power netlist (and with it the real cross-phase Cut network),
                // so it keeps this first-order output LPF approximation of the same control.
                const double cutHz = 800.0 + 19200.0 * (1.0 - pots::audio ((double) cu));
                const double cutCoeff = 1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * cutHz / juce::jmax (1.0, sampleRate));
                ch.cutFilterState += cutCoeff * (speakerVolts - ch.cutFilterState);
                speakerVolts = ch.cutFilterState;
            }
            constexpr double saneLimit = 120.0;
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
                out = speakerVolts * outputScale * outGain * speakerGain;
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

void AC30StyleAmplifierProcessor::drawIcon (juce::Graphics& g, juce::Rectangle<float> b) const
{
    static const std::unique_ptr<juce::Drawable> svg = icon::loadSvg (IconData::amp_svg, IconData::amp_svgSize);
    icon::drawSvg (g, b, svg.get());
}

} // namespace openguitarmultifx
