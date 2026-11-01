# MOTHER reference catalog

Measured from `reference/MOTHER.wav` (git-ignored; never shipped) by `tools/mother_ref.py`. The clip is film audio with the silent gaps edited out, so this is a **catalog of sounds**, not a timeline: its overall envelope, opening/closing silence and the spacing between sounds are editing artifacts. Relative levels between sounds are real. Frequencies in Hz, levels in dB.

Clip: 33.8 s, 44100 Hz, stereo, total RMS -41.1 dBFS, L/R correlation 0.93.

## Segmentation (clip time, s)

| sound | start | end |
|---|---|---|
| room_tone | 0.10 | 2.35 |
| drone | 3.40 | 8.90 |
| chirr | 9.00 | 10.40 |
| tone_490 | 10.45 | 10.95 |
| blip_700 | 11.62 | 12.05 |
| tone_430 | 19.55 | 21.40 |
| tone_1950 | 29.95 | 30.40 |
| tone_750 | 32.15 | 32.65 |
| vent_hiss | 22.62 | 24.60 |
| clunk | 31.15 | 31.85 |
| readout_a | 14.30 | 16.70 |
| readout_b | 28.80 | 30.50 |
| hum (continuous stretch) | 11.05 | 31.10 |
| hum-only windows used for partials | 12.4-13.9, 16.9-18.8, 24.9-26.4 | |

Times were read off spectrograms. The measurements below find their own peaks, so a wrong range would show up as a wrong pitch.

## Hum (machinery)

Main partial -44.6 dBFS; hum-only RMS -49.3 dBFS; L/R correlation 0.88; swell of the main partial across the stretch 17.5 dB.

| partial (Hz) | level re strongest (dB) |
|---|---|
| 132.4 | 0.0 |
| 149.4 | -7.7 |
| 116.3 | -15.1 |
| 107.5 | -19.5 |
| 298.6 | -22.6 |
| 166.0 | -22.9 |
| 191.8 | -25.3 |
| 50.0 | -27.7 |
| 250.9 | -28.8 |
| 286.7 | -30.5 |
| 182.7 | -31.1 |
| 233.6 | -31.6 |
| 82.3 | -31.8 |
| 209.0 | -32.2 |

### Steady stretches (hum decision, goal step 4)

A stretch counts when a partial cluster's centroid stays within +/-1.5 Hz of its median for at least 5 s (1.5 s analysis window, 0.25 s hop).

| tracked partial | band | steady runs (start-end s @ Hz) | track range Hz |
|---|---|---|---|
| hum_132 | | 5.2-33.8 @ 131.8 | 128.5-137.1 |
| drone_237 | | none | 231.5-246.6 |
| drone_185 | | none | 180.7-191.0 |
| drone_132 | | none | 128.5-137.1 |

Steady runs found: 1.

## Drone (2.5-9 s)

RMS -64.5 dBFS (about 15 dB below the hum), L/R -0.52. Strongest partials (re strongest):

240.6 Hz (0), 186.6 Hz (-11), 132.9 Hz (-11), 288.8 Hz (-19), 211.5 Hz (-19), 402.1 Hz (-19), 100.0 Hz (-19), 262.9 Hz (-20)

## Room tone (0-2.4 s)

RMS -76.5 dBFS (-29.0 dB re the hum's main partial, RMS); mains line 50.0 Hz at -81.4 dB; L/R 0.60.

## Chirr (9.0-10.4 s)

- pitch 2637.5 Hz; pulse rate 21.17/s; pulse length (FWHM) 19.6 ms
- 2nd harmonic -25.0 dB, 3rd harmonic -38.5 dB (re fundamental)
- fade (loudest pulse to 20 dB down) 757 ms; 29 pulses detected
- level +5.3 dB re the hum's main partial; L/R 0.90

## Single and mid-register tones

| tone | freq Hz | level dBFS | re hum dB | 2nd | 3rd | >-10 dB for ms | attack ms | decay ms | L/R |
|---|---|---|---|---|---|---|---|---|---|
| tone_490 | 492.3 | -51.8 | -7.2 | -9.6 | -20.6 | 303 | 22 | 0 | 0.92 |
| tone_430 | 429.8 | -63.3 | -18.7 | -22.8 | -28.7 | 936 | 67 | 618 | 0.94 |
| blip_700 | 698.4 | -56.7 | -12.1 | -36.1 | -30.0 | 204 | 11 | 25 | 0.70 |
| tone_750 | 748.3 | -42.5 | +2.0 | -21.5 | -16.9 | 281 | 140 | 0 | 1.00 |
| tone_1950 | 1940.5 | -45.0 | -0.4 | -39.7 | -24.4 | 83 | 183 | 208 | 0.98 |
| tone_973 | 981.9 | -61.4 | -16.8 | nan | nan | nan | nan | nan | nan |
| tone_1961 | 1959.1 | -64.2 | -19.6 | nan | nan | nan | nan | nan | nan |
| tone_920 | 909.5 | -69.0 | -24.4 | nan | nan | nan | nan | nan | nan |

## Vent hiss (22.6-24.6 s)

- RMS -41.5 dBFS (+6.1 dB re the hum's main partial, RMS); L/R 0.96
- envelope over 640-12000 Hz: attack 145 ms (25-75% of the plateau amplitude), decay 92 ms (75-25%), above 25% for 1980 ms
- octave-band shape (dB re total, background subtracted):

| band Hz | 0-40 | 40-80 | 80-160 | 160-320 | 320-640 | 640-1280 | 1280-2560 | 2560-5120 | 5120-10240 | 10240-24000 |
|---|---|---|---|---|---|---|---|---|---|---|
| dB | -41.9 | -36.4 | -12.0 | -5.3 | -16.5 | -10.6 | -10.3 | -6.5 | -6.7 | -23.5 |

## Clunk (31.15-31.85 s)

- RMS -32.2 dBFS (+15.4 dB re the hum's main partial, RMS); L/R 1.00
- envelope over 30-1000 Hz: attack 73 ms (25-75% of the plateau amplitude), decay 435 ms (75-25%), above 25% for 1018 ms
- octave-band shape (dB re total, background subtracted):

| band Hz | 0-40 | 40-80 | 80-160 | 160-320 | 320-640 | 640-1280 | 1280-2560 | 2560-5120 | 5120-10240 | 10240-24000 |
|---|---|---|---|---|---|---|---|---|---|---|
| dB | -34.8 | -18.6 | -3.0 | -4.3 | -12.7 | -25.9 | -20.5 | -13.7 | -24.4 | -35.8 |

## Readout bursts (not reproduced)

- readout_a: RMS -38.0 dBFS, pulse rate 18.662716885315263
- readout_b: RMS -37.7 dBFS, pulse rate 11.92214111922141

## Whole-clip octave profile (dB re total)

| band Hz | 0-40 | 40-80 | 80-160 | 160-320 | 320-640 | 640-1280 | 1280-2560 | 2560-5120 | 5120-10240 | 10240-24000 |
|---|---|---|---|---|---|---|---|---|---|---|
| dB | -44.4 | -25.5 | -5.5 | -10.4 | -11.1 | -8.1 | -7.7 | -6.8 | -20.6 | -30.4 |

