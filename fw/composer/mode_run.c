/*
 * mode_run.c - RUN: a dark, driving pulse. A filtered 16th-note pulse bass on a
 * minor root with flat-2 and tritone colour, a tight sine kick, metallic FM ticks
 * and noise hats, a low saw pad, sparse plucks into a dotted-8th echo.
 * Arranged in sections:
 *   warm-up -> sprint -> (stride: half-time | breathe: no drums) -> sprint ...
 * Key and tempo change in a breathe section. An original piece: the style brief
 * (minor, low and heavy, ~124-138 BPM with half-time stretches) is all it shares
 * with any reference.
 */
#include "cint.h"

#define R (c->m.r)
#define R_BUDGET   22
#define TRIM       22600             /* loudness calibration to -20 LUFS (tools/calibrate_trims.py) */

enum { I_KICK = 1, I_CLAP, I_HAT, I_TICK, I_BASS, I_PAD, I_PLUCK };

static const int32_t BASS_HZ[5] = {260, 420, 640, 900, 1250};   /* pulse bass LP at full sweep */
static const int32_t PAD_HZ[5]  = {420, 620, 900, 1250, 1700};
static const int32_t HAT_HZ[5]  = {5000, 5800, 6600, 7400, 8200};
static const int32_t KS_BRT[5]  = {6000, 9000, 13000, 18000, 24000};

/* 16-step bass figures, semitones above the phrase root, -1 = rest */
static const int8_t FIG[5][16] = {
    {0, -1, 0, 12,  0, -1, 0, 3,   0, -1, 0, 12,  0, 7, 6, -1},
    {0, 0, 12, 0,   0, 0, 10, 0,   0, 0, 12, 0,   0, 3, 0, 1},
    {0, -1, -1, 0,  -1, -1, 0, -1, 0, -1, -1, 0,  -1, 3, -1, 6},
    {0, 12, 0, 0,   7, 0, 0, 12,   0, 0, 3, 0,    6, 0, 1, 0},
    {0, -1, 0, 0,   -1, 0, 0, -1,  0, -1, 0, 0,   -1, 12, 10, 7},
};
/* 4-bar phrase roots, semitones above the key root */
static const int8_t PHR[5][4] = {
    {0, 0, 1, 0}, {0, 8, 0, 6}, {0, 3, 8, 1}, {0, 0, 10, 8}, {0, 6, 0, 1},
};
static const uint16_t KICKS[4] = {
    0x1111,                                          /* four to the floor */
    (1u << 0) | (1u << 3) | (1u << 8) | (1u << 10),
    (1u << 0) | (1u << 4) | (1u << 8) | (1u << 11) | (1u << 14),
    (1u << 0) | (1u << 6) | (1u << 8) | (1u << 12),
};
static const int8_t PLUCK_IV[6] = {12, 13, 18, 19, 15, 24};   /* root, b2, tritone, 5th, b3, octave */

/* ---------------------------------------------------------------- scheduling */

static uint64_t step_tick(comp_t *c, uint64_t bar_us, int step, int jitter_ms)
{
    uint64_t pos = bar_us + (uint64_t)step * (240000000ull / R.bpm / 16);
    int64_t t = (int64_t)(R.t0 + pos / 1000) + jitter_ms;
    return t < (int64_t)c->now ? c->now : (uint64_t)t;
}

static void hit(comp_t *c, uint64_t bar_us, int step, int inst, int pitch, int vel, uint32_t dur)
{
    int j = (inst == I_PAD || inst == I_PLUCK) ? prng_range(&c->r_rhythm, -8, 8)
                                               : prng_range(&c->r_rhythm, -2, 2);   /* machine-tight */
    sched_push(&c->sched, step_tick(c, bar_us, step, j), EV_R_HIT, inst == I_PAD ? 110 : 90, c->gen,
               ((uint32_t)inst << 24) | ((uint32_t)(pitch & 0xFF) << 8) | (uint32_t)clampi(vel, 1, 255), dur);
}

/* ------------------------------------------------------------------ bar logic */

static void next_section(comp_t *c)
{
    uint8_t prev = R.section;
    if (prev == R_SPRINT && (R.pending_key || prng_chance(&c->r_form, 22938))) {
        if (R.pending_key || prng_chance(&c->r_form, 32768)) {
            R.section = R_BREATHE;
            if (R.pending_key) {
                R.pending_key = 0;
                R.root = (uint8_t)key_centre_pc(c->key);
                R.bpm = (uint32_t)clampi((int32_t)R.bpm + prng_range(&c->r_form, -4, 4), 124, 138);
            }
        } else {
            R.section = R_STRIDE;
        }
        R.sec_left = 8;
    } else {
        R.section = R_SPRINT;
        R.sec_left = (uint8_t)(prng_chance(&c->r_form, 32768) ? 16 : 32);
        R.kick_pat = (uint8_t)prng_below(&c->r_form, 4);
        R.fig = (uint8_t)prng_below(&c->r_form, 5);
        if (prev != R_WARMUP && prng_chance(&c->r_form, 39321)) R.phrase = (uint8_t)prng_below(&c->r_harm, 5);
    }
    R.sec_bar = 0;
}

static int phrase_root(comp_t *c) { return 33 + ((R.root + 3) % 12) + PHR[R.phrase][(R.sec_bar / 4) & 3]; }

static void drums(comp_t *c, uint64_t bus, int32_t dq8)
{
    int fill = R.sec_left == 1;
    uint16_t kp = R.section == R_STRIDE ? (uint16_t)((1u << 0) | (1u << 10)) : KICKS[R.kick_pat];
    if (fill) kp &= 0x0FFF;
    R.kicks = kp;
    for (int s = 0; s < 16; s++)
        if (kp >> s & 1) hit(c, bus, s, I_KICK, 0, s == 0 ? 240 : prng_range(&c->r_timbre, 200, 230), 160);

    if (R.section == R_STRIDE) {
        hit(c, bus, 8, I_CLAP, 0, prng_range(&c->r_timbre, 200, 230), 160);
    } else if (dq8 >= 512 || (R.bar & 1)) {
        hit(c, bus, 4, I_CLAP, 0, prng_range(&c->r_timbre, 150, 190), 120);
        hit(c, bus, 12, I_CLAP, 0, prng_range(&c->r_timbre, 160, 200), 120);
    }
    if (fill) for (int s = 12; s < 16; s++) hit(c, bus, s, I_CLAP, 0, 110 + (s - 12) * 25, 80);

    uint32_t p16 = (uint32_t)clampi((dq8 - 384) * 50, 0, 45000);
    for (int s = 0; s < 16; s++) {
        int off = (s & 3) == 2;
        if (R.section == R_STRIDE && !off) continue;
        if (off) hit(c, bus, s, I_HAT, 0, prng_range(&c->r_timbre, 140, 175), 60);
        else if ((s & 1) && prng_chance(&c->r_rhythm, p16))
            hit(c, bus, s, I_HAT, 0, prng_range(&c->r_timbre, 50, 85), 30);
    }
    /* metal ticks: a short off-grid figure, more of them at high density */
    uint32_t pt = (uint32_t)clampi(9000 + (dq8 - 256) * 24, 6000, 34000);
    for (int s = 3; s < 16; s += 4)
        if (prng_chance(&c->r_rhythm, pt)) hit(c, bus, s + (prng_chance(&c->r_rhythm, 21845) ? 2 : 0),
                                               I_TICK, 0, prng_range(&c->r_timbre, 90, 150), 50);
}

static void bass_line(comp_t *c, uint64_t bus, int root, int sparse)
{
    const int8_t *f = FIG[R.fig];
    uint32_t step_ms = 15000u / R.bpm;
    if (sparse) {                                         /* pedal: two long notes */
        hit(c, bus, 0, I_BASS, root, 190, step_ms * 7);
        hit(c, bus, 8, I_BASS, root + (prng_chance(&c->r_harm, 16384) ? 1 : 0), 160, step_ms * 7);
        return;
    }
    for (int s = 0; s < 16; s++) {
        int o = f[s];
        if (prng_chance(&c->r_harm, 3277)) {              /* 5%: a passing variation */
            static const int8_t sub[6] = {0, 12, 3, 7, 6, -1};
            o = sub[prng_below(&c->r_harm, 6)];
        }
        if (o < 0) continue;
        int vel = (s & 3) == 0 ? 220 : (s & 1) ? prng_range(&c->r_timbre, 120, 160) : prng_range(&c->r_timbre, 160, 195);
        hit(c, bus, s, I_BASS, root + o, vel, step_ms * 3 / 4);
    }
}

static void pad(comp_t *c, uint64_t bus, int root, uint32_t bar_ms)
{
    if (R.sec_bar & 3) return;
    /* the pad's 3 notes are packed as (root, colour): colour 0 = minor triad, 1 = tritone dyad + b2 */
    int colour = R.section == R_BREATHE || prng_chance(&c->r_harm, 13107);
    hit(c, bus, 0, I_PAD, root + 24, 150 + colour, bar_ms * 4 - 200);
}

static void plucks(comp_t *c, uint64_t bus, int root, int32_t dq8)
{
    uint32_t p = (uint32_t)clampi(6000 + (dq8 - 256) * 18, 4000, 24000);
    if (R.section == R_BREATHE) p += 12000;
    if (!prng_chance(&c->r_form, p)) return;
    int n = prng_range(&c->r_rhythm, 1, 3);
    int s = 2 + 4 * (int)prng_below(&c->r_rhythm, 3);
    for (int k = 0; k < n && s < 16; k++, s += 3)
        hit(c, bus, s, I_PLUCK, root + 12 + PLUCK_IV[prng_below(&c->r_harm, 6)],
            prng_range(&c->r_timbre, 120, 190), 1600);
}

static void bar_event(comp_t *c)
{
    if (R.sec_left == 0) next_section(c);
    uint64_t bus = R.bar_us;
    uint64_t bar_len_us = 240000000ull / R.bpm;
    uint32_t bar_ms = (uint32_t)(bar_len_us / 1000);
    int32_t dq8 = c_density_q8(c);
    int root = phrase_root(c);
    R.bass_root = (uint8_t)root;

    switch (R.section) {
    case R_WARMUP:                                        /* sweep opens over 8 bars */
        R.sweep = clampi(6000 + R.sec_bar * 3300, 0, 32767);
        bass_line(c, bus, root, 0);
        if (R.sec_bar >= 4) {
            R.kicks = 0x1111;
            for (int s = 0; s < 16; s += 4) hit(c, bus, s, I_KICK, 0, 200, 160);
        } else {
            R.kicks = 0;
        }
        break;
    case R_SPRINT:
        R.sweep = clampi(R.sweep + prng_range(&c->r_timbre, -2600, 2600), 14000, 32767);
        bass_line(c, bus, root, 0);
        drums(c, bus, dq8);
        plucks(c, bus, root, dq8);
        break;
    case R_STRIDE:
        R.sweep = clampi(R.sweep - 1200, 16000, 32767);
        bass_line(c, bus, root, 0);
        drums(c, bus, dq8);
        break;
    default:                                              /* breathe: no drums */
        R.sweep = clampi(R.sweep - 3000, 6000, 32767);
        R.kicks = 0;
        bass_line(c, bus, root, 1);
        plucks(c, bus, root, dq8);
        break;
    }
    pad(c, bus, root, bar_ms);

    R.bar_us += bar_len_us;
    R.bar++;
    R.sec_bar++;
    R.sec_left--;
    sched_push(&c->sched, R.t0 + R.bar_us / 1000, EV_R_BAR, 120, c->gen, 0, 0);
}

/* ---------------------------------------------------------------- instruments */

static int vel_amp(int vel, int32_t full) { return (int)(((int64_t)full * vel) / 255); }

static void play_pad(comp_t *c, int root, int colour, uint32_t dur)
{
    static const int8_t IV[2][3] = {{0, 3, 7}, {0, 6, 13}};
    int32_t hz = c_lerp_q8(PAD_HZ, c_bright_q8(c));
    for (int i = 0; i < 3; i++) {
        int v = role_alloc(&R.pad_v[i], c->gen, 0, AP_KS_FIRST - 1, R_BUDGET);
        if (v < 0) continue;
        int p = root + IV[colour][i];
        vparams_t q = {0};
        q.algo = ALGO_PAD;
        q.pinc0 = pitch_inc(p * 100 - 6);
        q.pinc1 = pitch_inc(p * 100 + 7);
        q.wave = 4000;                                    /* mostly saw */
        q.attack = env_attack_ms(1800);
        q.decay = env_decay_ms(4000);
        q.sustain = 24000;
        q.release = env_release_ms(2500);
        q.cutoff = svf_coef_hz((uint32_t)hz);
        q.reso = 20000;
        q.fmode = FMODE_LP;
        q.fenv = 3000;
        q.amp = (uint32_t)(i == 0 ? 3600 : 2800);
        q.pan = (uint32_t)(16384 + (i - 1) * 6000);
        q.send_rev = 14000;
        voice_setup(v, &q);
        voice_on(v, c->gen, p * 100, SEC(30), c->now);
        c_schedule_off(c, v, dur);
    }
}

static void play_hit(comp_t *c, uint32_t a, uint32_t dur)
{
    int inst = (int)(a >> 24), pitch = (int)((a >> 8) & 0xFF), vel = (int)(a & 0xFF);
    if (inst == I_PAD) { play_pad(c, pitch, vel & 1, dur); return; }

    unsigned lo = 0, hi = AP_KS_FIRST - 1, budget = R_BUDGET;
    if (inst == I_PLUCK) { lo = AP_KS_FIRST; hi = AP_NUM_VOICES - 1; budget = AP_KS_SLOTS; }
    int v = voice_alloc(c->gen, lo, hi, budget);
    if (v < 0) return;
    int32_t bq8 = c_bright_q8(c);
    vparams_t q = {0};
    q.pan = 16384;
    q.reso = 32767;
    q.fmode = FMODE_BYPASS;
    q.attack = env_attack_ms(1);
    q.sustain = 0;
    int32_t trace_pitch = 0;
    switch (inst) {
    case I_KICK:
        q.algo = ALGO_SUB;
        q.pinc0 = pitch_inc(3100);                       /* ~49 Hz body */
        q.penv = pitch_inc(5400) - pitch_inc(3100);      /* drops from ~180 Hz */
        q.mod_decay = env_decay_ms(45);
        q.decay = env_decay_ms(300);
        q.release = env_release_ms(60);
        q.amp = (uint32_t)vel_amp(vel, 27000);
        q.send_rev = 600;
        break;
    case I_CLAP:
        q.algo = ALGO_NOISE; q.noise = NOISE_PINK; q.fmode = FMODE_LP;   /* LP, not BP: a BP skirt leaks above 16 kHz */
        q.cutoff = svf_coef_hz(2600); q.reso = 13000;
        q.decay = env_decay_ms(170);
        q.release = env_release_ms(110);
        q.amp = (uint32_t)vel_amp(vel, 12000);
        q.pan = 17500;
        q.send_rev = 9000;
        break;
    case I_HAT:
        q.algo = ALGO_NOISE; q.noise = NOISE_PINK; q.fmode = FMODE_LP;   /* resonant LP: no air above 16 kHz */
        q.cutoff = svf_coef_hz((uint32_t)c_lerp_q8(HAT_HZ, bq8)); q.reso = 9000;
        q.decay = env_decay_ms(dur > 40 ? 70 : 35);
        q.release = env_release_ms(30);
        q.amp = (uint32_t)vel_amp(vel, 4200);
        q.pan = 21000;
        q.send_rev = 1500;
        break;
    case I_TICK:                                          /* inharmonic FM: a metal tick */
        q.algo = ALGO_FM;
        q.pinc0 = pitch_inc(8300);                        /* ~1.4 kHz */
        q.pinc1 = inc_mul_ratio(q.pinc0, 1414, 1000);
        q.fm_index = 2200;
        q.mod_decay = env_decay_ms(40);
        q.fmode = FMODE_BP; q.cutoff = svf_coef_hz(2200); q.reso = 16000;
        q.decay = env_decay_ms(90);
        q.release = env_release_ms(60);
        q.amp = (uint32_t)vel_amp(vel, 5200);
        q.pan = c_pan_rand(c, 11000);
        q.send_rev = 5000;
        q.send_echo = 9000;
        break;
    case I_BASS: {
        int32_t full = c_lerp_q8(BASS_HZ, bq8);
        q.algo = ALGO_PAD;                                /* two saws: buzzy, and no DC (a pulse has some) */
        q.pinc0 = pitch_inc(pitch * 100 - 4);
        q.pinc1 = pitch_inc(pitch * 100 + 5);
        q.wave = 0;
        q.attack = env_attack_ms(2);
        q.decay = env_decay_ms(dur > 400 ? 1800 : 160);
        q.sustain = dur > 400 ? 16000 : 6000;
        q.release = env_release_ms(70);
        q.fmode = FMODE_LP;
        q.cutoff = svf_coef_hz((uint32_t)(80 + mul_q15(full, R.sweep)));
        q.reso = 15000;
        q.fenv = (uint32_t)(4000 + (vel - 120) * 60);     /* accents open the filter */
        q.amp = (uint32_t)vel_amp(vel, 13500);
        q.send_rev = 800;
        trace_pitch = pitch * 100;
        break;
    }
    case I_PLUCK:
        q.algo = ALGO_KS;
        q.ks_len = (uint32_t)(((1ull << 48) / pitch_inc(pitch * 100)) - 32768);
        q.ks_damp = (uint32_t)prng_range(&c->r_timbre, 32600, 32700);
        q.ks_bright = (uint32_t)c_lerp_q8(KS_BRT, bq8);
        q.attack = env_attack_ms(1);
        q.sustain = 32768;
        q.decay = env_decay_ms(900);
        q.release = env_release_ms(1200);
        q.fmode = FMODE_LP; q.cutoff = svf_coef_hz(3200); q.reso = 24000;
        q.amp = (uint32_t)vel_amp(vel, 6500);
        q.pan = c_pan_rand(c, 12000);
        q.send_rev = 9000;
        q.send_echo = 20000;
        trace_pitch = pitch * 100;
        R.pluck_p = (uint8_t)pitch;
        hal_visual_event(VIS_NOTE((uint32_t)pitch, q.pan));
        break;
    default: return;
    }
    voice_setup(v, &q);
    voice_on(v, c->gen, trace_pitch, SEC(15), c->now);
    c_schedule_off(c, v, dur);
}

/* --------------------------------------------------------------------- mode */

static void run_start(comp_t *c)
{
    R.root = (uint8_t)key_centre_pc(c->key);
    R.bpm = (uint32_t)prng_range(&c->r_form, 126, 136);
    R.t0 = c->now + 300;
    R.bar_us = 0;
    R.bar = 0;
    R.section = R_WARMUP;
    R.sec_left = 8;
    R.sec_bar = 0;
    R.kick_pat = 0;
    R.kicks = 0;
    R.fig = (uint8_t)prng_below(&c->r_form, 5);
    R.phrase = (uint8_t)prng_below(&c->r_harm, 5);
    R.pending_key = 0;
    R.sweep = 6000;
    R.pluck_p = 0;
    R.bass_root = 0;
    for (int i = 0; i < 3; i++) R.pad_v[i] = -1;
    sched_push(&c->sched, R.t0, EV_R_BAR, 120, c->gen, 0, 0);
}

static void run_tick(comp_t *c) { (void)c; }

static void run_event(comp_t *c, const ev_t *e)
{
    switch (e->type) {
    case EV_R_BAR: bar_event(c); break;
    case EV_R_HIT: play_hit(c, e->a, e->b); break;
    case EV_KEY:   R.pending_key = 1; break;              /* applied in the next breathe section */
    default: break;
    }
}

static void run_fx(const comp_t *c, fxset_t *f)
{
    f->t60_ms = 2200; f->rev_wet = 7000; f->rev_damp = 26000; f->predelay = 720;
    f->echo_fb = 13000; f->echo_wet = 9000; f->echo_damp = 20000; f->echo_to_rev = 5000;
    /* Dotted 8th (left) and quarter (right) at 130 BPM, fixed: the FX set must not depend on
     * live state (the title screen and a playing mode get the same FX), and at 124-138 BPM the
     * echo sits a few percent off the grid, which smears it slightly rather than flamming. */
    (void)c;
    f->echo_len_l = 16614;          /* 3 x 48000 * 15 / 130 */
    f->echo_len_r = 22152;          /* 4 x 48000 * 15 / 130 */
    f->trim = TRIM;
    f->dry = 32768;
}

const mode_ops_t MODE_RUN_OPS = {"RUN", run_start, run_tick, run_event, run_fx};
