# Goal: MOTHER audio accuracy (unattended run)

Paste the block below into Claude Code as a `/goal` command. Decisions behind it came from a grill-me session on 2026-11-01.

```text
/goal Make MOTHER mode's synthesized sounds measurably match reference/MOTHER.wav, working alone with no listening and no questions to me. Success means every check in steps 5-8 passes (or is reported as a skipped failure under the rules in GUARDRAILS) and all existing tests still pass.

SETTLED DECISIONS (do not re-litigate)
- "Like the sample" means the same MIX as the clip: only the sounds in the clip, each reproduced accurately. Priority is the fidelity of each unique sound. Sounds may be very sparse on the timeline.
- reference/MOTHER.wav is film audio with the silent gaps edited out. Treat it as a complete CATALOG of the reproducible sounds. Its overall envelope, opening/closing silence, and the spacing between sounds are editing artifacts, NOT structure to copy. Relative levels between sounds are real (they were recorded together).
- Synthesis only. Never embed, copy or ship samples of the clip. reference/ stays git-ignored and out of pkg/. No new PCM path, no RTL changes.
- Beeps return to the clip's real pitch (about 2.63 kHz), reversing the 1.55-2.2 kHz cap in fw/composer/mode_mother.c. The chirr's level defaults to the clip's level relative to the hum MINUS 3 dB, set by one named constant (it was found piercing and irritating before).
- Mix stays near -21.5 LUFS on average with a faint room-tone floor between events. No dynamic arc, no new analyzer exemptions.

STEPS
1. Catalog the clip. Segment it into its distinct sounds (hum, room tone, chirr, single tones, vent hiss, clunk, anything else, including the mid-register tones near 430/700/900 Hz and the ~1.95 kHz tone). For each, measure and record in docs/MOTHER_REFERENCE.md: frequencies, relative levels, harmonic levels, pulse rate and length, envelope times, octave-band spectrum, stereo width. Put the extraction in a new script under tools/. Decide whether the hum is one steady sound or several (see step 4) and say why.
2. Add a host-only "solo" option to the render tool so one MOTHER sound can be rendered alone. Change nothing that is built into the Pocket firmware or the FPGA.
3. Baseline first: render DRIFT, TIDES and HUSH (seed 123) and keep their checksums. Rendering is deterministic (verified), so these must stay bit-identical at the end.
4. Hum: if segmentation finds at least two steady stretches of 5 s or more, make each its own hum state and let the bed drift between them over many minutes with a crossfade of tens of seconds. Otherwise use the single longest steady hum. Never merge the stretches into one partial set. Explain the call in the report.
5. Per-sound accuracy. For each sound, iterate in fw/composer/mode_mother.c until it passes. Test with the mean and spread over about 200 solo renders (different seeds), not one render. Thresholds (tighten if easily met; never loosen without writing down why):
   - Pitches: mean within 1% of the clip. Hum partials: within 0.5 Hz and 1.5 dB.
   - Chirr: pulse rate within 5%, pulse length within 10%, 2nd and 3rd harmonic levels within 3 dB, fade time within 15%.
   - Hiss and clunk: octave-band shape within 3 dB per band, envelope times within 15%.
6. Per-event randomness (required, not optional). Level and timing: wide variation. Chirr and beep pitch: about +/-1-2%. Hum, hiss and clunk: moderate variation in length and level with a fixed spectral shape. The variation must not push the mean outside the step 5 thresholds.
7. Placement. Hum and room tone are a constant bed. Mean intervals, all scaled by the existing system_activity wander and drawn from random waits:
   - single tones every 1-3 min, chirr every 3-6 min, vent hiss every 3-8 min, clunk every 5-12 min.
   Keep these as named constants in one place. Refractory rule: after any sound above ~1.5 kHz (the 2.63 kHz beep, the ~1.95 kHz tone, the chirr) starts, none of them may start again for at least 90 s. Test it: render 8 hours, list every high event, assert the minimum gap.
8. Layers not in the clip (relays, servos, disk/tape drives, thermal pings) are CUT. Pipe flow (coolant beds and gurgles): render with and without it and keep it only if it does not worsen the compare_reference.py octave bands. The motion tracker is KEPT BY DECISION as a very rare event (about 1-4 h apart): label it "not in clip, kept by decision" and do not tune it.
9. Whole mode: tools/compare_reference.py with every octave band within 3 dB and L/R correlation within 0.05 of the clip's 0.93; tools/analyze_audio.py passes on all four modes with the existing thresholds.
10. Firmware: build the RISC-V firmware and run the project's existing checks (voice budget O_BUDGET, composer timing, fwcheck/rvsim, tests.exe). All must pass. Stop here.
11. Regression: DRIFT, TIDES and HUSH renders bit-identical to step 3; the full existing test suite passes.

GUARDRAILS
- Local builds and renders are authorized. Nothing else is: no pushes, PRs, tags, workflows or Actions, no cloud sessions, scheduled tasks or remote subagents, no paid APIs.
- Work on a new local branch, commit in small steps, never touch main, never push.
- Do not flash or write to the SD card (H:). Do not edit the release package in pkg/. Do NOT build the FPGA bitstream or package the core: that, the install, and the hardware test are mine and need my approval.
- No hourly or recurring tasks.
- If a single sound fails its thresholds after three attempts: keep its best attempt, mark it failed in the report with the numbers reached, and continue. A failed sound must never replace working code: if its best attempt scores worse than the current code, keep the current code.
- Whole-mode failures are NOT skippable: the step 9 band/correlation check, the 90 s refractory test, and the step 11 regression checks must pass before the run finishes. If they cannot after three attempts, stop and report the blocker and what you tried.

FINAL REPORT (top of docs/MOTHER_ACCURACY.md; also add an entry to docs/DECISIONS.md)
Per sound: clip value, final mean and spread, pass/fail/skipped. Then: the hum decision and why; which layers were cut and the pipe-flow measurement; the chirr level constant and its value; the sparseness constants; anything that could not be measured and so needs my ears; and the paths of the solo renders I should audition first (chirr, hum, hiss, clunk). End with: "Firmware builds and meets the voice budget and timing checks. A bitstream build and install are next, on your say-so."
```

## Known weak points

- Only the Pocket proves the mix feels right. The sparseness numbers, the 90 s gap and the -3 dB chirr margin are picks, not measurements. Expect to adjust them after listening.
- One recording of each sound: the statistical checks measure the synth's variation around that example, not the original sound's real range.
- Hum states depend on segmentation. If the 204-258 Hz section is not a hum, the run falls back to a single hum.
- Thresholds (1% pitch, 3 dB, 5% pulse rate) are plausible, not confirmed audible.
