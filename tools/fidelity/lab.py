#!/usr/bin/env python3
"""Offline, manifest-driven DSP measurements. Never imported by the audio engine."""
import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys

import numpy as np
import scipy
from scipy import signal
from scipy.io import wavfile

ROOT = Path(__file__).resolve().parents[2]
SEED = 1329048902
# CI runs this inside the toolchain container as root on a checkout owned by the runner user; git refuses such
# a "dubiously owned" repository unless it is marked safe for this one command.
GIT = ["git", "-c", f"safe.directory={ROOT}"]


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def save_json(path, value):
    Path(path).write_text(json.dumps(value, indent=2, allow_nan=False) + "\n")


def read_audio(path):
    sr, x = wavfile.read(path)
    if np.issubdtype(x.dtype, np.integer):
        if x.dtype == np.uint8:
            x = (x.astype(float) - 128) / 128
        else:
            x = x.astype(float) / (2 ** (np.iinfo(x.dtype).bits - 1))
    x = np.asarray(x, dtype=float)
    if x.ndim == 1:
        x = x[:, None]
    if len(x) < 2 or not np.isfinite(x).all():
        raise ValueError(f"empty/non-finite audio: {path}")
    return sr, x


def db(value):
    return float(20 * np.log10(max(float(value), 1e-15)))


def basic(x, sr):
    if len(x) < 2 or sr <= 0 or not np.isfinite(x).all():
        raise ValueError("metrics require nonempty finite audio")
    rms = float(np.sqrt(np.mean(x*x)))
    frame = max(1, int(sr * .01))
    env = [float(np.sqrt(np.mean(x[i:i+frame]**2))) for i in range(0, len(x), frame)]
    active = np.flatnonzero(np.asarray(env) > max(max(env)*.01, 1e-9))
    frequencies, psd = signal.welch(x, sr, nperseg=min(4096, len(x)))
    bands = {f"{lo}-{hi}": db(np.sqrt(np.sum(psd[(frequencies >= lo) & (frequencies < hi)])
                                         * (frequencies[1]-frequencies[0])))
             for lo, hi in [(20, 120), (120, 400), (400, 1600), (1600, 6000), (6000, sr/2)]}
    return dict(rms_dbfs=db(rms), peak_dbfs=db(np.max(np.abs(x))), dc=float(np.mean(x)),
                crest_db=db(np.max(np.abs(x))/max(rms, 1e-15)),
                over_full_scale=int(np.count_nonzero(np.abs(x) > 1)),
                onset_ms=float(active[0]*10) if len(active) else None,
                last_active_ms=float(active[-1]*10) if len(active) else None,
                envelope_10ms=env, bands_dbfs=bands)


def tone_metrics(x, sr, frequencies):
    # Only a final, integer-second, coherent window is admitted. DI never goes here.
    n = int(sr)
    if (len(x) < n or not 1 <= len(frequencies) <= 2
            or any(not 0 < f < sr/2 or abs(f - round(f)) > 1e-8 for f in frequencies)):
        raise ValueError("tone metrics require >=1 second and integer-Hz tones")
    power = np.abs(np.fft.rfft(x[-n:]))**2
    power[1:-1] *= 2
    power /= n*n
    fund = sum(power[int(f)] for f in frequencies)
    if fund < 1e-20:
        return {"valid": False, "reason": "fundamental below measurement floor"}
    harmonic_bins = {int(f*h) for f in frequencies for h in range(1, int((sr/2-1)/f)+1)}
    residual_mask = np.ones(len(power), dtype=bool)
    residual_mask[0] = False
    residual_mask[list(harmonic_bins)] = False
    result = {"valid": True, "nonharmonic_to_fundamental_db": db(np.sqrt(power[residual_mask].sum()/fund))}
    if len(frequencies) == 1:
        f = int(frequencies[0])
        hs = [(h, power[h*f]) for h in range(2, int((sr/2-1)/f)+1)]
        even = sum(p for h, p in hs if h % 2 == 0)
        odd = sum(p for h, p in hs if h % 2 == 1)
        result.update(thd_ratio=float(np.sqrt((even+odd)/fund)),
                      even_ratio=float(np.sqrt(even/fund)), odd_ratio=float(np.sqrt(odd/fund)))
    elif len(frequencies) == 2:
        a, b = map(int, frequencies)
        bins = {abs(m*a+k*b) for m in range(-3, 4) for k in range(-3, 4)
                if m and k and 2 <= abs(m)+abs(k) <= 3}
        bins = {v for v in bins if 0 < v < sr/2 and v not in harmonic_bins}
        result["imd_order_2_3_ratio"] = float(np.sqrt(sum(power[v] for v in bins)/fund))
    return result


def compare_audio(reference, candidate, sr):
    if reference.shape != candidate.shape:
        raise ValueError("comparison requires identical shape/rate; no silent truncation")
    rms_ref = np.sqrt(np.mean(reference**2))
    rms_test = np.sqrt(np.mean(candidate**2))
    if rms_ref < 1e-15:
        return {'level_delta_db':None,'physical_residual_db':None,
                'listening_gain_db':None,'level_matched_residual_db':None,
                'reason':'silent reference; inspect absolute output noise/DC instead',
                'alignment':'none'}
    if rms_test < 1e-15:
        return {'level_delta_db':None,'physical_residual_db':0.,
                'listening_gain_db':None,'level_matched_residual_db':None,
                'reason':'silent candidate; level matching is undefined','alignment':'none'}
    gain = rms_ref / max(rms_test, 1e-15)
    return {"level_delta_db": db(rms_test)-db(rms_ref),
            "physical_residual_db": db(np.sqrt(np.mean((candidate-reference)**2))/max(rms_ref, 1e-15)),
            "listening_gain_db": db(gain),
            "level_matched_residual_db": db(np.sqrt(np.mean((candidate*gain-reference)**2))/max(rms_ref, 1e-15)),
            "alignment": "none; residual includes latency/phase, not an alias-only measurement"}


def corpus(out):
    out.mkdir(parents=True, exist_ok=True)
    sr = 48000
    t = np.arange(sr*2)/sr
    # Scalar libm trig, not numpy's: numpy picks a SIMD (AVX-512 / SVML) sin/cos when the CPU has it, and the last bits
    # then depend on the runner. The corpus hash gates CI, so the probe signals must be bit-identical on every x86_64 host
    # (an AWS and an Azure runner disagreed on sweep.wav with the same numpy 1.26.4, 2026-12-23).
    def tone(hz):
        return np.array([math.sin(2*math.pi*hz*n/sr) for n in range(len(t))])
    def log_sweep(f0, f1, t1):
        # scipy.signal.chirp(method="logarithmic", phi=0): cos(2 pi f0 t1 / ln(f1/f0) * ((f1/f0)^(t/t1) - 1))
        k = 2*math.pi*f0*t1/math.log(f1/f0)
        return np.array([math.cos(k*(math.exp(math.log(f1/f0)*(n/sr)/t1) - 1)) for n in range(len(t))])
    sine = tone(997)
    envelope = np.where(t < .25, 0, np.where(t < .75, 1, np.where(t < 1.25, .1, 0)))
    probes = {"silence": np.zeros_like(t), "sine-low": .03*sine, "sine-hot": .4*sine,
              "two-tone": .1*(sine+tone(1201)),
              "burst": .3*sine*envelope,
              "sweep": .1*log_sweep(20, 20000, 2),
              "noise": np.random.default_rng(SEED).uniform(-.1, .1, len(t)),
              "impulse": np.r_[.5, np.zeros(len(t)-1)],
              "step": .1*envelope}
    entries = []
    for name, x in probes.items():
        path = out / (name + ".wav")
        wavfile.write(path, sr, x.astype(np.float32))
        entries.append(dict(id=name, path=path.name, sha256=digest(path), split="validation",
                            source="deterministic project generator", license="project-generated test signal",
                            sample_rate=sr, frames=len(x), channels=1,
                            calibration={"physical_reference": None, "normalization": "none"},
                            frequencies=[997] if name.startswith("sine-") else [997,1201] if name == "two-tone" else []))
    fixture = ROOT / "Tests/fixtures/di/guitar-di.wav"
    if fixture.exists():
        fs, x = read_audio(fixture)
        entries.append(dict(id="guitar-di", path=str(fixture), sha256=digest(fixture), split="validation",
                            source="https://freesound.org/people/josefpres/sounds/721687/", license="CC0-1.0 (existing fixture attribution)",
                            pickup="unknown", sample_rate=fs, frames=len(x), channels=x.shape[1],
                            calibration={"physical_reference": None, "normalization": "unknown at source"}, frequencies=[]))
    for folder, filename, name, source, pickup, normalization in [
        ('egipt', 'hb-couple-ordinario-12-44.wav', 'humbucker-note',
         'https://zenodo.org/records/15205644', 'Gibson SG, both humbuckers', 'unknown at source'),
        ('egfxset', 'neck-string6-fret22.wav', 'single-coil-note',
         'https://zenodo.org/records/7044411', 'American Stratocaster, neck', 'normalized at source'),
        ('guitartechs', 'p1-palm-mute-0-4s.wav', 'palm-mute',
         'https://zenodo.org/records/14963133', 'Ibanez PF300, bridge', 'unknown at source'),
        ('guitartechs', 'p1-set1-aug-0-4s.wav', 'chord',
         'https://zenodo.org/records/14963133', 'Ibanez PF300, bridge', 'unknown at source')]:
        path = ROOT / 'Tests/fixtures/di' / folder / filename
        if path.exists():
            fs, x = read_audio(path)
            entries.append(dict(id=name, path=str(path), sha256=digest(path), split='validation',
                                source=source, license='CC-BY-4.0', pickup=pickup,
                                sample_rate=fs, frames=len(x), channels=x.shape[1], frequencies=[],
                                calibration={'physical_reference':None, 'normalization':normalization}))
    save_json(out / "manifest.json", dict(version=1, seed=SEED, entries=entries))


def validate_manifest(path):
    data = json.loads(path.read_text())
    if data.get("version") != 1 or not data.get("entries"):
        raise ValueError("unsupported or empty corpus")
    result = {}
    for item in data["entries"]:
        name = item["id"]
        if name in result or not name or any(c not in "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_" for c in name):
            raise ValueError("duplicate/unsafe corpus ID")
        for field in ["source", "license", "split", "calibration", "sha256"]:
            if not item.get(field):
                raise ValueError(f"missing {field}: {name}")
        source = (path.parent / item["path"]).resolve()
        if digest(source) != item["sha256"]:
            raise ValueError(f"hash mismatch: {name}")
        sr, x = read_audio(source)
        if (sr, len(x), x.shape[1]) != (item["sample_rate"], item["frames"], item["channels"]):
            raise ValueError(f"audio metadata mismatch: {name}")
        if item["split"] not in ["fit", "validation"]:
            raise ValueError(f"invalid split: {name}")
        result[name] = (item, source)
    return result


def render(binary, infile, outfile, job, sr, catalog):
    params = job.get("parameters", {})
    chain = job["effect"].split("+")
    resolved = {}
    for key in chain:
        if key not in catalog:
            raise ValueError(f"unknown effect {key}")
        resolved[key] = {name: spec['default'] for name, spec in catalog[key].items()}
    for key, value in params.items():
        targets = [p for p in resolved.values() if key in p]
        if not targets or not isinstance(value, (int, float)) or not math.isfinite(value):
            raise ValueError(f"invalid parameter {key}")
        for effect in chain:
            if key in catalog[effect]:
                spec = catalog[effect][key]
                if not spec['min'] <= value <= spec['max']:
                    raise ValueError(f"out-of-range parameter {key}: {value}")
        for target in targets:
            target[key] = value
    cmd = [str(binary), str(infile), str(outfile), job["effect"],
           "--quality="+job.get("quality", "eco"), "--block="+str(job.get("block",128))]
    cmd += [f"{k}={v}" for k,v in sorted(params.items())]
    env = dict(os.environ, OGMFX_CAB="on", OGMFX_QUALITY=job.get("quality","eco"))
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True, env=env, timeout=job.get("timeout_seconds",300))
    except subprocess.TimeoutExpired as error:
        chunks = [v.decode(errors='replace') if isinstance(v,bytes) else v or ''
                  for v in [error.stdout,error.stderr]]
        outfile.with_suffix('.log').write_text(''.join(chunks)+'\nRenderer timed out.\n')
        raise
    outfile.with_suffix(".log").write_text(proc.stdout+proc.stderr)
    if proc.returncode:
        raise RuntimeError(f"renderer exit {proc.returncode}: {outfile.with_suffix('.log')}")
    fs, y = read_audio(outfile)
    if fs != sr:
        raise ValueError("renderer sample-rate mismatch")
    return y, dict(command=cmd, parameters=resolved, environment={"OGMFX_CAB":"on", "OGMFX_QUALITY":env["OGMFX_QUALITY"]})


def run(args):
    inputs = validate_manifest(args.manifest)
    matrix = json.loads(args.matrix.read_text())
    jobs = matrix["jobs"]
    if not jobs or len({j["id"] for j in jobs}) != len(jobs):
        raise ValueError("empty matrix or duplicate job ID")
    args.out.mkdir(parents=True, exist_ok=True)
    catalog_proc = subprocess.run([str(args.renderer.resolve()), "--list"], capture_output=True, text=True, check=True)
    (args.out / "catalog.txt").write_text(catalog_proc.stdout)
    catalog = {}
    for line in catalog_proc.stdout.splitlines():
        if line.startswith("FX "):
            current = line.split()[1]; catalog[current] = {}
        elif line.startswith("  P "):
            fields = line[4:].split("|")
            catalog[current][fields[0]] = dict(min=float(fields[2]), max=float(fields[3]), default=float(fields[4]))
    commit = subprocess.run(GIT+["rev-parse","HEAD"], cwd=ROOT, capture_output=True,text=True,check=True).stdout.strip()
    dirty = subprocess.run(GIT+["diff","--binary","HEAD"], cwd=ROOT,capture_output=True,check=True).stdout
    report = dict(version=1, commit=commit, tracked_diff_sha256=hashlib.sha256(dirty).hexdigest(),
                  renderer_sha256=digest(args.renderer), manifest_sha256=digest(args.manifest),
                  corpus_sha256=hashlib.sha256(json.dumps(
                      [{k:v for k,v in item.items() if k != 'path'} for item,_ in inputs.values()],
                      sort_keys=True).encode()).hexdigest(),
                  matrix_sha256=digest(args.matrix), seed=SEED, platform=platform.platform(),
                  python=sys.version, numpy=np.__version__, scipy=scipy.__version__,
                  measurement_tool_sha256=digest(__file__), jobs=[])
    for job in jobs:
        row = {"id":job["id"], "configuration":job, "status":"error"}
        try:
            if not job["id"] or any(c not in "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_" for c in job["id"]):
                raise ValueError("unsafe job ID")
            item, source = inputs[job["input"]]
            sr, x = read_audio(source)
            target_sr = job.get("sample_rate", sr)
            if not isinstance(target_sr, int) or not 8000 <= target_sr <= 768000:
                raise ValueError('sample_rate must be an integer between 8000 and 768000')
            if target_sr != sr:
                divisor = math.gcd(sr, target_sr)
                x = signal.resample_poly(x, target_sr//divisor, sr//divisor, axis=0)
            sr = target_sr
            # Explicit crop/gain only; never normalize a DI to force the same breakup.
            seconds, gain_db = job.get('seconds',len(x)/sr), job.get('input_gain_db',0)
            if not math.isfinite(seconds) or seconds <= 0 or not math.isfinite(gain_db) or abs(gain_db) > 120:
                raise ValueError('invalid duration/gain')
            x = x[:int(seconds*sr)] * 10**(gain_db/20)
            if len(x) < 2:
                raise ValueError('render requires at least two input samples')
            dry = args.out / (job["id"]+"-input.wav")
            wavfile.write(dry, sr, x.astype(np.float32))
            wet = args.out / (job["id"]+".wav")
            y, metadata = render(args.renderer.resolve(),dry,wet,job,sr,catalog)
            if y.shape != x.shape:
                raise ValueError("renderer changed duration/channel count")
            row.update(metadata, input_sha256=digest(dry), output_sha256=digest(wet), source=item,
                       channels=[basic(y[:,ch],sr) for ch in range(y.shape[1])],
                       transfer=compare_audio(x,y,sr))
            if item.get("frequencies"):
                row["tones"] = [tone_metrics(y[:,ch],sr,item["frequencies"]) for ch in range(y.shape[1])]
            factor = job.get("reference_factor",1)
            if not isinstance(factor,int) or factor not in [1,2,4,8]:
                raise ValueError("reference_factor must be 1/2/4/8")
            if factor > 1:
                hi = signal.resample_poly(x,factor,1,axis=0)
                ref_in = args.out / (job["id"]+"-reference-input.wav")
                wavfile.write(ref_in,sr*factor,hi.astype(np.float32))
                ref_out = args.out / (job["id"]+"-reference.wav")
                ref, _ = render(args.renderer.resolve(),ref_in,ref_out,job,sr*factor,catalog)
                ref = signal.resample_poly(ref,1,factor,axis=0)
                row["rate_reference"] = compare_audio(ref,y,sr)
            row["status"] = "measured"
        except (ValueError, KeyError, OSError, RuntimeError, subprocess.SubprocessError) as error:
            row["error"] = str(error)
        report["jobs"].append(row)
        save_json(args.out / "report.json",report)
        print(job["id"],row["status"],flush=True)
    failed = [r for r in report["jobs"] if r["status"] != "measured"]
    lines = ["# Fidelity report", "", f"Commit: `{commit}`; renderer SHA-256: `{report['renderer_sha256']}`", "",
             "Raw, unnormalized measurements. Nonharmonic energy is not proof of aliasing in DI.", "",
             "| Job | Status | RMS dBFS (ch 1) | Peak dBFS |", "|---|---|---:|---:|"]
    for r in report["jobs"]:
        b = r.get("channels",[{}])[0]
        lines.append(f"| {r['id']} | {r['status']} | {b.get('rms_dbfs','—')} | {b.get('peak_dbfs','—')} |")
    (args.out / "report.md").write_text("\n".join(lines)+"\n")
    return bool(failed)


def compare_reports(baseline, candidate, tolerance_db):
    if not math.isfinite(tolerance_db) or tolerance_db < 0:
        raise ValueError("invalid tolerance")
    corpus_field = 'corpus_sha256' if 'corpus_sha256' in baseline and 'corpus_sha256' in candidate else 'manifest_sha256'
    for field in [corpus_field, 'matrix_sha256']:
        if baseline[field] != candidate[field]:
            raise ValueError(f"incompatible {field}")
    before = {r['id']: r for r in baseline['jobs']}
    after = {r['id']: r for r in candidate['jobs']}
    if len(before) != len(baseline['jobs']) or len(after) != len(candidate['jobs']):
        raise ValueError("duplicate report job ID")
    if not before or before.keys() != after.keys():
        raise ValueError("missing or extra jobs")
    failures = []
    for name, a in before.items():
        b = after[name]
        if a['status'] != 'measured' or b['status'] != 'measured':
            raise ValueError(f"unmeasured job: {name}")
        if a['configuration'] != b['configuration'] or a['input_sha256'] != b['input_sha256']:
            raise ValueError(f"incompatible input/configuration: {name}")
        if len(a['channels']) != len(b['channels']):
            raise ValueError(f"channel count changed: {name}")
        for ch, (x, y) in enumerate(zip(a['channels'], b['channels'])):
            for metric in ['rms_dbfs', 'peak_dbfs']:
                delta = abs(x[metric]-y[metric])
                if not math.isfinite(delta) or delta > tolerance_db:
                    failures.append(f"{name} channel {ch}: {metric} delta {delta:.6g} dB")
            if x.get('bands_dbfs', {}).keys() != y.get('bands_dbfs', {}).keys():
                raise ValueError(f"incompatible frequency bands: {name}")
            for band, level in x.get('bands_dbfs', {}).items():
                delta = abs(level-y['bands_dbfs'][band])
                if not math.isfinite(delta) or delta > tolerance_db:
                    failures.append(f"{name} channel {ch}: band {band} delta {delta:.6g} dB")
    return failures


def listening_pair(reference, candidate, out, seed):
    sr, a = read_audio(reference)
    other_sr, b = read_audio(candidate)
    if sr != other_sr or a.shape != b.shape:
        raise ValueError('listening pair requires the same rate, channels and duration')
    levels = [float(np.sqrt(np.mean(x*x))) for x in [a,b]]
    if min(levels) < 1e-10:
        raise ValueError('cannot level-match silent material')
    gain = levels[0]/levels[1]
    peak = max(np.max(np.abs(a)),np.max(np.abs(b*gain)))
    headroom = min(1.,10**(-1/20)/max(peak,1e-15))
    out.mkdir(parents=True,exist_ok=True)
    order = np.random.default_rng(seed).permutation(2)
    sources = [reference,candidate]
    matched = [a*headroom,b*gain*headroom]
    key = {'seed':seed, 'sample_rate':sr, 'candidate_rms_gain_db':db(gain),
           'common_headroom_db':db(headroom), 'alignment':'none', 'labels':{}}
    for label,index in zip(['A','B'],order):
        shutil.copyfile(sources[index],out/f'{label}-physical.wav')
        wavfile.write(out/f'{label}-matched.wav',sr,matched[index].astype(np.float32))
        key['labels'][label] = {'role':['reference','candidate'][index],
                                'source_sha256':digest(sources[index])}
    save_json(out/'reveal.json',key)
    (out/'listening-notes.md').write_text(
        '# Listening notes\n\nFill before opening reveal.json.\n\n'
        '- Listener / date / playback chain:\n- Physical pair observations:\n'
        '- RMS-matched pair observations:\n- Attack / decay / noise / artifacts:\n'
        '- Preference / confidence / repeatability:\n\n'
        'RMS matching is not perceptual loudness calibration. No latency alignment.\n')


def comparison_details(baseline, candidate, limits):
    # Reuse identity/completeness validation before applying per-metric budgets.
    compare_reports(baseline,candidate,1e300)
    before = {r['id']:r for r in baseline['jobs']}
    after = {r['id']:r for r in candidate['jobs']}
    if limits.get('version') != 1 or set(limits.get('jobs',{})) != set(before):
        raise ValueError('limits must cover exactly the report jobs')
    jobs = []
    for name, rules in limits['jobs'].items():
        if not rules:
            raise ValueError(f'empty limits: {name}')
        measurements = []
        for rule in rules:
            budget = rule['max_abs_delta']
            if not rule.get('reason') or not math.isfinite(budget) or budget < 0:
                raise ValueError('each limit needs a finite nonnegative budget and a reason')
            values = []
            for row in [before[name],after[name]]:
                value = row
                parts = rule['metric'] if isinstance(rule['metric'],list) else rule['metric'].split('.')
                for part in parts:
                    value = value[int(part)] if isinstance(value,list) else value[part]
                if isinstance(value,bool) or not isinstance(value,(int,float)) or not math.isfinite(value):
                    raise ValueError(f"invalid measurement: {name}/{rule['metric']}")
                values.append(value)
            delta = values[1]-values[0]
            measurements.append(dict(metric=rule['metric'], baseline=values[0], candidate=values[1],
                                     delta=delta, max_abs_delta=budget, passed=abs(delta) <= budget,
                                     reason=rule['reason']))
        jobs.append(dict(id=name, configuration=after[name]['configuration'],
                         parameters=after[name].get('parameters', {}), measurements=measurements))
    return dict(version=1, baseline_commit=baseline.get('commit'), candidate_commit=candidate.get('commit'),
                jobs=jobs)


def limit_failures(details):
    return [f"{job['id']}: {m['metric']} delta {abs(m['delta']):.6g} > {m['max_abs_delta']}"
            for job in details['jobs'] for m in job['measurements'] if not m['passed']]


def compare_limits(baseline, candidate, limits):
    return limit_failures(comparison_details(baseline, candidate, limits))


def write_comparison(out, details):
    out.mkdir(parents=True, exist_ok=True)
    save_json(out/'comparison.json', details)
    lines = ['# Regression comparison', '',
             'Signed candidate minus baseline deltas, per input level and control setting. '
             'Budgets detect numerical drift; they do not certify physical or perceptual fidelity.', '']
    for job in details['jobs']:
        lines += [f"## {job['id']}", '',
                  'Configuration: `' + json.dumps(job['configuration'], sort_keys=True) + '`', '',
                  'Resolved controls: `' + json.dumps(job['parameters'], sort_keys=True) + '`', '',
                  '| Metric | Baseline | Candidate | Delta | Budget | Result |',
                  '|---|---:|---:|---:|---:|---|']
        for m in job['measurements']:
            metric = '/'.join(m['metric']) if isinstance(m['metric'], list) else m['metric']
            lines.append(f"| {metric} | {m['baseline']:.8g} | {m['candidate']:.8g} | "
                         f"{m['delta']:+.8g} | {m['max_abs_delta']:.8g} | {'pass' if m['passed'] else 'FAIL'} |")
        lines.append('')
    (out/'comparison.md').write_text('\n'.join(lines)+'\n')


# Default CI budgets. The CI renders run in one pinned toolchain image and repeat bit-identically, so any drift at
# all is a code change; these budgets sit far above float noise (0 measured) and well below a change worth hearing
# (a 0.5 dB band tilt, a few % more THD). A DSP change that moves a smoke job past them must regenerate the
# baseline in the same PR, with the measured difference in its description.
LEVEL_BUDGET_DB = 0.1
DC_BUDGET = 1e-4
DISTORTION_RATIO_BUDGET = 0.01
NONHARMONIC_BUDGET_DB = 1.0


def make_limits(report):
    """Per-job limits for every measured metric of a report: levels, bands, DC, and the coherent THD/IMD/
    nonharmonic numbers where the input is a tone. Silent/invalid tone rows are skipped, not given a budget."""
    jobs = {}
    for row in report['jobs']:
        if row.get('status') != 'measured':
            raise ValueError(f"unmeasured job: {row.get('id')}")
        rules = []
        def add(metric, budget, reason):
            rules.append(dict(metric=metric, max_abs_delta=budget, reason=reason))
        for ch, c in enumerate(row['channels']):
            for m in ['rms_dbfs', 'peak_dbfs']:
                add(f'channels.{ch}.{m}', LEVEL_BUDGET_DB, 'level drift; far above CI float noise, below audible')
            add(f'channels.{ch}.dc', DC_BUDGET, 'DC offset drift')
            for band in c.get('bands_dbfs', {}):
                add(['channels', str(ch), 'bands_dbfs', band], LEVEL_BUDGET_DB, 'spectral shape at equal RMS')
        for ch, t in enumerate(row.get('tones', [])):
            if not t.get('valid'):
                continue
            for m in ['thd_ratio', 'even_ratio', 'odd_ratio', 'imd_order_2_3_ratio']:
                if m in t:
                    add(f'tones.{ch}.{m}', DISTORTION_RATIO_BUDGET, 'breakup character at equal level')
            add(f'tones.{ch}.nonharmonic_to_fundamental_db', NONHARMONIC_BUDGET_DB,
                'nonharmonic floor (aliasing and noise; not alias-only)')
        jobs[row['id']] = rules
    return dict(version=1, scope='CI smoke gate: same pinned toolchain image as the baseline report.', jobs=jobs)


def main():
    parser = argparse.ArgumentParser(__doc__)
    sub = parser.add_subparsers(dest="command",required=True)
    make = sub.add_parser("corpus"); make.add_argument("out",type=Path)
    check = sub.add_parser("validate"); check.add_argument("manifest",type=Path)
    execute = sub.add_parser("run")
    execute.add_argument("--manifest",type=Path,required=True)
    execute.add_argument("--matrix",type=Path,required=True)
    execute.add_argument("--renderer",type=Path,required=True)
    execute.add_argument("--out",type=Path,required=True)
    compare = sub.add_parser('compare')
    compare.add_argument('baseline',type=Path)
    compare.add_argument('candidate',type=Path)
    compare.add_argument('--out',type=Path,help='Write per-setting JSON/Markdown deltas (requires --limits)')
    budget = compare.add_mutually_exclusive_group(required=True)
    budget.add_argument('--tolerance-db',type=float,
                         help='Explicit RMS/peak/band drift budget; not a perceptual fidelity threshold')
    budget.add_argument('--limits',type=Path,help='Versioned per-job metric limits with rationale')
    limits = sub.add_parser('limits', help='write the default CI limits for a baseline report')
    limits.add_argument('report',type=Path)
    limits.add_argument('--out',type=Path,required=True)
    listen = sub.add_parser('listen')
    listen.add_argument('reference',type=Path)
    listen.add_argument('candidate',type=Path)
    listen.add_argument('--out',type=Path,required=True)
    listen.add_argument('--seed',type=int,default=SEED)
    args = parser.parse_args()
    try:
        if args.command == "corpus": corpus(args.out)
        elif args.command == "validate": print(f"Validated {len(validate_manifest(args.manifest))} inputs")
        elif args.command == 'limits': save_json(args.out, make_limits(json.loads(args.report.read_text())))
        elif args.command == 'listen': listening_pair(args.reference,args.candidate,args.out,args.seed)
        elif args.command == 'compare':
            before, after = json.loads(args.baseline.read_text()),json.loads(args.candidate.read_text())
            if args.out and not args.limits:
                raise ValueError('--out requires --limits')
            if args.limits:
                details = comparison_details(before,after,json.loads(args.limits.read_text()))
                if args.out:
                    write_comparison(args.out, details)
                failures = limit_failures(details)
            else:
                failures = compare_reports(before,after,args.tolerance_db)
            print('\n'.join(failures) if failures else 'Regression checks passed')
            return int(bool(failures))
        else: return int(run(args))
    except (ValueError, KeyError, OSError, subprocess.SubprocessError) as error:
        parser.exit(2,str(error)+"\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
