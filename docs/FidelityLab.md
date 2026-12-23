# E01 fidelity lab

Offline tooling lives in `tools/fidelity`; it never runs on the audio thread.
Dependencies: Python, NumPy and SciPy. The pinned
`tools/fidelity/requirements.txt` is the Python 3.11 CI environment; the local
pilot used Python 3.14 / NumPy 2.5.3 / SciPy 1.18.1. Reports record actual
versions; do not assume numerical equivalence across environments.

```sh
python3 tools/fidelity/lab.py corpus /tmp/ogmfx-corpus
python3 tools/fidelity/lab.py validate /tmp/ogmfx-corpus/manifest.json
python3 tools/fidelity/lab.py run \
  --manifest /tmp/ogmfx-corpus/manifest.json \
  --matrix tools/fidelity/smoke.json \
  --renderer build/Tests/OpenGuitarMultiFx_RenderFx_artefacts/Release/OpenGuitarMultiFx_RenderFx \
  --out /tmp/ogmfx-measurements
python3 -m unittest discover -s tools/fidelity -p 'test_*.py'
```

The corpus contains deterministic silence, sine, two-tone, burst, sweep, noise,
impulse and step probes, plus available attributed DI fixtures. The manifest
records sample rate, length, channels, SHA-256, source, license, split and known
calibration. Validation rejects modified files. Generated and downloaded inputs
are currently validation-only: do not use them to fit model coefficients.

Downloaded single-coil and humbucker notes, plus Guitar-TECHS chord and
palm-mute excerpts, are licensed CC BY 4.0; see the README beside each WAV
under `Tests/fixtures/di`. The corpus has 14 inputs: nine synthetic probes,
one pre-existing CC0 guitar DI, and four attributed CC BY 4.0 DIs. It still
lacks controlled pick-strength and guitar-volume sweeps. The DIs have no known
voltage calibration; EGFxSet additionally normalized its recording at source.
Do not use them to claim physical breakup accuracy.

A matrix selects effects by registry key, parameters, quality, block size,
sample rate, explicit input gain, optional crop, and optional 2/4/8x reference.
Outputs are float WAV to preserve values above full scale. Reports retain raw
levels, peaks, DC, envelope, band energy, coherent THD/even/odd and two-tone IMD.
Stereo channels are measured independently. Full-scale excursions are reported,
not silently normalized. JSON records renderer hash, source hashes, commit,
tracked diff hash, resolved parameters and command; logs are kept per render.
Untracked source changes are not represented by the tracked diff hash.

Nonharmonic spectral energy is not an alias-only metric: noise and time-varying
behavior also contribute. The high-rate reference residual includes phase and
latency; it is not automatically a fidelity score. Physical residuals preserve
level differences; listening residuals apply a separately reported RMS gain.
Burst envelope traces support attack/recovery inspection, not a fitted time
constant. No perceptual acceptance threshold has yet been established.

For an explicit RMS/peak/band regression budget:

```sh
python3 tools/fidelity/lab.py compare baseline/report.json candidate/report.json --tolerance-db 0.1
```

The number above is an example, not an accepted sonic tolerance. Comparison
requires matching manifests, matrices, inputs, configurations and job sets.
Band energy detects coarse spectral changes even at equal RMS. The `--limits` mode additionally supports explicit per-job numeric metric
paths, including THD/IMD/DC, with a required reason for each budget. Envelope
and residual acceptance policies remain to be established.
Review and justify budgets before checking in a baseline; never overwrite a
baseline merely because a candidate failed.

The native test runner sorts suite names, fixes its seed, prints selection,
provides `--list`, and rejects empty filters/shards. `--shard i/n` is zero-based.
The measurement-math workflow runs analytical tests on PRs; the native CI
leg also renders the smoke matrix and uploads WAVs/JSON/logs, including failed
measurement artifacts. Both workflows record or pin Python dependencies; manual `extended_dsp` on the main CI workflow runs 16 native correctness
shards, excludes only Bench, and uploads logs even on failure.

Since 2026-12-23 the smoke matrix is a gate: after rendering, CI compares the report with
`tools/fidelity/baselines/ci-smoke.json` under `ci-smoke-limits.json` and fails on drift. It holds six TS808 jobs
and three amp jobs (AC15 hot sine and chord, Uberschall palm mute, both on the paths `quality: high` selects). The
baseline is a CI artifact, not a local render; how to regenerate it after an intended DSP change is in
`tools/fidelity/baselines/README.md`. The budgets catch code changes; they are not perceptual thresholds, and
physical/perceptual allowances remain outstanding.

Known failures reproduced before these changes: AC15 full/reduced band error
about 2.187 dB against a 2 dB bound; Uberschall full solver failure fraction
about 0.05965 against 0.02. The AC15 reduced-stage shelf now follows its drive
envelope; the Uberschall full-stage speaker load uses a calibrated effective
voice-coil inductance. (Both revised on 2026-12-23, see "Revision after the E02 merges" below.) On 2026-12-22, the targeted full-vs-reduced test passed:
AC15 worst level/band errors 1.89/1.97 dB (bounds 2.5/2.0), Uberschall
1.15/1.75 dB (bounds 2.0/6.0) with a driven full-solver failure fraction
0.007342 (bound 0.02). No thresholds were relaxed. These are internal-model
comparisons, not external amplifier measurements. The complete 37-amp
AmpFullVsReducedConsistency suite and AmpReferenceHealth also passed on the
final build. InputSource was removed
from the generic Mix law because it mixes external device input;
DeviceIoProcessors verifies its actual routing/mix contract. The full MixLaw
suite and DeviceIoProcessors suite both passed on 2026-12-22 after the fix.

For listening validation, randomize A/B labels, preserve a physical-level pair
and a separately level-matched pair, document playback chain and listener,
and record audible differences before revealing labels. Human listening and
real-hardware electrical calibration remain required; automated metrics do
not certify that a model matches an amplifier or pedal.

## Local validation evidence (2026-12-13)

Base commit: `9bc4a046303d724d2a0829b79be8dd94cefa6cd4`; local uncommitted changes.
Renderer SHA-256: `76df0d29bcabf291be4b53be10dbd6887f9eb39b5610dc99745faff826aa1e28`.

Six matrix renders repeated with identical output SHA-256 hashes (6/6).
RMS, peak and band drift checks passed at 0.000001 dB; this is a same-machine
repeatability check, not a proposed cross-platform or audible threshold.

| Job | RMS dBFS | Peak dBFS |
|---|---:|---:|
| ts-low | -21.71470 | -18.43456 |
| ts-hot | -14.19514 | -10.57990 |
| ts-imd | -18.50930 | -13.74009 |
| ts-silence | -222.63396 | -222.63396 |
| ts-single-coil-note | -23.54568 | -6.22152 |
| ts-humbucker-note | -25.80346 | -14.04553 |

DeviceIoProcessors passed on 2026-12-13 and 2026-12-22; MixLaw passed
on 2026-12-22. Invalid filter, malformed shard and unknown-option
checks returned exit 2. Analytical tests cover cubic THD, equal-RMS spectral
changes, silence/nonfinite inputs, physical versus listening gain, corpus
integrity and report regression/missing-job handling.

## Prepare a listening pair

```sh
python3 tools/fidelity/lab.py listen reference.wav candidate.wav --out /tmp/ab-pair --seed 42
```

This writes randomly assigned A/B physical originals, separate RMS-matched
float WAVs, a listening-notes template and `reveal.json`. Keep the reveal file
closed until observations are recorded. The matched pair gets a common gain
if needed for 1 dB of peak headroom; all gains are recorded. Physical originals
remain byte-identical, including any excursions above full scale. Inputs must
have identical rate, duration and channel count. No phase/latency alignment or
perceptual loudness model is applied. Identical-input generation was exercised
as a harness check; it is not a completed listening evaluation.

The extended matrix (`--matrix tools/fidelity/extended.json`) covers TS808,
DS-1, Big Muff, Fuzz Face, AC15 and Uberschall, each with two sine levels,
two-tone, burst, silence, single-coil DI, humbucker DI, chord and palm-mute DI.
The chord and palm-mute jobs explicitly render the first two seconds of each
four-second fixture. Successful measurement does not imply a physically faithful
model. The AC15/Uberschall full-versus-reduced checks were repaired and rerun
separately on 2026-12-22; no listening or measured-hardware comparison followed.

The original 42 extended renders repeated with identical output hashes (42/42).
The versioned local pilot and its zero-drift limits passed against the
independent repeat. See `tools/fidelity/baselines/README.md` for scope and
commands. That pilot predates the new DIs and 54-job matrix and cannot be
compared directly with a current report.

After the AC15/Uberschall corrections, a new 42-job extended render repeated with
identical output hashes (42/42). It changed seven
output hashes, all AC15. The Uberschall renderer uses the reduced path, so its
full-netlist speaker-load correction does not change those jobs. Against the
pre-correction pilot, AC15 RMS changes range from +0.287 to +1.337 dB on the
non-silent jobs; the silence change is +1.456 dB around -168 dBFS. The pilot's
zero-drift comparison therefore fails as intended. Keep the old baseline until
the audible and physical effects are reviewed; it is not a current acceptance
target for AC15. An anonymized, level-matched single-coil A/B pair was prepared
locally, but no human listening result has been recorded.

On 2026-12-23, the corpus gained two attributed Guitar-TECHS excerpts for
chords and palm mute. The expanded 54-job matrix completed twice on the host:
54/54 jobs measured and 54/54 output WAV SHA-256 hashes matched between runs.
The manifest validated all 14 inputs, and all 10 Python lab tests passed.
This checks local reproducibility, not audio fidelity or cross-platform
agreement. The corpus identity is
`5a62b6eeeb7830c425d5e4c4a061e4bbf30ec90f019d1833519d427f90aa4fb3`;
the matrix SHA-256 is
`1472b5dec49e739492c35af2d92c3c1ffb4cd28198440192d46dc9c28ef4d5e7`.
The old 42-job pilot is available in git history only for the historical before-change review.

Runner selection was also checked across four shards: all 188 registered
suites appeared exactly once, with no missing suites. A deliberately empty
shard returned exit 2. This verifies selection, not execution of all 188 suites.

## Revision after the E02 merges (2026-12-23)

The corrections above were measured on 9bc4a04. Rebased on main after the E02 PRs (#286-#292), they were measured
again:

- **Uberschall.** With the generic 1.1 mH voice coil restored, the full path's driven solve-failure fraction is
  0.000250 / 0.000258 (bound 0.02). The E02 solver work had already removed the 5.97 % failure regression, so the
  0.3 mH calibration was no longer needed. A speaker inductance chosen to make a solver converge changes the
  circuit, so it was reverted. Full vs reduced: level 1.30 dB (bound 2.0), band 3.36 dB (bound 6.0).
- **AC15.** On current main the 2026-12-22 fit failed again: band 2.00 dB against 2.0 (the E02 knee ADAA moved the
  reduced path). Its HF gain *above* 1 at quiet levels also worked against the 100 Hz sweep. A random search plus
  local refinement over shelf frequency, gains, drive knee and trim, scored against both chords and the
  seven-level sweep, gave two level-dependent shelves (90 Hz and 2.4 kHz) and a 0.80 trim. Result: chord level 1.60
  dB (bound 2.5), band 1.32 dB (bound 2.0), sweep worst 1.32 dB (bound 2.0). The same search over the one-shelf
  form could not get the band error below 1.85 dB. The constants are in AC15StyleAmplifierProcessor.h. This is
  internal consistency with the full netlist, not an AC15 measurement.

## Levels and control positions

`tools/fidelity/controls.json` covers TS808, DS-1, Big Muff, Fuzz Face, AC15 and Uberschall. Each circuit has nine
independent jobs: the 0.4-peak coherent sine at -24/-12/0 dB input gain, crossed with its drive/sustain/fuzz/volume
control at 0/0.5/1. Other controls retain their recorded factory defaults. This gives 54 cases and an input/output
curve at each control position. These digital gain changes are **not** recordings of different picking force or
guitar-volume settings (which can also change the source impedance and spectrum).

Run the matrix with the same `lab.py run` command above, replacing `smoke.json` with `controls.json`. The manual
`extended_dsp` CI run now also renders both `extended.json` and `controls.json` and uploads their WAVs, resolved
parameters, envelopes and metrics as `fidelity-extended-measurements`. These extended renders check that every job
can be measured; only the versioned smoke baseline is currently a cross-commit regression gate.

To review two compatible runs without averaging away errors at different operating points:

```sh
python3 tools/fidelity/lab.py limits baseline/report.json --out limits.json
python3 tools/fidelity/lab.py compare baseline/report.json candidate/report.json \
  --limits limits.json --out comparison
```

`comparison/comparison.json` and `.md` record signed candidate-minus-baseline deltas for every limited metric,
with each job's input gain and both explicit and resolved controls, including passing measurements. Failures still
return exit 1; invalid/incompatible reports return exit 2. The default budgets are numerical regression budgets,
not established listening thresholds. Review them for the chosen experiment before adopting them as acceptance.
The PR smoke CI preserves the same comparison artifact, including when a metric fails.

## Remaining physical and listening acceptance

The automated lab is usable independently of the following external validation. Do not mark these complete based
on a successful render, an A/B export or an internal full-versus-reduced comparison:

1. **Controlled DI capture (E01.1 / E05.1):** record single-coil and humbucker on the same interface/input, with all
   automatic gain, effects and normalization disabled. Log guitar/pickup, pickup selector, interface, input mode,
   sample rate, gain setting, performer and date. Capture silence, isolated light/strong picking, chords and palm
   mute, then repeated phrases at documented guitar-volume positions. Preserve raw WAVs; record consent/license,
   SHA-256 and fit/validation split. Reserve independent takes for validation, never use them to fit coefficients.
2. **Electrical calibration (E05.1):** record the measured input voltage and corresponding raw digital level using
   the actual interface and an appropriate known reference; document instrument uncertainty and the signal chain.
   Do not infer volts from downloaded/normalized DI files. Until measured, `physical_reference` remains null.
3. **Blind listening:** use the `listen` command on equal-duration/rate reference and candidate renders from the
   same DI and cabinet. Record commit, controls, input calibration, cabinet/IR hash, playback chain, listener and
   date. Listen to the original-level pair and the separately RMS-matched pair. Fill attack, decay, noise, artifacts,
   preference and repeatability notes before opening `reveal.json`. Keep unresolved differences in individual
   circuit cards. Human approval and physical/perceptual limits remain unmeasured until these results exist.
