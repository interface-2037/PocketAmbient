#!/usr/bin/env python3
"""Measure how closely MOTHER's synthesized sounds match reference/MOTHER.wav.

    python tools/mother_accuracy.py [--sounds hum,chirr,...] [--seeds 200] [--jobs 8] [--json reports/mother/accuracy.json]

Each sound is rendered alone and dry with `render --solo` (host-only) for many seeds, the events are cut
out of the renders, and the same measurement functions that produced docs/MOTHER_REFERENCE.md
(tools/mother_ref.py) are applied. The mean and spread over all events are compared with the clip.
Exit status is non-zero when a sound misses its thresholds.

Thresholds (goal step 5; never loosen without writing down why in docs/MOTHER_ACCURACY.md):
  pitches    mean within 1% of the clip           hum partials  within 0.5 Hz and 1.5 dB
  chirr      pulse rate 5%, pulse length 10%, 2nd and 3rd harmonic 3 dB, fade time 15%
  hiss/clunk octave-band shape 3 dB per band, envelope times 15%
"""
import argparse
import concurrent.futures as cf
import json
import os
import subprocess
import sys
import tempfile

import numpy as np
import soundfile as sf
from scipy import signal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mother_ref as R  # noqa: E402

RENDER = os.path.join("build", "render.exe" if os.name == "nt" else "render")
TH = dict(pitch_pct=1.0, hum_hz=0.5, hum_db=1.5, rate_pct=5.0, pulse_pct=10.0, harm_db=3.0, fade_pct=15.0,
          band_db=3.0, env_pct=15.0, level_db=3.0)
CHIRR_MARGIN_DB = 3.0       # must equal CHIRR_MARGIN_DB in fw/composer/mode_mother.c

# (solo name, tone key in the catalog, clip tone band Hz for the peak search)
TONES = [("tone432", "tone_430", (400, 470)), ("tone492", "tone_490", (450, 540)),
         ("tone700", "blip_700", (650, 760)), ("tone750", "tone_750", (700, 800)),
         ("tone910", "tone_920", (860, 960)), ("tone1950", "tone_1950", (1850, 2050))]
# hiss shape is checked where the clip's hum cannot contaminate the background-subtracted profile
HISS_BANDS_FROM = 5         # index of the 640-1280 Hz band


def render(solo, seed, seconds, out, div=20, extra=()):
    cmd = [RENDER, "--mode", "mother", "--seed", str(seed), "--seconds", str(seconds), "--solo", solo,
           "--solo-div", str(div), "--quiet", "--out", out, *extra]
    subprocess.run(cmd, check=True)
    x, fs = sf.read(out, always_2d=True)
    os.remove(out)
    return x, x.mean(1), fs


def segments(env, fs, rel, gap_s, min_s, floor=None):
    """Runs where env >= rel * max (or >= floor), bridging gaps shorter than gap_s."""
    thr = max(rel * env.max(), floor or 0)
    on = env >= thr
    idx = np.where(on)[0]
    if not len(idx):
        return []
    out, a, b = [], idx[0], idx[0]
    for i in idx[1:]:
        if i - b > gap_s * fs:
            if (b - a) / fs >= min_s:
                out.append((a, b))
            a = i
        b = i
    if (b - a) / fs >= min_s:
        out.append((a, b))
    return out


def band_amp(m, fs, lo, hi, smooth=200.0):
    sos = signal.butter(4, [lo, min(hi, fs * 0.47)], "bp", fs=fs, output="sos")
    y = signal.sosfilt(sos, m)
    return signal.sosfiltfilt(signal.butter(2, smooth, "lp", fs=fs, output="sos"), np.abs(y))


# ------------------------------------------------------------------ per-sound runs (one seed)

def run_hum(seed, secs=45):
    with tempfile.TemporaryDirectory() as d:
        x, m, fs = render("hum", seed, secs, os.path.join(d, "a.wav"))
    m = m[int(8 * fs):]                       # skip the 6 s fade-in
    parts = R.hum_partials(m, fs, [(0, len(m) / fs / 2), (len(m) / fs / 2, len(m) / fs)], lo=40, hi=330)
    ref = R.hum_ref_db(m, fs, 132.4)
    hb = R.hum_ref_band(m, fs, 132.4)
    sw = [R.db(np.mean(R.cut(hb, fs, a, a + 1) ** 2)) for a in range(0, int(len(m) / fs) - 1)]
    return dict(partials=parts, ref_db=ref, swell_db=float(max(sw) - min(sw)), rms_dbfs=R.rms_dbfs(m),
                lr=R.stereo(x[int(8 * fs):], 0, len(m) / fs, fs))


def run_room(seed, secs=30):
    with tempfile.TemporaryDirectory() as d:
        x, m, fs = render("room", seed, secs, os.path.join(d, "a.wav"))
    m2 = m[int(8 * fs):]
    return dict(rms_dbfs=R.rms_dbfs(m2), bands_db=R.octave_profile(m2, fs, nper=8192), lr=R.stereo(x[int(8 * fs):], 0, len(m2) / fs, fs))


def run_chirr(seed, secs=150):
    with tempfile.TemporaryDirectory() as d:
        x, m, fs = render("chirr", seed, secs, os.path.join(d, "a.wav"))
    env = band_amp(m, fs, 2300, 3000, 100.0)
    out = []
    for a, b in segments(env, fs, 0.03, 0.4, 0.5):
        seg = m[max(a - int(0.05 * fs), 0):b + int(0.05 * fs)]
        try:
            s = R.chirr_stats(seg, fs)
        except Exception:
            continue
        s["start_s"] = a / fs
        s["lr"] = R.stereo(x, a / fs, b / fs, fs)
        out.append(s)
    return out


def run_tone(solo, band, seed, secs=120):
    with tempfile.TemporaryDirectory() as d:
        x, m, fs = render(solo, seed, secs, os.path.join(d, "a.wav"))
    env = band_amp(m, fs, band[0], band[1], 60.0)
    out = []
    for a, b in segments(env, fs, 0.2, 0.05, 0.03):
        seg = m[a:b]
        if len(seg) < 256:
            continue
        t = R.tone_stats(seg, fs, band[0], band[1])
        e = R.band_env(seg, fs, t["freq"] * 0.95, t["freq"] * 1.05)
        t["dur_ms"] = float(np.sum(e >= e.max() * 0.1) / fs * 1000)
        t["start_s"] = a / fs
        out.append(t)
    return out


def run_event(solo, lo, hi, seed, secs=150, smooth=40.0):
    with tempfile.TemporaryDirectory() as d:
        x, m, fs = render(solo, seed, secs, os.path.join(d, "a.wav"))
    env = band_amp(m, fs, lo, hi, 60.0)
    out = []
    for a, b in segments(env, fs, 0.05, 0.3, 0.2):
        a0, b1 = max(a - int(0.3 * fs), 0), min(b + int(0.4 * fs), len(m))
        seg = m[a0:b1]
        e = R.band_env(seg, fs, lo, hi, smooth_hz=smooth)
        att, dec, dur, _ = R.env_times(e, fs)
        core = m[a:b]
        out.append(dict(bands_db=R.octave_profile(core, fs, nper=8192), attack_ms=att, decay_ms=dec, dur_ms=dur,
                        rms_dbfs=R.rms_dbfs(core), start_s=a / fs, lr=R.stereo(x, a / fs, b / fs, fs)))
    return out


# ------------------------------------------------------------------ aggregation / verdicts

def ms(v):
    v = np.array([q for q in v if q == q], float)
    return (float(v.mean()), float(v.std())) if len(v) else (float("nan"), float("nan"))


def pct(a, b):
    return 100.0 * (a - b) / b


def check(rows, name, mean, spread, clip, tol, kind="pct", unit=""):
    err = pct(mean, clip) if kind == "pct" else mean - clip
    ok = bool(abs(err) <= tol) if err == err else False
    rows.append(dict(sound=name, clip=clip, mean=mean, spread=spread, err=err, tol=tol, kind=kind, unit=unit,
                     verdict="pass" if ok else "FAIL"))


def evaluate(results, C):
    rows = []
    notes = {}
    hum_ref = None
    if "hum" in results:
        H = results["hum"]
        hum_ref = float(np.mean([h["ref_db"] for h in H]))
        notes["hum_ref_db_mean"] = hum_ref
        targets = [(f, l) for f, l in C["hum"]["partials"] if l >= -28.0]
        for f, l in targets:
            fe, le, found = [], [], 0
            for h in H:
                best = min(h["partials"], key=lambda p: abs(p[0] - f)) if h["partials"] else None
                if best and abs(best[0] - f) < 3.0:
                    found += 1
                    fe.append(best[0])
                    le.append(best[1])
            if not fe:
                rows.append(dict(sound=f"hum {f:.1f} Hz", clip=l, mean=float("nan"), spread=float("nan"), err=float("nan"),
                                 tol=TH["hum_db"], kind="abs", unit="dB", verdict="FAIL"))
                continue
            fm, fsd = ms(fe)
            lm, lsd = ms(le)
            check(rows, f"hum {f:.1f} Hz freq", fm, fsd, f, TH["hum_hz"], "abs", "Hz")
            check(rows, f"hum {f:.1f} Hz level", lm, lsd, l, TH["hum_db"], "abs", "dB")
        m_, s_ = ms([h["swell_db"] for h in H])
        notes["hum_swell_db"] = (m_, s_, C["hum"]["swell_db"])
    if "room" in results:
        R_ = results["room"]
        rm, rs = ms([r["rms_dbfs"] for r in R_])
        if hum_ref is not None:
            check(rows, "room tone level re hum", rm - (hum_ref - 3.0), rs, C["room_tone"]["level_re_hum_db"], TH["level_db"], "abs", "dB")
        bands = np.array([r["bands_db"] for r in R_])
        for i, (lo, hi) in enumerate(R.BANDS):
            check(rows, f"room tone band {lo}-{hi} Hz", float(bands[:, i].mean()), float(bands[:, i].std()),
                  C["room_tone"]["bands_db"][i], TH["band_db"], "abs", "dB")
    ch = results.get("chirr")
    if ch:
        E = [e for r in ch for e in r]
        c = C["chirr"]
        notes["chirr_events"] = len(E)
        for key, name, tol, kind, unit in [("freq", "chirr pitch", TH["pitch_pct"], "pct", "Hz"),
                                           ("rate", "chirr pulse rate", TH["rate_pct"], "pct", "/s"),
                                           ("pulse_ms", "chirr pulse length", TH["pulse_pct"], "pct", "ms"),
                                           ("h2_db", "chirr 2nd harmonic", TH["harm_db"], "abs", "dB"),
                                           ("h3_db", "chirr 3rd harmonic", TH["harm_db"], "abs", "dB"),
                                           ("fade_ms", "chirr fade time", TH["fade_pct"], "pct", "ms")]:
            mm, sd = ms([e[key] for e in E])
            check(rows, name, mm, sd, c[key], tol, kind, unit)
        if hum_ref is not None:
            lm, ls = ms([e["level_db"] for e in E])
            check(rows, "chirr level re hum (clip - margin)", lm - hum_ref, ls, c["level_re_hum_db"] - CHIRR_MARGIN_DB, 2.0, "abs", "dB")
        notes["chirr_top_rms"] = ms([e["top_rms_dbfs"] for e in E])
    for solo, key, band in TONES:
        T = results.get(solo)
        if T:
            E = [e for r in T for e in r]
            mm, sd = ms([e["freq"] for e in E])
            check(rows, f"{key} pitch ({len(E)} events)", mm, sd, C["tones"][key]["freq"], TH["pitch_pct"], "pct", "Hz")
            if hum_ref is not None:
                lm, ls = ms([e["level_dbfs"] for e in E])
                check(rows, f"{key} level re hum", lm - hum_ref, ls, C["tones"][key]["level_re_hum_db"], TH["level_db"], "abs", "dB")
            notes[f"{solo}_dur_ms"] = ms([e["dur_ms"] for e in E])
    for solo in ("hiss", "clunk"):
        V = results.get(solo)
        if V:
            E = [e for r in V for e in r]
            name = "vent_hiss" if solo == "hiss" else "clunk"
            cl = C["events"][name]
            first = HISS_BANDS_FROM if solo == "hiss" else 0
            bands = np.array([e["bands_db"] for e in E])
            for i, (lo, hi) in enumerate(R.BANDS):
                if i < first:
                    continue
                mm, sd = float(bands[:, i].mean()), float(bands[:, i].std())
                check(rows, f"{solo} band {lo}-{hi} Hz", mm, sd, cl["bands_db"][i], TH["band_db"], "abs", "dB")
            for key, label in (("attack_ms", "attack"), ("decay_ms", "decay")):
                mm, sd = ms([e[key] for e in E])
                check(rows, f"{solo} {label} time", mm, sd, cl[key], TH["env_pct"], "pct", "ms")
            if hum_ref is not None:
                lm, ls = ms([e["rms_dbfs"] for e in E])
                check(rows, f"{solo} level re hum", lm - (hum_ref - 3.0), ls, cl["level_re_hum_db"], TH["level_db"], "abs", "dB")
            notes[f"{solo}_events"] = len(E)
            notes[f"{solo}_rms"] = ms([e["rms_dbfs"] for e in E])
            notes[f"{solo}_dur"] = ms([e["dur_ms"] for e in E])
    return rows, notes


def fmt_rows(rows):
    lines = [f"{'check':36s} {'clip':>9s} {'mean':>9s} {'spread':>8s} {'error':>8s} {'tol':>5s}  verdict"]
    for r in rows:
        e = f"{r['err']:+.2f}{'%' if r['kind'] == 'pct' else ''}"
        lines.append(f"{r['sound']:36s} {r['clip']:9.2f} {r['mean']:9.2f} {r['spread']:8.2f} {e:>8s} {r['tol']:5.1f}  {r['verdict']}")
    return "\n".join(lines)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--reference", default="reference/MOTHER.wav")
    ap.add_argument("--catalog", default="reports/mother/catalog.json")
    ap.add_argument("--sounds", default="hum,room,chirr,tones,hiss,clunk")
    ap.add_argument("--seeds", type=int, default=200)
    ap.add_argument("--tone-seeds", type=int, default=40)
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    ap.add_argument("--json", default="reports/mother/accuracy.json")
    a = ap.parse_args()
    with open(a.catalog, encoding="utf-8") as f:
        C = json.load(f)
    want = a.sounds.split(",")
    jobs = []
    with cf.ThreadPoolExecutor(a.jobs) as ex:
        res = {}
        def sub(name, fn, *args, n):
            res[name] = [ex.submit(fn, *args, 1000 + s) for s in range(n)]
        if "hum" in want: sub("hum", run_hum, n=a.seeds)
        if "room" in want: sub("room", run_room, n=max(a.seeds // 10, 5))
        if "chirr" in want: sub("chirr", run_chirr, n=a.seeds)
        if "tones" in want:
            for solo, key, band in TONES:
                sub(solo, run_tone, solo, band, n=a.tone_seeds)
        if "hiss" in want: sub("hiss", run_event, "hiss", 640, 12000, n=a.seeds)
        if "clunk" in want: sub("clunk", run_event, "clunk", 30, 1000, n=a.seeds)
        results = {k: [f.result() for f in v] for k, v in res.items()}
    rows, notes = evaluate(results, C)
    print(fmt_rows(rows))
    print()
    for k, v in notes.items():
        print(f"  {k}: {v}")
    os.makedirs(os.path.dirname(a.json) or ".", exist_ok=True)
    with open(a.json, "w", encoding="utf-8") as f:
        json.dump(dict(rows=rows, notes=notes), f, indent=1, default=lambda o: o.tolist() if hasattr(o, "tolist") else str(o))
    bad = [r for r in rows if r["verdict"] != "pass"]
    print(f"\n{len(rows) - len(bad)} of {len(rows)} checks pass")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
