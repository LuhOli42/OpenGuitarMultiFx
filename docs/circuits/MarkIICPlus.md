# Mark IIC+-Style Amplifier

A component-level model of the **Mesa/Boogie Mark IIC+**, built from Bancika's "Mesa Mark IIc+ inspired preamp"
(diy-fever.com, `mesa_IIc_preamp.png`) -- the closest available component-level reference.

Display name: **Mark IIC+-Style Amplifier** (trademark-safe convention).

## 2026-12-22: V1b in block 1, gain-block theta at 2x (E02 follow-up)
* **V1b moved into block 1** with Volume 1 and the tone stack. Block 2 used to drive V1b's grid from the wiper voltage
  as an ideal source, so V1b's grid current could not clamp and its Miller capacitance filtered nothing. Block 1 now
  carries V1b's load as a copy (47nF -> X 100K || 3.3M, 22nF -> 680K -> Lead Drive -> V2a's grid 470K with 120 pF +
  ~51 x cgp), and block 2 is driven from V1b's plate. Level unchanged (AmpAudibleOutput 0.1496 -> 0.1497).
* **Gain blocks at theta 0.9 when oversampled** (`gainBlockTheta` / `gainThetaFor`): the saturating plates rang sample
  to sample at theta 0.6, which is why 2x did nothing for this amp. Registry now 1x / 2x / 2x; Normal 1318 Hz max drive
  -19.9 -> -26.5 dB, 330 Hz -27.4 -> -35.0 dB. Details and numbers: docs/circuits/Oversampling.md, last section.
* The "Three solver blocks" note below is superseded on one point: V1b is in block 1, not block 2.

## 2026-12-13: power-knee ADAA (E02)
The reducedOrder power stage's knee (n = 6) is anti-aliased with first-order ADAA (`KneeAdaa.h`, flag `kneeAdaa`). At
max drive the "digital" content of this amp is mostly aliasing of the 36th / 37th harmonics (inharmonic families at
k f0 +- 539 / 779 Hz for a 1318 Hz note -- not a self-oscillation, as the 2026-12-08 survey's sidebands suggested); at low
drive the knee was the main source and ADAA removes it (-27 -> -50 dB), at full drive the preamp's own steep edges
remain. Numbers: docs/circuits/Oversampling.md.

## 2026-10-08 rebuild (read first; supersedes the stage list below)
The first version misread that drawing: it took "1nF -> 250KB" (V1a's plate -> the TREBLE pot) for "1nF coupling ->
Gain pot", put a Fender stack AFTER the cascade, and read V2b's 3.3K cathode resistor as a "68K/3.3K divider" and
V3a's 87K grid leak as V2b's cathode. The Mark's defining trait is the opposite: **the tone stack right after V1a**,
so the EQ shapes the signal before the cascade distorts it. Now, as drawn:
* **V1a** (150K, 1.5K + 0.47uF; the drawing's switchable 6.8uF bypass left open) -> **tone stack**: 1nF -> Treble
  250KB, 100K slope, 0.1uF -> Bass 250KA (rheostat), 0.047uF -> Middle 10KB (rheostat). Pull Shift scales both
  coupling caps by 4.7/22 (the old model's ratio; the drawing has no shift switch).
* **Volume 1** (1MA, Pull Bright = 470 pF across it) -> **V1b** (100K, 1.5K + 6.8uF) -> 47nF -> X (100K).
* **Rhythm**: X -> 3.3M || 10pF -> A. **Lead**: X -> 22nF -> 680K -> **Lead Drive** (1MA) -> V2a (470K, 120pF grid ->
  cathode, 82K, 1.5K + 2.2uF) -> 22nF -> 270K -> Y (1nF, 68K) -> V2b (270K, 3.3K; its 0.22uF switch open) -> 47nF ->
  250pF || 220K -> A. In Rhythm the Lead Drive's output is grounded (the real amp's channel switching).
* **A** (87K, 547pF) = V3a's grid; V3a (100K, 1.5K) -> 47nF -> 47K -> **Lead Master** (250KA rheostat; forced to
  full in Rhythm) -> 150K -> 22nF -> **V3b** follower (1.5K + 100K, 470K grid leak bootstrapped from their junction;
  ideal follower whose grid-cathode DC is solved by `bootstrappedFollowerDrop()`).
* **Left out on purpose**: Bancika's 4.7K shunt after the 150K is the line-level output pad of his stand-alone
  preamp (~-30 dB); in the amp V3b drives the Master and PI at full level.
* Power block: V3b -> **Master** (1MA divider) -> PI (4x6L6, NFB with Presence/Pull Deep), unchanged otherwise;
  reducedOrder reads the PI grid through `CouplingCapHighpass` (0.022uF / 1M).
* **Three solver blocks** (CPU 15.6% -> 13.0%): V1a + stack + Volume 1 (V1b's ~61 x cgp Miller input capacitance
  kept as the wiper's load) -> V1b/V2a -> V2b/V3a/V3b. Both cuts are where the next stage sits behind a high
  impedance (V1b's grid; 270K and 3.3M into V2b/V3a), so they are feed-forward and near-exact.
* Power Drive (synthetic) defaults to 1.0. Registry trim +13.23 -> -11.79 dB.

Measured (AmpDynamicsBench): Rhythm clean over most of Volume 1, crunch from ~8 (5%), 18% fully up with a hot
input; Lead from crunch at Drive 2 (20%) to full saturation (39%).

### Preamp (five cascaded 12AX7 gain stages)

1. **V1a** (150K plate from B+4/sF, 68K grid stopper, 1M grid leak, 1.5K/0.47µF bypassed cathode)
   - The input stage. Guitar signal enters through a 68K grid stopper.

2. **1nF treble-forward coupling** → **Gain pot** (1MA audio taper, split rGainTop/rGainBot)
   - THE defining voicing element of the Mark series: the tiny 1nF cap rolls off bass before the Gain pot,
     so the high-gain stages amplify mostly upper harmonics. This is what gives the Mark its tight, focused
     lead tone vs. the mushier bass of a Marshall-derived design.

3. **V1b** (100K plate from B+3/sE, 100K series resistor from Gain wiper, 3.3M grid leak, 1.5K/6.8µF cathode)
   - Second gain stage. The 100K series from the wiper adds isolation.

4. **V2a** (82K plate from B+3/sE, 470K grid leak, 120pF enhanced Miller, 1.5K/2.2µF cathode)
   - Third gain stage. 47nF coupling from V1b through a 680K series resistor.

5. **68K/3.3K voltage divider** (attenuates V2a signal to ~4.6%)
   - A deliberate, massive attenuation between V2a and V2b. The Mark's secret: the preamp has FAR more
     gain than any single stage needs, and this divider throws most of it away, keeping only the harmonics
     generated by V2a's clipping.

6. **V2b** (270K plate from B+3/sE, 470K grid leak, 250pF enhanced Miller, 87K unbypassed cathode)
   - Fourth gain stage. Very low current (~25µA), very low gain (~2.5x), plate near supply (~415V).
     The 87K unbypassed cathode makes this a very soft, gradual compression stage.

7. **547pF silver mica coupling** → **V3a** (100K plate from B+2/sD, 220K grid leak, 1.5K unbypassed cathode)
   - Fifth and final gain stage. The 547pF silver mica cap is a high-pass at ~1.3kHz with the 220K grid leak,
     further tightening the bass before the tone stack.

8. **V3b cathode follower** (via `addFollower`)
   - Buffer between the preamp and tone stack. DC offset measured in a two-pass build.

### Tone stack

Fender-derived TMB (treble/mid/bass) with Mark-specific values:
- 47K slope resistor
- 250pF treble cap (vs SLO-100's 470pF — brighter)
- 22nF bass and mid caps
- Treble 250K, Mid 25K, Bass 250K linear pots

### Phase inverter

12AX7 long-tailed-pair, same topology as the SLO-100:
- 82K/81K plate loads, 470Ω tail resistor
- 47pF compensation cap between plates
- 22nF coupling caps to the power tubes

### Power amp

4 x 6L6GC beam tetrodes as two push-pull pairs (fixed bias at -55V):
- 0.047µF coupling caps, 1.1K grid stoppers, 220K grid leak resistors
- Same topology as the SLO-100

### Output transformer and global feedback

- 150K feedback resistor (vs SLO-100's 175K — more aggressive feedback for the lead channel)
- 25K presence pot, 0.1µF feedback cap, 1.5nF stray capacitance

### Power supply

470V nominal (vs SLO-100's 497V). Solid-state rectifier, 60Ω series resistance.
Choke-filtered chain: sA (plates) → sB (screens) → 10K → sC (PI/B+1, 16µF) → 10K → sD (B+2/V3, 10µF) →
1K → sE (B+3/V1b/V2, 10µF) → 1K → sF (B+4/V1a, 10µF).

## DC operating point (verified)

| Node | Voltage |
|------|---------|
| Plate rail (sA) | 470.0 V |
| Screen rail (sB) | 468.8 V |
| PI rail (sC) | 391.7 V |
| V3 rail (sD) | 317.6 V |
| V2 rail (sE) | 313.4 V |
| V1 rail (sF) | 312.5 V |
| V1a plate | 182.8 V |
| V1b plate | 211.7 V |
| V2a plate | 124.2 V |
| V2b plate | 301.2 V (near supply — very low current, as expected for 87K unbypassed cathode) |
| V3a plate | 214.5 V |
| Follower out | 214.5 V |
| PI tail | 2.9 V |
| Bias node | -51.3 V |

## Open issues

Same kg1 instability pattern as the SLO-100 and JCM800. The 40x kg1 stability fix that collapsed the
full reference's gain has since been REMOVED (see CircuitFamilies.md's dead-reference repair section).
The reduced-order power stage keeps the
Twin Reverb's own fitted 6L6GC constants (same tube type, same push-pull topology) rather than calibrating
against this unreliable reference.

## Performance

- Full model plucked note: 0 failures, 0 recoveries (was near-silent under kg1 collapse; healed since)
- Reduced-order: ~14.7% avg CPU, ~20.5% worst block (5 preamp gain stages — same cost class as the SLO-100)
- Unity trim: -0.51 dB

## Phase inverter rewired (2026-11-02)

Source: the factory "Driver Circuit" on the Mark IIC+ power-amp sheet (el34world `Boogie_mkiic_plus.pdf`, page 2).
V5B is drawn upside down on that sheet.

- **Grids**: both return through 100K to the tail node T.
- **Tail**: cathodes → 470 → T → 22K → N, then from N: 3.3K ∥ .047µ → 1.5K → ground.
- **V5B's grid**: AC-grounded to N by 1µF.
- **Feedback leg** into N: Presence 250K rheostat → 3.3K → 68K ∥ .0022µ. It comes from the 8 Ω speaker, so it is
  scaled by √2 for this model's 16 Ω tap.

The old netlist returned V5B's grid to the ~0 V feedback node while the cathodes sat near 30 V. That half was cut off,
the loop was dead, and the Presence was a stand-in shunt.

| | Before | After |
|---|---|---|
| PI plates at idle | 221 / 388 V | 273 / 273 V |
| AFVR level | — | 0.57 dB |
| AFVR band | — | 1.37 dB |

The AFVR figures are within the 5 / 6 dB bounds. The reduced path the app runs is unchanged.
