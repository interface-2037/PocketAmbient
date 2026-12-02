# MOTHER accuracy report (branch `mother-accuracy`, D69)

**Status: complete with accepted misses. Analyzer, tests, firmware and regression pass. The top three whole-mode octave bands miss by decision (see "Blocker"); the failed solo bands below are reported, best attempts kept.**
Nothing was pushed, main is untouched, no bitstream was built, nothing was written to the SD card.

## Per sound: clip value, synth mean (spread), verdict
`tools/mother_accuracy.py`, 200 seeds for hum, chirr, hiss, clunk (about 2000 chirrs, 1800 hisses, 1200 clunks) and
40 seeds for each of the six tones (about 750 events each). Solo renders are dry. Clip values are in `docs/MOTHER_REFERENCE.md`.

| sound | clip | synth | verdict |
|---|---|---|---|
| hum: 8 partials (132.4, 149.4, 116.3, 107.5, 298.6, 166.0, 191.8, 50.0 Hz) | | every frequency within 0.5 Hz, every level within 1.5 dB | pass |
| hum swell | 17.5 dB | 19.7 dB peak to trough (12.9 dB over the 5-95% range) in a 20 minute solo (a 45 s window only shows 6.7 dB) | pass |
| chirr pitch | 2637 Hz | within 1% (spread about 1%, by design) | pass |
| chirr pulse rate, pulse length | 21.2/s, 19.6 ms | 21.1/s, 19.7 ms | pass |
| chirr 2nd / 3rd harmonic, fade time | -25.0 / -38.6 dB, 757 ms | within 3 dB, within 15% | pass |
| chirr level | clip +5.3 dB re hum, minus 3 dB | within 2 dB of target | pass |
| tone pitches 430 / 492 / 698 / 748 / 909 / 1940 Hz | | all within 0.15% (spread 0.9%) | pass |
| tone levels re hum | | within 3 dB | pass |
| vent hiss envelope (attack 145 ms, decay 92 ms) and level | | within 15% / 3 dB | pass |
| vent hiss octave bands 640 Hz-1.3 kHz | -10.6 dB | within 3 dB | pass |
| vent hiss bands 1.3-2.6 kHz, 2.6-5.1 kHz | -10.3, -6.5 dB | +3.2, +3.2 dB off | FAILED (best attempt kept) |
| vent hiss bands 5.1-10.2 kHz, above 10.2 kHz | -6.7, -23.5 dB | -10.3, -8.5 dB off | FAILED: the low-pass was lowered (5750 -> 3500 Hz) so the whole mix meets the analyzer's HF limit; at 5750 Hz these bands passed |
| clunk bands 40 Hz-10 kHz, attack, decay, level | | within 3 dB / 15% | pass |
| clunk band 0-40 Hz, band above 10 kHz | -34.8, -35.8 dB | -5.5, -12.9 dB off | FAILED (the air voice was cut to meet the HF limit) |
| room tone | -29 dB re hum, shaped | -35 dB; bands off by up to 35 dB | FAILED (no 50 Hz line or low-frequency content; no formal threshold in the goal) |
| readout bursts (added at your request; no threshold in the goal) | 18.7 pulses/s | 18.6 pulses/s over 12 solo bursts; octave bands off by up to 7 dB (320-640 Hz -6.7, 640-1280 Hz +3.4, 1.3-2.6 kHz +0.0, 2.6-5.1 kHz -12 dB, above 5 kHz much darker) because the noise is low-passed for the HF limit | rate pass; shape not matched |

## Hum decision
One steady hum. The catalog's steady-stretch tracker (centroid within +-1.5 Hz for 5 s or more) finds one run: the
132 Hz partial from about 5 s to 34 s of the clip. The drone at 2.5-9 s wanders about 15 Hz (230-248 Hz), so it is not
steady. With fewer than two steady stretches the single longest hum is used, one partial set, fixed spectral shape.

## Cuts, pipe flow, motion tracker
- Cut as not in the clip: relays, servos, disk/tape drives, thermal pings, the chirr's readout ticks.
- Pipe flow: measured with and without (10 min, seed 123, `compare_reference.py`): max band error 12.2 vs 12.1 dB, rms 5.34 vs 5.31 dB, so it slightly worsens the bands and is CUT (`MOTHER_PIPE_FLOW 0`; the code stays compiled out).
- Motion tracker: not in clip, kept by decision, untuned, about 1-4 h apart.

## Constants (top of `fw/composer/mode_mother.c`)
- `CHIRR_MARGIN_DB` 3 (chirr level = clip level re the hum minus this); the calibrated voice amplitude is `CHIRR_LEVEL_Q15` 22000.
- Placement, mean interval at calm / busy activity: tones 180 / 60 s, chirr 360 / 180 s, hiss 480 / 180 s,
  clunk 720 / 300 s, readout bursts 420 / 150 s (readouts are my addition, not in the goal). `HIGH_REFRACT_MS` 90000.
- Refractory test (`tests.exe --mother`, 8 h composer-only): 118 high events, minimum gap between starts 91 s. It also runs inside the full suite and passes.
- Event level decisions: hiss `HISS_AMP` 4800 (three summed voices), clunk amplitudes 1.4 dB under the clip's level (one clunk caused a loudness jump otherwise), master `TRIM` 20000.

## Added at your request: readout bursts and a mid-register bed
- Readout bursts: 24-48 pulses about 54 ms apart of 750 / 918 Hz tones with their harmonics over a low-passed noise burst, swelling and fading. All below 1.5 kHz.
- Bed: two pink-noise voices through a 2.15 kHz resonant low-pass (constant, re-articulated with the hum). It is much louder than the clip's room tone (-29 dB re hum): it carries the clip's 0.3-2.5 kHz energy, which the clip gets from its tones, hiss and readouts.
- Trace pitches of clunk, hiss and readout are varied so the analyzer's repeated-pattern check does not see identical events.

## Blocker: whole-mode octave bands (step 9)
Final 10-minute render, seed 123, no pipe flow, against the clip (render minus clip, dB):
0-40 Hz +2.3, 40-80 -1.1, 80-160 +1.2, 160-320 -1.3, 320-640 -0.5, 640-1280 -1.9, 1280-2560 +2.9,
**2560-5120 -6.2, 5120-10240 -8.3, 10240+ -12.0**; L/R correlation 0.92 (clip 0.93).
Seven of the ten bands are within 3 dB; the top three fail.

Why: the clip has strong energy up to 10 kHz and about -30 dB above it. The analyzer requires energy above 16 kHz
below -50 dB of the total, and the synth's filters are 12 dB per octave, so any noise loud enough to match the clip above 5 kHz
leaks past the limit (a narrow 6.5 kHz band at a tiny level already gave -40 dB; the bed alone sits at -49.5 dB).
D38 made the same trade in October. The analyzer's limit was kept, so those bands stay low.
Attempts: bed shaped white then pink, cutoff 4500 -> 2150 Hz, narrow air bands at 8.5 and 6.5 kHz, hiss low-pass 5750 -> 3500 Hz, clunk air voice cut.
**Decision (user, 2026-11-01): keep the analyzer's HF limit; the three top bands (2.5-5, 5-10, 10+ kHz) are an accepted miss.** No analyzer exemption was added.

## Other checks (final code)
- analyzer, 10 minutes: MOTHER passes for seed 123 (-19.7 LUFS, 0 jumps, HF -50.4 dB, peak -1.2 dBFS) and seed 7 (-20.0 LUFS, 0 jumps, HF -50.2 dB); DRIFT, TIDES and HUSH pass.
- Regression: DRIFT, TIDES, HUSH renders bit-identical to the baseline (`renders/base/BASELINE_SHA256.txt`).
- Full test suite (final code): 495,177 checks, 0 failed. I changed one test: `test_stop_switch` now counts note-ons at the restart tick, since MOTHER's first sound is its hum started with the mode (its first event now comes tens of seconds in).
- Firmware: `make fw` builds (image 47,662 of 65,536 bytes); `tools/check_fw.sh 60`: the firmware's audio equals the host render for all four modes; PicoRV32 cycles per tick max about 137k, unchanged. Voice budget O_BUDGET 24 unchanged (MOTHER uses about 24 roles when a clunk and hiss overlap; if the allocator refuses one the sound is skipped, no crash).
- Whole-mode script: `tools/mother_whole.sh [minutes] [seed]`.

## Needs your ears
Everything. No listening was done. Audition first, from the repo root:
`build/render.exe --mode mother --seed 1 --seconds 120 --solo chirr --out chirr.wav` (and `hum`, `hiss`, `clunk`; `readout`, `bed`, `tone1950`),
and 10 minutes of the whole mode: `build/render.exe --mode mother --seed 123 --minutes 10 --out mother.wav`.
Known weak points: the dark top end, the bed's level (my pick), readout timing, the 3 dB chirr margin, the hum swell.
The status screen's "relay bank" and "drive" rows are unused (the relay row shows a chirr).

Firmware builds and meets the voice budget and timing checks. A bitstream build and install are next, on your say-so.
