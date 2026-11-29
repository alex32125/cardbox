/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Alex Wang */
/* Host test of the performance FX (docs/SPEC.md "Performance FX"; firmware/app/dbx_pfx.c, dbx_dsp.c pfx_run and
 * dly_throw): HOME + KNOB 1..4, the chips, HOME + ENV; each FX off leaves the mix untouched (pfx_run not even
 * called); GLITCH's slices on the grid and held at the buffer; FILTER's low and high side; STOP's halt time and its
 * spin-up; THROW bounded at the top and idle again after; the MIDI clock through it all. Screens in build/shots/.
 *   cc -O1 -Ibuild/gen -Ifirmware/src -Ifirmware/app -Itests -o build/host/pfx_test tests/pfx_test.c -lm */
#include "host_platform.h"
#include <math.h>

static int failed;
static void check(const char *what, int ok)
{
    printf("%-64s %s\n", what, ok ? "ok" : "FAIL");
    failed += !ok;
}

static void frames(uint32_t n)
{
    while (n--)
        host_frame();
}

static void fresh(void)                          /* a fresh unit past the opening, the FX at rest */
{
    host_nor_erase();
    memset((void *)fm1_in.enc_steps, 0, sizeof fm1_in.enc_steps);
    fm1_in.notes = fm1_in.buttons = 0;
    host_boot();
    frames(230);
    while (host_midi_out(&(uint32_t){0}))
        ;
    pfxv[0] = pfxv[2] = pfxv[3] = 0;             /* (statics: a real power-on starts them so; here the process goes on) */
    pfxv[1] = PFX_MID;
    pfx_publish();
    pfx_reset();
    pfx_arm = 0;
}

static void press(uint32_t b)
{
    host_press(b, 1);
    host_frame();
    host_press(b, 0);
    host_frame();
}

static void home_turn(uint32_t knob, int32_t steps)   /* HOME held, a knob turned, HOME still held */
{
    host_press(B_HOME, 1);
    host_frame();
    host_turn(EN_K1 + knob, steps);
    host_frame();
}

static void home_up(void)
{
    host_press(B_HOME, 0);
    host_frame();
}

/* ------------------------------------------------- the DSP on its own --- */
/* blocks of a test tone straight through pfx_run (the mix's place for GLITCH, STOP, FILTER), out into o */
static float o_l[2u * FS];
static uint32_t tone_ph;
static void run_tone(float hz, float amp, uint32_t n_out, float *o)
{
    uint32_t i, b;
    for (b = 0; b + CTL <= n_out; b += CTL) {
        float l[CTL], r[CTL];
        for (i = 0; i < CTL; i++) {
            float x = amp * sinf(6.2831853f * hz * (float)(tone_ph++) / (float)FS);
            l[i] = r[i] = x;
        }
        if (pfx_busy())
            pfx_run(l, r, CTL);
        if (o)
            memcpy(o + b, l, sizeof l);
    }
}

static float rms_f(const float *x, uint32_t n)
{
    double s = 0.0;
    uint32_t i;
    for (i = 0; i < n; i++)
        s += (double)x[i] * x[i];
    return n ? (float)sqrt(s / n) : 0.0f;
}

static float max_step(const float *x, uint32_t n)   /* the largest sample-to-sample jump */
{
    float m = 0.0f;
    uint32_t i;
    for (i = 1; i < n; i++)
        m = fabsf(x[i] - x[i - 1u]) > m ? fabsf(x[i] - x[i - 1u]) : m;
    return m;
}

static void filter_tests(void)
{
    float a;
    pfx_reset();
    pfx_req[1] = 0;                              /* low-pass all the way: ~150 Hz */
    run_tone(2000.0f, 0.5f, FS / 4u, 0);
    run_tone(2000.0f, 0.5f, FS / 4u, o_l);
    a = rms_f(o_l, FS / 4u) / (0.5f / sqrtf(2.0f));
    check("FILTER low: 2 kHz at least 30 dB down at the end", a < 0.0316f);
    run_tone(60.0f, 0.5f, FS / 4u, o_l);
    a = rms_f(o_l, FS / 4u) / (0.5f / sqrtf(2.0f));
    check("FILTER low: 60 Hz passes (within 3 dB)", a > 0.707f && a < 1.42f);
    pfx_req[1] = 127;                            /* high-pass all the way: ~6 kHz */
    run_tone(200.0f, 0.5f, FS / 4u, 0);
    run_tone(200.0f, 0.5f, FS / 4u, o_l);
    a = rms_f(o_l, FS / 4u) / (0.5f / sqrtf(2.0f));
    check("FILTER high: 200 Hz at least 30 dB down at the end", a < 0.0316f);
    pfx_req[1] = 0;
    run_tone(440.0f, 0.5f, FS / 8u, 0);
    pfx_req[1] = 127;                            /* the whole way across in one go: the cutoff glides, no step */
    run_tone(440.0f, 0.5f, FS / 8u, o_l);
    check("FILTER: low to high at once, no step (glides)", max_step(o_l, FS / 8u / CTL * CTL) < 0.1f);
    pfx_req[1] = 64;
    run_tone(440.0f, 0.5f, FS / 8u, 0);
    check("FILTER back in the middle: at rest, pfx_run no longer called", !pfx_busy());
}

static void glitch_tests(void)
{
    static const struct { uint8_t bpm; uint32_t want; } BPM[3] = {
        {60, PFX_N - 128u},                      /* 1/16 at 60 is 0.25 s: held at the buffer (0.21 s) */
        {120, 2756u},                            /* 1/16 at 120: 0.125 s, 2756 half-rate frames */
        {240, 1378u}};
    uint32_t i, k, ok = 1, waits = 1;
    float a, b;
    for (i = 0; i < 3u; i++) {                   /* on the grid while playing: caught at a tick on a 1/16 line */
        set.bpm = BPM[i].bpm;
        pfx_reset();
        pfx_arm = 1;
        pfx_req[0] = 2;
        pfx_clock(10, 1);
        pfx_clock(11, 1);                        /* tick 10 played: not on a line */
        run_tone(300.0f, 0.5f, CTL, 0);
        waits &= pfx.g_len == 0u && pfx.g_want == 2u;
        pfx_clock(25, 1);                        /* tick 24 played: a 1/16 line */
        run_tone(300.0f, 0.5f, CTL, 0);
        ok &= pfx.g_len == 2u && pfx.g_n == BPM[i].want;
        pfx_clock(25, 1);
    }
    check("GLITCH playing: waits for its line (tick 10 is none)", waits);
    check("GLITCH 1/16 at 60, 120, 240 BPM: its length (held at 0.21 s at 60)", ok);
    /* stopped: caught at once, and the output repeats with the slice's period */
    set.bpm = 120;
    pfx_reset();
    pfx_req[0] = 0;
    pfx_arm = 1;
    pfx_clock(0, 0);
    run_tone(97.0f, 0.5f, FS / 2u, 0);           /* (the buffer filled) */
    pfx_req[0] = 2;
    run_tone(97.0f, 0.5f, FS, o_l);
    for (k = 0, a = 0.0f, b = 0.0f; k < 5512u; k++) {   /* pass 3 against pass 4 (5512 samples a pass) */
        a += fabsf(o_l[2u * 5512u + k] - o_l[3u * 5512u + k]);
        b += fabsf(o_l[2u * 5512u + k]);
    }
    check("GLITCH stopped: caught at once, the slice repeats (period 1/16)", pfx.g_len == 2u && a < 1e-3f * b && b > 100.0f);
    pfx_req[0] = 0;                              /* out: live again within 5 ms, without a click */
    run_tone(97.0f, 0.5f, FS / 8u, o_l);
    check("GLITCH off: no click on the way out", max_step(o_l, FS / 8u / CTL * CTL) < 0.03f);
    check("GLITCH off: live again (pfx_run left at rest)", pfx.g_len == 0u);
    pfx_arm = 0;
    run_tone(97.0f, 0.5f, CTL, 0);
    check("all off and HOME up: pfx_run not called (the mix bit-exact)", !pfx_busy());
}

static void stop_tests(void)
{
    uint32_t i, q = 1;
    pfx_reset();
    pfx_arm = 1;
    run_tone(220.0f, 0.5f, FS / 4u, 0);
    pfx_req[2] = 127;                            /* the fastest stop: 0.1 s */
    run_tone(220.0f, 0.5f, FS / 10u + 64u, 0);
    check("STOP at 127: stopped after 0.1 s", pfx.s_on == 1u && pfx.s_rate == 0.0f);
    run_tone(220.0f, 0.5f, FS / 4u, o_l);
    for (i = 0; i < FS / 4u / CTL * CTL; i++)   /* (run_tone renders whole blocks) */
        q &= fabsf(o_l[i]) < 1e-4f;
    check("STOP: silent while stopped (the song goes on under it)", q);
    pfx_req[2] = 0;                              /* the spin-up: 100 ms, then live */
    run_tone(220.0f, 0.5f, FS / 10u + 64u, o_l);
    check("STOP back to 0: live again after the 100 ms spin-up", pfx.s_on == 0u);
    check("STOP: the spin-up without a click", max_step(o_l, FS / 10u / CTL * CTL) < 0.06f);
    pfx_reset();
    pfx_arm = 1;
    run_tone(220.0f, 0.5f, FS / 4u, 0);
    pfx_req[2] = 1;                              /* the slowest: 1.5 s, half speed after 0.75 s */
    run_tone(220.0f, 0.5f, (uint32_t)(0.75f * FS) / CTL * CTL, 0);
    check("STOP at 1: half speed after 0.75 s (1.5 s to a halt)", fabsf(pfx.s_rate - 0.5f) < 0.02f);
    run_tone(220.0f, 0.5f, FS, 0);
    check("STOP at 1: stopped after 1.5 s, the buffer held (no garbage)", pfx.s_rate == 0.0f &&
                                                                          pfx.w - pfx.s_abs < PFX_N);
    pfx_req[2] = 0;
    run_tone(220.0f, 0.5f, FS / 5u, 0);
    pfx_arm = 0;
    run_tone(220.0f, 0.5f, CTL, 0);
    check("STOP: at rest again", !pfx_busy());
}

static void throw_tests(void)
{
    static float sl[CTL], sr[CTL], ml[CTL], mr[CTL];
    uint32_t i, b, idle = 0;
    float pk = 0.0f;
    memset(dly_buf, 0, sizeof dly_buf);
    dly.zero_run = 0;
    set.bpm = 120;
    pfx_thr = 1.0f;                              /* THROW at the top, a full mix sent in for 30 s */
    for (b = 0; b < 30u * FS / CTL; b++) {
        for (i = 0; i < CTL; i++) {
            sl[i] = sr[i] = 0.9f * noise();
            ml[i] = mr[i] = 0.0f;
        }
        dly_run(sl, sr, ml, mr, CTL, 1);
        for (i = 0; i < CTL; i++)
            pk = fabsf(ml[i]) > pk ? fabsf(ml[i]) : pk;
    }
    check("THROW at the top, 30 s of a full mix: the delay stays bounded", pk <= 0.81f);
    pfx_thr = 0.0f;                              /* down: the tail rings out, the delay goes idle */
    for (b = 0; b < 60u * FS / CTL && !idle; b++) {
        for (i = 0; i < CTL; i++)
            sl[i] = sr[i] = ml[i] = mr[i] = 0.0f;
        dly_run(sl, sr, ml, mr, CTL, 0);
        idle = dly.zero_run >= DLY_N;
    }
    check("THROW down: the tail rings out to silence, the delay idle", idle);
}

/* ------------------------------------------------- the whole firmware --- */
static int32_t buf[2u * FS];

static void controls(void)
{
    uint32_t d0;
    fresh();
    press(B_FX);
    check("in the FX view", ui.view == V_FX);
    home_turn(0, 1);
    check("HOME + KNOB 1: GLITCH 1/8, to the ISR", pfxv[0] == 1u && pfx_req[0] == 1u);
    check("HOME + a knob: the chips up, a combination", pfx_panel() && ui.combo_used);
    host_clipped = 0;
    app_redraw = 1;
    host_frame();
    host_png("build/shots/pfx_chips.png");
    check("layout: the performance FX's chips, nothing cut or outside", host_clipped == 0u);
    host_turn(EN_K2, -40);                       /* FILTER all the way down, STOP and THROW up */
    host_turn(EN_K3, 20);
    host_turn(EN_K4, 60);
    host_frame();
    check("FILTER down (low-pass), STOP 60, THROW 127", pfxv[1] == 0u && pfxv[2] == 60u && pfxv[3] == 127u);
    host_clipped = 0;
    app_redraw = 1;
    host_frame();
    host_png("build/shots/pfx_chips_all.png");
    check("layout: all four up, nothing cut or outside", host_clipped == 0u);
    d0 = dirty;
    home_up();
    check("HOME up: the FX view again, not the Arrangement", ui.view == V_FX && !pfx_panel());
    check("HOME up: the FX keep their values (they stay on)", pfx_any() && pfx_req[3] == 127u);
    check("not stored: turning them marks nothing to save", dirty == d0);
    app_redraw = 1;
    host_frame();
    host_png("build/shots/pfx_on_bar.png");
    check("an FX on: the bar's lower edge in gold", host_fb[(HEAD_H - 2u) * 240u + 120u] == C_TEAL);
    host_press(B_HOME, 1);                       /* HOME + ENV: all off */
    host_frame();
    host_press(B_ENV, 1);
    host_frame();
    host_press(B_ENV, 0);
    host_press(B_HOME, 0);
    host_frame();
    check("HOME + ENV: all four off", !pfx_any() && pfx_req[1] == PFX_MID && pfx_req[3] == 0u);
    check("HOME + ENV: still the FX view (no envelope page, no jump)", ui.view == V_FX);
    host_press(B_HOME, 1);                       /* the help card, then a knob: the chips instead */
    frames(40);
    check("HOME held 0.6 s: the help card", ui.help);
    host_turn(EN_K4, 2);
    host_frame();
    check("then a knob: the help card closes, the chips come up", !ui.help && pfx_panel() && pfxv[3] == 6u);
    host_turn(EN_K4, -2);
    host_frame();
    home_up();
    check("released: the view, nothing left on", ui.view == V_FX && !pfx_any() && !ui.help);
}

static void with_sound(void)
{
    uint32_t c0, c1, c2;
    fresh();
    host_press(B_PLAY, 1);
    host_frame();
    host_press(B_PLAY, 0);
    host_frame();
    host_render(buf, FS / CTL * CTL / 2u);       /* (started) */
    c0 = sq.clock_out;
    host_render(buf, FS / CTL * CTL);
    c1 = sq.clock_out - c0;
    home_turn(0, 2);                             /* GLITCH 1/16, STOP 30, THROW up, while playing */
    host_turn(EN_K3, 10);
    host_turn(EN_K4, 50);
    host_frame();
    c0 = sq.clock_out;
    host_render(buf, FS / CTL * CTL);
    c2 = sq.clock_out - c0;
    check("playing with the FX: the MIDI clock unbroken (as many clocks a second)", c1 > 40u && c2 == c1);
    check("THROW up while playing: the delay runs", pfx_thr > 0.99f && dly.zero_run == 0u);
    host_press(B_ENV, 1);
    host_frame();
    host_press(B_ENV, 0);
    home_up();
    host_render(buf, FS / CTL * CTL);
    check("all off, HOME up, a second on: the FX at rest (bit-exact mix)", !pfx_busy() && pfx_thr == 0.0f);
}

int main(void)
{
    fresh();
    filter_tests();
    glitch_tests();
    stop_tests();
    throw_tests();
    controls();
    with_sound();
    printf(failed ? "PFX TESTS FAILED (%d)\n" : "pfx tests passed\n", failed);
    return failed != 0;
}
