/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Alex Wang */
/* Cardbox's sound engines, in the audio ISR: eight analog-style drum voices (one per drum, retriggered), one synth
 * voice per synth lane (mono with glide; POLY comes with the shared voice pool, SPEC.md milestone 4), the metronome
 * click and the mixer. Floats on the chip's FPU: every function here that touches a float carries FM1_FPU, and so does
 * every helper it calls (platform.h: an unmarked float helper would run as soft float).
 *
 * Costs (rough, per sample): a sounding drum voice ~25 flops, a synth voice ~45 (two naive oscillators, a
 * zero-delay-feedback state variable filter, two envelopes); idle voices cost nothing. Parameters are read from snd
 * (bytes the main loop writes; a torn read is impossible) once per block, the envelopes run per sample.
 *
 * Silence is exact: a voice whose envelope falls below SILENT stops and clears its filter, and nothing is added for
 * it, so a released note ends in zeros (tests/app_test.c checks it). */

#define SILENT 1.0e-4f
#define MIX_GAIN 11000.0f        /* full scale of one voice in Q15 (~ -9.5 dB: eight drums and four synths can meet) */

/* The MASTER pot's output level, Q12 (0 silent .. 4096 full): the main loop writes it (dbx_ui.c master_poll), the
 * render takes it once a block and ramps the gain from the last block's value to it across the block's 32 frames,
 * so turning the pot never steps the level (no zipper noise). A word: no torn reads. */
static volatile uint32_t dsp_master_q12 = 4096u;
static float dsp_master_g = -1.0f;       /* the gain the last block ended on (ISR only); < 0: none yet, the first
                                          * block starts at the pot's level (no fade from full at boot) */

static FM1_FPU inline float ex2(float x)       /* 2^x, ~1e-4 relative: exponent bits + a quartic on the fraction */
{
    union { float f; uint32_t u; } v;
    int32_t i;
    float f;
    if (x < -30.0f)
        return 0.0f;
    if (x > 30.0f)
        x = 30.0f;
    i = (int32_t)x;
    if ((float)i > x)
        i--;
    f = x - (float)i;
    v.f = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * 0.0096181f)));
    v.u += (uint32_t)i << 23;
    return v.f;
}

static FM1_FPU inline float note_hz(float note) { return 440.0f * ex2((note - 69.0f) * (1.0f / 12.0f)); }

static FM1_FPU inline float psine(float p)     /* sine of a phase 0..1 (two parabolas, ~0.06 % THD-ish) */
{
    return p < 0.5f ? 16.0f * p * (0.5f - p) : -16.0f * (p - 0.5f) * (1.0f - p);
}

static FM1_FPU inline float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }

static FM1_FPU inline float softclip(float x)  /* cubic, flat beyond +-1.5 */
{
    x = clampf(x, -1.5f, 1.5f);
    return x - x * x * x * (4.0f / 27.0f);
}

/* seconds of a time parameter 0..127: 1 ms .. ~8 s, exponential */
static FM1_FPU inline float ptime(uint32_t p) { return 0.001f * ex2((float)p * (13.0f / 127.0f)); }
/* the per-sample factor that takes a level to 1 % (-40 dB) in t seconds */
static FM1_FPU inline float decay_k(float t) { return ex2(-6.644f / (t * (float)FS)); }

static uint32_t dsp_rng = 0x9E3779B9u;
static FM1_FPU inline float noise(void)
{
    dsp_rng ^= dsp_rng << 13;
    dsp_rng ^= dsp_rng >> 17;
    dsp_rng ^= dsp_rng << 5;
    return (float)(int32_t)dsp_rng * (1.0f / 2147483648.0f);
}

/* ---------------------------------------------------------------- drums --- */
/* one voice model for all eight: a sine with a falling pitch, plus filtered noise, through an exponential decay.
 * The drum's character is its row here; TUNE, DECAY, TONE, SNAP, DRIVE shape it. */
typedef struct {
    float hz, sweep, pdecay, adecay, noise, nlp;   /* base pitch, pitch sweep (x base), its decay s, amp decay s,
                                                    * noise mix, noise colour (0 dark .. 1 bright) */
    uint8_t hp, bursts;                            /* noise high-passed (hats); clap bursts */
    float lvl;                                     /* the kit's balance at LEVEL 100 (below) */
} drum_model_t;
/* The balance: at the same LEVEL the clap (full-band noise, struck three times) sounded far louder than the kick,
 * whose energy is at 50 Hz where ears and small speakers hear least (measured: ~-11 dB RMS each over their first
 * 150 ms, the kick's almost all below 120 Hz). The clap is taken down 7 dB to sit with the snare, the kick up 3 dB
 * (after its soft clip: no extra distortion in the voice). */
static const drum_model_t DRUM_MODEL[NDRUM] = {
    {50.0f, 3.0f, 0.030f, 0.40f, 0.02f, 0.30f, 0, 0, 1.41f},     /* kick (+3 dB) */
    {185.0f, 1.0f, 0.020f, 0.18f, 0.65f, 0.70f, 0, 0, 1.00f},    /* snare */
    {1100.0f, 0.0f, 0.010f, 0.20f, 1.00f, 0.60f, 0, 3, 0.45f},   /* clap (-7 dB) */
    {0.0f, 0.0f, 0.010f, 0.05f, 1.00f, 0.90f, 1, 0, 1.00f},      /* closed hat */
    {0.0f, 0.0f, 0.010f, 0.40f, 1.00f, 0.90f, 1, 0, 1.00f},      /* open hat */
    {105.0f, 0.7f, 0.050f, 0.32f, 0.05f, 0.40f, 0, 0, 1.00f},    /* low tom */
    {170.0f, 0.7f, 0.040f, 0.26f, 0.05f, 0.40f, 0, 0, 1.00f},    /* high tom */
    {820.0f, 0.3f, 0.004f, 0.03f, 0.15f, 0.80f, 0, 0, 1.00f},    /* rim */
};

typedef struct {
    float ph, hz, sweep, pk, penv;   /* sine phase, base Hz, sweep depth, pitch env factor, pitch env */
    float amp, ak, nmix, nk, nlp;    /* amp env, its factor, noise mix, noise filter coefficient, its state */
    float gain, drive, l, r;         /* velocity x level, drive, pan gains */
    float ph2, t2, t2inc;            /* the second tone: its phase, level, increment */
    uint32_t bt, bursts;             /* samples to the next clap burst; clap bursts left */
    uint8_t on, hp;
} drum_voice_t;
static drum_voice_t dv[NDRUM];

static FM1_FPU __attribute__((noinline)) void drum_trig(uint32_t d, uint32_t vel)
{
    const drum_model_t *m = &DRUM_MODEL[d];
    const uint8_t *p = snd.drum[d];
    drum_voice_t *v = &dv[d];
    float vs = (float)p[DP_VELO] * (1.0f / 127.0f), vg = 1.0f - vs + vs * (float)vel * (1.0f / 127.0f);
    float pan = (float)p[DP_PAN] * (1.0f / 127.0f), tone = (float)p[DP_TONE] * (1.0f / 127.0f);
    v->hz = m->hz * ex2(((float)p[DP_TUNE] - 64.0f) * (1.0f / 64.0f));       /* +-1 octave */
    {                                            /* SWEEP: the model's sweep x1/4 .. x4, and more above the middle */
        float sw = ((float)p[DP_SWEEP] - 64.0f) * (1.0f / 32.0f);
        v->sweep = m->sweep * ex2(sw) + (sw > 0.0f ? sw : 0.0f);
    }
    v->pk = decay_k(m->pdecay * ex2(((float)p[DP_STIME] - 64.0f) * (1.0f / 32.0f)));   /* SWP TIME x1/4 .. x4 */
    v->penv = 1.0f;
    v->ph = 0.0f;
    v->ak = decay_k(m->adecay * ex2(((float)p[DP_DECAY] - 64.0f) * (1.0f / 32.0f)));   /* x1/4 .. x4 */
    v->amp = 1.0f;
    v->nmix = clampf(m->noise + ((float)p[DP_SNAP] - 40.0f) * (1.0f / 160.0f), 0.0f, 1.0f);
    v->nk = clampf((m->nlp * 0.5f + tone * 0.5f) * ex2(((float)p[DP_NCOL] - 64.0f) * (1.0f / 40.0f)), 0.02f, 0.98f);
    v->t2 = (float)p[DP_T2LVL] * (0.8f / 127.0f);   /* TONE 2: a second sine, a fifth up (T2 PITCH: x1/4 .. x4) */
    v->t2inc = (m->hz > 0.0f ? v->hz : 400.0f * ex2(((float)p[DP_TUNE] - 64.0f) * (1.0f / 64.0f))) * 1.5f *
               ex2(((float)p[DP_T2PITCH] - 64.0f) * (1.0f / 32.0f)) * (1.0f / (float)FS);
    v->ph2 = 0.0f;
    v->hp = m->hp;
    v->gain = vg * (float)p[DP_LEVEL] * (1.0f / 100.0f) * m->lvl;
    v->drive = 1.0f + (float)p[DP_DRIVE] * (4.0f / 127.0f);
    v->l = clampf(2.0f - 2.0f * pan, 0.0f, 1.0f);
    v->r = clampf(2.0f * pan, 0.0f, 1.0f);
    v->bt = 441u;
    v->bursts = m->bursts;
    v->on = 1;
    if (p[DP_CHOKE]) {                           /* a choke group: the others in it fade out in ~4 ms */
        uint32_t e;
        for (e = 0; e < NDRUM; e++)
            if (e != d && dv[e].on && snd.drum[e][DP_CHOKE] == p[DP_CHOKE]) {
                dv[e].ak = decay_k(0.004f);
                dv[e].bursts = 0;
            }
    }
}

/* ---------------------------------------------------------------- synths --- */
/* Eight voices: each synth lane has its own (sv[lane]: MONO plays only it, with its note stack, glide and legato) and
 * four more are shared (sv[4..7]). A POLY lane plays each note on a voice of its own, its own voice first, then a
 * free shared one, up to four at once; a fifth note takes the lane's oldest, and with nothing free the oldest
 * releasing (then sounding) voice of those it may use. Each voice plays its lane's sound (snd.syn[v->lane]).
 * Per voice: an engine before the filter (ANALOG: two oscillators, a sub, sync, ring; FM: a carrier and a
 * modulator with feedback, its index swept by the filter envelope; PLUCK: a Karplus-Strong string in the pool;
 * SUPERSAW: seven detuned saws and a sub; ORGAN: four drawbars, a percussion click, vibrato), then the state variable
 * filter (2-pole low, high, band, or 4-pole low, with drive in front), the amp envelope. Modulation once a block: the
 * LFOs, the mod envelope (attack, decay), glide. */
#define NSTACK 8u
#define PK_N 2048u               /* a pluck's string: up to 2048 samples (down to ~22 Hz) */
#define NVOICE 8u                /* the synth voices: one of each lane's own, four shared */
#define NPOLY 4u                 /* a POLY lane's voices at most */
static float pk_buf[NVOICE][PK_N] __attribute__((section(".pool")));
static const float RATIO_VAL[NRATIO] = {0.5f, 1.0f, 1.5f, 2.0f, 2.5f, 3.0f, 3.5f, 4.0f,
                                        5.0f, 6.0f, 7.0f, 8.0f, 9.0f, 10.0f, 12.0f, 14.0f};
static const float SAW_DET[7] = {-1.0f, -0.68f, -0.34f, 0.0f, 0.34f, 0.68f, 1.0f};
typedef struct {
    float ph1, ph2, ph3, hz, hz_to;  /* oscillator phases (ph3: the sub), pitch now and gliding to */
    float sph[7];                    /* the supersaw's phases */
    float env, fenv, menv;           /* amp, filter and mod envelopes 0..1 */
    float ic1, ic2, ic3, ic4;        /* the filter's integrators (3, 4: the 4-pole's second stage) */
    float lfo_ph, lfo, sh, lfo2_ph, lfo2, sh2, vib_ph;
    float fbm, perc, plast;          /* FM feedback, the organ's percussion, the string's last sample */
    float vel;
    uint32_t pw;                     /* the string's write index */
    uint8_t ast, fst, mst;           /* envelope stage: 0 idle, 1 attack, 2 decay/sustain, 3 release */
    uint8_t note, n;                 /* the sounding note; notes held (the stack) */
    uint8_t stack[NSTACK];           /* held notes, the newest last: mono plays the top one */
    uint8_t stack_vel[NSTACK];
    uint8_t lane;                    /* the synth lane it plays for (0..3; sv[0..3] always their own lane's) */
    uint32_t age;                    /* when it was given its note (POLY: the oldest goes first) */
} syn_voice_t;
static syn_voice_t sv[NVOICE];
static uint32_t sv_age;

static FM1_FPU inline float frac1(float x)      /* x mod 1, into 0..1 */
{
    float f = x - (float)(int32_t)x;
    return f < 0.0f ? f + 1.0f : f;
}

/* a pluck: the string filled with a burst of noise, low-passed (BRIGHT) and combed (PICK: the picking point) */
static FM1_FPU __attribute__((noinline)) void pluck_excite(uint32_t s, const uint8_t *p, float hz)
{
    syn_voice_t *v = &sv[s];
    float *b = pk_buf[s], a = 0.08f + (float)p[SP_E2] * (0.92f / 127.0f), y = 0.0f, len = (float)FS / hz;
    float g = 1.0f + 2.0f * (1.0f - a);
    uint32_t n, i, d, at;
    if (len > (float)(PK_N - 4u))
        len = (float)(PK_N - 4u);
    n = (uint32_t)len + 2u;
    at = v->pw + PK_N - n;
    for (i = 0; i < n; i++) {
        y += (noise() - y) * a;
        b[(at + i) & (PK_N - 1u)] = y * g;
    }
    d = (uint32_t)(len * (float)p[SP_E3] * (0.5f / 127.0f));
    if (d)
        for (i = n - 1u; i >= d; i--)
            b[(at + i) & (PK_N - 1u)] -= b[(at + i - d) & (PK_N - 1u)];
    {   /* no DC: the string's loop keeps whatever average the burst had (its filter passes DC), and a low-passed burst
         * of one period can average a good part of its swing: an offset that eats headroom, thumps at the note's end
         * and, filtered down to the fundamental, can drown the tone (no zero crossings at all). Once a note, not a
         * sample: the divide is fine here */
        float m = 0.0f;
        for (i = 0; i < n; i++)
            m += b[(at + i) & (PK_N - 1u)];
        m *= 1.0f / (float)n;
        for (i = 0; i < n; i++)
            b[(at + i) & (PK_N - 1u)] -= m;
    }
    v->plast = 0.0f;
}

static FM1_FPU void syn_gate(uint32_t s, uint32_t note, uint32_t vel, int legato)
{
    syn_voice_t *v = &sv[s];
    const uint8_t *p = snd.syn[sv[s].lane];
    uint32_t j;
    v->hz_to = note_hz((float)note);
    if (!legato || !p[SP_GLIDE] || v->ast == 0u)
        v->hz = v->hz_to;
    v->note = (uint8_t)note;
    if (!legato || v->ast == 0u || v->ast == 3u) {
        v->ast = v->fst = v->mst = 1;
        v->perc = 1.0f;
        v->vel = (float)vel * (1.0f / 127.0f);
        if (v->env < SILENT) {                   /* from silence: the filter and oscillators from rest */
            v->ic1 = v->ic2 = v->ic3 = v->ic4 = 0.0f;
            v->ph1 = v->ph2 = v->ph3 = 0.0f;
            v->fbm = 0.0f;
            v->menv = 0.0f;
            for (j = 0; j < 7u; j++)
                v->sph[j] = 0.5f + 0.5f * noise();
        }
    }
    if (p[SP_ENGINE] == EN_PLUCK)                /* a string is plucked by every note, legato too */
        pluck_excite(s, p, v->hz_to);
}

static FM1_FPU void syn_gate(uint32_t s, uint32_t note, uint32_t vel, int legato);
static int may_use(uint32_t l, uint32_t s) { return s == l || s >= NSYN; }   /* a POLY lane's voices: its own, the shared */

static FM1_FPU __attribute__((noinline)) void poly_on(uint32_t l, uint32_t note, uint32_t vel)
{
    uint32_t s, n = 0, pick = NVOICE, idle = NVOICE, rel = NVOICE, any = NVOICE, mine = NVOICE;
    for (s = 0; s < NVOICE; s++) {
        const syn_voice_t *v = &sv[s];
        int live = v->ast == 1u || v->ast == 2u;
        if (!may_use(l, s))
            continue;
        if (v->ast && v->lane == l && v->note == note)
            pick = s;                            /* the same note again: that voice, retriggered */
        if (live && v->lane == l) {
            n++;
            if (mine == NVOICE || v->age < sv[mine].age)
                mine = s;
        }
        if (!v->ast && (idle == NVOICE || s == l))
            idle = s;                            /* free: the lane's own first */
        if (v->ast == 3u && (rel == NVOICE || v->age < sv[rel].age))
            rel = s;
        if (live && (any == NVOICE || v->age < sv[any].age))
            any = s;
    }
    if (pick == NVOICE)
        pick = n >= NPOLY ? mine : idle != NVOICE ? idle : rel != NVOICE ? rel : any;
    if (pick == NVOICE)
        return;
    sv[pick].lane = (uint8_t)l;
    sv[pick].n = 0;
    sv[pick].age = ++sv_age;
    syn_gate(pick, note, vel, 0);
}

static FM1_FPU __attribute__((noinline)) void poly_off(uint32_t l, uint32_t note)
{
    uint32_t s;
    for (s = 0; s < NVOICE; s++)
        if (may_use(l, s) && sv[s].lane == l && sv[s].note == note && !sv[s].n && (sv[s].ast == 1u || sv[s].ast == 2u))
            sv[s].ast = sv[s].fst = 3;
}

static FM1_FPU __attribute__((noinline)) void syn_note_on(uint32_t s, uint32_t note, uint32_t vel)
{
    syn_voice_t *v = &sv[s];
    uint32_t i, j;
    if (snd.syn[s][SP_MODE]) {                   /* POLY */
        poly_on(s, note, vel);
        return;
    }
    v->lane = (uint8_t)s;
    for (i = 0; i < v->n; i++)                   /* again: to the top */
        if (v->stack[i] == note) {
            for (j = i; j + 1u < v->n; j++) {
                v->stack[j] = v->stack[j + 1u];
                v->stack_vel[j] = v->stack_vel[j + 1u];
            }
            v->n--;
            break;
        }
    if (v->n == NSTACK) {                        /* full: the oldest goes */
        for (j = 0; j + 1u < NSTACK; j++) {
            v->stack[j] = v->stack[j + 1u];
            v->stack_vel[j] = v->stack_vel[j + 1u];
        }
        v->n--;
    }
    v->stack[v->n] = (uint8_t)note;
    v->stack_vel[v->n] = (uint8_t)vel;
    v->n++;
    syn_gate(s, note, vel, v->n > 1u);
}

static FM1_FPU __attribute__((noinline)) void syn_note_off(uint32_t s, uint32_t note)
{
    syn_voice_t *v = &sv[s];
    uint32_t i, j;
    poly_off(s, note);                           /* POLY's voices (and any left from before a switch to MONO) */
    if (snd.syn[s][SP_MODE])
        return;
    for (i = 0; i < v->n; i++)
        if (v->stack[i] == note) {
            for (j = i; j + 1u < v->n; j++) {
                v->stack[j] = v->stack[j + 1u];
                v->stack_vel[j] = v->stack_vel[j + 1u];
            }
            v->n--;
            break;
        }
    if (!v->n) {
        if (v->ast && v->ast != 3u)
            v->ast = v->fst = 3;                 /* release */
    } else if (v->stack[v->n - 1u] != v->note)   /* back to the note still held, legato */
        syn_gate(s, v->stack[v->n - 1u], v->stack_vel[v->n - 1u], 1);
}

static FM1_FPU void syn_release_all(uint32_t l)   /* every voice of lane l */
{
    uint32_t s;
    sv[l].n = 0;
    for (s = 0; s < NVOICE; s++)
        if (may_use(l, s) && sv[s].lane == l && sv[s].ast && sv[s].ast != 3u)
            sv[s].ast = sv[s].fst = 3;
}

/* one envelope sample: attack linear, decay and release exponential */
static FM1_FPU inline float env_step(float e, uint8_t *st, float a_inc, float d_k, float sus, float r_k)
{
    switch (*st) {
    case 1:
        e += a_inc;
        if (e >= 1.0f) {
            e = 1.0f;
            *st = 2;
        }
        return e;
    case 2:
        return sus + (e - sus) * d_k;
    case 3:
        e *= r_k;
        if (e < SILENT) {
            e = 0.0f;
            *st = 0;
        }
        return e;
    default:
        return 0.0f;
    }
}

static FM1_FPU inline float osc(uint32_t wave, float ph, float pw)
{
    switch (wave) {
    case 0: return 2.0f * ph - 1.0f;
    case 1: return ph < pw ? 1.0f : -1.0f;
    case 2: return ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
    default: return psine(ph);
    }
}

static FM1_FPU inline float lfo_shape(uint32_t shape, float ph, float sh)
{
    return shape == 0u ? (ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph) : shape == 1u ? (ph < 0.5f ? 1.0f : -1.0f)
                                                                                          : sh;
}

static FM1_FPU inline float pow32(float k)      /* k^32 (a block of the per-sample factor) without a pow */
{
    k *= k;
    k *= k;
    k *= k;
    k *= k;
    return k * k;
}

/* one synth lane's block into the float bus (l, r) */
static FM1_FPU __attribute__((noinline)) void syn_render(uint32_t s, uint32_t l, float *bl, float *br, uint32_t n,
                                                          float lg, float rg)   /* voice s, playing for lane l */
{
    syn_voice_t *v = &sv[s];
    const uint8_t *p = snd.syn[l];               /* (indexed by l, not v->lane: the compiler keeps p apart from v) */
    float a_inc, d_k, sus, r_k, fa_inc, fd_k, fsus, fr_k, semis, f1, f2, inc1, inc2, pw, cut, g, k, a1, a2, a3, mix,
        nz, amp, keyt, mamt, l2, tmb = 0.0f, cutmod = 0.0f, pwmod = 0.0f, lvlmod = 1.0f, drive = 1.0f, idrive = 1.0f;
    float e_a = 0.0f, e_b = 0.0f, e_c = 0.0f, e_d = 0.0f, incs[7], db[4];
    uint32_t i, j, eng = p[SP_ENGINE] % NENG, w1 = p[SP_WAVE1], w2 = p[SP_WAVE2], ft = p[SP_FTYPE] & 3u, hmax = 8u;
    if (!v->ast)
        return;
    a_inc = 1.0f / (ptime(p[SP_A]) * (float)FS);
    d_k = decay_k(ptime(p[SP_D]));
    sus = (float)p[SP_S] * (1.0f / 127.0f);
    r_k = decay_k(ptime(p[SP_R]));
    fa_inc = 1.0f / (ptime(p[SP_FA]) * (float)FS);
    fd_k = decay_k(ptime(p[SP_FD]));
    fsus = (float)p[SP_FS] * (1.0f / 127.0f);
    fr_k = decay_k(ptime(p[SP_FR]));
    /* the LFOs, once a block: 0.05 .. 20 Hz */
    v->lfo_ph += 0.05f * ex2((float)p[SP_LRATE] * (8.64f / 127.0f)) * (float)n * (1.0f / (float)FS);
    if (v->lfo_ph >= 1.0f) {
        v->lfo_ph -= 1.0f;
        v->sh = noise();
    }
    v->lfo = lfo_shape(p[SP_LSHAPE], v->lfo_ph, v->sh);
    v->lfo2_ph += 0.05f * ex2((float)p[SP_L2RATE] * (8.64f / 127.0f)) * (float)n * (1.0f / (float)FS);
    if (v->lfo2_ph >= 1.0f) {
        v->lfo2_ph -= 1.0f;
        v->sh2 = noise();
    }
    v->lfo2 = lfo_shape(p[SP_L2SHAPE], v->lfo2_ph, v->sh2);
    /* the mod envelope, once a block: a linear attack, an exponential decay to nothing */
    if (v->mst == 1u) {
        v->menv += (float)n / (ptime(p[SP_MA]) * (float)FS);
        if (v->menv >= 1.0f) {
            v->menv = 1.0f;
            v->mst = 2;
        }
    } else if (v->mst == 2u) {
        v->menv *= pow32(decay_k(ptime(p[SP_MD])));
        if (v->menv < SILENT) {
            v->menv = 0.0f;
            v->mst = 0;
        }
    }
    /* where the mod envelope and LFO 2 go */
    mamt = ((float)p[SP_MAMT] - 64.0f) * (1.0f / 64.0f) * v->menv;
    l2 = v->lfo2 * (float)p[SP_L2AMT] * (1.0f / 127.0f);
    semis = v->lfo * (float)p[SP_LPITCH] * (12.0f / 127.0f);
    switch (p[SP_MDEST]) {
    case 0: semis += mamt * 24.0f; break;
    case 1: cutmod += mamt * 6.0f; break;
    case 2: pwmod += mamt * 0.45f; break;
    default: tmb += mamt; break;
    }
    switch (p[SP_L2DEST]) {
    case 0: semis += l2 * 12.0f; break;
    case 1: cutmod += l2 * 3.0f; break;
    case 2: pwmod += l2 * 0.4f; break;
    case 3: lvlmod = 1.0f - (float)p[SP_L2AMT] * (1.0f / 127.0f) * (0.5f + 0.5f * v->lfo2); break;
    default: tmb += l2; break;
    }
    if (eng == EN_ORGAN && p[SP_E6]) {           /* the organ's vibrato: 6.5 Hz, up to a third of a semitone */
        v->vib_ph += 6.5f * (float)n * (1.0f / (float)FS);
        if (v->vib_ph >= 1.0f)
            v->vib_ph -= 1.0f;
        semis += psine(v->vib_ph) * (float)p[SP_E6] * (0.35f / 127.0f);
    }
    /* glide: a time constant from the parameter, per block */
    if (v->hz != v->hz_to) {
        float bk = p[SP_GLIDE] ? pow32(decay_k(ptime(p[SP_GLIDE]) * 0.5f)) : 0.0f;
        v->hz = v->hz_to + (v->hz - v->hz_to) * bk;
        if (v->hz - v->hz_to < 0.01f && v->hz_to - v->hz < 0.01f)
            v->hz = v->hz_to;
    }
    f1 = v->hz * ex2(semis * (1.0f / 12.0f));
    if (eng == EN_FM)
        f2 = f1 * RATIO_VAL[p[SP_E1] % NRATIO] * (1.0f + ((float)p[SP_E5] - 64.0f) * (0.03f / 64.0f));
    else
        f2 = f1 * ex2(((float)p[SP_COARSE] - 24.0f) * (1.0f / 12.0f) + ((float)p[SP_DETUNE] - 64.0f) * (1.0f / 1536.0f));
    inc1 = clampf(f1 * (1.0f / (float)FS), 0.0f, 0.45f);
    inc2 = clampf(f2 * (1.0f / (float)FS), 0.0f, 0.45f);
    pw = clampf(0.5f + ((float)p[SP_PW] - 64.0f) * (0.45f / 64.0f) + v->lfo * (float)p[SP_LPW] * (0.4f / 127.0f) + pwmod,
                0.05f, 0.95f);
    /* the cutoff, once a block: 20 Hz .. 16 kHz, plus the filter envelope (+-7 octaves), the LFOs and the mod envelope,
     * key tracking, velocity */
    keyt = ((float)v->note - 60.0f) * (1.0f / 12.0f) * (float)p[SP_KEYTRK] * (1.0f / 127.0f);
    cut = (float)p[SP_CUT] * (9.64f / 127.0f) + ((float)p[SP_FENV] - 64.0f) * (7.0f / 64.0f) * v->fenv +
          v->lfo * (float)p[SP_LCUT] * (3.0f / 127.0f) + keyt + cutmod + v->vel * (float)p[SP_VCUT] * (4.0f / 127.0f);
    cut = clampf(20.0f * ex2(cut), 20.0f, 16000.0f);
    g = cut * (3.14159265f / (float)FS);
    g = g * (15.0f - g * g) / (15.0f - 6.0f * g * g);          /* tan(), Pade, < 0.3 % up to 16 kHz */
    k = 2.0f - 1.96f * (float)p[SP_RES] * (1.0f / 127.0f);     /* damping: 2 (none) .. 0.04 (near self-osc.) */
    a1 = 1.0f / (1.0f + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
    mix = (float)p[SP_MIX] * (1.0f / 127.0f);
    nz = (float)p[SP_NOISE] * (1.0f / 127.0f);
    if (p[SP_FDRIVE]) {
        drive = 1.0f + (float)p[SP_FDRIVE] * (4.0f / 127.0f);
        idrive = 1.0f / (1.0f + (float)p[SP_FDRIVE] * (1.5f / 127.0f));
    }
    {
        float vs = (float)p[SP_VELO] * (1.0f / 127.0f);
        amp = (1.0f - vs + vs * v->vel) * (float)p[SP_LEVEL] * (1.0f / 100.0f) * 0.7f * lvlmod;
    }
    /* the engine's own, once a block */
    switch (eng) {
    case EN_ANALOG:
        mix = clampf(mix + tmb * 0.5f, 0.0f, 1.0f);
        e_a = (float)p[SP_E1] * (0.8f / 127.0f);                 /* sub level */
        e_b = inc1 * (p[SP_E2] ? 0.25f : 0.5f);                    /* its increment */
        e_c = inc1 > 0.0f ? inc2 / inc1 : 1.0f;                    /* osc 2 against osc 1 (sync) */
        e_d = (float)p[SP_E4] * (1.0f / 127.0f);                 /* ring */
        break;
    case EN_FM:
        e_a = clampf((float)p[SP_E2] * (6.0f / 127.0f) + ((float)p[SP_E3] - 64.0f) * (6.0f / 64.0f) * v->fenv +
                     tmb * 6.0f, 0.0f, 12.0f) * (1.0f / 6.2831853f);   /* the index, in cycles */
        e_b = (float)p[SP_E4] * (0.8f / 127.0f);                 /* feedback */
        break;
    case EN_PLUCK:
        e_a = clampf((float)FS / (f1 > 20.0f ? f1 : 20.0f) - 0.5f, 2.0f, (float)(PK_N - 4u));   /* the string's
                                                                * length (the loop's averaging adds half a sample) */
        {                                        /* DAMP: the ring to -40 dB in 0.05 .. 10 s at any pitch (the
                                                  * loop's gain is per trip round the string) */
            float t = 0.05f * ex2(clampf((float)p[SP_E1] + tmb * 40.0f, 0.0f, 127.0f) * (7.6f / 127.0f));
            e_b = ex2(-6.644f * e_a / (t * (float)FS));
        }
        e_c = 0.2f + (float)p[SP_E4] * (0.6f / 127.0f);          /* body */
        break;
    case EN_SUPER:
        e_a = clampf((float)p[SP_E1] * (0.6f / 127.0f) + tmb * 0.6f, 0.0f, 1.2f);   /* the spread, semitones */
        for (j = 0; j < 7u; j++)
            incs[j] = clampf(inc1 * ex2(SAW_DET[j] * e_a * (1.0f / 12.0f)), 0.0f, 0.45f);
        e_b = 0.25f + (float)p[SP_E2] * (0.75f / 127.0f);        /* the centre saw */
        e_c = (1.0f - (float)p[SP_E2] * (0.6f / 127.0f)) * 0.3f; /* the six around it */
        e_d = (float)p[SP_E3] * (0.6f / 127.0f);                 /* sub */
        break;
    default:                                     /* ORGAN: drawbars 16' 8' 4' 2' of a phase at half the pitch */
        for (j = 0; j < 4u; j++)
            db[j] = (float)p[SP_E1 + j] * (0.32f / 127.0f);
        db[2] = clampf(db[2] + tmb * 0.32f, 0.0f, 0.32f);
        e_a = (float)p[SP_E5] * (0.6f / 127.0f) * v->perc;       /* the percussion (the 3rd harmonic of 8') */
        while (hmax > 1u && inc1 * 0.5f * (float)hmax > 0.45f)
            hmax >>= 1;                          /* no harmonic past Nyquist */
        break;
    }
    for (i = 0; i < n; i++) {
        float x, v1, v2, v3, y, o;
        v->env = env_step(v->env, &v->ast, a_inc, d_k, sus, r_k);
        v->fenv = env_step(v->fenv, &v->fst, fa_inc, fd_k, fsus, fr_k);
        switch (eng) {
        case EN_ANALOG: {
            float o1, o2;
            v->ph1 += inc1;
            v->ph2 += inc2;
            if (v->ph1 >= 1.0f) {
                v->ph1 -= 1.0f;
                if (p[SP_E3])                    /* hard sync: osc 2 restarts with osc 1 */
                    v->ph2 = v->ph1 * e_c;
            }
            if (v->ph2 >= 1.0f)
                v->ph2 -= 1.0f;
            o1 = osc(w1, v->ph1, pw);
            o2 = osc(w2, v->ph2, pw);
            x = o1 * (1.0f - mix) + o2 * mix;
            if (e_d > 0.0f)
                x += (o1 * o2 - x) * e_d;
            if (e_a > 0.0f) {
                v->ph3 += e_b;
                if (v->ph3 >= 1.0f)
                    v->ph3 -= 1.0f;
                x += (v->ph3 < 0.5f ? e_a : -e_a);
            }
            break;
        }
        case EN_FM: {
            float mo;
            v->ph1 += inc1;
            if (v->ph1 >= 1.0f)
                v->ph1 -= 1.0f;
            v->ph2 += inc2;
            if (v->ph2 >= 1.0f)
                v->ph2 -= 1.0f;
            mo = psine(frac1(v->ph2 + v->fbm * e_b));
            v->fbm = mo;
            x = psine(frac1(v->ph1 + e_a * mo));
            break;
        }
        case EN_PLUCK: {
            float *b = pk_buf[s], pos = (float)(v->pw + PK_N) - e_a, fr, s0, s1;
            uint32_t ip = (uint32_t)pos;
            fr = pos - (float)ip;
            s0 = b[ip & (PK_N - 1u)];
            s1 = b[(ip + 1u) & (PK_N - 1u)];
            x = s0 + (s1 - s0) * fr;
            b[v->pw] = e_b * (e_c * x + (1.0f - e_c) * v->plast);
            v->plast = x;
            v->pw = (v->pw + 1u) & (PK_N - 1u);
            x *= 1.6f;
            break;
        }
        case EN_SUPER: {
            float side = 0.0f;
            for (j = 0; j < 7u; j++) {
                v->sph[j] += incs[j];
                if (v->sph[j] >= 1.0f)
                    v->sph[j] -= 1.0f;
                if (j != 3u)
                    side += 2.0f * v->sph[j] - 1.0f;
            }
            x = (2.0f * v->sph[3] - 1.0f) * e_b + side * e_c;
            if (e_d > 0.0f) {
                v->ph3 += inc1 * 0.5f;
                if (v->ph3 >= 1.0f)
                    v->ph3 -= 1.0f;
                x += (v->ph3 < 0.5f ? e_d : -e_d);
            }
            break;
        }
        default: {
            float ph;
            v->ph1 += inc1 * 0.5f;
            if (v->ph1 >= 1.0f)
                v->ph1 -= 1.0f;
            ph = v->ph1;
            x = db[0] * psine(ph) + db[1] * psine(frac1(ph * 2.0f));
            if (hmax >= 4u)
                x += db[2] * psine(frac1(ph * 4.0f));
            if (hmax >= 8u) {
                x += db[3] * psine(frac1(ph * 8.0f));
                if (e_a > 0.0f)
                    x += e_a * psine(frac1(ph * 6.0f));
            }
            break;
        }
        }
        if (nz > 0.0f)
            x += noise() * nz;
        if (drive > 1.0f)
            x = softclip(x * drive) * idrive;
        v3 = x - v->ic2;                         /* the ZDF state variable filter (Simper) */
        v1 = a1 * v->ic1 + a2 * v3;
        v2 = v->ic2 + a2 * v->ic1 + a3 * v3;
        v->ic1 = 2.0f * v1 - v->ic1;
        v->ic2 = 2.0f * v2 - v->ic2;
        switch (ft) {
        case 1: y = x - k * v1 - v2; break;      /* high-pass */
        case 2: y = v1; break;                   /* band-pass */
        case 3: {                                /* 4-pole: a second low-pass stage */
            float u1, u2, u3 = v2 - v->ic4;
            u1 = a1 * v->ic3 + a2 * u3;
            u2 = v->ic4 + a2 * v->ic3 + a3 * u3;
            v->ic3 = 2.0f * u1 - v->ic3;
            v->ic4 = 2.0f * u2 - v->ic4;
            y = u2;
            break;
        }
        default: y = v2; break;
        }
        o = y * v->env * amp;
        bl[i] += o * lg;
        br[i] += o * rg;
    }
    if (eng == EN_ORGAN)                         /* the percussion fades (0.22 s) */
        v->perc *= pow32(decay_k(0.22f));
    if (!v->ast) {                               /* released to silence: rest, so the next note starts clean */
        v->env = v->fenv = v->menv = 0.0f;
        v->ic1 = v->ic2 = v->ic3 = v->ic4 = 0.0f;
        v->fbm = 0.0f;
        v->fst = v->mst = 0;
    }
}

/* ------------------------------------------------------------ the click --- */
static struct {
    float ph, inc, amp, k;
} click;

static FM1_FPU __attribute__((noinline)) void click_trig(int accent)
{
    click.ph = 0.0f;
    click.inc = (accent ? 1600.0f : 1000.0f) * (1.0f / (float)FS);
    click.amp = accent ? 0.5f : 0.32f;
    click.k = decay_k(0.025f);
}

/* ------------------------------------------------------------ the mixer --- */
static FM1_FPU inline void pan_gains(uint32_t pan, uint32_t lvl, float *l, float *r)
{
    float p = (float)pan * (1.0f / 127.0f), g = (float)lvl * (1.0f / 100.0f);
    *l = clampf(2.0f - 2.0f * p, 0.0f, 1.0f) * g;
    *r = clampf(2.0f * p, 0.0f, 1.0f) * g;
}

static uint8_t dsp_mute_mask;    /* lanes silenced by mute or solo (the ISR computes it once a block) */

/* ------------------------------------------------------------- the FX --- */
/* Each lane renders into a bus of its own, which takes its drive, crush and lo-fi (set.lfx, all off at 0) and sends
 * to a tempo-synced ping-pong delay and to the reverb (set.rsend, below). The delay keeps 16-bit samples in the pool (2 x 32768: 0.74 s; longer times are
 * held at that); its feedback path runs through a one-pole low-pass (TONE) and crosses over between the sides
 * (WIDTH). A stored sample is truncated towards zero, so a tail decays to exact zeros, and the delay stops running
 * once a whole buffer has read back silent with nothing sent to it. */
#define DLY_N 32768u
static int16_t dly_buf[2][DLY_N] __attribute__((section(".pool")));
static struct {
    uint32_t w, len, zero_run;
    float lp_l, lp_r;
    uint8_t bpm, time;           /* what len was worked out for */
} dly = {0, 0, DLY_N, 0.0f, 0.0f, 0, 0xFF};
static struct {
    uint32_t cnt;
    float hl, hr;
} lofi[NLANES];

static FM1_FPU __attribute__((noinline)) void dly_set_len(void)   /* (a divide: only when the tempo or time moves) */
{
    uint32_t len = (uint32_t)((float)FS * 15.0f / (float)set.bpm * (float)DT_SIXTEENTHS[set.dly[0] % NDT]);
    dly.len = len < 64u ? 64u : len > DLY_N - 1u ? DLY_N - 1u : len;
    dly.bpm = set.bpm;
    dly.time = set.dly[0];
}

static FM1_FPU __attribute__((noinline)) void lane_fx(uint32_t l, float *xl, float *xr, float *sl, float *sr,
                                                      uint32_t n)
{
    const uint8_t *f = set.lfx[l];
    uint32_t i;
    if (f[1]) {                                  /* drive: up to x7 into the soft clip, the level kept */
        float g = 1.0f + (float)f[1] * (6.0f / 127.0f), back = 1.0f / (1.0f + (float)f[1] * (0.6f / 127.0f));
        for (i = 0; i < n; i++) {
            xl[i] = softclip(xl[i] * g) * back;
            xr[i] = softclip(xr[i] * g) * back;
        }
    }
    if (f[2]) {                                  /* crush: 16 .. 3 bits */
        float q = ex2(15.0f - (float)f[2] * (13.0f / 127.0f)), iq = 1.0f / q;
        for (i = 0; i < n; i++) {
            xl[i] = (float)(int32_t)(xl[i] * q) * iq;
            xr[i] = (float)(int32_t)(xr[i] * q) * iq;
        }
    }
    if (f[3]) {                                  /* lo-fi: each sample held 1 .. 32 times */
        uint32_t hold = 1u + (uint32_t)f[3] / 4u;
        for (i = 0; i < n; i++) {
            if (lofi[l].cnt == 0u) {
                lofi[l].hl = xl[i];
                lofi[l].hr = xr[i];
                lofi[l].cnt = hold;
            }
            lofi[l].cnt--;
            xl[i] = lofi[l].hl;
            xr[i] = lofi[l].hr;
        }
    }
    if (f[0]) {                                  /* the delay send */
        float s = (float)f[0] * (1.0f / 127.0f);
        for (i = 0; i < n; i++) {
            sl[i] += xl[i] * s;
            sr[i] += xr[i] * s;
        }
    }
}

static FM1_FPU inline int rv_send(uint32_t l, const float *xl, const float *xr, float *rl, float *rr, uint32_t n)
{
    float s = (float)set.rsend[l] * (1.0f / 127.0f);   /* the reverb send, after the lane's own FX */
    uint32_t i;
    if (!set.rsend[l])
        return 0;
    for (i = 0; i < n; i++) {
        rl[i] += xl[i] * s;
        rr[i] += xr[i] * s;
    }
    return 1;
}

static float pfx_thr;            /* THROW's amount as heard, 0..1 (ISR only; the performance FX, below) */

/* the delay while THROW is up (dly_run hands over): the feedback raised towards 0.97 by THROW's amount and a soft
 * clip in the loop (its output is at most 1), so a full mix thrown in at 0.97 rings on but cannot run away. A block
 * of its own (and its own line in tests/target_budget.txt), so the delay's usual loop stays as it was. */
static FM1_FPU __attribute__((noinline)) void dly_throw(const float *sl, const float *sr, float *ml, float *mr,
                                                        uint32_t n, float fb, float tone, float w)
{
    uint32_t i;
    fb += (0.97f - fb) * pfx_thr;
    for (i = 0; i < n; i++) {
        uint32_t r = (dly.w + DLY_N - dly.len) & (DLY_N - 1u);
        float dl = (float)dly_buf[0][r] * (1.0f / 32768.0f), dr = (float)dly_buf[1][r] * (1.0f / 32768.0f), nl, nr;
        dly.lp_l += (dl - dly.lp_l) * tone;
        dly.lp_r += (dr - dly.lp_r) * tone;
        nl = softclip(sl[i] + fb * (dly.lp_r * w + dly.lp_l * (1.0f - w)));
        nr = softclip(sr[i] + fb * (dly.lp_l * w + dly.lp_r * (1.0f - w)));
        dly_buf[0][dly.w] = (int16_t)clampf(nl * 32768.0f, -32767.0f, 32767.0f);
        dly_buf[1][dly.w] = (int16_t)clampf(nr * 32768.0f, -32767.0f, 32767.0f);
        dly.w = (dly.w + 1u) & (DLY_N - 1u);
        ml[i] += dl * 0.8f;
        mr[i] += dr * 0.8f;
    }
    dly.zero_run = 0;                            /* (busy: the idle count starts again once THROW is down) */
}

static FM1_FPU __attribute__((noinline)) void dly_run(const float *sl, const float *sr, float *ml, float *mr,
                                                      uint32_t n, int fed)
{
    float fb = (float)set.dly[1] * (0.9f / 127.0f), tone = 0.08f + (float)set.dly[2] * (0.92f / 127.0f),
          w = (float)set.dly[3] * (1.0f / 127.0f);
    uint32_t i, quiet = 1;
    if (dly.bpm != set.bpm || dly.time != set.dly[0])
        dly_set_len();
    if (pfx_thr > 0.0f) {
        dly_throw(sl, sr, ml, mr, n, fb, tone, w);
        return;
    }
    for (i = 0; i < n; i++) {
        uint32_t r = (dly.w + DLY_N - dly.len) & (DLY_N - 1u);
        float dl = (float)dly_buf[0][r] * (1.0f / 32768.0f), dr = (float)dly_buf[1][r] * (1.0f / 32768.0f), nl, nr;
        if (dly_buf[0][r] | dly_buf[1][r])
            quiet = 0;
        dly.lp_l += (dl - dly.lp_l) * tone;
        dly.lp_r += (dr - dly.lp_r) * tone;
        nl = sl[i] + fb * (dly.lp_r * w + dly.lp_l * (1.0f - w));   /* ping-pong: each side feeds the other */
        nr = sr[i] + fb * (dly.lp_l * w + dly.lp_r * (1.0f - w));
        dly_buf[0][dly.w] = (int16_t)clampf(nl * 32768.0f, -32767.0f, 32767.0f);
        dly_buf[1][dly.w] = (int16_t)clampf(nr * 32768.0f, -32767.0f, 32767.0f);
        dly.w = (dly.w + 1u) & (DLY_N - 1u);
        ml[i] += dl * 0.8f;
        mr[i] += dr * 0.8f;
    }
    dly.zero_run = quiet && !fed ? dly.zero_run + n : 0u;
    if (dly.zero_run >= DLY_N)                   /* silent all the way round: rest, the filters too */
        dly.lp_l = dly.lp_r = 0.0f;
}

/* The reverb: a four-line feedback delay network after two all-pass diffusers per side (one per side for each
 * input, so a hard-panned lane stays on its side at first). The lines' lengths are mutually prime, 38 .. 63 ms, so
 * their echoes never line up; each pass goes through a one-pole low-pass in the loop (DAMP: the highs die first, as
 * in a real room) and a 4 x 4 Hadamard matrix scaled by 1/2 (orthonormal: it spreads every line into every other
 * without adding energy), then the SIZE gain, 0.55 .. 0.95 a pass (g holds half of it: the matrix's 1/2) (about 0.4 .. 6 s to -60 dB undamped). Lines 0 and
 * 2 are the left output, 1 and 3 the right; WIDTH blends that pair from mono to full stereo. 16-bit samples in the
 * pool (the line and all-pass buffers: 23 KB), truncated towards zero like the delay's, so a tail ends in exact
 * zeros and the reverb rests once the longest line has read back silent for a while with nothing sent to it. Every
 * operation per sample is a multiply, an add or a compare: no divides, the lengths are constants. */
#define RV_L0 1693u
#define RV_L1 2053u
#define RV_L2 2393u
#define RV_L3 2777u
#define RV_A0 347u                /* the diffusers: left 347 + 113, right 379 + 131 */
#define RV_A1 113u
#define RV_A2 379u
#define RV_A3 131u
#define RV_REST (4u * RV_L3)     /* silent this long: rest */
static int16_t rv_l0[RV_L0] __attribute__((section(".pool")));
static int16_t rv_l1[RV_L1] __attribute__((section(".pool")));
static int16_t rv_l2[RV_L2] __attribute__((section(".pool")));
static int16_t rv_l3[RV_L3] __attribute__((section(".pool")));
static int16_t rv_a0[RV_A0] __attribute__((section(".pool")));
static int16_t rv_a1[RV_A1] __attribute__((section(".pool")));
static int16_t rv_a2[RV_A2] __attribute__((section(".pool")));
static int16_t rv_a3[RV_A3] __attribute__((section(".pool")));
static struct {
    uint16_t i0, i1, i2, i3, j0, j1, j2, j3;   /* write = read positions (each buffer is exactly its delay long) */
    uint32_t zero_run;
    float lp0, lp1, lp2, lp3;
} rv = {0, 0, 0, 0, 0, 0, 0, 0, RV_REST, 0.0f, 0.0f, 0.0f, 0.0f};

#define RV_Q(x) ((int16_t)clampf((x) * 32768.0f, -32767.0f, 32767.0f))
#define RV_F(v) ((float)(v) * (1.0f / 32768.0f))
#define RV_STEP(ix, len) do { if (++(ix) == (len)) (ix) = 0u; } while (0)

static __attribute__((noinline)) void rv_clear(void)   /* the reverb's tail gone (dsp_silence, as the delay's) */
{
    memset(rv_l0, 0, sizeof rv_l0);
    memset(rv_l1, 0, sizeof rv_l1);
    memset(rv_l2, 0, sizeof rv_l2);
    memset(rv_l3, 0, sizeof rv_l3);
    memset(rv_a0, 0, sizeof rv_a0);
    memset(rv_a1, 0, sizeof rv_a1);
    memset(rv_a2, 0, sizeof rv_a2);
    memset(rv_a3, 0, sizeof rv_a3);
    rv.zero_run = RV_REST;
    rv.lp0 = rv.lp1 = rv.lp2 = rv.lp3 = 0.0f;
}

static FM1_FPU inline float rv_ap(int16_t *b, uint16_t *ix, uint16_t len, float x)   /* Schroeder all-pass, g 0.6 */
{
    float d = RV_F(b[*ix]), v = x + d * 0.6f;
    b[*ix] = RV_Q(v);
    RV_STEP(*ix, len);
    return d - v * 0.6f;
}

static FM1_FPU __attribute__((noinline)) void rv_run(const float *rl, const float *rr, float *ml, float *mr,
                                                     uint32_t n, int fed)
{
    float g = 0.275f + (float)set.rev[0] * (0.20f / 127.0f), k = 1.0f - (float)set.rev[1] * (0.85f / 127.0f),
          w = (float)set.rev[2] * (1.0f / 127.0f), wa = 0.5f + 0.5f * w, wb = 0.5f - 0.5f * w;
    uint32_t i, quiet = 1;
    for (i = 0; i < n; i++) {
        int16_t q0 = rv_l0[rv.i0], q1 = rv_l1[rv.i1], q2 = rv_l2[rv.i2], q3 = rv_l3[rv.i3];
        float il = rv_ap(rv_a1, &rv.j1, RV_A1, rv_ap(rv_a0, &rv.j0, RV_A0, rl[i])),
              ir = rv_ap(rv_a3, &rv.j3, RV_A3, rv_ap(rv_a2, &rv.j2, RV_A2, rr[i])), a, b, c, d, ol, or_;
        if (q0 | q1 | q2 | q3)
            quiet = 0;
        rv.lp0 += (RV_F(q0) - rv.lp0) * k;       /* DAMP: a one-pole low-pass in each line's loop */
        rv.lp1 += (RV_F(q1) - rv.lp1) * k;
        rv.lp2 += (RV_F(q2) - rv.lp2) * k;
        rv.lp3 += (RV_F(q3) - rv.lp3) * k;
        a = rv.lp0 + rv.lp1;                     /* the Hadamard matrix in two butterflies */
        b = rv.lp0 - rv.lp1;
        c = rv.lp2 + rv.lp3;
        d = rv.lp2 - rv.lp3;
        rv_l0[rv.i0] = RV_Q((a + c) * g + il);
        rv_l1[rv.i1] = RV_Q((b + d) * g + ir);
        rv_l2[rv.i2] = RV_Q((a - c) * g + il);
        rv_l3[rv.i3] = RV_Q((b - d) * g - ir);
        RV_STEP(rv.i0, RV_L0);
        RV_STEP(rv.i1, RV_L1);
        RV_STEP(rv.i2, RV_L2);
        RV_STEP(rv.i3, RV_L3);
        ol = RV_F(q0) + RV_F(q2);
        or_ = RV_F(q1) - RV_F(q3);
        ml[i] += (ol * wa + or_ * wb) * 0.5f;
        mr[i] += (or_ * wa + ol * wb) * 0.5f;
    }
    rv.zero_run = quiet && !fed ? rv.zero_run + n : 0u;
    if (rv.zero_run >= RV_REST)                  /* silent long enough (the lines read zeros): rest, the filters too */
        rv.lp0 = rv.lp1 = rv.lp2 = rv.lp3 = 0.0f;
}

/* ------------------------------------------------------ performance FX --- */
/* HOME + KNOB 1..4 (dbx_pfx.c), on the whole mix after the delay and the reverb, before MASTER: GLITCH (a beat repeat
 * on the song's grid), STOP (a tape stop), FILTER (a DJ filter: low-pass below the middle, high-pass above), and
 * THROW (every lane into the delay, its feedback up: in dsp_render and dly_throw). The main loop writes pfx_req; the
 * ISR takes it once a block and moves its own state, so nothing is edited mid-block. All four off (and their ramps
 * run out) cost one test a block and leave the mix bit-exact.
 *
 * GLITCH and STOP share one buffer of the mix at half rate (two frames averaged into one, read back with linear
 * interpolation: a little darker, as such a stutter often is): 2 x 4800 16-bit frames, 19 KB (what the pool can give
 * and keep build.py's 8 KB of headroom), 0.22 s. It fills while pfx_arm says so (HOME held, or an FX up), so a slice caught the moment a knob
 * turns is already there. Ring indices move by one and wrap by a compare: no divide in the sample loop.
 *   GLITCH plays the slice just before a line of its grid (1/8 .. 1/64: 48 .. 6 ticks) over and over, a 5 ms fade
 *   at both ends of every pass (shorter for a short slice) and a 5 ms crossfade in and out; a new length is caught
 *   at its next line (at once while the transport is stopped). A slice is at most 0.21 s (1/8 fits from 142 BPM,
 *   1/16 from 71; longer ones are held at that). The buffer stops filling before it would write over the slice playing.
 *   STOP reads the mix as it arrives at a falling rate (1 .. 0 over 1.5 .. 0.1 s); its lag grows to half the stop
 *   time, and once the buffer is about to write over what it reads the buffer holds (the sound is nearly stopped
 *   by then). Back at 0 the rate climbs to 1 in 100 ms while the live sound crossfades in over the same 100 ms.
 *   With both up, STOP is heard over GLITCH. */
#define PFX_N 4800u
#define PFX_FADE 110u                /* 5 ms at half rate */
#define PFX_SC 8192.0f               /* the mix's scale in the buffer (it can reach ~3: up to 4 kept) */
static int16_t pfx_buf[2][PFX_N] __attribute__((section(".pool")));
static volatile uint8_t pfx_req[4] = {0, 64, 0, 0};   /* main loop -> ISR: GLITCH 0..4, FILTER 0..127 (64: off),
                                                       * STOP 0..127, THROW 0..127 */
static volatile uint8_t pfx_arm;     /* main loop -> ISR: keep the buffer filling */
static const uint8_t PFX_TICKS[5] = {0, 48, 24, 12, 6};   /* GLITCH's slice in ticks (TPQ 96): 1/8 .. 1/64 */
static struct {
    uint32_t w, wr;              /* half-rate frames written (a count that wraps), and the ring index they go to */
    float acc_l, acc_r;          /* the decimator: the first frame of a pair */
    uint8_t odd;
    uint8_t g_len, g_want;       /* GLITCH: the slice playing (a PFX_TICKS index, 0 none), the one waiting for a line */
    uint32_t g_s0, g_r0, g_n;    /* the slice: its first frame (count), its ring index, its length in frames */
    uint32_t g_k, g_ri;          /* the pass: output samples into it (two a frame), the ring index being read */
    float g_ifade, g_mix;
    uint8_t s_on;                /* STOP: 0 off, 1 slowing (or stopped), 2 spinning up */
    uint32_t s_abs, s_ri;        /* the frame it reads (count, ring index) */
    float s_frac, s_rate, s_dr, s_mix;
    float f_u, f_l1, f_l2, f_r1, f_r2;   /* FILTER: where it is (-1 low-pass .. 0 off .. +1 high-pass), its state */
    uint32_t last_pos, tick;     /* the grid: the song's next tick at the last block, the tick that just played */
    uint8_t ticked, playing;
} pfx;

static void pfx_clock(uint32_t pos, int playing)  /* app_audio, each block before dsp_render: where the song is */
{
    pfx.ticked = (uint8_t)(playing && pos != pfx.last_pos);
    pfx.tick = pos - 1u;
    pfx.last_pos = pos;
    pfx.playing = (uint8_t)playing;
}

static FM1_FPU inline uint32_t pfx_next(uint32_t ri) { return ri + 1u < PFX_N ? ri + 1u : 0u; }

static FM1_FPU __attribute__((noinline)) void pfx_catch(uint32_t idx)   /* GLITCH: the slice before this line */
{
    float f = (float)FS * 30.0f * (float)PFX_TICKS[idx] / ((float)(set.bpm ? set.bpm : 120u) * (float)TPQ);
    uint32_t n = (uint32_t)f, fade;
    n = n > PFX_N - 128u ? PFX_N - 128u : n < 16u ? 16u : n;
    pfx.g_n = n;
    pfx.g_s0 = pfx.w - n;
    pfx.g_r0 = pfx.wr >= n ? pfx.wr - n : pfx.wr + PFX_N - n;
    pfx.g_k = 0;
    pfx.g_ri = pfx.g_r0;
    fade = n / 8u < PFX_FADE ? n / 8u : PFX_FADE;
    pfx.g_ifade = 1.0f / (float)(fade ? fade : 1u);
    pfx.g_len = (uint8_t)idx;
    pfx.g_want = 0;
}

static FM1_FPU __attribute__((noinline)) void pfx_stop_go(uint32_t v)   /* STOP turned up: 1.5 s (1) .. 0.1 s (127) */
{
    float t = 1.5f * ex2(-(float)(v - 1u) * (3.9069f / 126.0f));
    if (pfx.s_on == 0u) {                        /* from the live sound: read from just behind the writing */
        pfx.s_abs = pfx.w - 4u;
        pfx.s_ri = pfx.wr >= 4u ? pfx.wr - 4u : pfx.wr + PFX_N - 4u;
        pfx.s_frac = 0.0f;
        pfx.s_rate = 1.0f;
        pfx.s_mix = 0.0f;
    }                                            /* (from a spin-up: on from where it is) */
    pfx.s_dr = 1.0f / (t * (float)FS);
    pfx.s_on = 1;
}

static FM1_FPU inline float pfx_rd(const int16_t *b, uint32_t ri, float fr)
{
    float a = (float)b[ri], c = (float)b[pfx_next(ri)];
    return (a + (c - a) * fr) * (1.0f / PFX_SC);
}

static FM1_FPU __attribute__((noinline)) void pfx_run(float *ml, float *mr, uint32_t n)
{
    uint32_t i, gl = pfx_req[0] % 5u, sv = pfx_req[2] & 127u, fv = pfx_req[1] & 127u, wr_on;
    float ut = clampf(((float)fv - 64.0f) * (1.0f / 63.0f), -1.0f, 1.0f), a1 = 0.0f, a2 = 0.0f, a3 = 0.0f, k = 1.0f,
          wet = 0.0f, gt = gl ? 1.0f : 0.0f;
    int hp = 0, fon;
    /* GLITCH: a new length waits for its line (at once while stopped) */
    if (!gl)
        pfx.g_want = 0;
    else if (gl != pfx.g_len && gl != pfx.g_want)
        pfx.g_want = (uint8_t)gl;
    if (pfx.g_want && (!pfx.playing || (pfx.ticked && pfx.tick % PFX_TICKS[pfx.g_want] == 0u)))
        pfx_catch(pfx.g_want);
    /* STOP */
    if (sv && pfx.s_on != 1u)
        pfx_stop_go(sv);
    else if (!sv && pfx.s_on == 1u)
        pfx.s_on = 2;
    /* FILTER: its place glides (a fifth of the way a block, ~4 ms), its coefficients once a block */
    pfx.f_u += (ut - pfx.f_u) * 0.2f;
    if (fv == 64u && pfx.f_u > -1.0e-3f && pfx.f_u < 1.0e-3f) {
        pfx.f_u = 0.0f;
        pfx.f_l1 = pfx.f_l2 = pfx.f_r1 = pfx.f_r2 = 0.0f;
    }
    fon = pfx.f_u != 0.0f;
    if (fon) {
        float u = pfx.f_u, cut, g;
        hp = u > 0.0f;
        cut = hp ? 20.0f * ex2(u * 8.2288f) : 16000.0f * ex2(u * 6.737f);   /* 20 Hz .. 6 kHz, 16 kHz .. 150 Hz */
        g = cut * (3.14159265f / (float)FS);
        g = g * (15.0f - g * g) / (15.0f - 6.0f * g * g);
        k = 1.0f;                                /* a mild peak (Q 1), never a whistle */
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
        wet = clampf((u < 0.0f ? -u : u) * 8.0f, 0.0f, 1.0f);   /* from the bypass in, no step */
    }
    wr_on = pfx_arm || pfx.g_len || pfx.s_on;
    for (i = 0; i < n; i++) {
        float x = ml[i], y = mr[i];
        if (wr_on) {                             /* the buffer: two frames into one */
            if (!pfx.odd) {
                pfx.acc_l = x;
                pfx.acc_r = y;
                pfx.odd = 1;
            } else {
                pfx.odd = 0;
                if (!(pfx.g_len && pfx.w - pfx.g_s0 >= PFX_N - 1u) && !(pfx.s_on && pfx.w - pfx.s_abs >= PFX_N - 4u)) {
                    pfx_buf[0][pfx.wr] = (int16_t)clampf((pfx.acc_l + x) * (0.5f * PFX_SC), -32767.0f, 32767.0f);
                    pfx_buf[1][pfx.wr] = (int16_t)clampf((pfx.acc_r + y) * (0.5f * PFX_SC), -32767.0f, 32767.0f);
                    pfx.wr = pfx_next(pfx.wr);
                    pfx.w++;
                }
            }
        }
        if (pfx.g_len) {                         /* GLITCH: the slice again and again */
            float fr = (float)pfx.g_k * 0.5f, e = fr < (float)pfx.g_n - fr ? fr : (float)pfx.g_n - fr,
                  wn = clampf(e * pfx.g_ifade, 0.0f, 1.0f), h = (float)(pfx.g_k & 1u) * 0.5f;
            if (gt > pfx.g_mix)                  /* (held once there: not flickering about 1) */
                pfx.g_mix = clampf(pfx.g_mix + 1.0f / 220.0f, 0.0f, 1.0f);
            else if (gt < pfx.g_mix)
                pfx.g_mix = clampf(pfx.g_mix - 1.0f / 220.0f, 0.0f, 1.0f);
            x += (pfx_rd(pfx_buf[0], pfx.g_ri, h) * wn - x) * pfx.g_mix;   /* (the fades: the stutter's edges) */
            y += (pfx_rd(pfx_buf[1], pfx.g_ri, h) * wn - y) * pfx.g_mix;
            if (!(++pfx.g_k & 1u))               /* two output samples a frame */
                pfx.g_ri = pfx_next(pfx.g_ri);
            if (pfx.g_k >= 2u * pfx.g_n) {
                pfx.g_k = 0;
                pfx.g_ri = pfx.g_r0;
            }
        }
        if (pfx.s_on) {                          /* STOP: the mix read at a falling (or climbing) rate */
            float ga = clampf(pfx.s_rate * 5.0f, 0.0f, 1.0f),   /* (fading below a fifth of the speed: it ends silent,
                                                                  * not on the last sample held) */
                  tl = pfx_rd(pfx_buf[0], pfx.s_ri, pfx.s_frac) * ga, tr = pfx_rd(pfx_buf[1], pfx.s_ri, pfx.s_frac) * ga;
            if (pfx.s_on == 1u) {
                pfx.s_rate = pfx.s_rate > pfx.s_dr ? pfx.s_rate - pfx.s_dr : 0.0f;
                pfx.s_mix = clampf(pfx.s_mix + 1.0f / 220.0f, 0.0f, 1.0f);
            } else {
                pfx.s_rate = clampf(pfx.s_rate + 1.0f / 4410.0f, 0.0f, 1.0f);
                pfx.s_mix = clampf(pfx.s_mix - 1.0f / 4410.0f, 0.0f, 1.0f);
            }
            x += (tl - x) * pfx.s_mix;
            y += (tr - y) * pfx.s_mix;
            pfx.s_frac += pfx.s_rate * 0.5f;
            if (pfx.s_frac >= 1.0f) {
                if (pfx.w - pfx.s_abs > 2u) {    /* (never onto the frame being written) */
                    pfx.s_frac -= 1.0f;
                    pfx.s_ri = pfx_next(pfx.s_ri);
                    pfx.s_abs++;
                } else
                    pfx.s_frac = 0.999f;
            }
        }
        if (fon) {                               /* FILTER: the ZDF state variable filter, both sides */
            float v1, v2, v3, o;
            v3 = x - pfx.f_l2;
            v1 = a1 * pfx.f_l1 + a2 * v3;
            v2 = pfx.f_l2 + a2 * pfx.f_l1 + a3 * v3;
            pfx.f_l1 = 2.0f * v1 - pfx.f_l1;
            pfx.f_l2 = 2.0f * v2 - pfx.f_l2;
            o = hp ? x - k * v1 - v2 : v2;
            x += (o - x) * wet;
            v3 = y - pfx.f_r2;
            v1 = a1 * pfx.f_r1 + a2 * v3;
            v2 = pfx.f_r2 + a2 * pfx.f_r1 + a3 * v3;
            pfx.f_r1 = 2.0f * v1 - pfx.f_r1;
            pfx.f_r2 = 2.0f * v2 - pfx.f_r2;
            o = hp ? y - k * v1 - v2 : v2;
            y += (o - y) * wet;
        }
        ml[i] = x;
        mr[i] = y;
    }
    if (!gl && pfx.g_mix <= 0.0f)                /* out of GLITCH: live again */
        pfx.g_len = 0;
    if (pfx.s_on == 2u && pfx.s_mix <= 0.0f)
        pfx.s_on = 0;
}

static FM1_FPU inline int pfx_busy(void)        /* anything for pfx_run this block */
{
    return pfx_arm | pfx_req[0] | pfx_req[2] | pfx.g_len | pfx.g_want | pfx.s_on | (pfx_req[1] != 64u) |
           (pfx.f_u != 0.0f);
}

static FM1_FPU inline void pfx_throw_step(void)   /* THROW: its amount glides there in 50 ms (68 blocks) */
{
    float t = (float)(pfx_req[3] & 127u) * (1.0f / 127.0f);
    pfx_thr = t > pfx_thr ? clampf(pfx_thr + 1.0f / 68.0f, 0.0f, t) : clampf(pfx_thr - 1.0f / 68.0f, t, 1.0f);
}

static void pfx_reset(void)                       /* dsp_silence: every FX's state back to rest (not the knobs) */
{
    memset(pfx_buf, 0, sizeof pfx_buf);
    memset(&pfx, 0, sizeof pfx);
    pfx_thr = 0.0f;
}

/* everything that sounds, n frames into out (Q15 stereo) */
static FM1_FPU __attribute__((noinline)) void dsp_render(int32_t *out, uint32_t n)
{
    float ml[CTL], mr[CTL], xl[CTL], xr[CTL], sl[CTL], sr[CTL], rl[CTL], rr[CTL], lg, rg;
    uint32_t i, d, s;
    int fed = 0, rfed = 0, any = 0;
    for (i = 0; i < n; i++)
        ml[i] = mr[i] = sl[i] = sr[i] = xl[i] = xr[i] = rl[i] = rr[i] = 0.0f;
    if (pfx_req[3] || pfx_thr > 0.0f)
        pfx_throw_step();
    /* drums: their own bus, then the lane's level and pan, its FX */
    pan_gains(set.pan[L_DRUMS], set.lvl[L_DRUMS], &lg, &rg);
    if (dsp_mute_mask & 1u)
        lg = rg = 0.0f;
    for (d = 0; d < NDRUM; d++) {
        drum_voice_t *v = &dv[d];
        float l, r;
        if (!v->on)
            continue;
        any = 1;
        l = v->l * lg * v->gain;
        r = v->r * rg * v->gain;
        for (i = 0; i < n; i++) {
            float x = 0.0f, nz;
            if (v->hz > 0.0f) {
                v->ph += v->hz * (1.0f + v->sweep * v->penv) * (1.0f / (float)FS);
                if (v->ph >= 1.0f)
                    v->ph -= 1.0f;
                x = psine(v->ph) * (1.0f - v->nmix);
                v->penv *= v->pk;
            }
            if (v->t2 > 0.0f) {
                v->ph2 += v->t2inc * (1.0f + v->sweep * v->penv);
                if (v->ph2 >= 1.0f)
                    v->ph2 -= 1.0f;
                x += psine(v->ph2) * v->t2;
            }
            nz = noise();
            v->nlp += (nz - v->nlp) * v->nk;
            x += (v->hp ? nz - v->nlp : v->nlp) * v->nmix * 1.6f;
            if (v->bursts && --v->bt == 0u) {    /* the clap's three hands, 10 ms (441 samples) apart */
                v->bt = 441u;
                v->amp = 1.0f;
                v->bursts--;
            }
            x = softclip(x * v->drive) * v->amp;
            v->amp *= v->ak;
            xl[i] += x * l;
            xr[i] += x * r;
        }
        if (v->amp < SILENT && !v->bursts) {
            v->on = 0;
            v->nlp = 0.0f;
        }
    }
    if (any) {
        lane_fx(L_DRUMS, xl, xr, sl, sr, n);
        fed |= set.lfx[L_DRUMS][0] != 0u;
        rfed |= rv_send(L_DRUMS, xl, xr, rl, rr, n);
        for (i = 0; i < n; i++) {
            ml[i] += xl[i];
            mr[i] += xr[i];
        }
    }
    for (d = 0; d < NSYN; d++) {                 /* each synth lane: its voices summed, then its FX */
        int on = 0;
        for (s = 0; s < NVOICE; s++) {
            if (!sv[s].ast || sv[s].lane != d)
                continue;
            if (!on) {
                pan_gains(set.pan[d + 1u], set.lvl[d + 1u], &lg, &rg);
                if (dsp_mute_mask & (2u << d))
                    lg = rg = 0.0f;
                for (i = 0; i < n; i++)
                    xl[i] = xr[i] = 0.0f;
                on = 1;
            }
            syn_render(s, d, xl, xr, n, lg, rg);
        }
        if (!on)
            continue;
        lane_fx(d + 1u, xl, xr, sl, sr, n);
        fed |= set.lfx[d + 1u][0] != 0u;
        rfed |= rv_send(d + 1u, xl, xr, rl, rr, n);
        for (i = 0; i < n; i++) {
            ml[i] += xl[i];
            mr[i] += xr[i];
        }
    }
    if (pfx_thr > 0.0f) {                       /* THROW: every lane (as mixed so far) into the delay as well */
        for (i = 0; i < n; i++) {
            sl[i] += ml[i] * pfx_thr;
            sr[i] += mr[i] * pfx_thr;
        }
        fed = 1;
    }
    if (fed || dly.zero_run < DLY_N)
        dly_run(sl, sr, ml, mr, n, fed);
    if (rfed || rv.zero_run < RV_REST)
        rv_run(rl, rr, ml, mr, n, rfed);
    if (click.amp > SILENT) {
        for (i = 0; i < n; i++) {
            float x = psine(click.ph) * click.amp;
            click.ph += click.inc;
            if (click.ph >= 1.0f)
                click.ph -= 1.0f;
            click.amp *= click.k;
            ml[i] += x;
            mr[i] += x;
        }
        if (click.amp <= SILENT)
            click.amp = 0.0f;
    }
    if (pfx_busy())                              /* GLITCH, STOP, FILTER */
        pfx_run(ml, mr, n);
    {   /* MASTER: a linear ramp to the pot's level over the block (n is CTL: a constant, no divide) */
        float gt = (float)dsp_master_q12 * (1.0f / 4096.0f), g = dsp_master_g < 0.0f ? gt : dsp_master_g,
              dg = (gt - g) * (1.0f / (float)CTL);
        for (i = 0; i < n; i++) {
            float k = MIX_GAIN * g, l = clampf(ml[i] * k, -32767.0f, 32767.0f), r = clampf(mr[i] * k, -32767.0f, 32767.0f);
            out[2u * i] = (int32_t)l;
            out[2u * i + 1u] = (int32_t)r;
            g += dg;
        }
        dsp_master_g = gt;                       /* exact, so a held pot does not drift */
    }
}

static FM1_FPU __attribute__((noinline)) void dsp_silence(void)   /* app_audio_stop, MIDI lost: every voice off */
{
    uint32_t i;
    for (i = 0; i < NDRUM; i++) {
        dv[i].on = 0;
        dv[i].amp = 0.0f;
        dv[i].nlp = 0.0f;
    }
    for (i = 0; i < NVOICE; i++) {
        sv[i].n = 0;
        sv[i].ast = sv[i].fst = 0;
        sv[i].env = sv[i].fenv = 0.0f;
        sv[i].ic1 = sv[i].ic2 = sv[i].ic3 = sv[i].ic4 = 0.0f;
        sv[i].mst = 0;
        sv[i].menv = 0.0f;
    }
    click.amp = 0.0f;
    memset(dly_buf, 0, sizeof dly_buf);          /* (the delay's tail too) */
    dly.zero_run = DLY_N;
    dly.lp_l = dly.lp_r = 0.0f;
    rv_clear();
    pfx_reset();
}
