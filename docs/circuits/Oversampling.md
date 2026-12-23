# Oversampling the clipping pedals

`Source/Effects/OversampledEffect.h`, applied in `Source/EffectRegistry.cpp`.

## Why
A diode or transistor clipper makes harmonics far above 24 kHz. A real circuit
has no Nyquist frequency, so they simply die out; in a sampled model they fold
back into the audible band as **inharmonic** components (an input at 1.6 kHz
gives energy at frequencies that are not multiples of 1.6 kHz). That is the
harsh, "digital" top end and the extra fizz/hiss of an unoversampled distortion.
The fix is to run the circuit at 2x or 4x the host rate between a
half-band up-sampler and down-sampler (`juce::dsp::Oversampling`, polyphase-IIR
half-band, maximum quality).

## How it is built
A decorator: `OversampledEffect(inner, order)` (order 1 = 2x, 2 = 4x). The inner
processor is simply prepared at `fs * factor` and sees blocks `factor` times
longer, so no processor knows it is oversampled. Parameters, state, name, icon and
colour forward to the inner processor. `prepare()` with the same arguments is a
no-op (the engine re-prepares every processor whenever any block is dragged,
mid-signal; rebuilding the oversampler would tick). Latency: the IIR half-band is
minimum-phase, a few samples at the base rate, and the engine has no latency
compensation today.

## Measurements
Method: an input sine exactly on FFT bin 535 of 16384, 4 s of warmup, bins below 40
excluded; energy at bins that are **not** harmonics of the input, over the energy at
the harmonics (n = 1..15). Lower is cleaner. (`Tests/OversampledEffectTests.cpp`
keeps a version of this on a hard clipper; the pedal table was measured with a
temporary probe.)

| Pedal | 1x | 2x | 4x | CPU at 1x / 2x / 4x (% of a core, stereo dual-mono input) | Registry |
|---|---|---|---|---|---|
| DS-1 | -17.8 dB | -28.0 | -54.7 | 11 / 21 / 41 | **4x** |
| OD-1 | -37.9 | -55.2 | -75.3 | 5 / 11 / 21 | 2x |
| TS808 (TS9/TS10 same) | -41.2 | -62.4 | -94.0 | 6 / 13 / 25 | 2x |
| BD-2 | -36.6 | -51.6 | -63.5 | 17 / 29 / 57 | 2x |
| HM-2 | -45.1 | -62.7 | -71.7 | 16 / 28 / 53 | 2x |
| Big Muff (USA / Russian) | -21.1 / -26.1 | -41.0 / -46.3 | -47.1 / -69.0 | 7.3 / - / - | 1x / 2x / 4x (eco / normal / high) |
| Fuzz Face (Ge / Si) | -16.7 / -15.4 | -27.0 / -25.4 | -46.3 / -44.1 | 2.4 / - / - | 1x / 2x / 4x |
| Tone Bender Mk II (Ge / Si) | **-15.5 / -14.9** | -22.2 / -20.4 | -28.6 / -26.9 (8x: -35.1 / -35.2) | 4.2 / - / - | **1x / 4x / 8x** (2x skipped: it buys only ~7 dB) |
| Centaur | -81.0 | -88.4 | -94.5 | 5 / 9 / 19 | none |
| Booster | < -100 | | | 3 | none |
| Overdrive (old) | < -130 | | | ~0 | none |

Two things these numbers say beyond the choice of factors:

- The **BD-2's 1x figure used to be +36 dB** (more junk than signal). That was not
  aliasing, it was the solver failing to converge; see `NodalCircuitSolver.md`.
  Aliasing and solver noise look alike in a spectrum, which is why the
  *non-periodic* metric (output minus itself one input period later) exists: an
  alias is periodic and cancels, noise does not. After the solver fixes every pedal
  is at **-150 dB or better** on that metric at every rate.
- The DS-1 is the one that needs 4x: it is the hardest clipper (a heavily
  overdriven op-amp into hard diodes with a bright tone stage after it), and 2x still
  leaves it at -28 dB.

(The "Registry" column above is what the registry used before the quality tiers; the tiers below replace it.)

## Quality tiers -- chosen in the app: "..." -> Settings -> Rendering quality (Eco / Normal / High)
**Eco is the default** (the user's choice). The screen calls `EffectRegistry::setOversamplingQuality`,
saves the choice to `<app data>/OpenGuitarMultiFx/render_quality.txt` and rebuilds the distortion
pedals already in the chain in place (same position and grid cell, knob values and bypass kept;
their MIDI Learn bindings are cleared, as for any removed block). "Normal" is the `balanced`
column below. `OGMFX_QUALITY=eco|normal|high` overrides the saved value (development).
Chosen per pedal from the table above; CPU is % of one core on the dev PC (48 kHz, mono
guitar in a stereo buffer, noon knobs):

| Pedal | eco (default) | balanced = Normal | high |
|---|---|---|---|
| DS-1 | 1x 2.6% | 2x 4.6% | 4x 8.5% |
| BD-2 | 1x 6.9% | 2x 12.5% | 4x 24% |
| HM-2 | 1x 6.0% | 2x 9.9% | 4x 19% |
| TS808/9/10 | 1x 3.1% | 1x 3.0% | 2x 6.5% |
| OD-1 | 1x 2.6% | 1x 2.5% | 2x 5.4% |
| Klon | 1.9% (never oversampled) | | |

| Bassman-Style Amplifier | 1x 14-24% | 1x 14-24% | 2x ~28-48% (estimated: not measured, 2x is twice the work) |
Its tubes clip softly and the preamp is not a diode clipper, so unlike the DS-1 nothing measurable is gained at 2x for
normal playing; "High" exists for a hard-driven top end. Cost details in [Bassman5F6A.md](./Bassman5F6A.md).

Alias energy that survives below 5 kHz (a 1.6 kHz tone, worst case; dB re the harmonics):
DS-1 -26 / -37 / -55 (1x / 2x / 4x), BD-2 -39 / -53 / -63, HM-2 -33 / -48 / -62,
TS808 -42 / -63 / -95, OD-1 -49 / -70 / -88.

## Where the cost is, and what is left
Since the state-space core a linear block costs ~150 cycles and a nonlinear one 1000-2100
(Newton dominated, per-block table in NodalCircuitSolver.md); 5% of a core at 2x is ~1500
cycles per oversampled sample for the WHOLE pedal, about one nonlinear block, which is why
the BD-2 (two big ones) and HM-2 (three) do not fit at 2x. Ideas not done: merge the linear blocks that only
sit behind an ideal source (BD-2 A/E, HM-2's Color section) into their neighbours or run
them at the base rate around the oversampled core; replace the BD-2's two discrete gain
stages (each ~5 ports) by an op-amp macro-model with finite gain and a dominant pole --
needs the open-loop response fitted and the asymmetric class-A saturation checked.
Do not "fix" CPU by removing oversampling from a pedal without checking the table.

## Fuzz pedals (2026-09-23): hard clipping is the expensive case
The Big Muff, Fuzz Face and Tone Bender rows above show the pattern that matters for the high-gain models to come.
The two that clip *softly* (Big Muff diodes in the feedback path, Fuzz Face with no clipper at all) gain ~20 dB from
1x to 2x. The Tone Bender, with ~70 dB of gain, clips into almost a square wave whose harmonics fall as 1/n and gains
only 6-7 dB per doubling: -28.6 dB at 4x is what the DS-1 has at 2x. Its tiers skip 2x for that reason. Expect the
same from any future high-gain amp or fuzz: the Newton solve stays cheap (1.3 iterations/sample here), and the
oversampling factor it needs is what sets the cost.

## New pedals (2026-09-26): non-harmonic / harmonic at 1x / 2x / 4x / 8x (dev alias measurement, knobs at 0.7)
| Pedal | 1x | 2x | 4x | 8x | tiers chosen (eco / normal / high) | CPU at 1x |
|---|---|---|---|---|---|---|
| RAT (original) | -25.6 | -32.3 | -44.8 | -69.9 | 1x / 2x / 4x | 1.9% |
| RAT 2 | -25.9 | -33.0 | -45.0 | -70.7 | 1x / 2x / 4x | 1.9% |
| Turbo RAT (LEDs, OP07) | -34.9 | -42.2 | -58.3 | -79.9 | 1x / 2x / 4x | 1.9% |
| Crunch Box | -23.3 | -38.7 | -57.6 | -67.9 | 1x / 2x / 4x | 4.3% |
| Zendrive | -40.2 | -54.0 | -74.8 | -96.3 | 1x / 1x / 2x | 2.8% |
| OCD (MOSFET mode) | -25.1 | -40.6 | -62.0 | -75.6 | 1x / 2x / 4x | 5.3% |
The Zendrive's clipper sits in the feedback of a stage with modest gain (x1 .. x500 with the diodes limiting at ~1 V), so like the Tube Screamers it
is clean at 1x. The Crunch Box (x6700 into LEDs), the OCD (hard clipper between two gain stages) and the RATs follow the DS-1 / BD-2 pattern.

## Eco-tier CPU pass (2026-10-11): alias re-measured per offender (non-harmonic / harmonic at 1x, PEDAL_ALIAS probes)
The -40 dB bar decided which eco orders could drop a step and which needed a reduced-order netlist instead.

| Pedal | alias at 1x | verdict |
|---|---|---|
| Overdriver | -41.2 | eco 2x -> 1x (8.8% -> 2.2% eco) |
| Bass Big Muff | -26.2 (wet-only; -43.3 with Dry on was dilution, not headroom) | stays 2x |
| SansAmp BDDI | -59.8 (fully wet) | eco 2x -> 1x (11.2% -> 2.8% eco) |
| Zendrive | -39.8 | borderline, kept |
| Big Muff USA / Russian / Sovtek | -21.2 / -26.2 / -23.3 | reducedOrder: 4 saturating 1-port BJTs (~16% -> ~12% eco) |
| Metal Zone | -21.9 (2x only -27.8) | stays 2x; reduced model is a bigger job (m5218 macros) |
| HM-2 | -19.1 (reduced model, knobs 0.7); -27.8 worst case (knobs 1.0) | stays 2x; reducedOrder shipped (PR #85, bc-diode fix) but 1x is audibly aliased either way |
| ToneBender Ge / Si | -15.3 / -14.5 | stays 2x; 1-port saturating swap misfit the Q2/Q3 feedback pair (level swings +-6 dB) |
| DS-1 / BD-2 / OCD / CrunchBox / RATs / ODR-1 / DT-1 / Darkglass / TubeDriver / FuzzFaces | -10 .. -35 | stays 2x (all fail the -40 dB bar) |

## Octave-up fuzzes (2026-10-13)
Octavia -36.1 / -40.8 / -40.9, Green Ringer -35.3 / -56.4 / -61.9, Super-Fuzz -12.5 / -20.7 / -28.3, Tone Machine -14.1 / -21.7 / -29.1
(1x / 2x / 4x, knobs 0.7). Tiers 2x/2x/4x (Octavia, Green Ringer) and 2x/4x/8x (Super-Fuzz, Tone Machine); details and CPU in
[OctaveFuzzes.md](OctaveFuzzes.md).

## High-gain amps: where the inharmonic content comes from (2026-12-13, E02)

`Tests/AliasStageProbe.cpp` (`ALIAS_STAGES=1`, `=peaks` adds the inharmonic peak frequency, `=fails` lists the ENGL
preamp's failing samples; `PROBE_SR` runs the bare processor at 96/192 kHz, `PROBE_THETA` overrides the netlists'
default integration rule) measures the AmpAliasSurvey quantity at every internal node, audible band only (20 Hz -
20 kHz), max drive, no oversampling. Speaker node, 1318 Hz at 0.3 V, by processor rate:

| amp | 48 kHz | 96 kHz | 192 kHz | reading |
|---|---|---|---|---|
| Diezel | -14 | -30 | -46 | genuine aliasing, folded in the preamp stages; 2x fixes most of it (CPU 11 % -> 21 %) |
| Mark IIC+ | -18 | -16 | -30 | NOT aliasing: v2b/v3a stay put at 2x; the inharmonic peak sits at f0 +- ~540 Hz -- a self-oscillation of the preamp model (the +-102 Hz sidebands of the 2026-12-08 survey are the same family) |
| ENGL Powerball | -0.1 | -1.1 | -35 | preamp netlist (`pre`) fails 3-6 % of samples (400-iteration cap) in bursts of four -> `recover()` -> a periodic step heard as a 100-170 Hz "oscillation"; theta 0.6 / 0.75 / 0.9 / 1.0 does not change it |
| Bogner Uberschall | -0.0 | -0.9 | -38 | same as the ENGL at 0.3 V; theta >= 0.75 removes the failures but the preamp stays chaotic (-7 dB from the first stage) |

The behavioural power stage is not the source in any of them (the speaker is cleaner than the preamp follower), so
ADAA on the power knee would not help these four. The triode model's derivatives were checked
(`Tests/TubeModelJacobianTests.cpp`: analytic vs finite differences <= 1e-6, no table/formula seam), so the solver is
fed consistent Jacobians. Solver health per block: `NodalCircuit::getFailedSamples()` / `getWorstSampleIterations()`.

### Fixes applied (E02 phase 2, 2026-12-13)

- **Power-knee ADAA, Mark IIC+ pilot** (`Source/Effects/KneeAdaa.h`, `MarkIICPlusStyleAmplifierProcessor::kneeAdaa`): the
  behavioural power stage's knee g(u) = u / (1 + |u|^N)^(1/N) is static for a given rail, so first-order ADAA replaces
  g(u_n) by its average over the step (tabulated integral, one table per N, built in prepare()). Speaker inharmonic share,
  max drive, 1x: 1 mV in at 330 / 1318 Hz -68.5 / -27.0 -> -90.7 / -49.7 dB (the power stage is now as clean as the
  preamp); 0.1-0.3 V in -18..-25 -> -19..-28 dB (the preamp's own folding dominates there). Full-vs-reduced: level
  unchanged, treble band 0.06 dB lower; CPU unchanged within noise (12.9 -> 12.5-12.9 %). Guarded by
  `Tests/KneeAdaaTests.cpp`.
- **Power-knee ADAA, rolled out** to the twelve amps with the identical knee code (flag `kneeAdaa` on each). AmpAliasSurvey,
  eco (1x), max drive, inharmonic dB at 330 / 1318 Hz, before -> after:

  | amp | 330 Hz | 1318 Hz |
  |---|---|---|
  | AC30 | -103.6 -> -107.8 | **-36.0 -> -60.9** |
  | JCM800 | -119.6 -> -119.6 | **-46.6 -> -57.9** |
  | Super-Sonic | -75.6 -> -75.6 | **-43.7 -> -54.4** |
  | Super Lead | **-80.3 -> -95.7** | -44.2 -> -46.7 |
  | SLO-100 | -30.2 -> -36.4 | -24.3 -> -28.0 |
  | AC15 | -98.4 -> -102.8 | -39.1 -> -43.3 |
  | Rockerverb | -29.8 -> -30.9 | -23.3 -> -23.6 |
  | 5150 | -24.4 -> -25.1 | -15.9 -> -16.6 |
  | ENGL | -28.2 -> -29.4 | -0.3 -> -0.3 (solver failures dominate, see above) |
  | SVT / Twin / Deluxe | unchanged | -53.9 -> -54.3 / -57.2 -> -57.3 / -76.6 -> -76.7 |

  No amp got worse. Full-vs-reduced stays within every locked bound except the AC15's band (2.19 dB vs 2.0), which fails
  identically with the knee's ADAA off (2.187 vs 2.186) -- a pre-existing failure (E01).
- **Knee variants** (`f (x) = copysign (knee (|x| / k), x)` = bmYmax g (x / k); only the signal term goes through ADAA, the
  constant bias term stays a plain evaluation). Kept where it gains >= 1 dB at either frequency without losing > 0.3 dB at
  the other (eco, max drive, 330 / 1318 Hz, before -> after):

  | amp | 330 Hz | 1318 Hz |
  |---|---|---|
  | Trainwreck Express (before the 2026-12-23 NFB rebuild; same N = 3 knee, re-measure) | **-32.0 -> -53.5** | **-23.6 -> -33.8** |
  | Komet Concorde (same class, N = 2) | **-39.0 -> -61.9** | -14.3 -> -14.2 |
  | Jim Kelley | **-32.3 -> -43.1** | **-19.9 -> -25.1** |
  | Garnet Herzog | **-71.5 -> -79.9** | -28.5 -> -30.4 |
  | Diezel | **-55.3 -> -62.5** | -22.2 -> -24.6 |
  | Bogner Uberschall | -33.0 -> -35.6 | -25.4 -> -25.9 |
  | FTR37 | -44.2 -> -44.2 | -30.9 -> -32.5 |
  | Gibson EH-150 | -119.8 -> -119.8 | -107.5 -> -112.2 |
  | Fryette D120 | -33.3 -> -34.3 | -26.5 -> -26.8 |

  **Not migrated** (measured, no gain): Carr Rambler (1318 Hz -23.8 -> -23.3), Rivera Knucklehead (-37.8 -> -37.1), Sunn
  Model T (-70.4 -> -69.5; also pushed its full-vs-reduced treble band 2.99 -> 3.07 dB, over its 3.0 bound), Dumble ODS
  (+0.5 dB), Dumble Steel String (+0.4 dB). In those the preamp's own folding dominates and the half-sample average only
  reshuffles it. Acoustic 360 already had its own ADAA (#263).
- **Diezel 1x / 2x / 2x** (eco / normal / high; was 1x / 1x / 2x): 1318 Hz max drive -22.2 -> -35.8 dB at normal. Eco stays
  1x (user's choice: 2x costs 11 -> 21 % of a core).

## Amp tiers (E02, 2026-12-13)

**Per-stage oversampling, the card's premise, does not pay for these amps.** In every reducedOrder amp the cost is the
preamp netlist (three to six triodes solved per sample); the behavioural power stage is a handful of biquads and one knee.
Oversampling "only the nonlinear region" therefore means oversampling the preamp, which is ~the whole cost: no cheaper
than wrapping the amp. The knob that matters is the factor per amp and tier, chosen from measurement.

AmpAliasSurvey at max drive, 1318 Hz, with the E02 knee ADAA and solver branch restart in place: 1x (eco) vs 2x (high).
Every amp worse than -45 dB at 1x that 2x improves by >= 6 dB now runs **2x at Normal** too (Eco stays 1x everywhere,
the board's tier -- the user's choice for the Diezel, applied to the rest):

| amp | 1x | 2x |   | amp | 1x | 2x |
|---|---|---|---|---|---|---|
| Bassman | -19.8 | -71.6 | | Garnet Herzog | -30.4 | -65.4 |
| Komet Concorde | -14.2 | -61.2 | | Carr Rambler | -23.8 | -43.0 |
| JTM45 | -18.3 | -56.4 | | Trainwreck Express | -33.8 | -51.7 |
| AC15 | -43.3 | -76.2 | | Matchless HC30 | -31.1 | -48.6 |
| Mesa Bass 400+ | -40.7 | -68.7 | | SLO-100 | -28.0 | -43.8 |
| Astroverb 16 | -21.7 | -48.7 | | Diezel | -24.6 | -39.3 |
| Jim Kelley | -25.1 | -48.7 | | Carmen Ghia | -32.6 | -45.8 |
| FTR37 | -32.5 | -52.5 | | Hot Cat 30 | -23.3 | -34.3 |
| Dual Rectifier | -19.9 | -28.3 | | ENGL Powerball | -22.8 | -29.8 |
| Rockerverb | -23.6 | -30.4 | | Bogner / Fryette | -25.9 / -26.8 | -32.6 / -33.5 |

2x roughly doubles an amp's CPU at Normal (`EffectCostBench`, see the PR). **Not changed** (superseded for the Mark
on 2026-12-22, see the last section): Mark IIC+ (-19.9 -> -20.4 at
2x) and 5150 (-16.6 -> -21.3): their preamp edges are so steep that only 4x helps, and 4x costs 3x the CPU for 3-6 dB
(Mark 12 -> 42 %, 1318 Hz -19.9 -> -26.0; 5150 19 -> 60 %, -16.6 -> -19.6) -- measured, rejected. V4B, Dumble ODS,
Knucklehead: 2x changes < 1 dB. Amps already below -45 dB at 1x (Twin, Super Lead, JCM800, Sunn, ...) keep 1x at Normal.

## Mark IIC+ and 5150: grids behind ideal sources, ringing plates (2026-12-22, E02 follow-up)

The open card asked whether the two amps' preamp bandwidth was faithful. Per-node probes (`AliasStageProbe`, new
`PROBE_DUMP=<dir>` waveform dump, `PROBE_SET="Name=value"` overrides, `ALIAS_STAGES=resp` small-signal response,
5150 taps) found three model errors, none of them in the drawings' component values:

1. **Mark IIC+ V1b's grid was driven by an ideal source.** The preamp is cut into solver blocks; block 2 took Volume 1's
   wiper voltage as an ideal source on V1b's grid, so grid current could not clamp and the grid's Miller capacitance
   filtered nothing (v1b -26 dB inharmonic at 48 kHz, -50 at 96 kHz, -114 at 192 kHz). V1b now sits in block 1 with
   the wiper, and block 1 carries V1b's load (47nF / X / 22nF / 680K / Lead Drive / V2a's grid) as a copy -- the same
   pattern as V2a -> block 3. Block 2 is driven by V1b's plate. Level and CPU unchanged.
2. **5150 V3A's grid, same class.** The stack block computed C11's output (into R26 1M) and V3A's block took it as an
   ideal source -- with the Post up, V3A's grid conducts and nothing clamped it (plate -10 dB inharmonic; the speaker
   stayed at -18..-20 dB at 48, 96 AND 192 kHz, i.e. not aliasing). C11 + R26 now live in V3A's block, driven by the
   Post wiper through its Thevenin resistance (shunt legs 40K || pot bottom || pot top + HIGH's wiper). Speaker,
   1318 Hz / 0.3 V: 48 / 96 / 192 kHz -20.4 / -19.1 / -18.2 -> -22.9 / -22.8 / -38.1 dB.
3. **Ringing plates (Mark).** A saturating 12AX7's plate is a stiff node (100K into ~2 pF, tau ~0.2 us); at the
   netlists' default theta 0.6 it rings from sample to sample on every hard transition: V3a's plate at 192 kHz went
   305 -> 160 -> 38 -> 11.6 -> **290.6** -> 274 -> 159 ... V with zero solver failures (converged, just ringing). That is
   why 2x did nothing for the Mark. Theta 0.9 on the two gain blocks removes it (305 -> 271 -> 137 -> 87 -> 77 V). At 1x it
   would cost ~1.1 dB at 4 kHz in the small-signal response, so it is applied only at the 2x tiers
   (`MarkIICPlusStyleAmplifierProcessor::gainThetaFor`): there the response matches the old 1x one (4 kHz -5.60 vs
   -5.53 dB re 1 kHz, 8 kHz -25.5 vs -27.9 -- closer to the trapezoidal 2x reference -23.8). Tried on the 5150's gain
   blocks too: no gain (its limit is V3A, whose block already runs at 0.9), not applied.

AmpAliasSurvey (max drive, 0.1 V), before -> after:

| amp | Eco 330 / 1318 Hz | Normal 330 / 1318 Hz | High 330 / 1318 Hz |
|---|---|---|---|
| Mark IIC+ | 1318: -19.9 -> -19.3 (330: -27.4 after) | 1x (= Eco) -> **2x: -35.0 / -26.5** | 1318: -20.4 -> -35.0 / -26.5 |
| 5150 | -25.1 / -16.6 -> -31.4 / **-23.0** | same as Eco | 1318: -21.3 -> -30.1 / **-27.6** |

The Mark now meets the tier rule (2x gains >= 6 dB) and runs **1x / 2x / 2x** (`EffectCostBench` 13.0 % -> 24.5 % at
Normal; Eco unchanged at 13.0 %). The 5150 stays 1x / 1x / 2x (2x gains 4.6 dB). What remains at 1x is the cascade's
real near-square output: v2a / v3a edges of a few microseconds carry energy to ~100 kHz in the real amp as well.
Guarded by `Tests/HighGainAliasRegressionTests.cpp`.
