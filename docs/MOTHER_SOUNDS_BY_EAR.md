# MOTHER sounds: adjustments by ear

Branden's listening notes and every change made from them, sound by sound, so any one can be revisited.
Code: `fw/composer/mode_mother.c`. Burbles are rows of the `BURBLE[]` table (fields in `burble_t`); the beep is
`beep_tick()` with the `BEEP_*` defines. Listening pairs (the clip, then two takes of the rebuild over the hum)
are in `renders/clip_sounds/` (pass 1), `v2/`, `v3/`, and `tackity_v4_*`, `tackity_v5_*` (not in git).

Every clip is an excerpt of `reference/MOTHER.wav`. Clip start times: beep 31.98 s, blurp 31.05 s, readout 14.11 s,
ticktack 28.73 s, tackity 22.56 s, tickity 18.22 s.

## Status (2026-12-02)

| Sound | Status | Replaces |
|---|---|---|
| Hum | approved: original level, pitches and pulsing | - |
| Noise bed | removed (`BED_AMP_A/B 0`) | - |
| Vent hiss | removed (`MOTHER_VENT_HISS 0`) | - |
| beep | approved (pass 2, rising) | old 750 Hz tone |
| blurp | approved (pass 3) | old clunk |
| tackity | approved (pass 5) | the stretch the hiss modelled |
| readout | OK for now (pass 3), may revisit | old readout |
| tickity | OK for now (pass 3), may revisit | - (new) |
| ticktack | parked: not working (`BB_USE` leaves it out) | old 1.95 kHz tone |

Global: `TRIM` 20000 -> 40000 with every voice amp halved (same mix), so the rebuilds can reach the clip's level over
the hum. The rebuilds' table amps are calibrated at event level `BB_LVL_MEAN`.

## Per sound

### Hum / bed / hiss
- "Hum with no noise bed is great, leave it." Bed amps 3900 -> 0 (bed voices no longer allocated).
- "I don't like the hiss, take it out completely." Hiss compiled out.

### beep (`beep_tick`, `BEEP_*`)
- Pass 1: noise burst, tone rising ~707 -> 797 Hz with 3rd harmonic, second burst, tone ~711 -> 770 Hz.
- Note: "close but the pitch seems to do the opposite." The clip does rise (measured). Pass 1 was a semitone sharp
  (cents error: 7830 = 754 Hz, not 707). Fixed: 707 Hz = 7718 cents, rise +113 / +205 cents; second tone 7728, +143.
  `BEEP_DIR` (1 rising, -1 falling) added to offer both.
- Note: "beep rising is good." Kept `BEEP_DIR 1`.
- Levels: `BEEP_TONE_AMP 24000`, `BEEP_N1_AMP 4000` (burst 1 at /2, its high band /8), `BEEP_N2_AMP 30000` (high band /3).

### blurp (`BB_BLURP`)
- Pass 1: 29 pulses/s (per 34 ms, gate 8) of 3-5 kHz noise, bed 200 -> 330 Hz.
- Note: "needs more low end bass." Bed 4600 -> 5700 cents (~120 -> 220 Hz), amp 20000.
- Note: "a bit deeper." Bed 3900 -> 5000 cents (~80 -> 150 Hz), reso 4000, amp 28000.
- Note: "blurp is good."

### tackity (`BB_TACKITY`)
- Pass 1: irregular 4-6 kHz ticks (per 40 +/-20 ms, gate 8), 1.28 kHz blip under ~40% of them.
- Note: "nice ticking but needs to breathe more." Pass 2: per 55 +/-35, 30% of pulses skipped (`skip 80`).
- Note: "was better before but neither are good. A part swinging up and down, almost a scrape."
  Pass 3: back to pass 1 timing (skip 0); a pink noise bed swings 1.5 <-> 3.4 kHz every 0.7 s (`b_sweep 700`).
- Note: "swing too slow, the end of the up and down swing should match the tick timing."
  Pass 4: `b_sweep = BB_SWEEP_TICK`: the band turns round on every tick (slew = per/3).
- Note: "lower the pitch halfway." Pass 5: everything -600 cents (half an octave): ticks 10077-10794 (~2.8-4.2 kHz),
  blip 8148 (~0.9 kHz), scrape 8400 <-> 10100 (~1.05 <-> 2.4 kHz).
- Note: "That works."

### readout (`BB_READOUT`) and tickity (`BB_TICKITY`)
- Pass 1: readout ~11 pulses/s (per 91), broadband noise and a bleep per pulse (~450/740/950/2670 Hz).
  Tickity ~16 pulses/s (per 62), 0.3-2 kHz noise and a ~500 Hz bleep. Both with a quiet lead-in.
- Note: "need to sound more like ticking than beeping." Pass 2: `tick 1` (pulses decay to silence over the gate),
  tones much quieter.
- Note: "need a clunkier, more muffled sound." Pass 3: low noise thuds (readout 5500-7900 cents ~0.2-0.8 kHz, gate 40;
  tickity 5800-8000 ~0.25-0.9 kHz, gate 32) and decaying low knocks (~140-310 Hz with 2nd harmonic).
- Note: "OK with readout and tickity, maybe adjust more later."

### ticktack (`BB_TICKTACK`)
- Pass 1: legato two-register notes (~1.95-2.5 kHz over 0.5-1.1 kHz).
- Note: "more like ticking." Pass 2: pitched noise ticks at 1.95-2.5 kHz plus low blips.
- Note: should sound like "bickeh-bookah-backah-bicky-bop". Pass 3: ~9 syllables/s, a knock plus a decaying
  vowel-like tone (1.95 kHz / 560 / 900 / 1250 Hz).
- Note: "isn't working, let's not worry about it for now." Parked (out of `BB_USE`); code kept.

## Peaks normalized (2026-12-02)
- Note (on the 2-minute mix): "normalize the peaks, it's a bit too jarring."
- Measured each sound solo: 50 ms peak over the mean hum was beep +19, blurp +18, readout +13, chirr +12, tickity +7,
  tackity +3.5 dB. All six scaled to about +8 dB (beep -11, blurp -10, readout -4.6, chirr -3.8, tickity +0.6, tackity
  +4.5 dB), and per-event variation narrowed from about -6..+2 dB to -2.5..+2 dB (`BB_LVL_VAR 8000`).
- New values: `BEEP_TONE_AMP 6840`, `BEEP_N1_AMP 1140`, `BEEP_N2_AMP 8550`, `CHIRR_LEVEL_Q15 7100`; readout n/tone/bed
  19300/5300/1470; tackity 10080/4200/4200; tickity 21400/9630; blurp n/bed 2780/8650.
- The faint single tones (430/492/700/910 Hz, -7 to -24 dB re hum) were left alone.

## Variation: beep and durations (2026-12-02)
- Question: "how random will these sounds be?" Everything but the beep varied per tick or per event; the beep repeated.
- Note: "make your recommended changes to beep" and "considerable variation on the duration of each sound, either
  through repetition or pace."
- beep (`beep_tick`, `BEEP_T[]` script): per event, pitch shift +/-200 cents (`beep_p`), rises scaled 0.6-1.4x
  (`beep_rise`, Q8), pace 0.7-1.5x (`beep_pace`), and the second half (burst + rising tone) played 1-3 times
  (`beep_rep`). Measured lengths now 0.6-1.5 s (was 0.7 s every time).
- Burbles (readout, tickity, tackity, blurp): per event, pace 0.7-1.5x (`bb_pace`: pulse spacing and pulse length) and
  body length 0.5-2.5x. Knobs: `VAR_PACE_LO/HI` (180/384), `VAR_LEN_LO/HI` (128/640). E.g. readout now 2-5 s.
- Chirr: 14-27 pulses (starts part-way into the train) and pace 0.7-1.5x.
- Single tones: length 0.5-2x (was +/-33%).
- Listening: `renders/clip_sounds/variation/<sound>_6_events.wav` (six consecutive events over the hum).
- Note: "all sound great." Variation approved as is.
