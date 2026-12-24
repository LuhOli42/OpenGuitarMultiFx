# Trainwreck Express-Style Amplifier

Processor: `Source/Effects/TrainwreckExpressStyleAmplifierProcessor.{h,cpp}` (registry key `TrainwreckExpressStyleAmplifier`).
The Komet Concorde (`docs/circuits/KometConcorde.md`) is built from the same class and shares this research.

## Sources

- Trainwreck Express schematic set, Amp Garage archive: <https://ampgarage.com/forum/files/wreckxpr.pdf> -- builders' traces
  of real amps, several variants that differ in details (100k plates, 1k5 / 2k7 cathodes, 22 uF bypass, 250k vs 1M tone pots,
  ~5k plate-to-plate OT, 8 / 16 ohm taps, B+ nodes of about 395 / 380 / 295 / 282 / 267 V).
- *The Trainwreck Pages* (Ken Fischer's own notes, hosted and annotated by Rob Robinette):
  <https://robrobinette.com/The_Trainwreck_Pages.htm>. Fischer: the Liverpool 30 "employs a cathode biasing system which
  requires no adjustment" with four EL84s; the Express takes two EL34s (or 6V6s) and is biased "by the Voltage Method by
  setting the grid voltage ... -30 volts on Pin 5 of the output tube, which may be adjusted by using the variable adjuster
  inside the chassis".
- Builders' field readings quoted in the same threads (individual builds, not a spec): first-stage plates ~175-203 V,
  later preamp plates ~257 V, PI plates ~223-232 V, EL34 plates ~369-389 V.

Trainwreck never published service data; everything here is either Fischer's notes or builders' traces, and they disagree
in details.

## What the Express actually is (relevant to the model)

- **Preamp: three cascaded 12AX7 triode stages, one Volume knob, tone stack first.** Every Express drawing in the Amp Garage
  set (A0, A1, A1a, A1b, A2, A3, A4, A6, A7) has the same order: V1 (100k plate, 1k5 + 22 uF) -> **anode-driven tone stack**
  straight off its plate (no cathode follower; 500 pF treble cap, 100k slope, .022 bass / mid caps, Marshall TMB topology)
  -> the 1MA **Volume** on the treble wiper -> 820R -> V2 (100k plate, 2k7 + 22 uF or 220 uF) -> **.001 uF into a 56k-150k
  grid leak** -> V3 (100k plate, 10k cathode unbypassed: the "cold" clipping stage) -> 0.1 uF into the PI. The .001 uF
  coupling is a ~2.8 kHz high-pass into 56k: it strips most of the bass before the cold stage, which is why the amp stays
  tight instead of flubbing. There is no master volume, no gain knob separate from Volume, no channel switching.
- **Long-tailed-pair phase inverter** (third 12AX7): 82k / 100k plates, a small bias resistor over a ~22k tail (values vary by
  variant; estimated in the model).
- **Two EL34s**, .022 couplings, 220k grid leaks into a **fixed (negative) bias supply** with a bias trimmer -- Fischer's
  "-30 volts on Pin 5", adjustable inside the chassis.
- **~5k plate-to-plate output transformer**, 8 / 16 ohm taps.
- **Global negative feedback, Marshall-style Presence.** Every Express drawing returns a resistor from the 16 ohm tap to the
  PI's feedback node: 100k on A1 / A1a / A1b / A2 / A4 / A7, 47k on A0 / A3. The PI's tail resistor and its second grid's
  0.1 uF return to that node, and the 5k Presence pot holds it near ground with 0.1 uF from its wiper to ground: Presence up
  shunts the top end out of the feedback, so the loop opens there. (The no-NFB, conjunctive-filter amps in the same set are
  the EL84 *Blues Express* derivatives A5h / A8a / A9h / A9k, not the Express.)
- Solid-state rectified supply, first filter in the 80 uF region, a 1k dropper to the screens and kilohm-class droppers down to
  the PI / preamp nodes (395 / 380 / 295 / 282 / 267 V on the drawings).

### About "cathode-biased"

The session brief described the power pair as cathode-biased. In the Trainwreck lineage the cathode-biased amp is the
**Liverpool 30 (4x EL84)**; Fischer's own notes say the Express is set "by setting the grid voltage ... -30 volts on Pin 5"
with an internal adjuster, i.e. **fixed bias**, and the drawings show the negative supply and trimmer. The model follows the
documented Express (fixed bias, adjustable on page 2). A cathode-biased variant would be a small change in
`buildChannel()` (shared cathode R + bypass in place of the bias node).

## What is modelled

Three NodalCircuit blocks per channel, same structure as the AC15 / Super Lead models:

The values follow the Amp Garage set's **Version A1** ("Version One from The Mystery Man", a trace of a real amp), the
variant that agrees with the most other drawings on each value (.001 uF / 56k into V3, 22 uF on V2, 100k NFB, 22k tail,
.022 output couplings, mid pot as a variable resistor).

1. **preamp** (`pre`): 1M input leak straight onto V1's grid (no stopper on the A-series drawings), V1 (1k5 + 22 uF), the
   anode-driven stack (500 pF / 100k / .022 / .022, 250k audio treble, 250k lin bass, 25k lin middle), Volume (1M audio,
   `pots::audio`) on the treble wiper, 820R, V2 (2k7 + 22 uF), .001 uF into 56k, V3 (10k unbypassed), and V3's AC load
   (0.1 uF into the PI's 1M leak).
2. **power** (`power`): 0.1 uF into the LTP (1M leaks to the tail tap, 22k tail and the second grid's 0.1 uF to the feedback
   node), .022 couplings, 220k leaks into the bias node (15k from the bias source, 10 uF), 1k5 grid stoppers, two
   individual EL34 pentodes (own grid / plate each, a real push-pull pair), coupled-inductor output transformer (centre tap on
   the plate rail, 16 ohm secondary), winding capacitance / loss network, the project's speaker model, and the NFB leg
   (100k from the 16 ohm tap, 5k Presence with 0.1 uF wiper-to-ground, 1.5 nF stray pole as on the Super Lead).
3. **supply** (`supply`): diode + winding resistance, reservoir, 1k to the screen node; the PI and preamp rails follow the
   screen node through first-order RC lags (the dropper / filter chain). Plate and screen currents are fed back every 8 samples.

## Tubes

- 12AX7: Koren's ECC83 set (`KorenTriode::Parameters{}`), as everywhere in this project.
- EL34: the Super Lead's fitted EL34 set (mu 8.11, Ex 1.50, Kg1 1201, Kg2 3720, Kp 100, Kvb 24) with the pair-doubling
  removed, file-local in the .cpp. That fit's cutoff sits lower than a real EL34's (the Super Lead doc: a plexi is -55 V on
  it), so Fischer's -30 V would idle the model at >100 mA per tube. The model's bias noon is therefore -41 V, which gives
  ~40 mA (~15-16 W, ~70 % of an EL34's 25 W) -- matching the operating point, not the grid voltage.

## Controls

| Control | Real amp | Model |
|---|---|---|
| Volume | 1M audio pot between V1B and V1A | same (documented) |
| Treble / Middle / Bass | anode-driven TMB stack | same topology; values from the drawings, pot sizes per revision vary |
| Presence | 5k pot in the NFB leg, 0.1 uF wiper to ground | same (documented; linear taper assumed) |
| Power Drive (page 2) | -- | synthetic master ahead of the PI (project convention; 1 = the real amp) |
| Bias (page 2) | internal bias adjuster | -47 .. -35 V grid, noon = -41 V on the fitted EL34 set, ~40 mA idle (Fischer sets a real Express to -30 V; see "Tubes") |
| Tube Feel (page 2) | -- | supply series resistance, 1 = the real amp |
| Speaker (page 2) | 8 / 16 ohm taps | 4 / 8 / 16 ohm speaker model on the 16 ohm tap (project convention) |
| Output (page 2) | -- | plug-in level |

## Honest simplifications (documented, not hidden)

- **Component values follow drawing A1** (see "What is modelled"); the other variants differ in the V3 grid leak (56k-150k),
  V2's bypass (22 / 220 uF), the NFB resistor (47k / 100k) and the tail (10k / 22k). Estimated: the OT inductance (6 H per
  half), the 40 uF lumped screen / downstream filter, the 6 mA preamp + PI current, the Presence pot's taper.
- The bright cap(s) some revisions show on the Volume pot are not modelled.
- Screen voltages are a solved supply node, not a per-tube resistor network (both screens share the 1k dropper's node).
- The PI / preamp rails are first-order lags of the screen node rather than solved RC sections (their currents are tiny).
- Output transformer: linear coupled inductors, no core saturation / hysteresis.

## Stability

- The NFB loop uses the Super Lead's winding sense (same PI side, same coupled-inductor signs). Checked negative: opening the
  loop (feedback resistor 1e12) raises the small-signal output by 12.5 dB and the distortion with it.
- The bias node is a 10 uF-bypassed node behind 15k (the grid-bias bypass requirement), the PI's second grid is AC-grounded
  through 0.1 uF, and every block calls `NodalCircuit::prepare()` after the netlist and initial guesses are complete.
- Unit test: 1.5 s of zero input after a 1.5 s warm-up must give AC RMS < 0.01 with zero solver failures;
  `AmpAudibleOutputTests` gates the registered model on the same check.

## Verification targets

- DC: plate rail 370-420 V, screens 350-400 V, PI rail 260-320 V; first-stage plate 140-230 V / cathode 0.8-2.2 V (estimated
  from 1k5 at ~1 mA); second-stage cathode 1-3 V; cold-stage plate 220-285 V / cathode 1.5-4.5 V; PI plates 150-260 V; EL34 grids -30..-50 V (fitted-tube scale, see "Tubes"); idle 15-65 mA per tube, matched.
- Volume / Treble / Bass / Presence each move the output in the expected direction; Bias moves idle current.
- RenderFx over `Tests/fixtures/di/guitar-di.wav` and `bass-di.wav`: output spectrum must keep fundamentals, mids and top
  bands (no rumble-only or silent output).

## Revision 2026-12-23 (E03: topology rebuilt from the drawings)

Until this revision the Express netlist had the stack after the third stage, no .001 uF coupling, a 0.68 uF "partial"
bypass on V2, no global NFB, and an estimated primary-shunt Presence. Rebuilt from the Amp Garage drawings (all thirteen pages
read; the Express variants agree on the order and on the NFB). The Concorde branch, which already had the stack-first order,
is unchanged.

Full netlist, THD of a ~111 Hz sine at the speaker (`AMP_SWEEP=1 AMP_SWEEP_SINES=1 AMP_VOLUME=v`, input volts peak):

| Volume | 0.05 V | 0.2 V | 0.6 V |
|---|---|---|---|
| 0.1 before / after | 15.3 % / 0.36 % | -- / 1.46 % | -- / 5.3 % |
| 0.2 before / after | 26.0 % / 0.16 % | 34.5 % / 0.83 % | 35.3 % / 10.9 % |
| 0.5 before / after | 34.6 % / 1.47 % | 35.4 % / 22.5 % | 34.7 % / 36.4 % |

Before, the amp was already saturated at Volume 0.02 (the output rose 66 dB from Volume 0 to 0.02 and 7 dB more to 1.0);
now it breaks up progressively with Volume and picking strength.

Reduced path (`reducedOrder`, the app's default), refitted to the new reference:
- Knee: TWX_POWERCAL sweep; N = 3, ymax 0.110, small-signal gain 13 (16.3 measured at 100 Hz; the extra 70 Hz cone resonance
  below adds the rest at the test tones), trim 1.13. N = 1 fitted the peak-vs-peak curve best but distorted 10x too early
  (1.6 % vs 0.16 % at Volume 0.2 / 0.05 V).
- NFB tone: TWX_FREQRESP (dev test) measures the small-signal speaker response at Presence 0 / 0.5 / 1. Fitted: x2.3 above
  1.8 kHz (30 % of it, in dB, on the drive ahead of the knee, 70 % on the output) and x(1 + 0.6 p) above 500 Hz on the
  output; within ~1.3 dB from 60 Hz to 3 kHz (2.7 dB worst at Presence 1). The tail's 70 Hz / +3 dB cone resonance brings the
  DI's bass band in.
- AmpFullVsReducedConsistency: level 0.42 dB, band 1.29 dB (bounds 1.5 / 1.5).
- **Known gap:** at heavy drive (Volume >= 0.5, >= 0.2 V) the netlist reaches 22-40 % THD while its output *drops* (blocking /
  bias shift in the power stage); the static knee stays at 12-35 %. That is the dynamic power-stage behaviour E03.1 covers.

Numerical only: no listening round, no hardware comparison, no NAM capture of a real Express.
