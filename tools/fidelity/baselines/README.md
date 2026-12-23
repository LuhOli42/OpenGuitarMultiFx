# CI smoke baseline

`ci-smoke.json` is the `report.json` of the `fidelity-smoke-measurements` artifact from the x86_64 CI job, rendered
in the pinned toolchain image (`tools/toolchain/Dockerfile`). `ci-smoke-limits.json` comes from it:

```sh
python3 tools/fidelity/lab.py limits tools/fidelity/baselines/ci-smoke.json --out tools/fidelity/baselines/ci-smoke-limits.json
```

The CI job renders `tools/fidelity/smoke.json` again and fails if any metric drifts past its budget
(`make_limits` in `lab.py`: 0.1 dB levels/bands, 1e-4 DC, 0.01 THD/even/odd/IMD ratio, 1 dB nonharmonic floor).
The CI renders repeat bit for bit, so a failure is a code change, never noise.

Why the baseline must come from CI: the renderer is built by the image's compiler, and a local build uses
another one. The corpus itself is generated with scalar libm `math.sin`/`math.cos`, not NumPy's vectorised trig:
NumPy's SIMD dispatch (AVX-512/SVML) picks a different code path per runner CPU, and on 2026-12-23 an AWS and an
Azure runner produced different `sweep.wav` bytes from the same image. A report from a developer machine has different input hashes, and `compare`
rejects it (exit 2) instead of comparing it.

A DSP change that moves a smoke job: download the failing run's artifact, replace `ci-smoke.json` with its
`render/report.json`, regenerate the limits, and state the measured differences in the PR. Never widen a budget
to make a run pass. The same applies to a toolchain image change that alters the corpus hashes.

The earlier 42-job local pilot (2026-12-13) was removed on 2026-12-23: it no longer matched the matrix and its
zero-drift budgets could not gate anything. It is in git history (commit 9653ed9).
