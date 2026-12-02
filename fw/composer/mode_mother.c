/*
 * mode_mother.c - MOTHER: inside the Nostromo. No music, no score: machinery.
 *
 * Every sound here reproduces one sound in the user's reference clip (reference/MOTHER.wav), measured by
 * tools/mother_ref.py into docs/MOTHER_REFERENCE.md. The clip is film audio with the silent gaps edited
 * out, so it is a catalog of sounds: its overall envelope and the spacing between sounds are NOT copied.
 * Only the mix is: the sounds that are in the clip, each as accurate as the synth allows, and sparse.
 *  - Machinery hum: one steady partial set (131-133 / 149 / 116 / 107 / 50 / ... Hz at the clip's levels),
 *    swelling slowly over ~18 dB, under a faint room-tone floor.
 *  - Data chirr: sine pulses at the clip's 2.63 kHz, ~21 per second, 2nd/3rd harmonic as in the clip,
 *    fading out over ~0.8 s. Its level is the clip's level relative to the hum minus CHIRR_MARGIN_DB.
 *  - Single tones at 430 / 490 / 700 / 750 / 910 / 1950 Hz, the clip's mid-register tones.
 *  - Clunk (heavy low thump), rare. The vent hiss was cut by ear (Branden): MOTHER_VENT_HISS.
 *  - Coolant / pipe flow (low resonant noise beds and gurgles): optional, MOTHER_PIPE_FLOW.
 *  - Motion tracker: NOT IN THE CLIP, kept by decision as a very rare event (~1-4 h apart). Not tuned.
 * Cut because they are not in the clip (D69): relays, servos, disk/tape drives, thermal pings, readout ticks.
 *
 * Conductor: `system_activity` wanders slowly (weather + random walk + the density setting) and scales how
 * often everything happens (calm = long waits, busy = short). Sounds above ~1.5 kHz (the chirr and the
 * 1.95 kHz tone) never start within HIGH_REFRACT_MS of each other.
 */
#include "cint.h"

#define O (c->m.o)
#define O_BUDGET 24
#define TRIM     40000               /* loudness calibration (-21.5 LUFS). Doubled with every voice amp halved (same mix):
                                       * headroom so the clip rebuilds can reach the clip's level over the hum */
#define AQ(x)    ((int32_t)((x) * 32768))

/* ---- placement: mean interval (ms) at calm (zero activity) and busy (full activity) system activity.
 * Waits are random: a quarter of the mean fixed plus an exponential for the rest. ---- */
#define TONE_CALM_MS    180000       /* single tones: every 1-3 min */
#define TONE_BUSY_MS     60000
#define CHIRR_CALM_MS   360000       /* chirr: every 3-6 min */
#define CHIRR_BUSY_MS   180000
#define HISS_CALM_MS    480000       /* vent hiss: every 3-8 min */
#define HISS_BUSY_MS    180000
#define CLUNK_CALM_MS   720000       /* clunk: every 5-12 min */
#define CLUNK_BUSY_MS   300000
#define READOUT_CALM_MS 420000       /* readout bursts: every 2.5-7 min */
#define READOUT_BUSY_MS 150000
#define HIGH_REFRACT_MS  90000       /* chirr / 1.95 kHz tone: at least this long between starts */
#define HIGH_CENTS         9300      /* ~1.8 kHz: "high" for the refractory rule and its test */
/* duration variation (Branden: "considerable variation on the duration of each sound, through repetition or pace").
 * Per event, Q8 (256 = as measured): pace scales pulse spacing and pulse length; length scales the body. */
#define VAR_PACE_LO   180           /* 0.7x: faster */
#define VAR_PACE_HI   384           /* 1.5x: slower */
#define VAR_LEN_LO    128           /* 0.5x */
#define VAR_LEN_HI    640           /* 2.5x */

/* ---- levels. Q15 voice amplitudes derive from one reference: the hum's strongest partial (HUM_REF at the
 * mean swell). Other sounds are the clip's level relative to the hum, in dB, from the catalog. ---- */
/* mid-register bed: two wide noise bands under the hum (the whole-mix check needs the clip's 0.3-5 kHz energy) */
#define BED_HZ_A   2150             /* pink noise through a resonant 2nd-order low-pass: body to ~3 kHz, steep above (keeps HF low) */
#define BED_HZ_B   2150
#define BED_RESO   5500
#define BED_AIR_HZ   6500
#define BED_AIR_RESO 3000
#define BED_AIR_AMP   0
#define BED_AMP_A  0                /* bed off by ear (Branden): the hum alone, no noise under it. Set >0 to bring it back. */
#define BED_AMP_B  0
#define HUM_REF          4500        /* voice amp of a 0 dB partial at full hum level (g = 1.0) */
#define HUM_REF_MEAN     2000        /* ... at the mean swell: the level everything else is measured against */
#define CHIRR_MARGIN_DB  3           /* the chirr sits this far below the clip's level re the hum (it was piercing) */
#define CHIRR_LEVEL_Q15  7100         /* chirr voice amp = HUM_REF_MEAN * 10^((5.5 - CHIRR_MARGIN_DB)/20); recalibrated by measurement */

/* hum partials: Hz -> cents; levels re the strongest partial (dB). Voices pair partials (SUB: two sines). */
static const int32_t HUM_C0[MOTHER_HUM_VOICES] = {4806, 5030, 4596, 5212, 3135};   /* 131.3 149.4 116.3 166.0 50.0 */
static const int32_t HUM_C1[MOTHER_HUM_VOICES] = {4835, 6229, 4460, 5463, 3135};   /* 133.5 298.6 107.5 191.8  - */
static const int32_t HUM_W [MOTHER_HUM_VOICES] = {32768, 5610, 19200, 28900, 0};   /* osc1 level re osc0 */
static const int32_t HUM_AMP[MOTHER_HUM_VOICES] = {3185, 1770, 790, 287, 214};    /* HUM_REF * 10^(L/20) */

/* chirr: per-pulse level (Q15 re the loudest) from the clip: 27 pulses, ~21 per second */
#define CHIRR_PULSES 27
static const uint16_t CHIRR_ENV[CHIRR_PULSES] = {
    17597, 19973, 19074, 17801, 16805, 14303, 16234, 30580, 32767, 28869, 29204, 27570, 27889, 25730,
    24012, 20675, 19518, 17196, 20675, 11362, 7951, 7169, 6032, 4078, 2954, 2374, 1720};
#define CHIRR_CENTS   10000          /* 2637.5 Hz */
#define CHIRR_SPREAD     26          /* +/- cents (1.5%) */
#define CHIRR_H2_Q15   1843          /* -25 dB */
#define CHIRR_H3_Q15    327          /* -38.5 dB, carried by a second voice */
#define CHIRR_GATE_MS    20

/* single tones: pitch (cents), level re the hum (Q15 multiplier of HUM_REF_MEAN), 2nd harmonic (Q15), gate ms */
#define TONE_N 6
static const int32_t TONE_C[TONE_N]    = {6859, 7094, 7700, 7819, 8157, 9470};   /* 430 492 698 748 909 1940 Hz */
static const int32_t TONE_LV[TONE_N]   = {3800, 14300, 8200, 41000, 2100, 31300};
static const int32_t TONE_H2[TONE_N]   = {2370, 10880, 521, 2751, 1036, 340};
static const int32_t TONE_GATE[TONE_N] = {936, 303, 204, 281, 300, 83};
#define TONE_HIGH 5

#define HISS_ATTACK_MS   310         /* envelope times: the rise 25-75% takes 145 ms in the clip */
#define HISS_RELEASE_MS  580         /* ... and the fall 75-25% takes 92 ms */
#define HISS_LEN_MS     1700
#define HISS_LP_HZ      3500         /* 5750 fits the clip's >10 kHz band but fails the analyzer's -50 dB HF limit */
#define HISS_AMP        4800
#define CLUNK_ATTACK_MS  200
#define CLUNK_RELEASE_MS 2700        /* the clip's fall 75-25% takes 435 ms */
#define CLUNK_LEN_MS     370                  /* index of the 1.95 kHz tone */

/* ---- host-only solo option (model/render.c --solo): render one MOTHER sound alone and dry, with its
 * events speeded up. Compiled only into the host renderer; the firmware and the tests are unchanged. ---- */
#ifdef AP_HOST_SOLO
extern uint32_t g_mother_solo, g_mother_solo_div;
#define SOLO_HUM    (1u << 0)
#define SOLO_ROOM   (1u << 1)
#define SOLO_CHIRR  (1u << 2)
#define SOLO_HISS   (1u << 3)
#define SOLO_CLUNK  (1u << 4)
#define SOLO_FLOW   (1u << 5)
#define SOLO_TRACK  (1u << 6)
#define SOLO_BED    (1u << 7)
#define SOLO_READOUT (1u << 14)
#define SOLO_TONE0  8                /* bits 8..13 = tone types 0..5 */
#define SOLO_BB0    15               /* bits 15..19 = burbles, 20 = beep */
#define SOLO_BEEP   (1u << 20)
#define SOLO_ON(bit) (g_mother_solo == 0 || (g_mother_solo & (bit)))
#define SOLO_PACE(ms) ((int32_t)(g_mother_solo ? (ms) / (int32_t)(g_mother_solo_div ? g_mother_solo_div : 1) : (ms)))
#else
#define SOLO_ON(bit) 1
#define SOLO_PACE(ms) (ms)
#define SOLO_HUM 0
#define SOLO_ROOM 0
#define SOLO_CHIRR 0
#define SOLO_HISS 0
#define SOLO_CLUNK 0
#define SOLO_FLOW 0
#define SOLO_TRACK 0
#define SOLO_BED 0
#define SOLO_READOUT 0
#define SOLO_TONE0 0
#define SOLO_BEEP 0
#endif

#ifndef MOTHER_OLD_SOUNDS
#define MOTHER_OLD_SOUNDS 0          /* the first readout and clunk, replaced by the clip rebuilds (burbles, beep) */
#endif

#ifndef MOTHER_VENT_HISS
#define MOTHER_VENT_HISS 0           /* vent hiss: cut by ear (Branden did not like it); the code stays for reference */
#endif

#ifndef MOTHER_PIPE_FLOW
#define MOTHER_PIPE_FLOW 0           /* measured with and without: flow made the octave bands slightly worse (max 12.2 vs 12.1 dB, rms 5.34 vs 5.31), so it is cut */
#endif

static int role(comp_t *c, int *slot) { return role_alloc(slot, c->gen, 0, AP_KS_FIRST - 1, O_BUDGET); }
static int owned(comp_t *c, int v) { return v >= 0 && g_vinfo[v].owner == c->gen; }
static uint16_t slew_code(uint32_t ms) { return ms ? env_rate_tau(ms * 16) : 0; }

static void trigger(comp_t *c, int v, int32_t cents, uint32_t max_ms)
{
    voice_off(v);
    voice_on(v, c->gen, cents, max_ms, c->now);
}
static void off(comp_t *c, int v) { if (owned(c, v)) voice_off(v); }

/* mean interval: `calm_ms` at zero activity down to `busy_ms` at full activity */
static int32_t mean_ms(comp_t *c, int32_t calm_ms, int32_t busy_ms)
{
    return calm_ms + mul_q15(busy_ms - calm_ms, O.activity);
}
/* a random wait with that mean: a quarter fixed, the rest exponential */
static int32_t wait_ms(comp_t *c, int32_t calm_ms, int32_t busy_ms)
{
    int32_t mean = mean_ms(c, calm_ms, busy_ms);
    int32_t w = mean / 4 + (int32_t)prng_exp(&c->r_rhythm, (uint32_t)(mean - mean / 4));
    return SOLO_PACE(w);
}
/* a high event (chirr, 1.95 kHz tone) starts now: nothing high may start for HIGH_REFRACT_MS */
static void hi_start(comp_t *c) { O.hi_block = SOLO_PACE(HIGH_REFRACT_MS); }

/* level of a sound `lv_q15` times the hum reference, with wide per-event variation (about -6..+3.5 dB) */
static int32_t event_amp(comp_t *c, int32_t lv_q15)
{
    int32_t w = prng_range(&c->r_timbre, -32768, 32767);
    return clampi(mod_q15(mul_q15(HUM_REF_MEAN, lv_q15), w, 16000), 0, 32767);
}

/* -------------------------------------------------------------- coolant flow */

#if MOTHER_PIPE_FLOW
static void flow_start(comp_t *c, int i)
{
    if (role(c, &O.flow_v[i]) < 0) return;
    vparams_t p = {0};
    p.algo = ALGO_NOISE; p.noise = NOISE_PINK; p.fmode = FMODE_LP;    /* resonant LP: no HF spill */
    p.cutoff = svf_coef_hz(i ? 180 : 90); p.reso = 9000;      /* low hum, not wind */
    p.attack = env_attack_ms(6000); p.decay = env_decay_ms(1000); p.sustain = 32768;
    p.release = env_release_ms(6000);
    p.amp = i ? 2500 : 3000; p.pan = (uint32_t)(i ? 19500 : 13500);
    p.send_rev = 9000;
    p.slew = slew_code(3000);
    voice_setup(O.flow_v[i], &p);
    trigger(c, O.flow_v[i], 0, MIN(40));
    O.flow_left[i] = prng_range(&c->r_form, MIN(20), MIN(30));     /* re-articulate (crossfade) */
    O.flow_next[i] = prng_range(&c->r_rhythm, 1000, 4000);
}

static void flow_tick(comp_t *c, int i)
{
    if (--O.flow_left[i] <= 0) { flow_start(c, i); return; }
    if (--O.flow_next[i] > 0 || !owned(c, O.flow_v[i])) return;
    /* new resonance / level targets, reached over several seconds */
    unsigned v = (unsigned)O.flow_v[i];
    uint32_t slew = (uint32_t)prng_range(&c->r_rhythm, 2000, 6000);
    hal_vwrite(v, VR_SLEW, slew_code(slew));
    hal_vwrite(v, VR_CUTOFF, svf_coef_hz((uint32_t)(i ? prng_range(&c->r_timbre, 140, 260)
                                                      : prng_range(&c->r_timbre, 70, 140))));
    hal_vwrite(v, VR_RESO, (uint32_t)prng_range(&c->r_timbre, 9000, 14000));   /* no sharp whistle */
    int32_t amp = i ? prng_range(&c->r_timbre, 1500, 3000) : prng_range(&c->r_timbre, 2000, 3500);
    hal_vwrite(v, VR_AMP, (uint32_t)mod_q15(amp, O.activity - AQ(0.5), 9000));
    O.flow_next[i] = (int32_t)slew + prng_range(&c->r_rhythm, 0, 2500);
}

static void gurgle_tick(comp_t *c)
{
    if (--O.gurgle_next > 0) return;
    if (!O.gurgle_left) {                                 /* start a gurgle */
        if (role(c, &O.gurgle_v) < 0) { O.gurgle_next = 5000; return; }
        vparams_t p = {0};
        p.algo = ALGO_NOISE; p.noise = NOISE_PINK; p.fmode = FMODE_BP;
        p.cutoff = svf_coef_hz(300); p.reso = 2400;       /* high resonance: bubbly tone */
        p.attack = env_attack_ms(3); p.decay = env_decay_ms(70); p.sustain = 0;
        p.release = env_release_ms(60);
        p.amp = 5000; p.pan = c_pan_rand(c, 2500); p.send_rev = 8000;
        voice_setup(O.gurgle_v, &p);
        O.gurgle_left = (uint8_t)prng_range(&c->r_rhythm, 3, 8);
    }
    unsigned v = (unsigned)O.gurgle_v;
    hal_vwrite(v, VR_CUTOFF, svf_coef_hz((uint32_t)prng_range(&c->r_timbre, 180, 650)));
    hal_vwrite(v, VR_AMP, (uint32_t)prng_range(&c->r_timbre, 3000, 6000));
    trigger(c, O.gurgle_v, 0, SEC(5));
    O.gurgle_step = 20;                                   /* gate length */
    if (--O.gurgle_left) O.gurgle_next = prng_range(&c->r_rhythm, 60, 200);
    else O.gurgle_next = SOLO_PACE(wait_ms(c, 45000, 15000));
}
#endif

/* ------------------------------------------------------------- data chirr */

/* A chirr: CHIRR_PULSES sine pulses ~47 ms apart, levels from the clip's pulse train, pitch +/-1.5% of 2.63 kHz.
 * Voice 0 carries the fundamental and the 2nd harmonic, voice 1 the 3rd. */
static void chirr_patch(comp_t *c, int v, int32_t cents, uint32_t wave, uint32_t pan)
{
    (void)c;
    vparams_t p = {0};
    p.algo = ALGO_SUB; p.wave = wave;
    p.pinc0 = pitch_inc(cents); p.pinc1 = pitch_inc(cents + 1200);
    p.fmode = FMODE_BYPASS; p.reso = 32767;
    p.attack = env_attack_ms(2); p.decay = env_decay_ms(1000); p.sustain = 32768;
    p.release = env_release_ms(3);
    p.amp = 0; p.pan = pan;
    p.send_rev = 9000; p.send_echo = 2500;
    p.slew = slew_code(1);                                /* per-pulse level steps */
    voice_setup(v, &p);
}

static void chirr_tick(comp_t *c)
{
    if (O.chirr_off > 0 && --O.chirr_off == 0) { off(c, O.chirr_v[0]); off(c, O.chirr_v[1]); }
    if (!SOLO_ON(SOLO_CHIRR) || --O.chirr_next > 0) return;
    if (O.chirr_left <= 0) {                              /* start a chirr, unless a high sound is too recent */
        if (O.hi_block > 0) { O.chirr_next = O.hi_block + SOLO_PACE(prng_range(&c->r_rhythm, 1000, 30000)); return; }
        if (role(c, &O.chirr_v[0]) < 0 || role(c, &O.chirr_v[1]) < 0) { O.chirr_next = 2000; return; }
        int32_t spread = prng_range(&c->r_harm, -CHIRR_SPREAD, CHIRR_SPREAD);
        O.chirr_cents = CHIRR_CENTS + spread;
        O.chirr_amp = event_amp(c, CHIRR_LEVEL_Q15 * 32768 / HUM_REF_MEAN);
        uint32_t pan = (uint32_t)c_pan_rand(c, 1500);
        chirr_patch(c, O.chirr_v[0], O.chirr_cents, CHIRR_H2_Q15, pan);
        chirr_patch(c, O.chirr_v[1], O.chirr_cents + 1902, 0, pan);       /* 3 f */
        O.chirr_n = CHIRR_PULSES;                         /* length varies: start 0-13 pulses into the train (14-27 pulses) */
        O.chirr_left = (int16_t)prng_range(&c->r_rhythm, CHIRR_PULSES - 13, CHIRR_PULSES);
        O.chirr_pace = (int16_t)prng_range(&c->r_rhythm, VAR_PACE_LO, VAR_PACE_HI);   /* and its pace */
        hi_start(c);
    }
    if (owned(c, O.chirr_v[0]) && owned(c, O.chirr_v[1])) {
        int k = O.chirr_n - O.chirr_left;                 /* pulse index */
        int32_t w = prng_range(&c->r_timbre, -32768, 32767);
        int32_t amp = mod_q15(mul_q15(O.chirr_amp, CHIRR_ENV[k]), w, 3000);   /* +/-1 dB */
        hal_vwrite((unsigned)O.chirr_v[0], VR_AMP, (uint32_t)clampi(amp, 0, 32767));
        hal_vwrite((unsigned)O.chirr_v[1], VR_AMP, (uint32_t)mul_q15(amp, CHIRR_H3_Q15));
        trigger(c, O.chirr_v[0], O.chirr_cents, SEC(2));
        trigger(c, O.chirr_v[1], O.chirr_cents + 1902, SEC(2));
        O.chirr_off = CHIRR_GATE_MS + prng_range(&c->r_rhythm, -2, 2);
    }
    if (--O.chirr_left > 0) O.chirr_next = prng_range(&c->r_rhythm, 43, 52) * O.chirr_pace >> 8;
    else O.chirr_next = wait_ms(c, CHIRR_CALM_MS, CHIRR_BUSY_MS);
}

/* ---------------------------------------------------------- readout bursts */

/* The clip's pulsed multi-tone data readout (14.3-16.7 s): 18.7 pulses per second of 750 / 918 Hz tones
 * with their harmonics over a noise burst, swelling and fading over 1-2.5 s. Everything stays below
 * 1.5 kHz, so it is not a "high" sound for the refractory rule. */
#define READOUT_LV      9000         /* voice amp of the 750 Hz tone; recalibrated by measurement */
#define READOUT_NOISE_Q15 24000      /* noise burst level re the tone */
#if MOTHER_OLD_SOUNDS
static void readout_tick(comp_t *c)
{
    if (O.ro_off > 0 && --O.ro_off == 0) for (int i = 0; i < 3; i++) off(c, O.ro_v[i]);
    if (!SOLO_ON(SOLO_READOUT) || --O.ro_next > 0) return;
    if (O.ro_left <= 0) {                                 /* start a burst */
        for (int i = 0; i < 3; i++) if (role(c, &O.ro_v[i]) < 0) { O.ro_next = 2000; return; }
        uint16_t pan = c_pan_rand(c, 3000);
        static const int32_t C0[2] = {7823, 8173}, C1[2] = {9023, 8608};
        for (int i = 0; i < 2; i++) {                     /* two tones: 750 (+1500) and 918 (+1180) Hz */
            vparams_t p = {0};
            p.algo = ALGO_SUB; p.wave = 16000;
            p.pinc0 = pitch_inc(C0[i]); p.pinc1 = pitch_inc(C1[i]);
            p.fmode = FMODE_BYPASS; p.reso = 32767;
            p.attack = env_attack_ms(2); p.decay = env_decay_ms(1000); p.sustain = 32768;
            p.release = env_release_ms(4);
            p.amp = 0; p.pan = pan; p.send_rev = 9000; p.send_echo = 2500;
            p.slew = slew_code(1);
            voice_setup(O.ro_v[i], &p);
        }
        vparams_t q = {0};                                /* the noise burst under each pulse */
        q.algo = ALGO_NOISE; q.noise = NOISE_PINK; q.fmode = FMODE_LP;
        q.cutoff = svf_coef_hz(2000); q.reso = 8000;
        q.attack = env_attack_ms(2); q.decay = env_decay_ms(1000); q.sustain = 32768;
        q.release = env_release_ms(4);
        q.amp = 0; q.pan = pan; q.send_rev = 9000;
        q.slew = slew_code(1);
        voice_setup(O.ro_v[2], &q);
        O.ro_n = O.ro_left = (int16_t)prng_range(&c->r_rhythm, 24, 48);
        O.ro_amp = event_amp(c, 32768 * READOUT_LV / HUM_REF_MEAN);
    }
    if (owned(c, O.ro_v[0]) && owned(c, O.ro_v[1]) && owned(c, O.ro_v[2])) {
        int32_t k = O.ro_n - O.ro_left;                   /* swell and fade: a parabola over the pulses */
        int32_t sh = ((k + 1) * (O.ro_n - k) * 4 * 32768) / ((O.ro_n + 1) * (O.ro_n + 1));
        int32_t w = prng_range(&c->r_timbre, -32768, 32767);
        int32_t amp = clampi(mod_q15(mul_q15(O.ro_amp, sh), w, 6000), 0, 32767);
        hal_vwrite((unsigned)O.ro_v[0], VR_AMP, (uint32_t)amp);
        hal_vwrite((unsigned)O.ro_v[1], VR_AMP, (uint32_t)mul_q15(amp, 20000));
        hal_vwrite((unsigned)O.ro_v[2], VR_AMP, (uint32_t)mul_q15(amp, READOUT_NOISE_Q15));
        int32_t tp = prng_range(&c->r_timbre, 7700, 7940);   /* trace pitch only (varies, so bursts never look repeated) */
        trigger(c, O.ro_v[0], tp, SEC(2));
        trigger(c, O.ro_v[1], tp, SEC(2));
        trigger(c, O.ro_v[2], tp, SEC(2));
        O.ro_off = 24 + prng_range(&c->r_rhythm, -3, 3);
    }
    if (--O.ro_left > 0) O.ro_next = prng_range(&c->r_rhythm, 49, 58);
    else O.ro_next = wait_ms(c, READOUT_CALM_MS, READOUT_BUSY_MS);
}
#endif

/* ------------------------------------------------- clip sounds (burbles, beep) */

/* Sounds Branden picked out of the reference clip, rebuilt one at a time. Five are pulse trains
 * ("burbles"): every pulse is a band of noise at a random centre and/or a short tone at a random pitch
 * from a small set, over an optional sustained bed. One generator plays all five from a table row, one
 * burble at a time. Times are ms; pitches and noise centres are MIDI cents. */
typedef struct {
    uint8_t  prob;                   /* chance per pulse, /256 (0 = layer off) */
    uint8_t  n;                      /* pitch set size */
    int16_t  c[4];                   /* pitch set */
    int16_t  spread;                 /* +/- cents around the chosen pitch */
    uint16_t amp;                    /* voice amp */
    uint16_t h2;                     /* SUB osc B level (2nd harmonic) */
} bb_tone_t;

typedef struct {
    uint16_t per, per_jit;           /* pulse period, +/- (uniform) */
    uint16_t gate, gate_jit;         /* pulse length */
    uint16_t len, len_jit;           /* body length */
    uint16_t lead;                   /* quieter lead-in before the body */
    uint16_t lead_q15;               /* its level re the body */
    uint16_t fade;                   /* fade-out at the end of the body */
    uint16_t lvl_jit;                /* per-pulse level variation (mod_q15 depth) */
    int16_t  n_lo, n_hi;             /* noise band centre range (n_lo = 0: no noise layer) */
    uint16_t n_reso, n_amp;
    uint8_t  n_pink;
    bb_tone_t t[2];
    int16_t  b_lo, b_hi;             /* bed: noise band centre glides b_lo -> b_hi over the body (0: none) */
    uint16_t b_reso, b_amp;
    uint8_t  high;                   /* a high sound: obeys the refractory rule */
    uint8_t  tick;                   /* 1: percussive pulses (ticks): they decay to silence over the gate */
    uint8_t  skip;                   /* chance per pulse that it is silent, /256 (gaps: room to breathe) */
    uint16_t b_sweep;                /* bed: ms for one up-and-down swing b_lo <-> b_hi (0 = one glide over the body,
                                        BB_SWEEP_TICK = each swing ends on a tick: the band turns round at every pulse) */
} burble_t;

enum { BB_READOUT, BB_TICKTACK, BB_TACKITY, BB_TICKITY, BB_BLURP, BB_N };
#define BB_SWEEP_TICK 1
#define BB_USE 0x1Du                 /* burbles in rotation: ticktack is parked (Branden: not working yet) */

static const burble_t BURBLE[BB_N] = {
    /* readout (clip 14.1-16.7 s): ~11 pulses/s, a quiet lead-in, then the body. By ear (Branden): clunky and
     * muffled ticks, not bleeps: each pulse is a low noise thud (0.2-0.8 kHz) and a decaying low knock */
    [BB_READOUT] = {91, 10, 40, 10, 1900, 300, 450, 9000, 250, 9000,
                    5500, 7900, 7000, 19300, 1,
                    {{200, 4, {4900, 5400, 5900, 6300}, 40, 5300, 6000}, {0}},
                    6000, 6800, 24000, 1470, 1, 1, 0, 0},
    /* ticktack (clip 28.7-30.7 s; replaces the old 1.95 kHz tone). By ear: "bickeh-bookah-backah-bicky-bop",
     * syllables ~9/s: a knock ("b") plus a decaying vowel-like tone (~1.95 kHz / 560 / 900 / 1250 Hz) */
    [BB_TICKTACK] = {115, 40, 75, 25, 1650, 200, 0, 32767, 150, 10000,
                     9900, 10900, 12000, 5000, 0,
                     {{255, 4, {9474, 7300, 8200, 8700}, 60, 14000, 5000},
                      {220, 2, {4700, 5200}, 60, 16000, 0}},
                     0, 0, 0, 0, 1, 1, 0, 0},
    /* tackity (clip 22.6-24.5 s): irregular 4-6 kHz ticks ~40 ms apart, a 1.28 kHz blip under some. By ear:
     * a part swinging up and down, a scrape: a noise band under the ticks swings between two ends, turning round
     * on every tick (each swing ends with a tick). Everything half an octave below the clip, by ear: ticks ~2.8-4.2 kHz,
     * blip ~0.9 kHz, scrape ~1.05 <-> 2.4 kHz */
    [BB_TACKITY] = {40, 20, 8, 2, 1800, 100, 0, 32767, 120, 12000,
                    10077, 10794, 5000, 10080, 0,
                    {{110, 1, {8148}, 20, 4200, 0}, {0}},
                    8400, 10100, 5000, 4200, 1, 0, 0, BB_SWEEP_TICK},
    /* tickity (clip 18.2-19.4 s): ~16 pulses/s, a quiet lead-in, then the body, which stops dead. By ear:
     * clunky and muffled: low noise thuds (0.25-0.9 kHz) with a decaying low knock */
    [BB_TICKITY] = {62, 8, 32, 8, 650, 100, 550, 7000, 10, 8000,
                    5800, 8000, 7000, 21400, 1,
                    {{180, 4, {5000, 5500, 6000, 6400}, 40, 9630, 6000}, {0}},
                    0, 0, 0, 0, 0, 1, 0, 0},
    /* blurp (clip 31.1-31.9 s): fast 29 pulses/s of 3-5 kHz noise over a low rumble rising ~80 -> 150 Hz
     * (the clip's 200-330 Hz rumble, moved down and up in level by ear: more bass) */
    [BB_BLURP] = {34, 1, 8, 2, 600, 80, 60, 9000, 60, 5000,
                  10100, 10900, 5000, 2780, 0,
                  {{0}, {0}},
                  3900, 5000, 4000, 8650, 0, 0, 0, 0},
};
#define BB_LVL_MEAN 26000            /* Q15: the event level the table amps are calibrated at */
#define BB_LVL_VAR   8000            /* per-event level variation, about -2.5..+2 dB (was 16000: peaks too jarring) */
/* Peaks normalized by ear (Branden, "a bit too jarring"): beep, blurp, readout, chirr, tickity and tackity all peak
 * about +8 dB over the mean hum (50 ms windows). Amps below were scaled from the clip levels to get there. */
static const int32_t BB_CALM_MS[BB_N] = {420000, 420000, 540000, 480000, 600000};
static const int32_t BB_BUSY_MS[BB_N] = {150000, 150000, 200000, 180000, 240000};

static int bb_solo_on(int k)
{
#ifdef AP_HOST_SOLO
    return SOLO_ON(1u << (SOLO_BB0 + k));
#else
    (void)k; return 1;
#endif
}

static void bb_setup_noise(int v, int32_t cents, uint32_t reso, int pink, uint16_t pan, uint32_t decay_ms, int tick)
{
    vparams_t p = {0};
    p.algo = ALGO_NOISE; p.noise = pink ? NOISE_PINK : NOISE_WHITE; p.fmode = FMODE_BP;
    p.cutoff = svf_coef_hz(pitch_hz(cents)); p.reso = reso;
    p.attack = env_attack_ms(tick ? 0 : 1); p.decay = env_decay_ms(decay_ms);
    p.sustain = tick ? 0 : (decay_ms < 1000 ? 9000 : 32768);
    p.release = env_release_ms(6);
    p.amp = 0; p.pan = pan; p.send_rev = 9000; p.send_echo = 2000;
    p.slew = slew_code(1);
    voice_setup(v, &p);
}
static void bb_setup_tone(int v, uint32_t h2, uint16_t pan, uint32_t tick_ms)
{
    vparams_t p = {0};
    p.algo = ALGO_SUB; p.wave = h2;
    p.pinc0 = pitch_inc(8000); p.pinc1 = pitch_inc(9200);
    p.fmode = FMODE_BYPASS; p.reso = 32767;
    p.attack = env_attack_ms(tick_ms ? 1 : 2); p.decay = env_decay_ms(tick_ms ? tick_ms : 1000); p.sustain = tick_ms ? 0 : 32768;
    p.release = env_release_ms(8);
    p.amp = 0; p.pan = pan; p.send_rev = 9000; p.send_echo = 2500;
    p.slew = slew_code(1);
    voice_setup(v, &p);
}

static void bb_stop(comp_t *c)
{
    for (int i = 0; i < 4; i++) off(c, O.bb_v[i]);
    O.bb_k = -1;
    O.bb_off = 0;
}

static void bb_begin(comp_t *c, int k)
{
    const burble_t *b = &BURBLE[k];
    for (int i = 0; i < 4; i++) if (role(c, &O.bb_v[i]) < 0) { bb_stop(c); return; }
    uint16_t pan = c_pan_rand(c, 3000);
    if (b->n_lo) bb_setup_noise(O.bb_v[0], b->n_lo, b->n_reso, b->n_pink, pan, b->gate, b->tick);   /* pulses decay over the gate */
    for (int i = 0; i < 2; i++) if (b->t[i].prob) bb_setup_tone(O.bb_v[1 + i], b->t[i].h2, pan, b->tick ? b->gate : 0);
    O.bb_k = (int8_t)k;
    O.bb_t = 0;
    O.bb_pace = (int16_t)prng_range(&c->r_rhythm, VAR_PACE_LO, VAR_PACE_HI);
    O.bb_end = b->lead + ((b->len + prng_range(&c->r_rhythm, -(int32_t)b->len_jit, b->len_jit)) *
                          prng_range(&c->r_rhythm, VAR_LEN_LO, VAR_LEN_HI) >> 8);
    O.bb_next = 0;
    O.bb_sw = 1;
    if (b->b_lo) {                                        /* bed: pink noise band, gliding over the body */
        vparams_t p = {0};
        p.algo = ALGO_NOISE; p.noise = NOISE_PINK; p.fmode = FMODE_BP;
        p.cutoff = svf_coef_hz(pitch_hz(b->b_lo)); p.reso = b->b_reso;
        p.attack = env_attack_ms((uint32_t)b->lead + 60); p.decay = env_decay_ms(1000); p.sustain = 32768;
        p.release = env_release_ms((uint32_t)b->fade + 40);
        p.amp = (uint32_t)mul_q15(b->b_amp, O.bb_amp); p.pan = pan; p.send_rev = 9000;
        voice_setup(O.bb_v[3], &p);
        trigger(c, O.bb_v[3], 3000, SEC(5));
        hal_vwrite((unsigned)O.bb_v[3], VR_CUT_SLEW, slew_code(b->b_sweep == BB_SWEEP_TICK ? b->per / 3 : b->b_sweep ? b->b_sweep / 4 : (uint32_t)O.bb_end / 2));
        hal_vwrite((unsigned)O.bb_v[3], VR_CUTOFF, svf_coef_hz(pitch_hz(b->b_hi)));
    }
    if (b->high) hi_start(c);
}

/* level of the pulse at time t: lead-in, body, fade-out */
static int32_t bb_shape(const burble_t *b, int32_t t, int32_t end)
{
    if (t < b->lead) return b->lead_q15;
    if (b->fade && t > end - b->fade) return (int32_t)(((int64_t)(end - t) << 15) / b->fade);
    return 32767;
}

static void bb_pulse(comp_t *c)
{
    const burble_t *b = &BURBLE[O.bb_k];
    O.bb_next = (b->per + prng_range(&c->r_rhythm, -(int32_t)b->per_jit, b->per_jit)) * O.bb_pace >> 8;
    if (b->skip && prng_range(&c->r_rhythm, 0, 255) < b->skip) return;      /* a gap */
    if (b->b_sweep == BB_SWEEP_TICK && owned(c, O.bb_v[3])) {               /* the swing turns round on this tick */
        O.bb_sw ^= 1;
        hal_vwrite((unsigned)O.bb_v[3], VR_CUTOFF, svf_coef_hz(pitch_hz(O.bb_sw ? b->b_hi : b->b_lo)));
    }
    int32_t sh = mul_q15(bb_shape(b, O.bb_t, O.bb_end), O.bb_amp);
    int32_t w = prng_range(&c->r_timbre, -32768, 32767);
    sh = clampi(mod_q15(sh, w, b->lvl_jit), 0, 32767);
    if (b->n_lo && owned(c, O.bb_v[0])) {
        unsigned v = (unsigned)O.bb_v[0];
        hal_vwrite(v, VR_CUTOFF, svf_coef_hz(pitch_hz(prng_range(&c->r_harm, b->n_lo, b->n_hi))));
        hal_vwrite(v, VR_AMP, (uint32_t)mul_q15(b->n_amp, sh));
        trigger(c, O.bb_v[0], 3000, SEC(2));             /* trace pitch only: a noise band is not a note */
    }
    for (int i = 0; i < 2; i++) {
        const bb_tone_t *t = &b->t[i];
        int v = O.bb_v[1 + i];
        if (!t->prob || !owned(c, v)) continue;
        if (prng_range(&c->r_harm, 0, 255) >= t->prob) continue;
        int32_t pc = t->c[prng_range(&c->r_harm, 0, t->n - 1)] + prng_range(&c->r_harm, -t->spread, t->spread);
        hal_vwrite((unsigned)v, VR_PINC0, pitch_inc(pc));
        hal_vwrite((unsigned)v, VR_PINC1, pitch_inc(pc + 1200));
        hal_vwrite((unsigned)v, VR_AMP, (uint32_t)mul_q15(t->amp, sh));
        trigger(c, v, pc, SEC(2));
    }
    O.bb_off = (b->gate + prng_range(&c->r_rhythm, -(int32_t)b->gate_jit, b->gate_jit)) * O.bb_pace >> 8;
    if (O.bb_off < 2) O.bb_off = 2;
}

static void bb_tick(comp_t *c)
{
    for (int k = 0; k < BB_N; k++) if (O.bb_wait[k] > 0) O.bb_wait[k]--;
    if (O.bb_off > 0 && --O.bb_off == 0) for (int i = 0; i < 3; i++) off(c, O.bb_v[i]);
    if (O.bb_k < 0) {                                     /* idle: start the first burble whose wait is over */
        for (int k = 0; k < BB_N; k++) {
            if (O.bb_wait[k] > 0) continue;
            if (!(BB_USE & (1u << k))) { O.bb_wait[k] = 0x7FFFFFFF; continue; }
            if (!bb_solo_on(k)) { O.bb_wait[k] = 0x7FFFFFFF; continue; }
            if (BURBLE[k].high && O.hi_block > 0) { O.bb_wait[k] = O.hi_block + SOLO_PACE(prng_range(&c->r_rhythm, 1000, 30000)); continue; }
            O.bb_wait[k] = wait_ms(c, BB_CALM_MS[k], BB_BUSY_MS[k]);
            {   /* table amps are the clip's level at BB_LVL_MEAN; each event varies about -6..+2 dB around it */
                int32_t w = prng_range(&c->r_timbre, -32768, 32767);
                O.bb_amp = clampi(mod_q15(BB_LVL_MEAN, w, BB_LVL_VAR), 0, 32767);
            }
            bb_begin(c, k);
            break;
        }
        return;
    }
    O.bb_t++;
    {   /* a swinging bed: the band swings up and down, b_sweep ms per swing (a scrape) */
        const burble_t *b = &BURBLE[O.bb_k];
        int32_t half = b->b_sweep > BB_SWEEP_TICK ? b->b_sweep / 2 : 0;
        if (half && O.bb_t % half == 0 && owned(c, O.bb_v[3]))
            hal_vwrite((unsigned)O.bb_v[3], VR_CUTOFF, svf_coef_hz(pitch_hz((O.bb_t / half) & 1 ? b->b_lo : b->b_hi)));
    }
    if (O.bb_t >= O.bb_end) {                             /* body over: let the last pulse and the bed ring out */
        if (O.bb_off <= 0) bb_stop(c);
        return;
    }
    if (--O.bb_next <= 0) bb_pulse(c);
}

/* beep (clip 32.0-32.8 s; replaces the old steady 750 Hz tone): a noise burst, a tone rising 707 -> 797 Hz
 * with its 3rd harmonic, a second burst, then a shorter tone rising 711 -> 770 Hz. A script by time (ms). */
#ifndef BEEP_DIR
#define BEEP_DIR       1             /* 1: the tones rise, as in the clip; -1: they fall */
#endif
#define BEEP_TONE_AMP  6840
#define BEEP_H3        2600          /* 3rd harmonic re the fundamental (-22 dB) */
#define BEEP_N1_AMP    1140
#define BEEP_N2_AMP    8550
#define BEEP_CALM_MS 360000
#define BEEP_BUSY_MS 120000
static void beep_tone(comp_t *c, int32_t cents, uint32_t glide_ms)
{
    unsigned v = (unsigned)O.beep_v[0];
    hal_vwrite(v, VR_GLIDE, slew_code(glide_ms));
    hal_vwrite(v, VR_PINC0, pitch_inc(cents));
    hal_vwrite(v, VR_PINC1, pitch_inc(cents + 1902));
    (void)c;
}
static void beep_noise(comp_t *c, int i, uint32_t hz, uint32_t reso, int32_t amp)
{
    unsigned v = (unsigned)O.beep_v[1 + i];
    hal_vwrite(v, VR_CUTOFF, svf_coef_hz(hz));
    hal_vwrite(v, VR_RESO, reso);
    hal_vwrite(v, VR_AMP, (uint32_t)mul_q15(amp, O.beep_amp));
    trigger(c, O.beep_v[1 + i], 3000, SEC(2));
}
/* the script: step times (ms at pace 1.0). Each event: pitch shifted by up to +/-2 semitones, the rises scaled
 * 0.6-1.4x, pace 0.7-1.5x, and the second half (burst + rising tone) played 1-3 times. */
static const uint16_t BEEP_T[] = {0, 55, 70, 150, 230, 315, 395, 430, 460, 540, 700};
#define BEEP_REPEAT_STEP 5           /* repeats jump back to step 5 (the second burst) */
static void beep_step(comp_t *c, int k)
{
    int32_t p = O.beep_p, rise = O.beep_rise;
    switch (k) {
    case 0:  beep_noise(c, 0, 1000, 14000, BEEP_N1_AMP / 2); beep_noise(c, 1, 5500, 9000, BEEP_N1_AMP / 8); break;
    case 1:  beep_tone(c, 7718 + p, 0); trigger(c, O.beep_v[0], 7718 + p, SEC(2)); break;          /* 707 Hz */
    case 2:  off(c, O.beep_v[1]); off(c, O.beep_v[2]); break;
    case 3:  beep_tone(c, 7718 + p + BEEP_DIR * (113 * rise >> 8), 50); break;                     /* -> 753 */
    case 4:  beep_tone(c, 7718 + p + BEEP_DIR * (205 * rise >> 8), 50); break;                     /* -> 796 */
    case 5:  off(c, O.beep_v[0]);
             beep_noise(c, 0, 450, 20000, BEEP_N2_AMP); beep_noise(c, 1, 2250, 9000, BEEP_N2_AMP / 3); break;
    case 6:  off(c, O.beep_v[1]); off(c, O.beep_v[2]); break;
    case 7:  beep_tone(c, 7728 + p, 0); trigger(c, O.beep_v[0], 7728 + p, SEC(2)); break;          /* 711 Hz */
    case 8:  beep_tone(c, 7728 + p + BEEP_DIR * (143 * rise >> 8), 50); break;                     /* -> 770 */
    case 9:  off(c, O.beep_v[0]); break;
    default: break;
    }
}
static void beep_tick(comp_t *c)
{
    if (O.beep_t < 0) {
        if (!SOLO_ON(SOLO_BEEP) || --O.beep_next > 0) return;
        O.beep_next = wait_ms(c, BEEP_CALM_MS, BEEP_BUSY_MS);
        for (int i = 0; i < 3; i++) if (role(c, &O.beep_v[i]) < 0) return;
        int32_t w = prng_range(&c->r_timbre, -32768, 32767);
        O.beep_amp = clampi(mod_q15(BB_LVL_MEAN, w, BB_LVL_VAR), 0, 32767);
        O.beep_p = (int16_t)prng_range(&c->r_harm, -200, 200);
        O.beep_rise = (int16_t)prng_range(&c->r_harm, 154, 358);              /* rise 0.6x .. 1.4x (Q8) */
        O.beep_pace = (int16_t)prng_range(&c->r_rhythm, VAR_PACE_LO, VAR_PACE_HI);
        O.beep_rep = (int8_t)prng_range(&c->r_rhythm, 0, 2);
        uint16_t pan = c_pan_rand(c, 3000);
        vparams_t p = {0};
        p.algo = ALGO_SUB; p.wave = BEEP_H3;
        p.pinc0 = pitch_inc(7718 + O.beep_p); p.pinc1 = pitch_inc(7718 + O.beep_p + 1902);
        p.fmode = FMODE_BYPASS; p.reso = 32767;
        p.attack = env_attack_ms(35); p.decay = env_decay_ms(1000); p.sustain = 32768;
        p.release = env_release_ms(40);
        p.amp = (uint32_t)mul_q15(BEEP_TONE_AMP, O.beep_amp); p.pan = pan; p.send_rev = 9000; p.send_echo = 2500;
        voice_setup(O.beep_v[0], &p);
        for (int i = 0; i < 2; i++) {
            bb_setup_noise(O.beep_v[1 + i], 8400, 16000, 1, pan, 1000, 0);
            hal_vwrite((unsigned)O.beep_v[1 + i], VR_ATTACK, env_attack_ms(8));
            hal_vwrite((unsigned)O.beep_v[1 + i], VR_RELEASE, env_release_ms(40));
        }
        O.beep_t = 0;                                     /* script clock, Q8 ms */
        O.beep_k = 0;
    }
    int32_t ms = O.beep_t >> 8;
    while (O.beep_k < (int8_t)(sizeof BEEP_T / sizeof BEEP_T[0]) && ms >= BEEP_T[O.beep_k]) {
        int k = O.beep_k++;
        beep_step(c, k);
        if (k == 9 && O.beep_rep > 0) {                   /* repeat the second half */
            O.beep_rep--;
            O.beep_k = BEEP_REPEAT_STEP;
            O.beep_t = (int32_t)BEEP_T[BEEP_REPEAT_STEP] << 8;
            ms = BEEP_T[BEEP_REPEAT_STEP];
            break;
        }
        if (k == 10) { O.beep_t = -1; return; }
    }
    O.beep_t += (256 * 256) / O.beep_pace;               /* pace 1.5x slower -> the clock runs at 1/1.5 */
}

/* ------------------------------------------------------------ single tones */


#define TONE_USE 0x17u                 /* tones in use: 430 492 700 910. 750 is now the beep, 1950 part of ticktack */
static int tone_allowed(comp_t *c, int k)
{
    if (!(TONE_USE & (1u << k))) return 0;
    if (k == TONE_HIGH && O.hi_block > 0) return 0;       /* the 1.95 kHz tone is a high sound */
#ifdef AP_HOST_SOLO
    if (g_mother_solo && !(g_mother_solo & (1u << (SOLO_TONE0 + k)))) return 0;
#endif
    return 1;
}

static void tone_tick(comp_t *c)
{
    if (O.tone_off > 0 && --O.tone_off == 0) off(c, O.tone_v);
    if (--O.tone_next > 0) return;
    O.tone_next = wait_ms(c, TONE_CALM_MS, TONE_BUSY_MS);
    int k = (int)prng_range(&c->r_harm, 0, TONE_N - 1);
    for (int tries = 0; tries < TONE_N && !tone_allowed(c, k); tries++) k = (k + 1) % TONE_N;
    if (!tone_allowed(c, k) || role(c, &O.tone_v) < 0) return;
    int32_t cents = TONE_C[k] + prng_range(&c->r_harm, -26, 26);        /* +/-1.5% */
    int32_t amp = event_amp(c, TONE_LV[k]);
    vparams_t p = {0};
    p.algo = ALGO_SUB; p.wave = (uint32_t)TONE_H2[k];
    p.pinc0 = pitch_inc(cents); p.pinc1 = pitch_inc(cents + 1200);
    p.fmode = FMODE_BYPASS; p.reso = 32767;
    p.attack = env_attack_ms(6); p.decay = env_decay_ms(1000); p.sustain = 32768;
    p.release = env_release_ms(30);
    p.amp = (uint32_t)amp; p.pan = c_pan_rand(c, 3000);
    p.send_rev = 9000; p.send_echo = 2500;
    voice_setup(O.tone_v, &p);
    trigger(c, O.tone_v, cents, SEC(3));
    int32_t gate = TONE_GATE[k];
    O.tone_off = gate / 2 + prng_range(&c->r_rhythm, 0, gate * 3 / 2);          /* 0.5x .. 2x */
    if (k == TONE_HIGH) hi_start(c);
}

/* ------------------------------------------------------- vent hiss / clunk */

#if MOTHER_VENT_HISS
#define HISS_VOICES 3                /* three summed noise voices: one cannot reach the clip's level over the hum */
static void vent_tick(comp_t *c)
{
    if (O.vent_off > 0 && --O.vent_off == 0)
        for (int i = 0; i < HISS_VOICES; i++) off(c, O.vent_v[i]);
    if (!SOLO_ON(SOLO_HISS) || --O.vent_next > 0) return;
    O.vent_next = wait_ms(c, HISS_CALM_MS, HISS_BUSY_MS);
    int32_t w = prng_range(&c->r_timbre, -32768, 32767);
    uint16_t pan = c_pan_rand(c, 2000);
    for (int i = 0; i < HISS_VOICES; i++) {
        if (role(c, &O.vent_v[i]) < 0) continue;
        vparams_t p = {0};
        p.algo = ALGO_NOISE; p.noise = NOISE_PINK; p.fmode = FMODE_LP;
        p.cutoff = svf_coef_hz(HISS_LP_HZ); p.reso = 6550;       /* shape fitted to the clip's octave bands, then pulled down for the HF limit */
        p.attack = env_attack_ms(HISS_ATTACK_MS);
        p.decay = env_decay_ms(1000); p.sustain = 32768;
        p.release = env_release_ms(HISS_RELEASE_MS);
        p.amp = (uint32_t)clampi(mod_q15(HISS_AMP, w, 8000), 0, 32767);
        p.pan = pan; p.send_rev = 9000;
        voice_setup(O.vent_v[i], &p);
        int32_t th = 2000 + prng_range(&c->r_timbre, 0, 400);   /* trace pitch only */
        trigger(c, O.vent_v[i], th, SEC(5));
    }
    int32_t len = HISS_LEN_MS;
    O.vent_off = len - len / 4 + prng_range(&c->r_rhythm, 0, len / 2);    /* +/-25% */
}
#endif


/* clunk: a heavy low thump. The clip's is modal (a metal structure ringing), so it is rebuilt from sine pairs
 * whose levels set each octave band (62 / 100+128 / 190+250 / 420 / 800 / 1700 Hz), plus a noise knock at 2.5-5 kHz. */
#if MOTHER_OLD_SOUNDS
#define CLUNK_VOICES 6
#define CLUNK_AIR_AMP 200
static const int32_t CLUNK_C0[CLUNK_VOICES]  = {4335, 4762, 5921, 9240, 10388, 11562};
static const int32_t CLUNK_C1[CLUNK_VOICES]  = {3507, 5446, 6819, 7935, 10847, 11562};
static const int32_t CLUNK_W[CLUNK_VOICES]   = {7685, 28255, 17643, 17599, 32768, 0};      /* osc1 level re osc0 */
static const int32_t CLUNK_AMP[CLUNK_VOICES] = {16750, 16750, 14450, 3160, 4900, 2020};   /* HUM_REF_MEAN * 5.86 (+15.4 dB re the hum) * band share */

static void clunk_tick(comp_t *c)
{
    if (O.clunk_off > 0 && --O.clunk_off == 0)
        for (int i = 0; i <= CLUNK_VOICES; i++) off(c, O.clunk_v[i]);
    if (!SOLO_ON(SOLO_CLUNK) || --O.clunk_next > 0) return;
    O.clunk_next = wait_ms(c, CLUNK_CALM_MS, CLUNK_BUSY_MS);
    uint16_t pan = c_pan_rand(c, 2500);
    int32_t w = prng_range(&c->r_timbre, -32768, 32767);           /* one level draw: the spectral shape is fixed */
    for (int i = 0; i < CLUNK_VOICES; i++) {
        if (role(c, &O.clunk_v[i]) < 0) continue;
        vparams_t q = {0};
        q.algo = ALGO_SUB; q.fmode = FMODE_BYPASS; q.reso = 32767;
        q.pinc0 = pitch_inc(CLUNK_C0[i]); q.pinc1 = pitch_inc(CLUNK_C1[i]);
        q.wave = (uint32_t)CLUNK_W[i];
        q.attack = env_attack_ms(CLUNK_ATTACK_MS); q.decay = env_decay_ms(1000); q.sustain = 32768;
        q.release = env_release_ms(CLUNK_RELEASE_MS);
        q.amp = (uint32_t)mod_q15(CLUNK_AMP[i], w, 16000);
        q.pan = pan; q.send_rev = 9000;
        voice_setup(O.clunk_v[i], &q);
        int32_t tp = 3300 + prng_range(&c->r_timbre, 0, 400);   /* trace pitch only: a clunk is not a "high" sound;
                                                                  it varies so the analyzer never sees a repeated pattern */
        trigger(c, O.clunk_v[i], tp, SEC(5));
    }
    if (role(c, &O.clunk_v[CLUNK_VOICES]) >= 0) {                   /* faint air above 10 kHz, as in the clip */
        vparams_t q = {0};
        q.algo = ALGO_NOISE; q.noise = NOISE_WHITE; q.fmode = FMODE_HP;
        q.cutoff = svf_coef_hz(11000); q.reso = 20000;
        q.attack = env_attack_ms(CLUNK_ATTACK_MS); q.decay = env_decay_ms(1000); q.sustain = 32768;
        q.release = env_release_ms(CLUNK_RELEASE_MS);
        q.amp = (uint32_t)mod_q15(CLUNK_AIR_AMP, w, 16000);
        q.pan = pan; q.send_rev = 9000;
        voice_setup(O.clunk_v[CLUNK_VOICES], &q);
        int32_t tq = 3300 + prng_range(&c->r_timbre, 0, 400);
        trigger(c, O.clunk_v[CLUNK_VOICES], tq, SEC(5));
    }
    int32_t len = CLUNK_LEN_MS;
    O.clunk_off = len - len / 5 + prng_range(&c->r_rhythm, 0, len * 2 / 5);     /* +/-20% */
}
#endif

/* ------------------------------------------------------------------- hum */

/* one steady partial set; re-articulated now and then (crossfade) so no voice runs for hours */
static void hum_start(comp_t *c)
{
    if (SOLO_ON(SOLO_HUM))
    for (int i = 0; i < MOTHER_HUM_VOICES; i++) {
        if (role(c, &O.hum_v[i]) < 0) continue;
        vparams_t p = {0};
        p.algo = ALGO_SUB;
        p.pinc0 = pitch_inc(HUM_C0[i]);
        p.pinc1 = pitch_inc(HUM_C1[i]);
        p.wave = (uint32_t)HUM_W[i];
        p.vib_rate = (uint32_t)prng_range(&c->r_timbre, 600, 1400) * 89478u / 1000u;     /* ~1 Hz wobble */
        p.vib_depth = 60;
        p.fmode = FMODE_BYPASS; p.reso = 32767;
        p.attack = env_attack_ms(6000); p.decay = env_decay_ms(1000); p.sustain = 32768;
        p.release = env_release_ms(6000);
        p.amp = (uint32_t)mul_q15(HUM_AMP[i], O.hum_g);       /* re-articulate at the current level */
        p.pan = (uint32_t)(16384 + (i & 1 ? 7000 : -7000));
        p.send_rev = 5000;
        p.slew = slew_code(5000);
        voice_setup(O.hum_v[i], &p);
        trigger(c, O.hum_v[i], HUM_C0[i], MIN(40));
    }
    if (SOLO_ON(SOLO_ROOM) && role(c, &O.room_v) >= 0) {   /* room tone: faint, steady, never swells */
        vparams_t p = {0};
        p.algo = ALGO_NOISE; p.noise = NOISE_WHITE; p.fmode = FMODE_BP;
        p.cutoff = svf_coef_hz(350); p.reso = 8000;
        p.attack = env_attack_ms(6000); p.decay = env_decay_ms(1000); p.sustain = 32768;
        p.release = env_release_ms(6000);
        p.amp = 100; p.pan = 16384; p.send_rev = 5000;
        voice_setup(O.room_v, &p);
        trigger(c, O.room_v, 0, MIN(40));
    }
    if (BED_AMP_A + BED_AMP_B > 0 && SOLO_ON(SOLO_BED)) { /* mid-register bed: the 0.3-5 kHz air of a busy room */
        static const int32_t HZ[2] = {BED_HZ_A, BED_HZ_B};
        static const int32_t AMP[2] = {BED_AMP_A, BED_AMP_B};
        for (int i = 0; i < 2; i++) {
            if (role(c, &O.bed_v[i]) < 0) continue;
            vparams_t p = {0};
            p.algo = ALGO_NOISE; p.noise = NOISE_PINK; p.fmode = FMODE_LP;
            p.cutoff = svf_coef_hz((uint32_t)HZ[i]); p.reso = BED_RESO;
            p.attack = env_attack_ms(6000); p.decay = env_decay_ms(1000); p.sustain = 32768;
            p.release = env_release_ms(6000);
            p.amp = (uint32_t)AMP[i]; p.pan = (uint32_t)(i ? 18800 : 14000); p.send_rev = 5000;
            voice_setup(O.bed_v[i], &p);
            trigger(c, O.bed_v[i], 0, MIN(40));
        }
    }
    if (BED_AIR_AMP > 0 && SOLO_ON(SOLO_BED) && role(c, &O.bed_v[2]) >= 0) {   /* the clip's 5-12 kHz air, in a narrow band so little spills above 16 kHz */
        vparams_t p = {0};
        p.algo = ALGO_NOISE; p.noise = NOISE_WHITE; p.fmode = FMODE_BP;
        p.cutoff = svf_coef_hz(BED_AIR_HZ); p.reso = BED_AIR_RESO;
        p.attack = env_attack_ms(6000); p.decay = env_decay_ms(1000); p.sustain = 32768;
        p.release = env_release_ms(6000);
        p.amp = BED_AIR_AMP; p.pan = 16384; p.send_rev = 5000;
        voice_setup(O.bed_v[2], &p);
        trigger(c, O.bed_v[2], 0, MIN(40));
    }
    O.hum_left = prng_range(&c->r_form, MIN(20), MIN(30));
    O.hum_next = 6000;
}

static void hum_tick(comp_t *c)
{
    if (--O.hum_left <= 0) { hum_start(c); return; }
    if (--O.hum_next > 0) return;
    /* slow builds and recessions over tens of seconds (~18 dB of range, as in the clip); louder when busy.
     * The partials move together: the spectral shape is fixed. */
    int32_t g = clampi(prng_range(&c->r_timbre, 4000, 30000) + mul_q15(O.activity - AQ(0.5), 12000), 3000, 32767);
    uint32_t slew = (uint32_t)prng_range(&c->r_rhythm, 8000, 20000);
    for (int i = 0; i < MOTHER_HUM_VOICES; i++) {
        if (!owned(c, O.hum_v[i])) continue;
        hal_vwrite((unsigned)O.hum_v[i], VR_SLEW, slew_code(slew));
        hal_vwrite((unsigned)O.hum_v[i], VR_AMP, (uint32_t)mul_q15(HUM_AMP[i], g));
    }
    O.hum_g = g;
    O.hum_next = (int32_t)slew + prng_range(&c->r_rhythm, 0, 5000);
}

/* --------------------------------------------------------- motion tracker */
/* NOT IN THE CLIP: kept by decision as a very rare event (~1-4 h apart). Not tuned to the clip. */

static void ping(comp_t *c)
{
    if (!owned(c, O.ping_v)) {
        if (role(c, &O.ping_v) < 0) return;
        vparams_t p = {0};
        p.algo = ALGO_FM;
        p.fm_index = 120; p.fm_sus = 0; p.mod_decay = env_decay_ms(220);
        p.attack = env_attack_ms(0); p.decay = env_decay_ms(220); p.sustain = 0;
        p.release = env_release_ms(150);
        p.fmode = FMODE_LP; p.cutoff = svf_coef_hz(6500); p.reso = 26000;
        p.amp = 3000; p.pan = 16384; p.send_rev = 9000; p.send_echo = 15000;
        voice_setup(O.ping_v, &p);
    }
    unsigned v = (unsigned)O.ping_v;
    int32_t cents = 8670 + mul_q15(32767 - O.distance, 400);         /* closer -> slightly higher */
    uint32_t inc = pitch_inc(cents);
    hal_vwrite(v, VR_PINC0, inc);
    hal_vwrite(v, VR_PINC1, inc);
    hal_vwrite(v, VR_PENV, inc * 3 / 100);                           /* starts 3% high, falls */
    trigger(c, O.ping_v, cents, SEC(2));
    O.ping_off = 25;
}

static void tracker_tick(comp_t *c)
{
    if (O.ping_off > 0 && --O.ping_off == 0) off(c, O.ping_v);
    if (!O.alert) return;
    if (O.close_ms > 0) {                                /* contact: rapid, urgent beeping */
        if (--O.ping_next <= 0) { ping(c); O.ping_next = prng_range(&c->r_rhythm, 105, 125); }
        if (--O.close_ms == 0) O.alert = 0;
        return;
    }
    O.distance -= O.approach;
    if (O.distance <= 2500) {
        O.distance = 2500;
        O.close_ms = prng_range(&c->r_rhythm, 2500, 4500);
        return;
    }
    if (--O.ping_next <= 0) {
        ping(c);
        O.ping_next = 120 + (int32_t)(((int64_t)O.distance * 2000) >> 15);   /* 2.1 s far -> 0.12 s near */
    }
}

static void maybe_alert(comp_t *c)
{
    if (O.alert || !SOLO_ON(SOLO_TRACK)) return;
    /* very rare: mean ~4.5 h between alerts, ~1.1 h when the shared tension is high */
    int32_t t = (c->wx.out[W_TENSION] + 32768) >> 1;
    uint32_t p = (uint32_t)clampi(1 + t / 10923, 1, 4);               /* per 250 ms, /65536 */
    if (!prng_chance(&c->r_form, p)) return;
    O.alert = 1;
    O.distance = 32767;
    int32_t dur = prng_range(&c->r_rhythm, 25000, 60000);
    O.approach = 32767 / dur + 1;
    O.ping_next = 1;
    O.close_ms = 0;
    hal_trace(TR_MARK, 2, (uint32_t)dur + 9000, 0);       /* intentional build-up */
}

/* -------------------------------------------------------------------- mode */

static void mother_start(comp_t *c)
{
    O.act_walk = 0;
    O.activity = AQ(0.45);
    for (int i = 0; i < 2; i++) { O.flow_v[i] = -1; O.chirr_v[i] = -1; }
    for (int i = 0; i < 7; i++) O.clunk_v[i] = -1;
    O.gurgle_v = O.ping_v = -1;
    O.tone_v = O.room_v = -1;
    for (int i = 0; i < 3; i++) O.vent_v[i] = -1;
    O.chirr_left = 0; O.chirr_off = O.tone_off = O.vent_off = O.clunk_off = 0;
    O.hi_block = 0;
    O.chirr_next = SOLO_PACE(prng_range(&c->r_rhythm, 30000, 90000));
    O.tone_next = SOLO_PACE(prng_range(&c->r_rhythm, 20000, 60000));
    O.vent_next = SOLO_PACE(prng_range(&c->r_rhythm, 60000, 180000));
    O.clunk_next = SOLO_PACE(prng_range(&c->r_rhythm, 90000, 240000));
    for (int i = 0; i < MOTHER_HUM_VOICES; i++) O.hum_v[i] = -1;
    for (int i = 0; i < 3; i++) O.ro_v[i] = -1;
    O.bed_v[0] = O.bed_v[1] = O.bed_v[2] = -1;
    O.ro_left = 0; O.ro_off = 0;
    O.ro_next = SOLO_PACE(prng_range(&c->r_rhythm, 40000, 150000));
    for (int i = 0; i < 4; i++) O.bb_v[i] = -1;
    for (int i = 0; i < 3; i++) O.beep_v[i] = -1;
    O.bb_k = -1; O.bb_off = 0;
    for (int k = 0; k < BB_N; k++) O.bb_wait[k] = SOLO_PACE(prng_range(&c->r_rhythm, 30000, 240000));
    O.beep_t = -1;
    O.beep_next = SOLO_PACE(prng_range(&c->r_rhythm, 30000, 150000));
    O.hum_g = 16384;
    hum_start(c);
#if MOTHER_PIPE_FLOW
    O.gurgle_left = 0;
    O.gurgle_next = prng_range(&c->r_rhythm, 5000, 20000);
    if (SOLO_ON(SOLO_FLOW)) { flow_start(c, 0); flow_start(c, 1); }
#endif
    O.relay_left = O.drive_phase = 0;
    O.alert = 0;
    O.ping_off = 0;
}

static void mother_tick(comp_t *c)
{
    if (c->now % 250 == 9) {
        O.act_walk = clampi(O.act_walk + prng_range(&c->r_form, -700, 700) - O.act_walk / 48, -16000, 16000);
        O.activity = clampi(14000 + mul_q15(c->wx.out[W_DENSITY], 6000) + mul_q15(c->wx.out[W_TENSION], 4000) +
                            O.act_walk + (c->density - 3) * 2500, 0, 32767);
        maybe_alert(c);
    }
    if (O.hi_block > 0) O.hi_block--;
    hum_tick(c);
#if MOTHER_PIPE_FLOW
    if (SOLO_ON(SOLO_FLOW)) {
        if (O.gurgle_step > 0 && --O.gurgle_step == 0) off(c, O.gurgle_v);
        flow_tick(c, 0);
        flow_tick(c, 1);
        gurgle_tick(c);
    }
#endif
    O.relay_left = O.chirr_left > 0;                      /* status screen: "RELAY BANK" shows a chirr */
    chirr_tick(c);
#if MOTHER_OLD_SOUNDS
    readout_tick(c);
    clunk_tick(c);
#endif
    bb_tick(c);
    beep_tick(c);
    tone_tick(c);
#if MOTHER_VENT_HISS
    vent_tick(c);
#endif
    tracker_tick(c);
}

static void mother_event(comp_t *c, const ev_t *e) { (void)c; (void)e; }   /* no harmony to follow */

static void mother_fx(const comp_t *c, fxset_t *f)
{
    (void)c;
    /* a darker, slightly larger metal room */
    f->t60_ms = 2500; f->rev_wet = 9000; f->rev_damp = 20000; f->predelay = 720;
    f->echo_fb = 9000; f->echo_wet = 7000; f->echo_damp = 22000; f->echo_to_rev = 5000;
    f->echo_len_l = 11040; f->echo_len_r = 14880;           /* 230 / 310 ms: hollow sonar */
    f->trim = TRIM;
    f->dry = 32768;
#ifdef AP_HOST_SOLO
    if (g_mother_solo) { f->rev_wet = 0; f->echo_wet = 0; f->echo_to_rev = 0; }   /* solo renders are dry */
#endif
}

const mode_ops_t MODE_MOTHER_OPS = {"MOTHER", mother_start, mother_tick, mother_event, mother_fx};
