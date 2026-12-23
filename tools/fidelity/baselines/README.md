# Local pilot observation

`host-pilot.json` records 42 renders of `extended.json` on 2026-12-13.
Source: base commit 9bc4a046303d724d2a0829b79be8dd94cefa6cd4 plus the local E01
changes. Renderer, measurement tool, tracked diff, corpus and matrix hashes
are embedded. Commands and source absolute paths are omitted; envelope traces and ungated transfer comparisons
are omitted to keep the reference small. Regenerate full traces with the lab.

Every output WAV had an identical SHA-256 across two consecutive runs. The
per-job limits in `host-pilot-limits.json` therefore use **zero absolute drift**
for this initial same-build, same-host repeatability gate. These are deliberately
strict diagnostic limits, not an allowance for other compilers/CPUs or an
assertion that the circuit models are physically correct. The AC15/Uberschall
full-versus-reduced failures present at this baseline were corrected locally on
2026-12-22. Their resulting renders are expected to differ from this pilot;
retain the old report as a before-change observation until the deltas and a
replacement baseline are reviewed.

```sh
python3 tools/fidelity/lab.py compare tools/fidelity/baselines/host-pilot.json \
  /tmp/e01-extended/report.json \
  --limits tools/fidelity/baselines/host-pilot-limits.json
```

A future approved DSP change must include its measured difference and a review
of the affected limits/reference. Do not regenerate these files to hide a
failure. Cross-platform numerical allowances and physical/perceptual tolerances
remain to be established from measurements. This pilot is not a mandatory CI
gate while that review is outstanding.

The corpus and `extended.json` were expanded later to 14 inputs and 54 jobs,
adding licensed chord and palm-mute DIs. The versioned pilot preserves the old
42-job matrix/manifest identities and therefore cannot be compared directly
with new extended reports. It remains a historical before-change observation.
