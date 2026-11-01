#!/usr/bin/env python3
"""Measure the sounds in reference/MOTHER.wav and write docs/MOTHER_REFERENCE.md.

    python tools/mother_ref.py reference/MOTHER.wav [--md docs/MOTHER_REFERENCE.md] [--json reports/mother/catalog.json]

The clip is film audio with the silent gaps edited out, so this is a CATALOG of sounds, not a
timeline. Segment times below were read off spectrograms (and checked by the measurements
themselves: each routine finds its own peak, so a wrong time range shows up as a wrong pitch).

The measurement functions are also used by tools/mother_accuracy.py on the synth's solo renders,
so the clip and the synth are measured with exactly the same definitions. Nothing here copies
audio into the project: only numbers leave this script.
"""
import argparse
import json
import os
import sys

import numpy as np
import soundfile as sf
from scipy import signal

BANDS = [(0, 40), (40, 80), (80, 160), (160, 320), (320, 640), (640, 1280), (1280, 2560),
         (2560, 5120), (5120, 10240), (10240, 24000)]

# --- segment table: (start s, end s) in reference/MOTHER.wav -----------------------------
SEG = {
    "room_tone":   (0.10, 2.35),     # 50 Hz mains line over a faint broadband floor
    "drone":       (3.40, 8.90),     # quiet harmonic drone (~237 Hz and friends)
    "chirr":       (9.00, 10.40),    # 2.63 kHz sine pulses, ~20/s, fading out
    "tone_490":    (10.45, 10.95),   # gated 490 / 973 / 1961 Hz stack
    "blip_700":    (11.62, 12.05),   # short rising 700 Hz tone
    "tone_430":    (19.55, 21.40),   # steady 430-ish Hz tones
    "tone_1950":   (29.95, 30.40),   # ~1.95 kHz inside the second readout burst
    "tone_750":    (32.15, 32.65),   # ~700-750 Hz glide / tone before the end
    "vent_hiss":   (22.62, 24.60),   # broadband air release over the hum
    "clunk":       (31.15, 31.85),   # heavy low thump
    "readout_a":   (14.30, 16.70),   # pulsed multi-tone data readout
    "readout_b":   (28.80, 30.50),   # second readout burst
}
# hum-only windows (nothing but the machinery hum, room, and the 50 Hz line)
HUM_WINDOWS = [(12.40, 13.90), (16.90, 18.80), (24.90, 26.40)]
HUM_SPAN = (11.05, 31.10)            # the stretch over which the hum is continuous
BG = {                               # nearby event-free stretches for background subtraction
    "vent_hiss": (24.90, 26.40), "clunk": (28.60, 28.80), "tone_430": (16.90, 18.80),
}


# ================================================================== helpers

def load_mono(path):
    x, fs = sf.read(path, always_2d=True)
    return x, x.mean(1), fs


def cut(m, fs, a, b):
    return m[int(a * fs):int(b * fs)]


def db(v, floor=1e-12):
    return 10 * np.log10(np.maximum(v, floor))


def rms_dbfs(m):
    return float(db(np.mean(m.astype(np.float64) ** 2)))


def peak_near(m, fs, lo, hi, nfft=2 ** 18, win=None):
    """Strongest spectral peak in [lo, hi] Hz, parabolic-interpolated -> (freq Hz, power dB)."""
    w = np.hanning(len(m)) if win is None else win
    S = np.abs(np.fft.rfft(m * w, nfft)) ** 2
    f = np.fft.rfftfreq(nfft, 1 / fs)
    s = np.where((f >= lo) & (f <= hi))[0]
    k = s[S[s].argmax()]
    a, b, c = np.log(S[k - 1] + 1e-30), np.log(S[k] + 1e-30), np.log(S[k + 1] + 1e-30)
    d = 0.5 * (a - c) / (a - 2 * b + c) if (a - 2 * b + c) != 0 else 0.0
    return float(f[k] + d * (f[1] - f[0])), float(db(S[k] / (np.sum(w) ** 2 / 4)))


def avg_power_spectrum(m, fs, wins, nfft=2 ** 17):
    """Mean power spectrum over several windows (each a (start, end) in s)."""
    acc = None
    for a, b in wins:
        seg = cut(m, fs, a, b)
        w = np.hanning(len(seg))
        S = np.abs(np.fft.rfft(seg * w, nfft)) ** 2 / (np.sum(w) ** 2 / 4)
        acc = S if acc is None else acc + S
    return np.fft.rfftfreq(nfft, 1 / fs), acc / len(wins)


def hum_partials(m, fs, wins, lo=40, hi=330, floor_db=-32, nfft=2 ** 17, half_hz=4.0):
    """Steady partials in `wins`: list of (freq Hz, level dB re the strongest) with each partial taken as
    the power centroid and integrated power within +/-half_hz of a peak of the 3 Hz-smoothed spectrum.
    Clusters rather than bins, because the hum's twin oscillators beat and split a bin-level peak."""
    f, S = avg_power_spectrum(m, fs, wins, nfft)
    df = f[1] - f[0]
    k = max(int(3.0 / df), 1)
    Ss = np.convolve(S, np.hanning(2 * k + 1) / np.hanning(2 * k + 1).sum(), mode="same")
    Sd = db(Ss)
    band = (f >= lo) & (f <= hi)
    ref = Sd[band].max()
    pk, _ = signal.find_peaks(Sd, height=ref + floor_db, prominence=3, distance=int(6.0 / df))
    out = []
    for i in pk:
        if not lo <= f[i] <= hi:
            continue
        r = np.abs(f - f[i]) <= half_hz
        out.append((float((f[r] * S[r]).sum() / S[r].sum()), float(db(S[r].sum()))))
    top = max(p[1] for p in out)
    return sorted(((fq, lv - top) for fq, lv in out), key=lambda p: -p[1])


def octave_profile(m, fs, bg=None, nper=16384):
    """Octave-band power (dB re the total) of m; if bg is given, its mean spectrum is subtracted
    first (power domain, floored at 5% of the signal) so a steady hum under the event drops out."""
    f, p = signal.welch(m, fs=fs, nperseg=min(nper, len(m)))
    if bg is not None:
        fb, pb = signal.welch(bg, fs=fs, nperseg=min(nper, len(bg)))
        pb = np.interp(f, fb, pb)
        p = np.maximum(p - pb, 0.05 * p)
    tot = p.sum()
    return [float(db(p[(f >= lo) & (f < hi)].sum() / tot, 1e-20)) for lo, hi in BANDS]


def band_env(m, fs, lo, hi, smooth_hz=60.0, bg_power=None):
    """Band-limited power envelope (linear power), smoothed; optionally background-subtracted."""
    sos = signal.butter(4, [lo, min(hi, fs / 2 * 0.95)], "bp", fs=fs, output="sos")
    y = signal.sosfilt(sos, m)
    e = signal.sosfiltfilt(signal.butter(2, smooth_hz, "lp", fs=fs, output="sos"), y * y)
    if bg_power is not None:
        e = np.maximum(e - bg_power, 1e-14)
    return np.maximum(e, 1e-14)


def env_times(e, fs):
    """Envelope times in ms from a power envelope, robust to noise dips: `attack` = first rise from 25% to
    75% of the plateau amplitude, `decay` = last fall from 75% to 25%, `dur` = first 25% crossing to last.
    The plateau is the 90th percentile of the amplitude over the event (a max would chase noise spikes)."""
    a = np.sqrt(e)
    pk = np.percentile(a[a > 0.1 * a.max()], 90)
    up25 = np.where(a >= 0.25 * pk)[0]
    up75 = np.where(a >= 0.75 * pk)[0]
    if not len(up25) or not len(up75):
        return float("nan"), float("nan"), float("nan"), float(db(pk ** 2))
    attack = (up75[0] - up25[0]) / fs * 1000
    decay = (up25[-1] - up75[-1]) / fs * 1000
    dur = (up25[-1] - up25[0]) / fs * 1000
    return float(attack), float(decay), float(dur), float(db(pk ** 2))


def stereo(x, a, b, fs):
    s = x[int(a * fs):int(b * fs)]
    if s.shape[1] < 2 or np.std(s[:, 0]) == 0 or np.std(s[:, 1]) == 0:
        return 1.0
    return float(np.corrcoef(s[:, 0], s[:, 1])[0, 1])


# ================================================================== per-sound measurements

def chirr_stats(m, fs, f_lo=2300, f_hi=3000, t0=0.0):
    """Pulse train of a sine chirr: pitch, harmonics, rate, pulse length and fade. `m` holds the chirr
    (plus a little margin); times are relative to the start of `m`."""
    f0, _ = peak_near(m, fs, f_lo, f_hi)
    sos = signal.butter(4, [f0 * 0.88, f0 * 1.12], "bp", fs=fs, output="sos")
    y = signal.sosfiltfilt(sos, m)
    env = np.abs(signal.hilbert(y))
    env = signal.sosfiltfilt(signal.butter(2, 600, "lp", fs=fs, output="sos"), env)
    pk, _ = signal.find_peaks(env, distance=int(0.025 * fs), prominence=env.max() * 0.05)
    amp = env[pk]
    t = pk / fs
    top = amp.max()
    keep = amp >= top * 0.25                       # the loud, regular part (> -12 dB)
    pk, amp, t = pk[keep], amp[keep], t[keep]
    iv = np.diff(t)
    rate = 1.0 / np.median(iv) if len(iv) else float("nan")
    # pulse length: width at half amplitude, median over the pulses
    wid = []
    for i, a in zip(pk, amp):
        h, l, r = a / 2, i, i
        while l > 0 and env[l] > h: l -= 1
        while r < len(env) - 1 and env[r] > h: r += 1
        wid.append((r - l) / fs * 1000)
    # harmonics: spectrum over the loud part
    seg = m[max(int((t[0] - 0.01) * fs), 0):int((t[-1] + 0.03) * fs)]
    _, p1 = peak_near(seg, fs, f0 * 0.97, f0 * 1.03)
    _, p2 = peak_near(seg, fs, f0 * 1.94, f0 * 2.06)
    _, p3 = peak_near(seg, fs, f0 * 2.91, f0 * 3.09)
    # fade time: from the loudest pulse to the first pulse 20 dB down (all pulses, not only loud ones)
    pk_all, _ = signal.find_peaks(env, distance=int(0.025 * fs), prominence=env.max() * 0.02)
    a_all, t_all = env[pk_all], pk_all / fs
    kmax = int(a_all.argmax())
    down = np.where((np.arange(len(a_all)) > kmax) & (a_all <= a_all[kmax] * 0.1))[0]
    fade = (t_all[down[0]] - t_all[kmax]) * 1000 if len(down) else float("nan")
    t0 = float(t[0])                               # level of the full-level pulses: 0.05-0.55 s after the first loud one
    _, lv = peak_near(m[int((t0 + 0.05) * fs):int((t0 + 0.55) * fs)], fs, f0 * 0.97, f0 * 1.03)
    return dict(freq=f0, rate=float(rate), pulse_ms=float(np.median(wid)), h2_db=p2 - p1, h3_db=p3 - p1, level_db=float(lv),
                fade_ms=float(fade), n_pulses=int(len(t_all)), top_rms_dbfs=rms_dbfs(seg))


def hum_ref_db(m, fs, f_main, t0=None, t1=None, half_hz=4.0):
    """Mean level of the hum's main partial over a stretch, in the same units as peak_near (a sine of
    amplitude A reads 20*log10(A)): power in a +/-half_hz band around it, so the swell is averaged."""
    sos = signal.butter(4, [f_main - half_hz, f_main + half_hz], "bp", fs=fs, output="sos")
    y = signal.sosfiltfilt(sos, m)
    if t0 is not None:
        y = y[int(t0 * fs):int(t1 * fs)]
    return float(db(2 * np.mean(y ** 2)))


def hum_ref_band(m, fs, f_main, half_hz=4.0):
    sos = signal.butter(4, [f_main - half_hz, f_main + half_hz], "bp", fs=fs, output="sos")
    return signal.sosfiltfilt(sos, m)


def tone_stats(m, fs, lo, hi):
    f0, _ = peak_near(m, fs, lo, hi)
    _, p1 = peak_near(m, fs, f0 * 0.98, f0 * 1.02)
    _, p2 = peak_near(m, fs, f0 * 1.96, f0 * 2.04)
    _, p3 = peak_near(m, fs, f0 * 2.94, f0 * 3.06)
    return dict(freq=f0, level_dbfs=p1, h2_db=p2 - p1, h3_db=p3 - p1)


def track_steady(m, fs, lo, hi, win=1.5, hop=0.25, tol=1.5, min_s=5.0, t_range=None):
    """Steady-stretch finder: track the power centroid of the strongest cluster in [lo, hi] (a cluster,
    because the partial wobbles and beats) and report runs where it stays within +/-tol Hz of the
    run's median for min_s seconds or more."""
    n, h = int(win * fs), int(hop * fs)
    w = np.hanning(n)
    nfft = 2 ** 16
    f = np.fft.rfftfreq(nfft, 1 / fs)
    band = (f >= lo) & (f <= hi)
    ts, fr = [], []
    for i in range(0, len(m) - n, h):
        t = i / fs + win / 2
        if t_range and not (t_range[0] <= t <= t_range[1]):
            continue
        S = np.abs(np.fft.rfft(m[i:i + n] * w, nfft)) ** 2
        p, ff = S[band], f[band]
        sel = p > p.max() * 0.03
        ts.append(t)
        fr.append((ff[sel] * p[sel]).sum() / p[sel].sum())
    ts, fr = np.array(ts), np.array(fr)
    runs, i = [], 0
    while i < len(ts):
        j = i + 1
        while j < len(ts) and np.all(np.abs(fr[i:j + 1] - np.median(fr[i:j + 1])) <= tol):
            j += 1
        if ts[j - 1] - ts[i] + win >= min_s:
            runs.append((float(ts[i] - win / 2), float(ts[j - 1] + win / 2), float(np.median(fr[i:j]))))
            i = j
        else:
            i += 1
    merged = []                       # one outlier frame (an event on top of the hum) must not split a run
    for r in runs:
        if merged and r[0] - merged[-1][1] <= 0.6 and abs(r[2] - merged[-1][2]) <= tol:
            merged[-1] = (merged[-1][0], r[1], (merged[-1][2] + r[2]) / 2)
        else:
            merged.append(r)
    return merged, ts, fr


# ================================================================== the catalog

def catalog(path):
    x, m, fs = load_mono(path)
    C = {"fs": fs, "dur_s": len(m) / fs, "seg": SEG}
    C["total_rms_dbfs"] = rms_dbfs(m)
    C["lr_corr_all"] = stereo(x, 0, len(m) / fs, fs)

    # --- hum ---
    parts = hum_partials(m, fs, HUM_WINDOWS)
    f0_hum = max(parts, key=lambda p: p[1] if 120 < p[0] < 145 else -99)[0] if parts else 131.9
    C["hum"] = dict(partials=parts, windows=HUM_WINDOWS,
                    rms_dbfs=float(np.mean([rms_dbfs(cut(m, fs, a, b)) for a, b in HUM_WINDOWS])),
                    lr_corr=float(np.mean([stereo(x, a, b, fs) for a, b in HUM_WINDOWS])),
                    f_main=f0_hum)
    # level excursion of the hum's swell (4 Hz-wide band around the main partial, 1 s frames)
    sos = signal.butter(4, [f0_hum - 3, f0_hum + 3], "bp", fs=fs, output="sos")
    hb = signal.sosfiltfilt(sos, m)
    seg = hb[int(HUM_SPAN[0] * fs):int(HUM_SPAN[1] * fs)]
    fr = [db(np.mean(seg[i:i + fs] ** 2)) for i in range(0, len(seg) - fs, fs // 2)]
    C["hum"]["swell_db"] = float(max(fr) - min(fr))
    C["hum"]["main_level_dbfs"] = hum_ref_db(m, fs, f0_hum, *HUM_SPAN)

    # --- steady-stretch check (decides one hum or several, step 4) ---
    steady = {}
    for name, (lo, hi, tr) in {"hum_132": (126, 140, (2.5, 33.5)), "drone_237": (228, 252, (2.5, 9.0)),
                               "drone_185": (178, 196, (2.5, 9.0)), "drone_132": (126, 140, (2.5, 9.0))}.items():
        runs, ts, fr = track_steady(m, fs, lo, hi, t_range=tr)
        steady[name] = dict(runs=runs, track_std_hz=float(np.std(fr)), track_range_hz=[float(fr.min()), float(fr.max())])
    C["steady"] = steady

    # --- drone ---
    a, b = SEG["drone"]
    dp = hum_partials(m, fs, [(a, b)], lo=60, hi=600, floor_db=-30)
    C["drone"] = dict(partials=dp, rms_dbfs=rms_dbfs(cut(m, fs, a, b)), lr_corr=stereo(x, a, b, fs))

    # --- room tone ---
    a, b = SEG["room_tone"]
    rt = cut(m, fs, a, b)
    C["room_tone"] = dict(rms_dbfs=rms_dbfs(rt), level_re_hum_db=rms_dbfs(rt) - (C["hum"]["main_level_dbfs"] - 3.0), bands_db=octave_profile(rt, fs, nper=8192),
                          line_hz=peak_near(rt, fs, 45, 55)[0], line_db=peak_near(rt, fs, 45, 55)[1],
                          lr_corr=stereo(x, a, b, fs))

    # --- chirr ---
    a, b = SEG["chirr"]
    seg = cut(m, fs, a - 0.05, b)
    C["chirr"] = chirr_stats(seg, fs)
    C["chirr"]["lr_corr"] = stereo(x, a, b, fs)

    # --- single tones / mid-register tones ---
    tones = {}
    for name, lo, hi in [("tone_490", 440, 540), ("tone_430", 415, 445), ("blip_700", 650, 800),
                         ("tone_750", 650, 800), ("tone_1950", 1850, 2050)]:
        a, b = SEG[name]
        t = tone_stats(cut(m, fs, a, b), fs, lo, hi)
        t["lr_corr"] = stereo(x, a, b, fs)
        # duration: time the tone's band envelope stays within 10 dB of its peak
        e = band_env(cut(m, fs, a, b), fs, t["freq"] * 0.95, t["freq"] * 1.05)
        t["dur_10db_ms"] = float(np.sum(e >= e.max() * 0.1) / fs * 1000)
        t["att_ms"], t["dec_ms"], _, _ = env_times(e, fs)
        tones[name] = t
    # second partial of the 490 stack and the harmonic families
    a, b = SEG["tone_490"]
    for nm, lo, hi in [("tone_973", 940, 1000), ("tone_1961", 1930, 1990)]:
        f, p = peak_near(cut(m, fs, a, b), fs, lo, hi)
        tones[nm] = dict(freq=f, level_dbfs=p)
    a, b = 19.6, 20.4
    f, p = peak_near(cut(m, fs, a, b), fs, 880, 960)
    tones["tone_920"] = dict(freq=f, level_dbfs=p)
    # level of every tone relative to the hum's main partial in the hum-only windows
    hum_lvl = hum_ref_db(m, fs, f0_hum, *HUM_SPAN)
    for t in tones.values():
        t["level_re_hum_db"] = t["level_dbfs"] - hum_lvl
    C["tones"] = tones
    C["hum"]["main_level_dbfs"] = hum_lvl
    # level of the chirr relative to the hum's main partial (the constant the chirr level is derived from)
    C["chirr"]["level_re_hum_db"] = C["chirr"]["level_db"] - hum_lvl

    # --- vent hiss / clunk: background-subtracted octave profile and envelope times ---
    ev = {}
    for name in ("vent_hiss", "clunk"):
        a, b = SEG[name]
        seg = cut(m, fs, a, b)
        bgs = BG.get(name)
        bg = cut(m, fs, *bgs) if bgs else None
        prof = octave_profile(seg, fs, bg=bg, nper=8192)
        lo, hi = (640, 12000) if name == "vent_hiss" else (30, 1000)
        bgp = float(np.mean(band_env(bg, fs, lo, hi))) if (bg is not None and name == "clunk") else None
        e = band_env(cut(m, fs, a - 0.30, b + 0.40), fs, lo, hi, smooth_hz=40, bg_power=bgp)
        att, dec, dur, pk = env_times(e, fs)
        ev[name] = dict(bands_db=prof, attack_ms=att, decay_ms=dec, peak_db=pk,
                        dur_ms=dur, rms_dbfs=rms_dbfs(seg),
                        level_re_hum_db=rms_dbfs(seg) - (hum_lvl - 3.0), lr_corr=stereo(x, a, b, fs),
                        env_band_hz=[lo, hi])
    C["events"] = ev

    # --- readouts (not reproduced; measured so the cut is documented) ---
    ro = {}
    for name in ("readout_a", "readout_b"):
        a, b = SEG[name]
        seg = cut(m, fs, a, b)
        e = band_env(seg, fs, 300, 8000, smooth_hz=120)
        pk, _ = signal.find_peaks(e, distance=int(0.03 * fs), prominence=e.max() * 0.05)
        ro[name] = dict(rms_dbfs=rms_dbfs(seg), pulse_rate=float(1 / np.median(np.diff(pk / fs))) if len(pk) > 2 else None,
                        bands_db=octave_profile(seg, fs, nper=8192))
    C["readouts"] = ro

    # --- whole clip octave profile ---
    C["bands_all_db"] = octave_profile(m, fs, nper=32768)
    return C


# ================================================================== report

def fmt_md(C):
    L = []
    w = L.append
    w("# MOTHER reference catalog")
    w("")
    w("Measured from `reference/MOTHER.wav` (git-ignored; never shipped) by `tools/mother_ref.py`. "
      "The clip is film audio with the silent gaps edited out, so this is a **catalog of sounds**, "
      "not a timeline: its overall envelope, opening/closing silence and the spacing between sounds are "
      "editing artifacts. Relative levels between sounds are real. Frequencies in Hz, levels in dB.")
    w("")
    w(f"Clip: {C['dur_s']:.1f} s, {C['fs']} Hz, stereo, total RMS {C['total_rms_dbfs']:.1f} dBFS, "
      f"L/R correlation {C['lr_corr_all']:.2f}.")
    w("")
    w("## Segmentation (clip time, s)")
    w("")
    w("| sound | start | end |")
    w("|---|---|---|")
    for k, (a, b) in C["seg"].items():
        w(f"| {k} | {a:.2f} | {b:.2f} |")
    w(f"| hum (continuous stretch) | {HUM_SPAN[0]:.2f} | {HUM_SPAN[1]:.2f} |")
    w(f"| hum-only windows used for partials | " + ", ".join(f"{a:.1f}-{b:.1f}" for a, b in HUM_WINDOWS) + " | |")
    w("")
    w("Times were read off spectrograms. The measurements below find their own peaks, so a wrong range "
      "would show up as a wrong pitch.")
    w("")
    h = C["hum"]
    w("## Hum (machinery)")
    w("")
    w(f"Main partial {h['main_level_dbfs']:.1f} dBFS; hum-only RMS {h['rms_dbfs']:.1f} dBFS; "
      f"L/R correlation {h['lr_corr']:.2f}; swell of the main partial across the stretch {h['swell_db']:.1f} dB.")
    w("")
    w("| partial (Hz) | level re strongest (dB) |")
    w("|---|---|")
    for f, l in h["partials"]:
        w(f"| {f:.1f} | {l:.1f} |")
    w("")
    w("### Steady stretches (hum decision, goal step 4)")
    w("")
    w("A stretch counts when a partial cluster's centroid stays within +/-1.5 Hz of its median for at least 5 s "
      "(1.5 s analysis window, 0.25 s hop).")
    w("")
    w("| tracked partial | band | steady runs (start-end s @ Hz) | track range Hz |")
    w("|---|---|---|---|")
    for k, v in C["steady"].items():
        runs = "; ".join(f"{a:.1f}-{b:.1f} @ {f:.1f}" for a, b, f in v["runs"]) or "none"
        w(f"| {k} | | {runs} | {v['track_range_hz'][0]:.1f}-{v['track_range_hz'][1]:.1f} |")
    n_hum = len([r for v in C["steady"].values() for r in v["runs"]])
    w("")
    w(f"Steady runs found: {n_hum}.")
    w("")
    d = C["drone"]
    w("## Drone (2.5-9 s)")
    w("")
    w(f"RMS {d['rms_dbfs']:.1f} dBFS (about {C['hum']['rms_dbfs'] - d['rms_dbfs']:.0f} dB below the hum), "
      f"L/R {d['lr_corr']:.2f}. Strongest partials (re strongest):")
    w("")
    w(", ".join(f"{f:.1f} Hz ({l:.0f})" for f, l in d["partials"][:8]))
    w("")
    r = C["room_tone"]
    w("## Room tone (0-2.4 s)")
    w("")
    w(f"RMS {r['rms_dbfs']:.1f} dBFS ({r['level_re_hum_db']:+.1f} dB re the hum's main partial, RMS); "
      f"mains line {r['line_hz']:.1f} Hz at {r['line_db']:.1f} dB; L/R {r['lr_corr']:.2f}.")
    w("")
    w("## Chirr (9.0-10.4 s)")
    w("")
    c = C["chirr"]
    w(f"- pitch {c['freq']:.1f} Hz; pulse rate {c['rate']:.2f}/s; pulse length (FWHM) {c['pulse_ms']:.1f} ms")
    w(f"- 2nd harmonic {c['h2_db']:.1f} dB, 3rd harmonic {c['h3_db']:.1f} dB (re fundamental)")
    w(f"- fade (loudest pulse to 20 dB down) {c['fade_ms']:.0f} ms; {c['n_pulses']} pulses detected")
    w(f"- level {c['level_re_hum_db']:+.1f} dB re the hum's main partial; L/R {c['lr_corr']:.2f}")
    w("")
    w("## Single and mid-register tones")
    w("")
    w("| tone | freq Hz | level dBFS | re hum dB | 2nd | 3rd | >-10 dB for ms | attack ms | decay ms | L/R |")
    w("|---|---|---|---|---|---|---|---|---|---|")
    for k, t in C["tones"].items():
        w(f"| {k} | {t['freq']:.1f} | {t['level_dbfs']:.1f} | {t['level_re_hum_db']:+.1f} | "
          f"{t.get('h2_db', float('nan')):.1f} | {t.get('h3_db', float('nan')):.1f} | "
          f"{t.get('dur_10db_ms', float('nan')):.0f} | {t.get('att_ms', float('nan')):.0f} | "
          f"{t.get('dec_ms', float('nan')):.0f} | {t.get('lr_corr', float('nan')):.2f} |")
    w("")
    for name, title in (("vent_hiss", "Vent hiss (22.6-24.6 s)"), ("clunk", "Clunk (31.15-31.85 s)")):
        e = C["events"][name]
        w(f"## {title}")
        w("")
        w(f"- RMS {e['rms_dbfs']:.1f} dBFS ({e['level_re_hum_db']:+.1f} dB re the hum's main partial, RMS); L/R {e['lr_corr']:.2f}")
        w(f"- envelope over {e['env_band_hz'][0]}-{e['env_band_hz'][1]} Hz: attack {e['attack_ms']:.0f} ms (25-75% of the plateau amplitude), "
          f"decay {e['decay_ms']:.0f} ms (75-25%), above 25% for {e['dur_ms']:.0f} ms")
        w("- octave-band shape (dB re total, background subtracted):")
        w("")
        w("| band Hz | " + " | ".join(f"{lo}-{hi}" for lo, hi in BANDS) + " |")
        w("|---|" + "---|" * len(BANDS))
        w("| dB | " + " | ".join(f"{v:.1f}" for v in e["bands_db"]) + " |")
        w("")
    w("## Readout bursts (not reproduced)")
    w("")
    for k, v in C["readouts"].items():
        w(f"- {k}: RMS {v['rms_dbfs']:.1f} dBFS, pulse rate {v['pulse_rate']}")
    w("")
    w("## Whole-clip octave profile (dB re total)")
    w("")
    w("| band Hz | " + " | ".join(f"{lo}-{hi}" for lo, hi in BANDS) + " |")
    w("|---|" + "---|" * len(BANDS))
    w("| dB | " + " | ".join(f"{v:.1f}" for v in C["bands_all_db"]) + " |")
    w("")
    return "\n".join(L)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("reference", nargs="?", default="reference/MOTHER.wav")
    ap.add_argument("--md", default=None)
    ap.add_argument("--json", default=None)
    a = ap.parse_args()
    C = catalog(a.reference)
    md = fmt_md(C)
    if a.md:
        with open(a.md, "w", encoding="utf-8") as f:
            f.write(md + "\n")
    if a.json:
        os.makedirs(os.path.dirname(a.json) or ".", exist_ok=True)
        with open(a.json, "w", encoding="utf-8") as f:
            json.dump(C, f, indent=1, default=lambda o: o.tolist() if hasattr(o, "tolist") else str(o))
    if not a.md:
        print(md)


if __name__ == "__main__":
    main()
