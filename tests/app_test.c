/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 M-Vave-OP1 contributors
 * Copyright (C) 2026 Alex Wang */
/* Host test of Cardbox (firmware/app/) on the host platform (tests/host_platform.h): the splash and every view
 * (drawn, lazy, redrawn after the platform drew over it, the layout lint at the widest values), the controls of
 * docs/SPEC.md's table, the LEDs, the project in flash (SAVE, power-on, another app's data, values out of range, no
 * flash), the sound (drums from the pads, a synth's pitch, exact silence after a release, MIDI in, a lost MIDI stream,
 * app_audio_stop) and the arrangement (playback, MIDI clock and notes out, a recorded take quantized into a clip, a
 * synth note's length). Screens in build/shots/. Prove each new check can fail (break the code once, watch it go red).
 *   cc -O1 -Ibuild/gen -Ifirmware/src -Ifirmware/app -Itests -o build/host/app_test tests/app_test.c -lm
 *   build/host/app_test */
#include "host_platform.h"
#include <math.h>
#include <stddef.h>

static int failed;
static void check(const char *what, int ok)
{
    printf("%-64s %s\n", what, ok ? "ok" : "FAIL");
    failed += !ok;
}

/* ---------------------------------------------------------------- helpers --- */
static uint32_t ink_rows(uint32_t y0, uint32_t y1)   /* rows in y0..y1 with anything but the background */
{
    uint32_t x, y, n = 0;
    for (y = y0; y < y1; y++)
        for (x = 0; x < 240u; x++)
            if (host_fb[y * 240u + x] != T_BG) {
                n++;
                break;
            }
    return n;
}

static void frames(uint32_t n)
{
    while (n--)
        host_frame();
}

static void press(uint32_t b)
{
    host_press(b, 1);
    host_frame();
    host_press(b, 0);
    host_frame();
}

static void settle(void)                         /* until the zoom's glide is over */
{
    uint32_t n;
    for (n = 0; n < 60u && (ui.azx >= 0 || ui.czx >= 0 || ui.avis16 != ARR_VIS16[set.zoom % NZA] ||
                            ui.csp16 != span_goal() * 16u); n++)
        host_frame();
}

static void zoom(int32_t n)                      /* PRESETS, n detents, one a frame, then the glide settles */
{
    while (n) {
        host_turn(EN_PRESET, n > 0 ? 1 : -1);
        n -= n > 0 ? 1 : -1;
        host_frame();
    }
    settle();
}

static void tap_key(uint32_t k)                  /* a note key, for the main loop (steps, selections) */
{
    fm1_in.notes |= 1u << k;
    host_frame();
    fm1_in.notes &= ~(1u << k);
    host_frame();
}

static void lint(const char *what, const char *png)
{
    char b[96];
    settle();
    host_clipped = 0;
    app_redraw = 1;
    host_frame();
    host_png(png);
    snprintf(b, sizeof b, "layout: %s, nothing cut or outside its canvas", what);
    check(b, host_clipped == 0u);
    if (host_clipped)
        printf("  (%u, the last: %s)\n", host_clipped, host_clip_what);
}

#define SECS 2u
static int32_t buf[2u * FS * SECS];

static double pitch(const int32_t *b, uint32_t frames_)   /* rising zero crossings per second, left channel */
{
    uint32_t i, n = 0, first = 0, last = 0;
    for (i = 1; i < frames_; i++)
        if (b[2u * (i - 1u)] < 0 && b[2u * i] >= 0) {
            if (!n)
                first = i;
            last = i;
            n++;
        }
    return n > 1u ? (double)(n - 1u) * FS / (double)(last - first) : 0.0;
}

static int32_t peak(const int32_t *b, uint32_t frames_)
{
    int32_t m = 0;
    uint32_t i;
    for (i = 0; i < 2u * frames_; i++)
        m = abs(b[i]) > m ? abs(b[i]) : m;
    return m;
}

static double rms(const int32_t *b, uint32_t frames_)   /* left channel */
{
    double s = 0.0;
    uint32_t i;
    for (i = 0; i < frames_; i++)
        s += (double)b[2u * i] * (double)b[2u * i];
    return frames_ ? sqrt(s / frames_) : 0.0;
}

static void render(uint32_t frames_)             /* frames_ (a multiple of CTL) into buf, a main loop pass per ~16 ms */
{
    uint32_t done = 0;
    while (done < frames_) {
        uint32_t n = frames_ - done > 704u ? 704u : frames_ - done;   /* 704 = 22 blocks ~ 16 ms */
        host_render(buf + 2u * done, n);
        done += n;
        host_frame();
    }
}

static void fresh(void)                          /* a fresh unit, booted past the splash, Arrangement view */
{
    host_nor_erase();
    memset((void *)fm1_in.enc_steps, 0, sizeof fm1_in.enc_steps);
    fm1_in.notes = fm1_in.buttons = 0;
    host_boot();
    frames(230);                                 /* past the opening (3.4 s) */
    while (host_midi_out(&(uint32_t){0}))
        ;
}

static int out_has(uint32_t want)                /* drain MIDI out: was a packet with these status/d1 bytes sent */
{
    uint32_t pkt;
    int seen = 0;
    while (host_midi_out(&pkt))
        if ((pkt & 0xFFFF00u) == (want & 0xFFFF00u))
            seen = 1;
    return seen;
}
#define PKT(st, d1) ((uint32_t)(st) << 8 | (uint32_t)(d1) << 16)

/* ---------------------------------------------------------------- screens --- */
static void screens(void)
{
    host_nor_erase();
    host_boot();
    host_frame();
    check("boot: the opening deals its card", ink_rows(40, 150) > 60u && ui.splash);
    {
        const char *c = APP_NAME;
        int all = 1;
        for (; *c; c++)
            all &= glyph_at(&AF_L, (uint8_t)*c) >= 0 && glyph_at(&AF_W, (uint8_t)*c) >= 0;
        check("boot: every character of APP_NAME is in the large and the title fonts", all);
    }
    {                                            /* the opening's shots (heist_art.h, dbx_ui.c splash_shot) */
        static const struct { uint32_t shot; const char *png; } SH[] = {
            {7, "build/shots/splash_deal.png"}, {12, "build/shots/splash_card.png"}, {20, "build/shots/splash_draw.png"},
            {21, "build/shots/splash_bang.png"}, {24, "build/shots/splash.png"}, {31, "build/shots/splash_title.png"}};
        uint32_t i, n, seen = 0;
        for (i = 0; i < sizeof SH / sizeof SH[0]; i++) {
            for (n = 0; n < 400u && ui.splash && splash_shot(fm1_ms - ui.splash_t0) < SH[i].shot; n++)
                frames(1);
            seen += ui.splash && splash_shot(fm1_ms - ui.splash_t0) == SH[i].shot;
            host_png(SH[i].png);
        }
        check("the opening: deal, card, close-up, bang, burst, title, each shown", seen == 6u);
        frames(60);
    }
    check("after 3.4 s: the Arrangement view", !ui.splash && ui.view == V_ARR && ink_rows(0, 21) > 5u);
    printf("  (ink rows %u)\n", ink_rows(48, 238));
    check("arrangement: six lanes drawn", ink_rows(48, 238) > 130u);
    host_png("build/shots/arrange_empty.png");
    host_frame();
    check("lazy: nothing changed, nothing sent to the panel", host_blits == 0u);

    host_turn(EN_ALGO, 1);
    host_frame();
    check("ALGORITHM: the next lane (SYN 1)", set.lane == 1u && host_blits > 0u);
    host_turn(EN_ALGO, -5);
    host_turn(EN_SELECT, 3);
    host_frame();
    check("SELECT: the cursor moves along the bars", set.cursor == 3u && set.lane == 0u);
    check("boot: the Arrangement 4 bars across", arr_vis() == 4u);
    {
        uint32_t w0 = ui.avis16, mid;
        host_turn(EN_PRESET, 1);
        host_frame();
        mid = ui.avis16;
        check("PRESETS: one soft step (5 bars), no dialog box; the view glides", set.zoom == 9u && arr_vis() == 5u &&
              fm1_ms >= ui.pop_until && mid > w0 && mid < ARR_VIS16[9]);
        check("the zoom's gauge in the bar", gauge_on());
        host_png("build/shots/zoom_gauge.png");
    }
    host_clipped = 0;
    zoom(3);
    check("four detents: twice as wide (8 bars)", arr_vis() == 8u);
    host_clipped = 0;
    zoom(-6);
    zoom(6);
    check("the Arrangement's glides: nothing cut or outside its canvas", host_clipped == 0u);
    frames(70);
    check("a second later the gauge is gone", !gauge_on());
    host_turn(EN_PRESET, 4);                     /* a fast spin */
    host_frame();
    check("PRESETS spun fast: at most two steps a frame", set.zoom == 14u);
    settle();
    zoom(-14);
    check("PRESETS: zoom in down to 1 bar across, the cursor on screen",
          arr_vis() == 1u && arr_first() <= set.cursor && set.cursor < arr_first() + arr_vis());
    host_png("build/shots/arrange_zoom1.png");
    {
        int32_t x = arr_x(set.cursor), x1;
        zoom(5);
        x1 = arr_x(set.cursor);
        check("zooming out: the cursor stays where it was on the screen", x1 >= x - 1 && x1 <= x + 1);
        zoom(3);
    }
    host_turn(EN_SELECT, -3);
    host_frame();

    press(B_SEQ);
    check("SEQ: the Clip view", ui.view == V_CLIP);
    host_png("build/shots/clip_empty.png");
    tap_key(0);                                  /* F3: the kick pad, written at the cursor */
    check("a pad on an empty bar: a one-bar clip with the kick at 1.1.1", cur_clip() >= 0 &&
                                                                         clips[cur_clip()].n == 1u &&
                                                                         clips[cur_clip()].ev[0].tick == 0u);
    check("the pad released: the cursor on by a 1/16", ui.ccur == T16);
    tap_key(2);                                  /* G3: the snare at 1.1.2 */
    tap_key(0);                                  /* the kick at 1.1.3 */
    check("step record: snare then kick, the cursor at 1.1.4", ui.ccur == 3u * T16 &&
                                                                  clip_find((uint32_t)cur_clip(), T16, 2u * T16, 1) >= 0 &&
                                                                  clip_find((uint32_t)cur_clip(), 2u * T16, 3u * T16, 0) >= 0);
    host_turn(EN_SELECT, -1);
    host_frame();
    tap_key(0);
    check("the same pad at the cursor again: removed, the cursor stays",
          clip_find((uint32_t)cur_clip(), 2u * T16, 3u * T16, 0) < 0 && ui.ccur == 2u * T16);
    host_turn(EN_ALGO, -1);                      /* grid 1/8 */
    host_turn(EN_K3, 3);                         /* KNOB 3 on drums: no step length (a hit goes one step) */
    host_frame();
    check("ALGORITHM: the grid (1/8); KNOB 3 on drums: the step length untouched", grid_t() == 48u && ui.clen == 1u);
    host_turn(EN_SELECT, 10);                    /* to the last 1/8 of the bar */
    host_frame();
    tap_key(0);
    check("past the clip's end: the clip grows a bar, the cursor one step on", clips[cur_clip()].bars == 2u &&
                                                                                 ui.ccur == TPB);
    host_turn(EN_K2, -10);
    host_turn(EN_SELECT, -4);
    host_frame();
    check("SELECT moves back by the grid", ui.ccur == TPB - 4u * 48u);
    zoom(12);                                    /* 8 bars across */
    check("PRESETS: the view zooms out to 8 bars", span_t() == 8u * TPB);
    host_png("build/shots/clip_drums.png");

    press(B_EDIT);
    check("EDIT: the Sound view", ui.view == V_SOUND);
    host_turn(EN_K1, 5);
    host_frame();
    check("KNOB 1: the selected drum's TUNE (the kick, last pad played)", set.drum == 0u && snd.drum[0][DP_TUNE] == 69u && (dirty & DIRTY_SND));
    host_png("build/shots/sound_drums.png");
    press(B_LFO);
    check("LFO on the drum lane: its second page", ui.dpage == 1u);

    press(B_GLO);
    check("GLO tapped: the Mixer", ui.view == V_MIX && !ui.global);
    host_turn(EN_K3, 1);
    host_frame();
    check("KNOB 3 in the Mixer: the drums muted", set.mute[0] == 1u);
    host_turn(EN_K3, -1);
    host_frame();
    host_png("build/shots/mixer.png");
    host_press(B_GLO, 1);
    frames(30);
    check("GLO held: Global", ui.global);
    host_turn(EN_K1, 10);
    host_frame();
    check("Global: KNOB on TEMPO", set.bpm == 130u);
    host_png("build/shots/global.png");
    host_press(B_GLO, 0);
    host_frame();
    check("GLO released: Global gone, the Mixer stays", !ui.global && ui.view == V_MIX);
    press(B_HOME);
    check("HOME: the Arrangement", ui.view == V_ARR);
    host_png("build/shots/arrange_clip.png");
    frames(120);
    press(B_OCTUP);
    check("OCT+: the octave up, its LED lit", set.oct == 4u && host_led[panel.btn[B_OCTUP]]);
    press(B_OCTDN);

    {   /* the platform drew over the screen (UBOOT countdown): a blank screen in our background colour */
        uint32_t i;
        for (i = 0; i < 240u * 240u; i++)
            host_fb[i] = T_BG;
    }
    frames(120);                                 /* (any dialog box gone) */
    app_redraw = 1;
    host_frame();
    check("app_redraw: the whole screen drawn again", ink_rows(48, 238) > 130u && !app_redraw);

    press(B_SEQ);                                /* hold HOME: this view's help, its release goes back to it */
    host_press(B_HOME, 1);
    frames(40);
    check("HOME held: the Clip view's help", ui.help && ui.view == V_CLIP);
    lint("help", "build/shots/help.png");
    host_press(B_HOME, 0);
    host_frame();
    check("HOME released after help: still the Clip view", !ui.help && ui.view == V_CLIP);
    press(B_HOME);
    check("HOME tapped: the Arrangement", ui.view == V_ARR);

    /* everything at its widest */
    {
        uint32_t l, i, c;
        set.bpm = 240;
        set.cursor = 127;
        set.loop_a = 120;
        set.loop_b = 128;
        for (l = 0; l < NLANES; l++) {
            c = (uint32_t)clip_new(l, 8);
            for (i = 0; i < CLIPEV; i++)
                clip_add(c, i * 24u, l == L_DRUMS ? i % NDRUM : l == L_AUTO ? i % NAUTO : 30u + i % 90u, 127,
                         l == L_AUTO ? 1u + i % 5u : 48u);
            pl_new(l, c, 120, 8);
            if (l < NSLN) {
                set.mute[l] = set.solo[l] = 1;
                set.pan[l] = 0;
            }
        }
        set.lane = 1;
        toast("ALL 64 CLIPS USED - A LONG MESSAGE THAT MUST BE CUT");
        lint("Arrangement", "build/shots/wide_arrange.png");
        set.zoom = 13;
        lint("Arrangement zoomed out", "build/shots/wide_arrange_zoom.png");
        set.zoom = 0;
        set_view(V_CLIP);
        ui.roll_base = 40;
        ui.ccur = 8u * TPB - 6u;
        ui.cgrid = 4;
        ui.cspan = 0;
        lint("Clip, note cards", "build/shots/wide_clip_cards.png");
        ui.roll = 1;
        lint("Clip, piano roll", "build/shots/wide_clip_roll.png");
        ui.roll = 0;
        set.lane = 0;
        set.drum = 7;
        lint("Clip, drums", "build/shots/wide_clip_drums.png");
        ui.cspan = 20;
        ui.ccur = 0;
        lint("Clip, drums, 8 bars", "build/shots/wide_clip_drums8.png");
        set.zoom = 0;
        set_view(V_ARR);
        lint("Arrangement, 1 bar across", "build/shots/wide_arrange_zoom1.png");
        set_view(V_CLIP);
        set_view(V_SOUND);
        set.lane = 1;
        for (ui.spage = 0; ui.spage < NSPAGE; ui.spage++)
            lint("Sound, every synth page", "build/shots/wide_sound.png");
        ui.spage = 0;
        set_view(V_MIX);
        ui.msel = 12;
        lint("Mixer", "build/shots/wide_mixer.png");
        ui.global = 1;
        set.clock = CLK_TRS;
        set.countin = 1;
        lint("Global", "build/shots/wide_global.png");
        ui.global = 0;
    }
}

/* ---------------------------------------------------------------- sound --- */
static void sound(void)
{
    uint8_t *p;
    double f;
    fresh();
    set.metro = 0;
    host_render(buf, 1024);
    check("silence with nothing held", peak(buf, 1024) == 0);

    fm1_in.notes = 1u;                           /* F3: the kick pad */
    render(4096);
    check("drum lane: F3 plays the kick", peak(buf, 4096) > 3000);
    check("the pad selects the drum", set.drum == 0u);
    fm1_in.notes = 0;
    render(FS);
    render(2048);
    check("the kick ends in exact silence, the voice off", peak(buf, 2048) == 0 && !dv[0].on);
    fm1_in.notes = 1u << 4;                      /* A3: the clap */
    render(4096);
    check("A3 plays the clap", peak(buf, 4096) > 2000 && set.drum == 2u);
    fm1_in.notes = 0;
    render(FS);
    host_midi(0x90, 36, 100);                    /* MIDI on the drum lane: GM 36 */
    render(512);
    check("drum lane: MIDI GM 36 plays the kick", dv[0].on && peak(buf, 512) > 2000);
    host_midi(0x90, 40, 100);                    /* GM 40 (electric snare): the nearest, the snare */
    render(512);
    check("drum lane: MIDI GM 40 plays the snare", dv[1].on);
    host_midi(0x90, 60, 100);                    /* C4: the FM-1's own key layout, the 5th white key: open hat */
    render(512);
    check("drum lane: MIDI C4 plays the pad under the C4 key (open hat)", dv[4].on);
    render(FS);
    render(FS);

    host_turn(EN_ALGO, 1);                       /* SYN 1, a test tone: a sine, filter open, no modulation */
    host_frame();
    p = snd.syn[0];
    p[SP_WAVE1] = 3;
    p[SP_MIX] = 0;
    p[SP_NOISE] = 0;
    p[SP_CUT] = 127;
    p[SP_RES] = 0;
    p[SP_FENV] = 64;
    p[SP_LPITCH] = p[SP_LCUT] = p[SP_LPW] = 0;
    p[SP_A] = 0;
    p[SP_S] = 127;
    p[SP_R] = 0;
    p[SP_GLIDE] = 0;
    fm1_in.notes = 1u << 16;                     /* A4 */
    render(FS);
    f = pitch(buf + 2u * 4096u, FS - 4096u);
    printf("  (A4 measured %.3f Hz)\n", f);
    check("SYN 1: the A4 key sounds 440 Hz (+-0.5)", fabs(f - 440.0) < 0.5);
    check("SYN 1: a healthy level", peak(buf, FS) > 3000 && peak(buf, FS) <= 32767);
    {   /* the MASTER pot is the output level: down is silence, half way ~ -12 dB (the square), up is full again,
         * and a turn ramps (no sample-to-sample step bigger than the note's own) */
        int32_t full = peak(buf + 2u * (FS / 2u), FS / 2u), half, step = 0, step0 = 0;
        uint32_t i;
        for (i = 1; i < FS / 2u; i++)            /* the note's own largest step, the pot still */
            step0 = abs(buf[2u * (FS / 2u + i)] - buf[2u * (FS / 2u + i - 1u)]) > step0
                        ? abs(buf[2u * (FS / 2u + i)] - buf[2u * (FS / 2u + i - 1u)]) : step0;
        host_adc[FM1_ADC_MASTER] = 0;
        render(FS);
        for (i = 1; i < FS / 4u; i++)            /* the turn down: the level falls in small steps */
            step = abs(buf[2u * i] - buf[2u * (i - 1u)]) > step ? abs(buf[2u * i] - buf[2u * (i - 1u)]) : step;
        check("MASTER down: exact silence", peak(buf + 2u * (FS / 2u), FS / 2u) == 0);
        check("MASTER: turning it ramps, no click", step <= step0);
        host_adc[FM1_ADC_MASTER] = 512;
        render(FS);
        half = peak(buf + 2u * (FS / 2u), FS / 2u);
        printf("  (MASTER: full %d, half way %d)\n", (int)full, (int)half);
        check("MASTER half way: ~ -12 dB", half > full * 22 / 100 && half < full * 28 / 100);
        host_adc[FM1_ADC_MASTER] = 1023;
        render(FS);
        check("MASTER up: full level again", abs(peak(buf + 2u * (FS / 2u), FS / 2u) - full) <= full / 100);
        fm1_in.notes = 0;
        frames(70);                              /* the gauge's second over */
        check("MASTER held still: no gauge", !master_on());
        host_adc[FM1_ADC_MASTER] = 1022;         /* the converter's last bit: not a turn */
        frames(20);
        check("MASTER: a jitter of one step shows nothing", !master_on());
        host_adc[FM1_ADC_MASTER] = 700;
        frames(40);                              /* (the smoothing settles: ~0.6 s) */
        check("MASTER turned: its gauge in the bar", master_on() && master_shown > 2700 && master_shown < 2900);
        lint("the MASTER gauge", "build/shots/master_gauge.png");
        frames(90);
        check("MASTER: the gauge goes after a second", !master_on());
        host_adc[FM1_ADC_MASTER] = 1023;
        frames(70);
        fm1_in.notes = 1u << 16;
    }
    fm1_in.notes = 0;
    render(4096);
    render(1024);
    check("released: exact silence, the voice idle", peak(buf, 1024) == 0 && sv[0].ast == 0u);

    host_midi(0x90, 57, 100);                    /* A3 over USB-MIDI: the selected lane plays it */
    render(FS / 2u);
    f = pitch(buf + 2u * 4096u, FS / 2u - 4096u);
    check("MIDI A3 on the selected lane: 220 Hz (+-1)", fabs(f - 220.0) < 1.0);
    host_midi(0x80, 60, 0);
    render(2048);
    check("another note's off: A3 goes on", peak(buf + 2u * 1024u, 1024) > 3000);
    host_midi(0x90, 57, 0);
    render(4096);
    render(1024);
    check("note-on velocity 0: off, silence", peak(buf, 1024) == 0);
    host_midi(0x99, 38, 100);                    /* ch 10 with SYN 1 selected: the drums, not a low synth note */
    render(512);
    check("MIDI ch 10 plays the drums whatever lane is selected", dv[1].on && sv[0].ast == 0u);
    host_midi(0x89, 38, 0);
    render(FS);
    render(1024);
    check("after the ch 10 snare: silence again", peak(buf, 1024) == 0);
    host_midi(0x90, 64, 100);
    render(2048);
    midi_in_overflow = 1;
    render(8192);
    render(1024);
    check("MIDI ring overflow: every note released", peak(buf, 1024) == 0 && !midi_in_overflow);
    fm1_in.notes = 1u << 16;
    render(2048);
    app_audio_stop();
    host_render(buf, 1024);
    check("app_audio_stop: silent at once", peak(buf, 1024) == 0);
    fm1_in.notes = 0;
    render(1024);
}

/* --------------------------------------------------------- arrangement --- */
static void arrangement(void)
{
    int c;
    uint32_t i, tick;
    fresh();
    set.metro = 0;
    c = clip_new(L_DRUMS, 1);
    clip_add((uint32_t)c, 0, 0, 120, 0);         /* a kick on the one */
    pl_new(L_DRUMS, (uint32_t)c, 0, 1);
    press(B_PLAY);
    render(4096);
    check("PLAY: the transport runs, the kick on bar 1 sounds", sq.playing && peak(buf, 4096) > 3000);
    check("MIDI out: start, then clock", out_has(PKT(0xFA, 0)) && sq.clock_out > 0u);
    sq.clock_out = 0;
    render(FS / 4u);
    check("MIDI out: 24 clocks a quarter (0.25 s at 120 BPM: ~12)", sq.clock_out >= 11u && sq.clock_out <= 14u);
    check("the playhead moved", sq.pos > TPQ / 2u);
    press(B_PLAY);
    render(1024);
    check("PLAY again: stopped", !sq.playing);
    host_turn(EN_SELECT, 2);                     /* the cursor on bar 3 */
    host_frame();
    press(B_PLAY);
    render(CTL);
    check("PLAY starts from the cursor (bar 3)", sq.playing && sq.pos / TPB == 2u);
    for (i = 0; i < 4u; i++)                     /* 4.5 s: bars 3-4, the loop's end, then bars 1-2 again */
        render(FS);
    render(FS / 2u);
    check("the loop (bars 1-4) wraps at its end: back in bar 1 or 2", sq.playing && sq.pos < 2u * TPB);
    press(B_PLAY);
    render(1024);
    host_turn(EN_SELECT, 4);                     /* bar 7: after the loop */
    host_frame();
    press(B_PLAY);
    for (i = 0; i < 2u; i++)
        render(FS);
    check("started after the loop: plays on (bar 8), no jump back", sq.playing && sq.pos / TPB == 7u);
    press(B_PLAY);
    render(1024);
    host_turn(EN_SELECT, -4);
    host_frame();

    /* a take: REC armed, PLAY, the snare pad in the middle of beat 2 */
    host_turn(EN_SELECT, -2);
    host_frame();
    while (host_midi_out(&(uint32_t){0}))
        ;
    press(B_REC);
    check("REC: armed, its LED lit", sq.rec && host_led[panel.btn[B_REC]]);
    press(B_PLAY);
    render(CTL);                                 /* the transport starts in the next block */
    while (sq.pos < TPQ + 30u)                   /* beat 2 + 30 ticks: quantized to the 1/16 at +24 */
        render(CTL);
    tick = sq.pos;
    fm1_in.notes = 1u << 2;                      /* G3: the snare */
    render(2048);
    fm1_in.notes = 0;
    render(2048);
    check("MIDI out: the snare on channel 10 (GM 38)", out_has(PKT(0x99, 38)));
    {
        int e = clip_find((uint32_t)c, 0, TPB, 1);
        check("the take: the snare written into the clip", e >= 0);
        if (e >= 0)
            check("the take: quantized to the nearest 1/16", clips[c].ev[e].tick % T16 == 0u &&
                                                                 (int)clips[c].ev[e].tick - (int)tick <= (int)T16 / 2 &&
                                                                 (int)tick - (int)clips[c].ev[e].tick <= (int)T16 / 2);
    }
    /* a synth take on SYN 2 in bar 2: a new clip there, the note's length as held */
    host_turn(EN_ALGO, 2);
    host_frame();
    while (sq.pos / TPB != 1u)
        render(CTL);
    fm1_in.notes = 1u << 7;                      /* C4 */
    render(FS / 2u);                             /* half a second: a quarter at 120 BPM = 96 ticks */
    fm1_in.notes = 0;
    render(2048);
    {
        int p = pl_at(2, 1);
        check("SYN 2 take: a new clip in bar 2", p >= 0);
        if (p >= 0) {
            const clip_t *k = &clips[arr.pl[2][p].clip - 1u];
            check("SYN 2 take: the note C4, held ~a quarter (96 +-8 ticks)", k->n == 1u && k->ev[0].key == 60u &&
                                                                                abs((int)k->ev[0].len - 96) <= 8);
        }
    }
    press(B_PLAY);
    press(B_REC);
    render(1024);
    for (i = 0; i < NSYN; i++)
        check("stopped: no synth note left hanging", i > 0u || (sv[0].n == 0u && sv[1].n == 0u));

    /* copy, paste linked, make unique, delete */
    host_turn(EN_ALGO, -2);                      /* the drums, the cursor on bar 1 */
    host_frame();
    host_press(B_HOME, 1);
    host_frame();
    press(B_SEQ);
    host_press(B_HOME, 0);
    host_frame();
    host_turn(EN_SELECT, 5);
    host_frame();
    host_press(B_HOME, 1);
    host_frame();
    press(B_PLAY);
    host_press(B_HOME, 0);
    host_frame();
    check("HOME+SEQ, HOME+PLAY: pasted at bar 6, linked", pl_at(0, 5) >= 0 && clip_users((uint32_t)c) == 2);
    host_press(B_HOME, 1);
    host_frame();
    press(B_REC);
    host_press(B_HOME, 0);
    host_frame();
    check("HOME+REC: made unique", clip_users((uint32_t)c) == 1 && cur_clip() != c && cur_clip() >= 0);
    host_press(B_HOME, 1);
    host_frame();
    press(B_SAVE);
    check("HOME+SAVE once: asks to confirm, nothing deleted (no loader)", pl_at(0, 5) >= 0 && ui.del_armed && !ui.songs);
    press(B_SAVE);
    host_press(B_HOME, 0);
    host_frame();
    check("HOME+SAVE twice: deleted, its clip free again", pl_at(0, 5) < 0);
    host_png("build/shots/arrange_take.png");
}

/* the tick a hit on the second 16th (tick 24) sounds at, with this swing */
static double swung_tick(uint32_t swing)
{
    int c;
    uint32_t i;
    fresh();
    set.metro = 0;
    set.swing = (uint8_t)swing;
    c = clip_new(L_DRUMS, 1);
    clip_add((uint32_t)c, T16, 1, 120, 0);
    pl_new(L_DRUMS, (uint32_t)c, 0, 1);
    press(B_PLAY);
    render(FS / 2u);                             /* half a second: a quarter at 120 BPM */
    press(B_PLAY);
    for (i = 0; i < FS / 2u; i++)
        if (buf[2u * i] || buf[2u * i + 1u])
            return (double)i * 120.0 * TPQ / (FS * 60.0);
    return -1.0;
}

/* a take is as long as the recording: rests at its end and between notes kept, a note held over bar lines and
 * through STOP kept whole, STOP just after a downbeat adding no empty bar */
static void play_to(uint32_t tick)               /* the transport on until the song reaches tick (at most ~30 s); a
                                                  * block first, so a PLAY just pressed has started (the position
                                                  * may still be the last run's) */
{
    uint32_t i = 0;
    do
        render(CTL * 8u);
    while (sq.pos < tick && ++i < 6000u);
}
/* The AUTO lane (v0.6): step locks in its Clip view, playback into the FX and levels (chased at a jump, released
 * at a stop and where no clip is), the hand winning while it turns, a take of HOME + knob moves, THE TABLE, the sound
 * views kept from it, a v0.5 arrangement record */
static uint32_t voices_on(uint32_t l);
static void power_cycle(void);
static void auto_lane(void)
{
    int c, p;
    uint32_t i, n, ok, was;
    fresh();
    set.metro = 0;
    set.countin = 0;
    set.loop_a = set.loop_b = 0;
    set.lane = L_AUTO;
    set.cursor = 0;
    set_view(V_CLIP);
    check("AUTO lane: the Clip view opens on it", ui.view == V_CLIP && set.lane == L_AUTO);
    ui.atgt = AT_GLITCH;
    tap_key(0);                                  /* stopped: a key locks the target at the cursor */
    c = cur_clip();
    check("AUTO: a key makes a clip and locks GLITCH at the cursor (its value, off)",
          c >= 0 && clips[c].lane == L_AUTO && clips[c].n == 1u && clips[c].ev[0].key == AT_GLITCH &&
              clips[c].ev[0].len == 1u && ui.ccur == grid_t());
    host_turn(EN_K1, 1);                         /* KNOB 1: the next target */
    host_frame();
    check("AUTO: KNOB 1 picks the target (FILTER)", ui.atgt == AT_FILTER);
    ui.ccur = 0;
    host_turn(EN_K2, -10);                       /* KNOB 2: FILTER's lock at the cursor, from the knob's 64 */
    host_frame();
    i = (uint32_t)clip_find((uint32_t)c, 0, grid_t(), AT_FILTER);
    printf("  (FILTER lock: %d)\n", (int)i >= 0 ? (int)clips[c].ev[i].len - 1 : -1);
    check("AUTO: KNOB 2 locks FILTER at the cursor, 64 - 20 = 44", (int)i >= 0 && clips[c].ev[i].len == 45u);
    host_turn(EN_K1, 4);
    host_frame();
    ui.ccur = (uint16_t)(2u * TPBEAT);
    host_turn(EN_K2, -15);
    host_frame();
    ui.pop_until = 0;
    ui.atgt = AT_FILTER;
    lint("Clip view, the AUTO lane's locks", "build/shots/auto_clip.png");
    ui.atgt = AT_LVL0 + 1u;
    ui.pop_until = 0;
    lint("Clip view, the AUTO lane's level page", "build/shots/auto_clip_levels.png");
    ui.ccur = 0;
    ui.atgt = AT_GLITCH;
    tap_key(0);
    check("AUTO: the same key again takes the lock out", clip_find((uint32_t)c, 0, grid_t(), AT_GLITCH) < 0);
    host_press(B_HOME, 1);                       /* its help */
    frames(40);
    check("AUTO: HOME held, its own help", ui.help && help_rows(&n) == HELP_AUTO);
    lint("the AUTO clip's help", "build/shots/auto_help.png");
    host_press(B_HOME, 0);
    frames(2);
    set_view(V_ARR);
    lint("Arrangement with an AUTO clip", "build/shots/auto_arrange.png");
    press(B_EDIT);
    check("AUTO lane: EDIT does not open the Sound view (no sound)", ui.view == V_ARR);
    fm1_in.notes = 1u;                           /* the keys on the AUTO lane: no note */
    render(2048);
    fm1_in.notes = 0;
    check("AUTO lane: a key plays nothing", !voices_on(0) && !dv[0].on && peak(buf, 2048) == 0);
    render(2048);

    /* playback: FILTER 20 at the bar's start, SYN 1's level 40 on beat 3; a one-bar loop */
    fresh();
    set.metro = 0;
    c = clip_new(L_AUTO, 1);
    clip_add((uint32_t)c, 0, AT_FILTER, 127, 21);
    clip_add((uint32_t)c, 2u * TPBEAT, AT_LVL0 + 1u, 127, 41);
    pl_new(L_AUTO, (uint32_t)c, 0, 1);
    set.loop_a = 0;
    set.loop_b = 1;
    press(B_PLAY);
    play_to(TPBEAT);
    check("AUTO playing: FILTER at its lock (20), the level not yet", auto_v[AT_FILTER] == 20u && pfx_eff(1) == 20u &&
                                                                   auto_v[AT_LVL0 + 1u] == 0xFFu);
    play_to(2u * TPBEAT + 24u);
    render(CTL * 64u);
    check("AUTO playing: SYN 1's level at its lock (40), the mix gliding there", auto_v[AT_LVL0 + 1u] == 40u &&
                                                                                lvl_s[1] > 39.0f && lvl_s[1] < 41.0f);
    for (i = 0, was = 0; i < 4000u && !(was && sq.pos > 4u && sq.pos < TPBEAT); i++) {   /* round the loop */
        was |= sq.pos > 3u * TPBEAT;
        render(CTL * 4u);
    }
    printf("  (round the loop: was %u, pos %u, level %u, filter %u)\n", (unsigned)was, (unsigned)sq.pos,
           (unsigned)auto_v[AT_LVL0 + 1u], (unsigned)auto_v[AT_FILTER]);
    check("AUTO: round the loop it chases (the level's lock is after the start: the fader's again)",
          was && auto_v[AT_LVL0 + 1u] == 0xFFu && auto_v[AT_FILTER] == 20u);
    for (i = 0, was = 0; i < 4000u && !(was && sq.pos > 4u && sq.pos < TPBEAT); i++) {
        auto_live(AT_FILTER, 90);                /* the hand, turning on through the lock */
        was |= sq.pos > 3u * TPBEAT;
        render(CTL * 4u);
    }
    check("AUTO: a target turned by hand is left alone (the knob's)", auto_v[AT_FILTER] == 0xFFu);
    frames(30);                                  /* let go */
    for (i = 0, was = 0; i < 4000u && !(was && sq.pos > 4u && sq.pos < TPBEAT); i++) {
        was |= sq.pos > 3u * TPBEAT;
        render(CTL * 4u);
    }
    check("AUTO: let go, the lane has it again at its next lock", auto_v[AT_FILTER] == 20u);
    press(B_PLAY);
    render(2048);
    for (i = 0, ok = 1; i < NAUTO; i++)
        ok &= auto_v[i] == 0xFFu;
    check("AUTO: a stop gives every target back to the knobs and faders", ok && pfx_eff(1) == pfx_req[1]);

    /* THE TABLE: the AUTO lane's slot */
    TBL(L_AUTO, 0) = (uint8_t)(c + 1);
    set.tq = TQ_NOW;
    set_view(V_TBL);
    lint("THE TABLE with the AUTO lane's slot", "build/shots/auto_table.png");
    press(B_PLAY);
    render(2048);
    tb_queue(L_AUTO, 1);
    render(CTL * 64u);
    check("THE TABLE: the AUTO lane's slot plays its clip (FILTER 20)", sq.tb_mode[L_AUTO] == TBM_CLIP &&
                                                                      auto_v[AT_FILTER] == 20u);
    press(B_PLAY);
    render(2048);
    set_view(V_ARR);

    /* a take: HOME + KNOB 2 moved with the AUTO lane selected, REC armed */
    fresh();
    set.metro = 0;
    set.countin = 0;
    set.loop_a = set.loop_b = 0;
    set.lane = L_AUTO;
    press(B_REC);
    press(B_PLAY);
    render(4096);
    host_press(B_HOME, 1);
    host_frame();
    for (i = 0; i < 6u; i++) {
        host_turn(EN_K2, -4);
        host_frame();
        render(CTL * 64u);
    }
    host_press(B_HOME, 0);
    host_frame();
    press(B_PLAY);
    render(2048);
    press(B_REC);
    p = pl_at(L_AUTO, 0);
    for (i = 0, n = 0; p >= 0 && i < clips[arr.pl[L_AUTO][p].clip - 1u].n; i++)
        n += clips[arr.pl[L_AUTO][p].clip - 1u].ev[i].key == AT_FILTER;
    check("AUTO take: HOME + KNOB 2 written into the AUTO lane at the playhead (FILTER moves)",
          p >= 0 && n >= 3u && clips[arr.pl[L_AUTO][p].clip - 1u].lane == L_AUTO);
    check("AUTO take: nothing on the other lanes", pl_at(0, 0) < 0 && pl_at(1, 0) < 0);
    pfx_all_off();
    frames(30);

    /* a v0.5 arrangement record (five lanes) loads, the AUTO lane empty */
    fresh();
    c = clip_new(1, 1);
    clip_add((uint32_t)c, 0, 60, 100, 24);
    pl_new(1, (uint32_t)c, 2, 1);
    model_save();
    store_save(SLOT_ARR, APP_ID, &arr, (uint32_t)ARR_V5_SIZE);
    power_cycle();
    check("a v0.5 arrangement record: its placements kept, the AUTO lane empty",
          pl_at(1, 2) >= 0 && pl_at(L_AUTO, 0) < 0);
}

static void rec_length(void)
{
    int p, p3;
    fresh();
    set.metro = 0;
    set.loop_a = set.loop_b = 0;                 /* no loop: the song runs on */
    host_turn(EN_ALGO, 1);                       /* SYN 1 */
    host_frame();
    press(B_REC);
    press(B_PLAY);
    play_to(TPQ / 2u);
    fm1_in.notes = 1u << 7;                      /* C4 for an eighth, then four bars of rest */
    play_to(TPQ);
    fm1_in.notes = 0;
    play_to(2u * TPB + TPQ);                     /* (a note in bar 3, after a bar of rest) */
    fm1_in.notes = 1u << 9;
    play_to(2u * TPB + 2u * TPQ);
    fm1_in.notes = 0;
    play_to(4u * TPB + TPQ / 3u);                /* STOP a moment after bar 5's downbeat */
    press(B_PLAY);
    render(2048);
    p = pl_at(1, 0);
    p3 = pl_at(1, 2);
    check("take: the rest bar in the middle kept (one clip, bars 1..3)", p >= 0 && p == p3);
    check("take: the empty bar at the end removed (3 bars, not 4)", p >= 0 && arr.pl[1][p].len == 3u &&
                                                                      clips[arr.pl[1][p].clip - 1u].bars == 3u);
    check("take: STOP just after a downbeat adds no empty bar", pl_at(1, 4) < 0 && pl_at(1, 3) < 0);
    press(B_REC);
    host_frame();

    fresh();                                     /* STOP late in the bar after the last note */
    set.metro = 0;
    set.loop_a = set.loop_b = 0;
    host_turn(EN_ALGO, 1);
    host_frame();
    press(B_REC);
    press(B_PLAY);
    play_to(TPQ / 2u);
    fm1_in.notes = 1u << 7;                      /* a note in bar 1 and one in bar 2 */
    play_to(TPQ);
    fm1_in.notes = 0;
    play_to(TPB + TPQ / 2u);
    fm1_in.notes = 1u << 9;
    play_to(TPB + TPQ);
    fm1_in.notes = 0;
    play_to(3u * TPB + 3u * TPQ);                /* STOP on beat 4 of bar 4: two empty bars at the end */
    press(B_PLAY);
    render(2048);
    p = pl_at(1, 0);
    check("take: STOP late, the empty bars at the end removed (2 bars)",
          p >= 0 && arr.pl[1][p].len == 2u && clips[arr.pl[1][p].clip - 1u].bars == 2u && pl_at(1, 2) < 0);
    press(B_REC);
    host_frame();

    fresh();                                     /* a note held over two bar lines and through STOP */
    set.metro = 0;
    set.loop_a = set.loop_b = 0;
    host_turn(EN_ALGO, 1);
    host_frame();
    press(B_REC);
    press(B_PLAY);
    play_to(TPQ);
    fm1_in.notes = 1u << 7;
    play_to(2u * TPB + 2u * TPQ);                /* held to the middle of bar 3 */
    press(B_PLAY);                               /* STOP, still held */
    render(2048);
    fm1_in.notes = 0;
    render(2048);
    p = pl_at(1, 0);
    {
        const clip_t *k = p >= 0 ? &clips[arr.pl[1][p].clip - 1u] : 0;
        uint32_t want = 2u * TPB + TPQ;          /* from beat 2 of bar 1 to the middle of bar 3 */
        if (k && k->n)
            printf("  (held note: %u ticks, the clip %u bars)\n", (unsigned)k->ev[0].len, (unsigned)k->bars);
        check("take: a note held through STOP is recorded", k && k->n == 1u && k->ev[0].key == 60u);
        check("take: ... its whole length, the clip long enough (3 bars)",
              k && k->n == 1u && k->bars == 3u && abs((int)k->ev[0].len - (int)want) <= (int)TPQ / 4);
    }
    press(B_REC);
    host_frame();

    fresh();                                     /* the loop (bars 1..4, the default): a note in bar 1, rests after */
    set.metro = 0;
    host_turn(EN_ALGO, 1);
    host_frame();
    press(B_REC);
    press(B_PLAY);
    play_to(TPQ / 2u);
    fm1_in.notes = 1u << 7;
    play_to(TPQ);
    fm1_in.notes = 0;
    play_to(4u * TPB - TPQ);                     /* into bar 4's last beat; the loop then wraps */
    while (sq.pos > TPB)
        render(CTL * 8u);
    play_to(TPB + TPQ);                          /* a beat into the second pass */
    press(B_PLAY);
    render(2048);
    p = pl_at(1, 0);
    check("take in a loop: the whole loop (4 bars, one clip), not just the bar played",
          p >= 0 && arr.pl[1][p].len == 4u && clips[arr.pl[1][p].clip - 1u].bars == 4u && pl_at(1, 3) == p);
    press(B_REC);
    host_frame();
}

/* the last of SPEC's SOON: the metronome from anywhere, POLY and the shared voices, undo of the last take, the
 * count-in, MIDI clock in */
static void combo_press(uint32_t b);
static void load_demo(void);
static uint32_t voices_on(uint32_t l)            /* lane l's voices sounding (not releasing) */
{
    uint32_t s, n = 0;
    for (s = 0; s < NVOICE; s++)
        n += sv[s].lane == l && (sv[s].ast == 1u || sv[s].ast == 2u);
    return n;
}
static uint32_t live_events(int c)
{
    uint32_t k, n = 0;
    for (k = 0; c >= 0 && k < clips[c].n; k++)
        n += clips[c].ev[k].vel != 0u;
    return n;
}
static void finish_features(void)
{
    uint32_t i, n, s, ok;
    int c, p;
    /* the metronome, from any view */
    fresh();
    n = set.metro;
    combo_press(B_LFO);
    check("HOME+LFO: the metronome on/off from any view, a stamp says so", set.metro == !n && fm1_ms < ui.pop_until);
    combo_press(B_LFO);
    check("HOME+LFO again: back", set.metro == n);

    /* a new song: HOME+EDIT twice. Nothing of the last song carries over (its sounds, mixer, FX, tempo); the unit's
     * setup stays */
    load_demo();                                 /* the demo: a song to clear */
    for (n = 0, i = 0; i < NCLIPS; i++)
        n += clips[i].used;
    {
        uint8_t ch3 = 0;
        set.lvl[2] = 40;                         /* the last song's mixer, FX and setup */
        set.pan[1] = 10;
        set.mute[3] = 1;
        set.lfx[1][1] = 90;
        set.dly[1] = 100;
        set.rev[0] = 20;
        set.swing = 66;
        set.ch[3] = 12;
        set.key_vel = 77;
        ch3 = set.ch[3];
        pfxv[PFX_GLITCH] = 2;
        pfx_publish();
        dirty = 0;
        combo_press(B_EDIT);
        check("HOME+EDIT: asks first (red tape), nothing cleared yet", n > 0u && pop_tape() && clips[0].used);
        combo_press(B_EDIT);
        for (ok = 1, i = 0; i < NCLIPS; i++)
            ok &= !clips[i].used;
        for (s = 0; s < NLANES; s++)
            for (i = 0; i < NPLACE; i++)
                ok &= !arr.pl[s][i].clip;
        check("HOME+EDIT again: every clip and placement gone, the loop 1..4, a stamp",
              ok && set.loop_a == 0u && set.loop_b == 4u && ui.pop_good && ui.view == V_ARR);
        {
            static snd_t fresh_snd;
            static snd_t now;
            memcpy(&now, &snd, sizeof now);
            snd_defaults();
            memcpy(&fresh_snd, &snd, sizeof fresh_snd);
            memcpy(&snd, &now, sizeof snd);
            check("new song: the default sounds (not the demo's), 120 BPM, no swing, the whole project marked",
                  !memcmp(&fresh_snd, &snd, sizeof snd) && set.bpm == 120u && set.swing == 50u &&
                      dirty == (~0u >> 13));
        }
        check("new song: the mixer and FX at their defaults, the performance FX off",
              set.lvl[2] == 100u && set.pan[1] == 64u && !set.mute[3] && set.lfx[1][1] == FXPAR[5].def &&
                  set.dly[1] == FXPAR[1].def && set.rev[0] == FXPAR[9].def && set.rsend[3] == FXPAR[8].def &&
                  !pfx_any() && !set.arp[2][ARP_ON]);
        check("new song: the unit's setup kept (MIDI channels, key velocity)", set.ch[3] == ch3 && set.key_vel == 77u);
        frames(30);
        press(B_PLAY);
        render(FS / 4u);
        press(B_PLAY);
        check("new song: plays (empty), no crash", sq.pos > 0u || !sq.playing);
    }

    /* the Mixer's and the FX view's HOME+EDIT twice: their reset, the song kept */
    load_demo();
    set_view(V_MIX);
    set.lvl[1] = 20;
    set.solo[2] = 1;
    set.lfx[2][0] = 90;
    pfxv[PFX_THROW] = 60;
    pfx_publish();
    combo_press(B_EDIT);
    check("Mixer, HOME+EDIT: asks first, nothing reset yet", pop_tape() && set.lvl[1] == 20u);
    combo_press(B_EDIT);
    check("Mixer, HOME+EDIT again: levels, pans, mute and solo reset, the performance FX off, the FX kept",
          set.lvl[1] == 100u && !set.solo[2] && !pfx_any() && set.lfx[2][0] == 90u && clips[0].used &&
              ui.view == V_MIX);
    lint("Mixer after its reset", "build/shots/mixer_reset.png");
    set_view(V_FX);
    set.rsend[2] = 99;
    combo_press(B_EDIT);
    combo_press(B_EDIT);
    check("FX, HOME+EDIT twice: every lane's FX and sends, the delay and reverb at their defaults, the song kept",
          set.lfx[2][0] == FXPAR[4].def && set.rsend[2] == FXPAR[8].def && clips[0].used && ui.view == V_FX);

    /* POLY */
    fresh();
    set.metro = 0;
    host_turn(EN_ALGO, 1);                       /* SYN 1 */
    host_frame();
    snd_load_preset(1, 2);                       /* PAD */
    snd_load_preset(2, 2);
    snd.syn[0][SP_MODE] = snd.syn[1][SP_MODE] = 1;
    snd.syn[0][SP_R] = snd.syn[1][SP_R] = 30;
    host_midi(0x90, 60, 100);
    host_midi(0x90, 64, 100);
    host_midi(0x90, 67, 100);
    render(2048);
    check("POLY: a chord of three, three voices", voices_on(0) == 3u);
    host_midi(0x90, 71, 100);
    host_midi(0x90, 74, 100);
    host_midi(0x90, 77, 100);
    render(2048);
    for (ok = 1, s = 0; s < NVOICE; s++)
        if (sv[s].lane == 0u && (sv[s].ast == 1u || sv[s].ast == 2u))
            ok &= sv[s].note == 67u || sv[s].note == 71u || sv[s].note == 74u || sv[s].note == 77u;
    check("POLY: four voices a lane at most, the oldest notes give way", voices_on(0) == 4u && ok);
    host_turn(EN_ALGO, 1);                       /* SYN 2, while SYN 1 holds its four */
    host_frame();
    host_midi(0x90, 48, 100);
    host_midi(0x90, 52, 100);
    host_midi(0x90, 55, 100);
    render(2048);
    check("POLY: two lanes share the eight voices (SYN 2 three, SYN 1 gives one)",
          voices_on(1) == 3u && voices_on(0) == 3u);
    for (i = 0; i < 12u; i++) {
        static const uint8_t NOTES[12] = {60, 64, 67, 71, 74, 77, 48, 52, 55, 0, 0, 0};
        if (NOTES[i])
            host_midi(0x80, NOTES[i], 0);
    }
    render(FS);
    render(FS);
    render(4096);
    check("POLY: let go, exact silence, every voice idle", peak(buf, 4096) == 0 && voices_on(0) + voices_on(1) == 0u);
    c = clip_new(1, 1);                          /* a chord in a clip plays as a chord */
    pl_new(1, (uint32_t)c, 0, 1);
    clip_add((uint32_t)c, 0, 60, 100, TPB / 2u);
    clip_add((uint32_t)c, 0, 64, 100, TPB / 2u);
    clip_add((uint32_t)c, 0, 67, 100, TPB / 2u);
    set.loop_a = set.loop_b = 0;
    press(B_PLAY);
    render(4096);
    check("POLY: a clip's chord plays all its notes", voices_on(0) == 3u);
    press(B_PLAY);
    render(FS);

    /* undo of the last take */
    fresh();
    set.metro = 0;
    set.loop_a = set.loop_b = 0;
    host_turn(EN_ALGO, 1);
    host_frame();
    press(B_REC);
    press(B_PLAY);
    play_to(TPQ);
    fm1_in.notes = 1u << 7;
    play_to(2u * TPQ);
    fm1_in.notes = 0;
    play_to(2u * TPB + TPQ);
    press(B_PLAY);
    render(2048);
    p = pl_at(1, 0);
    check("undo: a take made a clip", p >= 0);
    frames(30);
    press(B_REC);
    press(B_REC);                                /* twice: undo */
    check("REC twice: the take undone, its clip gone, the clip free", pl_at(1, 0) < 0 && ui.pop_good &&
                                                                     (p < 0 || !clips[arr.pl[1][p].clip].used));
    frames(30);
    press(B_REC);                                /* (disarmed) */
    c = clip_new(1, 1);                          /* an overdub into a clip that was there */
    pl_new(1, (uint32_t)c, 0, 1);
    clip_add((uint32_t)c, 0, 60, 100, 24);
    frames(30);
    press(B_REC);
    press(B_PLAY);
    play_to(TPQ / 2u);
    play_to(2u * TPQ);
    fm1_in.notes = 1u << 9;
    play_to(2u * TPQ + 30u);
    fm1_in.notes = 0;
    play_to(TPB - TPQ / 2u);
    press(B_PLAY);
    render(2048);
    check("undo: the overdub added its note", live_events(c) == 2u && clips[c].bars == 1u);
    frames(30);
    press(B_REC);
    press(B_REC);
    check("REC twice: the clip as it was before the take (its one note)",
          live_events(c) == 1u && clips[c].ev[0].key == 60u && pl_at(1, 0) >= 0);
    frames(30);
    press(B_REC);
    press(B_REC);
    check("REC twice again: nothing more to undo", live_events(c) == 1u && !ui.pop_good);
    frames(30);

    /* the count-in */
    fresh();
    set.metro = 0;
    set.countin = 1;
    set.loop_a = set.loop_b = 0;
    host_turn(EN_ALGO, 1);
    host_frame();
    press(B_REC);
    press(B_PLAY);
    render(4096);
    check("COUNT-IN: REC + PLAY, a bar of clicks first; the song waits, nothing recorded yet",
          sq.count > 0u && sq.pos == 0u && !recording() && peak(buf, 4096) > 500);
    host_frame();
    play_to(TPQ);
    check("COUNT-IN: then the song runs, recording", sq.count == 0u && recording() && sq.pos >= TPQ);
    press(B_PLAY);
    press(B_REC);
    set.countin = 0;

    /* the take's pre-roll: a first hit a little early is recorded on the take's first tick, not lost */
    fresh();
    set.metro = 0;
    set.countin = 1;
    set.loop_a = set.loop_b = 0;
    press(B_REC);
    press(B_PLAY);
    host_render(buf, CTL);                       /* the count-in starts */
    for (i = 0; sq.count > 10u && i < 20000u; i++)   /* to ~50 ms before its end */
        host_render(buf, CTL);
    fm1_in.notes |= 1u;                          /* the kick pad, early */
    host_render(buf, CTL);
    fm1_in.notes &= ~1u;
    play_to(TPQ);
    c = pl_at(L_DRUMS, 0) >= 0 ? (int)arr.pl[L_DRUMS][pl_at(L_DRUMS, 0)].clip - 1 : -1;
    check("pre-roll: a kick ~50 ms before the count-in ends goes in on 1.1.1",
          c >= 0 && live_events(c) == 1u && clip_find((uint32_t)c, 0, 1, 0) >= 0);
    press(B_PLAY);
    press(B_REC);
    set.countin = 0;

    fresh();
    set.metro = 0;
    set.loop_a = set.loop_b = 0;
    press(B_REC);
    fm1_in.notes |= 1u;                          /* the pad a moment before PLAY reaches the transport */
    host_render(buf, CTL * 8u);
    fm1_in.notes &= ~1u;
    host_render(buf, CTL * 8u);
    press(B_PLAY);
    play_to(TPQ);
    c = pl_at(L_DRUMS, 0) >= 0 ? (int)arr.pl[L_DRUMS][pl_at(L_DRUMS, 0)].clip - 1 : -1;
    check("pre-roll: a pad struck together with PLAY (seen ~45 ms before it) is the take's first note",
          c >= 0 && live_events(c) == 1u && clip_find((uint32_t)c, 0, 1, 0) >= 0);
    press(B_PLAY);
    press(B_REC);

    fresh();
    set.metro = 0;
    set.loop_a = set.loop_b = 0;
    press(B_REC);
    fm1_in.notes |= 1u;
    host_render(buf, CTL * 4u);
    fm1_in.notes &= ~1u;
    render(CTL * 704u);                          /* ~510 ms later: too long before to belong to the take */
    press(B_PLAY);
    play_to(TPQ);
    check("pre-roll: a pad half a second before PLAY is not recorded", pl_at(L_DRUMS, 0) < 0);
    press(B_PLAY);
    press(B_REC);

    /* step record on an empty bar with the cursor past its first step: the note where the cursor is */
    fresh();
    press(B_SEQ);
    check("step record: the Clip view of an empty bar", ui.view == V_CLIP && cur_clip() < 0 && ui.ccur == 0u);
    host_turn(EN_SELECT, 8);                     /* 1/16 grid: the cursor on beat 3 */
    host_frame();
    tap_key(2);                                  /* the snare pad */
    check("a pad on an empty bar with the cursor on beat 3: the new clip's snare on beat 3, not on 1",
          set.lane == L_DRUMS && cur_clip() >= 0 && clips[cur_clip()].n == 1u &&
          clips[cur_clip()].ev[0].tick == 8u * T16 && ui.ccur == 9u * T16);
    press(B_SEQ);

    /* MIDI clock in */
    fresh();
    set.metro = 0;
    set.loop_a = set.loop_b = 0;
    set.clock = CLK_USB;
    host_midi(0xFA, 0, 0);                       /* START */
    render(CTL);
    check("CLOCK IN (USB): START plays from the top", sq.playing && sq.pos == 0u);
    for (i = 0; i < 24u; i++) {                  /* a quarter at 120 BPM: a clock every ~919 samples */
        host_midi(0xF8, 0, 0);
        render(CTL * 29u);
    }
    check("CLOCK IN: 24 clocks move the song a quarter (96 ticks)", sq.pos == TPQ);
    host_frame();
    printf("  (clock in: %u BPM, %u samples a clock, FS %u)\n", (unsigned)set.bpm, (unsigned)sq.ext_dt, (unsigned)FS);
    check("CLOCK IN: its tempo becomes the song's (~120 BPM)", set.bpm >= 117u && set.bpm <= 123u);
    host_midi(0xFC, 0, 0);
    render(CTL);
    check("CLOCK IN: STOP stops", !sq.playing);
    host_midi(0xF2, 16, 0);                      /* SONG POSITION: 16 sixteenths, bar 2 */
    render(CTL);
    check("CLOCK IN: SONG POSITION moves it while stopped", sq.pos == TPB);
    host_midi(0xFB, 0, 0);
    render(CTL);
    check("CLOCK IN: CONTINUE plays on from there", sq.playing && sq.pos == TPB);
    host_midi(0xFC, 0, 0);
    render(CTL);
    set.clock = CLK_TRS;
    host_midi(0xFA, 0, 0);                       /* USB's START: not the chosen source */
    render(CTL);
    check("CLOCK IN (TRS): USB's START is not followed", !sq.playing);
    midi_enqueue(0xFu | 0xFAu << 8, 2u);         /* TRS's START */
    render(CTL);
    check("CLOCK IN (TRS): TRS's START is", sq.playing);
    midi_enqueue(0xFu | 0xFCu << 8, 2u);
    render(CTL);
    set.clock = CLK_INT;
    host_midi(0xFA, 0, 0);
    render(CTL);
    check("INTERNAL: a START in is not followed", !sq.playing);
}

static void swing(void)
{
    double straight = swung_tick(50), swung = swung_tick(75);
    printf("  (second 16th sounds at tick %.1f straight, %.1f at 75 %% swing)\n", straight, swung);
    check("swing 50 %: the second 16th on tick 24 (+-1)", fabs(straight - 24.0) <= 1.0);
    check("swing 75 %: the second 16th 12 ticks later (36 +-1)", fabs(swung - 36.0) <= 1.0);
}

/* ------------------------------------------------------ split and glue --- */
static void combo_press(uint32_t b)              /* HOME held + b */
{
    host_press(B_HOME, 1);
    host_frame();
    press(b);
    host_press(B_HOME, 0);
    host_frame();
}

static void split_glue(void)
{
    int c, p, q;
    fresh();
    c = clip_new(L_DRUMS, 2);                    /* two bars: a kick on bar 1's one, a snare on bar 2's one */
    clip_add((uint32_t)c, 0, 0, 100, 0);
    clip_add((uint32_t)c, TPB, 1, 100, 0);
    pl_new(L_DRUMS, (uint32_t)c, 0, 2);
    host_turn(EN_SELECT, 1);                     /* the cursor on bar 2 */
    host_frame();
    combo_press(B_OCTDN);
    p = pl_at(0, 0);
    q = pl_at(0, 1);
    check("HOME+OCT-: split at the cursor into two placements", p >= 0 && q >= 0 && p != q &&
                                                                    arr.pl[0][p].len == 1u && arr.pl[0][q].len == 1u);
    if (p >= 0 && q >= 0 && p != q) {
        const clip_t *a = &clips[arr.pl[0][p].clip - 1u], *b = &clips[arr.pl[0][q].clip - 1u];
        check("split: the left part keeps bar 1 (the kick), one bar long",
              a->bars == 1u && clip_find(arr.pl[0][p].clip - 1u, 0, TPB, 0) >= 0);
        check("split: the right part starts at the cut (the snare on its one)",
              b->bars == 1u && clip_find(arr.pl[0][q].clip - 1u, 0, T16, 1) >= 0 &&
                  clip_find(arr.pl[0][q].clip - 1u, 0, TPB, 0) < 0);
    }
    check("split: a sparkle in the dialog box", str_eq(ui.pop_t, "SPLIT IN TWO") && ui.spark_t0);
    lint("the dialog box with sparkles", "build/shots/sparkle.png");
    host_turn(EN_SELECT, -1);                    /* back on bar 1: glue it to the next */
    host_frame();
    combo_press(B_OCTUP);
    p = pl_at(0, 0);
    check("HOME+OCT+: glued back into one two-bar clip", p >= 0 && pl_at(0, 1) == p && arr.pl[0][p].len == 2u &&
                                                          clips[arr.pl[0][p].clip - 1u].bars == 2u);
    if (p >= 0)
        check("glue: both hits where they played", clip_find(arr.pl[0][p].clip - 1u, 0, T16, 0) >= 0 &&
                                                       clip_find(arr.pl[0][p].clip - 1u, TPB, TPB + T16, 1) >= 0);
    combo_press(B_OCTUP);
    check("glue with nothing after it: a message, nothing changed", str_eq(ui.pop_t, "NO CLIP RIGHT AFTER THIS ONE"));
    combo_press(B_OCTDN);
    check("split at a clip's first bar: refused", pl_at(0, 0) == pl_at(0, 1));
}

/* a piano roll and a drum page with something in them, for the eye (build/shots/roll.png, drums.png) */
static void editor_shots(void)
{
    int c;
    uint32_t i;
    static const uint8_t MEL[8] = {60, 62, 64, 67, 64, 62, 60, 59};
    fresh();
    host_turn(EN_ALGO, 1);                       /* SYN 1 */
    host_frame();
    c = clip_new(1, 1);
    for (i = 0; i < 8u; i++)
        clip_add((uint32_t)c, i * 2u * T16, MEL[i], 40u + i * 11u, i == 3u ? 3u * T16 : T16);
    clip_add((uint32_t)c, 12u * T16, 55, 110, 4u * T16);   /* and a chord at the end */
    clip_add((uint32_t)c, 12u * T16, 59, 110, 4u * T16);
    pl_new(1, (uint32_t)c, 0, 1);
    press(B_SEQ);
    check("a synth clip opens on the note cards", cards_on());
    ui.ccur = 6u * T16;
    lint("note cards with notes", "build/shots/cards.png");
    ui.ccur = 12u * T16;
    lint("note cards on a chord", "build/shots/cards_chord.png");
    zoom(1);
    check("PRESETS out of the cards: the piano roll, 1 beat across", !cards_on() && span_t() == TPQ);
    zoom(8);
    ui.pop_until = 0;
    lint("piano roll with notes", "build/shots/roll.png");
    host_clipped = 0;
    zoom(-4);
    zoom(9);
    check("the piano roll's glides: nothing cut or outside its canvas", host_clipped == 0u);
    zoom(-30);
    check("PRESETS all the way in: the note cards again", cards_on());
    press(B_HOME);
    host_turn(EN_ALGO, -1);
    host_frame();
    c = clip_new(0, 1);
    for (i = 0; i < 16u; i++) {
        if (i % 4u == 0u)
            clip_add((uint32_t)c, i * T16, 0, 120, 0);
        if (i % 8u == 4u)
            clip_add((uint32_t)c, i * T16, 1, 100, 0);
    }
    pl_new(0, (uint32_t)c, 0, 1);
    press(B_SEQ);
    lint("drum page with a beat", "build/shots/drums.png");
    {                                            /* a synth's long step length must not throw the drum cursor */
        uint32_t k0;
        ui.clen = 16;                            /* (x16 at 1/16: a whole bar, set on a synth lane) */
        ui.ccur = 2u * T16;
        tap_key(WHITE[2]);                       /* a pad, stopped: one step on, not to the end */
        k0 = ui.ccur;
        host_turn(EN_K3, 3);
        host_frame();
        tap_key(WHITE[3]);
        check("drums, stopped: each pad press moves one grid step (the step length is not theirs)",
              k0 == 3u * T16 && ui.ccur == 4u * T16 && ui.clen == 16u && clips[c].bars == 1u);
        ui.clen = 1;
    }
    press(B_HOME);
    lint("arrangement with clips", "build/shots/arrange_map.png");
}

/* ------------------------------------------------------------ FX, scale --- */
static void fx_scale(void)
{
    uint32_t i, s1 = 0;
    int echo = 0;
    fresh();
    set.metro = 0;
    press(B_FX);
    check("FX: the FX view, its LED lit", ui.view == V_FX && host_led[panel.btn[B_FX]]);
    lint("FX delay page", "build/shots/fx_delay.png");
    host_turn(EN_SELECT, 1);
    host_turn(EN_K1, 127);                       /* the drums' delay send all the way */
    host_frame();
    check("FX page 2: the lane's send", ui.fpage == 1u && set.lfx[0][0] == 127u);
    lint("FX lane page", "build/shots/fx_lane.png");
    fm1_in.notes = 1u;                           /* a kick, then listen for its echo after it has died away */
    render(2048);
    fm1_in.notes = 0;
    for (i = 0; i < 4u; i++) {                   /* 1/8 dotted at 120 BPM = 0.375 s: echoes in each half second */
        render(FS / 2u);
        if (i >= 1u && peak(buf, FS / 2u) > 200)
            echo = 1;
    }
    check("delay: the kick echoes after it has died away", echo);
    for (i = 0; i < 12u; i++)
        render(FS);
    check("delay: the tail ends in exact silence", peak(buf, FS) == 0);
    set.lfx[0][0] = 0;
    set.lfx[0][2] = 120;                         /* crush: the kick in a few bits */
    fm1_in.notes = 1u;
    render(4096);
    for (i = 1; i < 4096u; i++)
        s1 += buf[2u * i] != buf[2u * (i - 1u)];
    fm1_in.notes = 0;
    check("crush: the kick comes out in steps (few distinct changes)", s1 > 0u && s1 < 1500u);
    set.lfx[0][2] = 0;
    render(FS);

    {   /* the reverb: page 3, the drums' send; a kick, and the room still rings after the kick's own sound */
        int32_t dry, wet;
        fm1_in.notes = 1u;                       /* the dry kick's own length, with no send */
        render(2048);
        fm1_in.notes = 0;
        render(FS / 4u);
        render(FS / 4u);
        dry = peak(buf, FS / 4u);
        for (i = 0; i < 4u; i++)
            render(FS);
        host_turn(EN_SELECT, 1);
        host_turn(EN_K1, 100);                   /* REVERB SEND */
        host_turn(EN_K2, 127);                   /* SIZE: the largest room */
        host_frame();
        check("FX page 3: the reverb, its send this lane's", ui.fpage == 2u && set.rsend[0] == 100u &&
                                                               set.rev[0] == 127u && !strcmp(page_title(), "REVERB"));
        lint("FX reverb page", "build/shots/fx_reverb.png");
        fm1_in.notes = 1u;
        render(2048);
        fm1_in.notes = 0;
        render(FS / 4u);
        render(FS / 4u);
        wet = peak(buf, FS / 4u);
        check("reverb: the kick rings on after its own sound has died away", wet > 200 && wet > 4 * dry + 50);
        for (i = 0; i < 30u; i++)
            render(FS);
        check("reverb: the tail ends in exact silence", peak(buf, FS) == 0);
        set.rsend[0] = 0;
        render(FS);
        ui.help = 1;                             /* the FX view's help: ten rows, the reverb's among them */
        host_frame();
        lint("FX help", "build/shots/fx_help.png");
        ui.help = 0;
        app_redraw = 1;
        host_frame();
    }

    press(B_SCL);
    check("SCL: the Scale view", ui.view == V_SCL);
    host_turn(EN_K2, 1);                         /* C major */
    host_frame();
    check("SCL: C major, FOLD", set.scale == SC_MAJOR && set.smode == SM_FOLD);
    lint("Scale view", "build/shots/scale.png");
    check("FOLD: key 0 F3, key 1 G3, key 2 A3 (every key in C major)",
          key_map[0] == 53u && key_map[1] == 55u && key_map[2] == 57u && key_map[3] == 59u && key_map[4] == 60u);
    host_turn(EN_K3, -1);                        /* SNAP */
    host_frame();
    check("SNAP: F#3 plays F3, G3 plays G3", key_map[1] == 53u && key_map[2] == 55u);
    host_turn(EN_K1, 2);                         /* D major: F#3 is in it */
    host_frame();
    check("SNAP in D major: F#3 plays F#3, F3 plays E3", key_map[1] == 54u && key_map[0] == 52u);
    host_turn(EN_ALGO, 1);                       /* SYN 1 sounds the mapped note */
    host_frame();
    fm1_in.notes = 1u;
    render(2048);
    check("a synth lane plays the scale's note (E3 for F3)", sv[0].note == 52u);
    fm1_in.notes = 0;
    render(FS);
    host_turn(EN_K2, -1);
    host_frame();
    check("SCALE OFF: chromatic again", key_map[1] == 54u && key_map[0] == 53u);
}

/* ---------------------------------------------------------------- flash --- */
static void power_cycle(void)                    /* the app's RAM gone, the flash kept */
{
    memset(&set, 0, sizeof set);
    memset(&snd, 0, sizeof snd);
    memset(&arr, 0, sizeof arr);
    memset(clips, 0, sizeof clips);
    host_boot();
    frames(230);                                 /* past the opening */
}

static void persistence(void)
{
    int c;
    fresh();
    host_erases = 0;                             /* (other tests saved before) */
    set.bpm = 133;
    dirty |= DIRTY_SET;
    snd.syn[2][SP_CUT] = 11;
    dirty |= DIRTY_SND;
    c = clip_new(3, 2);
    clip_add((uint32_t)c, 100, 64, 90, 30);
    pl_new(3, (uint32_t)c, 7, 4);
    power_cycle();
    check("not saved: power-on starts from the defaults", set.bpm == 120u && pl_at(3, 7) < 0);
    set.bpm = 133;
    set.rsend[2] = 45;
    set.rev[1] = 99;
    dirty |= DIRTY_SET;
    snd.syn[2][SP_CUT] = 11;
    dirty |= DIRTY_SND;
    c = clip_new(3, 2);
    clip_add((uint32_t)c, 100, 64, 90, 30);
    pl_new(3, (uint32_t)c, 7, 4);
    press(B_SAVE);
    check("SAVE once: the song loader, on NEW SONG (a new song has no slot), nothing written",
          ui.songs && srow_song(ui.ssel) == 0 && host_erases == 0u && dirty);
    press(B_SAVE);
    check("SAVE twice: stored as SONG 01 and as the working song, the loader closed, a stamp says so",
          host_erases > 0u && !dirty && !ui.songs && lib[1].parts && set.song == 1u &&
              str_eq(ui.pop_t, "SONG 01 SAVED"));
    power_cycle();
    {
        int p = pl_at(3, 8);
        check("power-on: the working song is SONG 01", set.song == 1u);
        check("power-on: tempo and sound back", set.bpm == 133u && snd.syn[2][SP_CUT] == 11u);
        check("power-on: the reverb's send and damp back", set.rsend[2] == 45u && set.rev[1] == 99u);
        check("power-on: the clip and its placement back", p >= 0 && arr.pl[3][p].len == 4u &&
                                                               clips[arr.pl[3][p].clip - 1u].n == 1u &&
                                                               clips[arr.pl[3][p].clip - 1u].ev[0].len == 30u);
    }
    {   /* the unit ran another firmware since: its records in the same slots read as empty */
        uint8_t other[64];
        memset(other, 0x55, sizeof other);
        host_nor_erase();
        store_save(SLOT_SET, 0x12345678u, other, sizeof other);
        power_cycle();
        check("another app's record: ignored (defaults)", set.bpm == 120u && set.quant == Q_16);
    }
    {   /* settings saved before the reverb: a shorter record, the reverb at its defaults */
        set_t s = set;
        host_nor_erase();
        s.bpm = 133;
        s.rsend[2] = 45;                         /* past the record's end: not stored */
        s.rev[0] = 3;
        store_save(SLOT_SET, APP_ID, &s, (uint32_t)offsetof(set_t, rev));
        power_cycle();
        check("settings from before the reverb: its defaults, the rest kept", set.bpm == 133u &&
              set.rsend[2] == 0u && set.rev[0] == FXPAR[9].def && set.rev[1] == FXPAR[10].def &&
              set.rev[2] == FXPAR[11].def);
    }
    {   /* settings of version 2: one zoom level to each doubling, now four */
        set_t s = set;
        host_nor_erase();
        s.ver = 2;
        s.zoom = 3;                              /* 8 bars across */
        store_save(SLOT_SET, APP_ID, &s, sizeof s);
        power_cycle();
        check("version 2 settings: the zoom kept (8 bars across, level 12)", set.zoom == 12u && arr_vis() == 8u);
    }
    {   /* records of ours with values out of range: clamped, bad events dropped */
        set_t s = set;
        clip_t k[CLIPS_PER_SLOT];
        s.bpm = 250;
        s.lane = 9;
        s.quant = 77;
        store_save(SLOT_SET, APP_ID, &s, sizeof s);
        memset(k, 0, sizeof k);
        k[0].used = 1;
        k[0].lane = 0;
        k[0].bars = 1;
        k[0].n = 2;
        k[0].ev[0] = (ev_t){10, 3, 100, 0, 0};
        k[0].ev[1] = (ev_t){5000, 9, 100, 0, 0};  /* a tick past the clip, a drum that does not exist */
        store_save(SLOT_CLIP0, APP_ID, k, sizeof k);
        memset(&arr, 0, sizeof arr);
        arr.pl[0][0] = (place_t){1, 2, 1};
        arr.pl[1][0] = (place_t){1, 0, 1};       /* the drum clip on a synth lane: dropped */
        store_save(SLOT_ARR, APP_ID, &arr, sizeof arr);
        power_cycle();
        check("stored values out of range: clamped", set.bpm == 120u && set.lane == 0u && set.quant == Q_16);
        check("a damaged clip: the bad event dropped, the good one kept",
              clips[0].used && clips[0].ev[0].vel == 100u && clips[0].ev[1].vel == 0u);
        check("a placement on the wrong lane: dropped", pl_at(0, 2) >= 0 && pl_at(1, 0) < 0);
    }
    flash_ok = 0;
    set.bpm = 99;
    dirty |= DIRTY_SET;
    press(B_SAVE);
    press(B_SAVE);
    check("no flash: SAVE fails visibly, the loader still up", str_eq(ui.pop_t, "SAVE FAILED") && dirty && ui.songs);
    flash_ok = 1;
}

/* ------------------------------------------------------- engines, drums --- */
static void play_a4(uint32_t frames_)            /* SYN 1's A4 key held for frames_, into buf */
{
    fm1_in.notes = 1u << 16;
    render(frames_);
}
static int to_silence(void)                      /* released: exact zeros within 4 s, the voice idle */
{
    uint32_t t;
    fm1_in.notes = 0;
    for (t = 0; t < 4u * FS; t += FS / 2u) {
        render(FS / 2u);
        if (peak(buf, FS / 2u) == 0 && sv[0].ast == 0u)
            return 1;
    }
    return 0;
}

static void engines(void)
{
    uint32_t i;
    uint8_t *p;
    char b[96];
    double f;
    fresh();
    set.metro = 0;
    set.loop_a = set.loop_b = 0;                 /* no loop: the song runs on */
    host_turn(EN_ALGO, 1);                       /* SYN 1 */
    host_frame();
    for (i = 0; i < NSPRESET; i++) {             /* every preset (every engine) sounds and ends in silence */
        int32_t pk;
        snd_load_preset(1, i);
        play_a4(FS / 2u);
        pk = peak(buf, FS / 2u);
        snprintf(b, sizeof b, "preset %-8s (%s): sounds (peak %d), released to exact silence", SPRESET_NAME[i],
                 ENG_NAME[snd.syn[0][SP_ENGINE]], (int)pk);
        check(b, pk > 1500 && pk <= 32767 && to_silence());
    }
    p = snd.syn[0];
    snd_load_preset(1, 5);                       /* FM, the index at nothing: a plain sine at the carrier */
    p[SP_E2] = 0;
    p[SP_E3] = 64;
    p[SP_S] = 127;
    p[SP_LPITCH] = 0;                            /* (the preset's vibrato off) */
    play_a4(FS);
    f = pitch(buf + 2u * 4096u, FS - 4096u);
    printf("  (FM, index 0: %.2f Hz)\n", f);
    check("FM: the carrier at the note (440 Hz +-0.5)", fabs(f - 440.0) < 0.5);
    p[SP_E2] = 80;
    play_a4(FS / 4u);
    check("FM: an index adds partials (more zero crossings)", pitch(buf, FS / 4u) > 600.0);
    to_silence();
    p[SP_E2] = 0;                                /* FM's operator 3: 3 > 2 > 1, operator 2 silent, 3 at an index:
                                                  * still a sine (3 only reaches 1 through 2) */
    p[SP_E7] = 100;
    p[SP_ALGO] = 0;
    play_a4(FS / 4u);
    f = pitch(buf + 2u * 4096u, FS / 4u - 4096u);
    check("FM 3>2>1: operator 3 reaches the sound only through 2", fabs(f - 440.0) < 0.5);
    p[SP_ALGO] = 1;                              /* 2 + 3 > 1: 3 modulates the carrier itself */
    play_a4(FS / 4u);
    check("FM 2+3>1: operator 3 adds partials", pitch(buf, FS / 4u) > 600.0);
    p[SP_ALGO] = 3;                              /* 1 + 2 + 3, 2 and 3 silent: the carrier's sine alone */
    p[SP_E7] = 0;
    play_a4(FS / 4u);
    f = pitch(buf + 2u * 4096u, FS / 4u - 4096u);
    check("FM 1+2+3: three sines, two at 0, the carrier alone", fabs(f - 440.0) < 0.5);
    p[SP_E7] = 127;                              /* operator 3 at x2 and full: louder, more crossings */
    play_a4(FS / 4u);
    check("FM 1+2+3: operator 3 sounds (an octave up)", pitch(buf + 2u * 4096u, FS / 4u - 4096u) > 600.0);
    to_silence();
    snd_load_preset(1, 10);                      /* SUPER (the old SUPERSAW engine): ANALOG, WAVE 1 SUPER */
    check("preset SUPER loads as ANALOG with the SUPER wave", p[SP_ENGINE] == EN_ANALOG && p[SP_WAVE1] == W_SUPER &&
                                                                  p[SP_MIX] == 0u);
    p[SP_CUT] = 58;                              /* ~420 Hz, 4-pole, no key tracking: the overtones gone */
    p[SP_FTYPE] = 3;
    p[SP_KEYTRK] = 0;
    p[SP_FENV] = 64;
    p[SP_RES] = 0;
    p[SP_E5] = 0;                                /* no spread: seven saws on one pitch */
    p[SP_E1] = 0;
    p[SP_LPITCH] = p[SP_L2AMT] = 0;
    p[SP_A] = 0;
    p[SP_S] = 127;
    play_a4(FS / 2u);
    f = pitch(buf + 2u * 4096u, FS / 2u - 4096u);
    printf("  (SUPER: %.2f Hz)\n", f);
    check("SUPER wave: in tune (440 Hz +-1)", fabs(f - 440.0) < 1.0);
    to_silence();
    snd_load_preset(1, 11);                      /* ORGAN: FM's 1+2+3, its drawbars the levels */
    check("preset ORGAN loads as FM 1+2+3 (x0.5, x1, x2)", p[SP_ENGINE] == EN_FM && p[SP_ALGO] == 3u &&
                                                               p[SP_E1] == 0u && p[SP_E6] == 3u && p[SP_E7] > 0u);
    snd_load_preset(1, 8);                       /* GUITAR (PLUCK): ANALOG, a plucked envelope */
    check("preset GUITAR loads as ANALOG, sustain 0", p[SP_ENGINE] == EN_ANALOG && p[SP_S] == 0u);
    {                                            /* a song saved with the old engines: converted as it loads */
        uint32_t e;
        for (e = EN_PLUCK; e < NENG; e++) {
            snd_engine(p, e);
            snd_check();
            snprintf(b, sizeof b, "a saved %s sound loads as %s", ENG_NAME[e], ENG_NAME[eng_now(e)]);
            check(b, p[SP_ENGINE] == eng_now(e));
        }
    }

    snd_load_preset(1, 0);                       /* the filter's types on a low saw: high-pass thins it */
    p[SP_CUT] = 90;
    p[SP_RES] = 0;
    p[SP_FENV] = 64;
    p[SP_S] = 127;
    fm1_in.notes = 1u;                           /* F3 */
    render(FS / 4u);
    {
        double lp = rms(buf + 2u * 4096u, FS / 4u - 4096u), hp, l4;   /* (a saw's edge spikes through a
                                                                        * high-pass: its level, not its peak) */
        p[SP_FTYPE] = 1;
        render(FS / 4u);
        hp = rms(buf + 2u * 4096u, FS / 4u - 4096u);
        p[SP_FTYPE] = 3;
        render(FS / 4u);
        l4 = rms(buf + 2u * 4096u, FS / 4u - 4096u);
        printf("  (rms: low 2P %.0f, high %.0f, low 4P %.0f)\n", lp, hp, l4);
        check("FILTER TYPE: high-pass quieter than low-pass on a low note", hp < lp && hp > 0);
        check("FILTER TYPE: the 4-pole low-pass sounds", l4 > 300.0);
    }
    p[SP_FTYPE] = 0;
    p[SP_MDEST] = 0;                             /* the mod envelope on pitch: a fast drop at the start */
    p[SP_MAMT] = 127;
    p[SP_MA] = 0;
    p[SP_MD] = 60;
    fm1_in.notes = 0;
    to_silence();
    p[SP_WAVE1] = 3;
    p[SP_MIX] = 0;
    p[SP_CUT] = 127;
    play_a4(FS / 8u);
    f = pitch(buf, 1024);
    play_a4(FS / 2u);
    printf("  (mod env on pitch: %.0f Hz, then %.1f Hz)\n", f, pitch(buf + 2u * 8192u, FS / 2u - 8192u));
    check("MOD ENV on pitch: high at the start, the note after its decay", f > 550.0 &&
                                                       fabs(pitch(buf + 2u * 8192u, FS / 2u - 8192u) - 440.0) < 1.0);
    to_silence();

    /* the Sound view follows the engine: ENGINE on KNOB 1, its own parameters, the pages it shows */
    snd_load_preset(1, 0);
    press(B_EDIT);
    ui.spage = PG_ENGINE;
    check("ANALOG: 13 pages (PRESET, OSC, ENGINE 2 with RING)", npages() == 13u);
    host_turn(EN_K1, 1);
    host_frame();
    check("KNOB 1 on ENGINE: FM, its RATIO at x1, FM ALGO in, the OSC page gone",
          p[SP_ENGINE] == EN_FM && p[SP_E1] == 1u && npages() == 13u);
    lint("Sound view, FM engine", "build/shots/sound_fm.png");
    host_turn(EN_K1, 2);
    host_frame();
    check("ENGINE offers two: FM is the last", p[SP_ENGINE] == EN_FM);
    host_turn(EN_SELECT, 1);
    host_frame();
    host_turn(EN_SELECT, 1);
    host_frame();
    check("SELECT from ENGINE: ENGINE 2, then FM ALGO", ui.spage == PG_ENGINE3);
    host_turn(EN_SELECT, 1);
    host_frame();
    check("SELECT on: over the hidden OSC page to MIX", ui.spage == PG_MIX);
    for (i = 0; i < NSPAGE; i++) {
        ui.spage = (uint8_t)i;
        if (spage_ok(i))
            lint(SPAGE_NAME[i], "build/shots/sound_page.png");
    }
    ui.spage = PG_ENGINE3;
    snd_engine(p, EN_FM);
    p[SP_ALGO] = 2;
    lint("Sound view, FM ALGO", "build/shots/sound_fm_algo.png");
    snd_engine(p, EN_ANALOG);
    p[SP_WAVE1] = W_SUPER;
    ui.spage = PG_ENGINE2;
    lint("Sound view, ANALOG ENGINE 2 (SPREAD, CENTER)", "build/shots/sound_super.png");
    ui.spage = PG_OSC;
    lint("Sound view, OSC with WAVE 1 SUPER", "build/shots/sound_osc_super.png");
    press(B_ENV);
    press(B_ENV);
    press(B_ENV);
    check("ENV three times: AMP, FILT, MOD ENV", ui.spage == PG_MENV);
    press(B_LFO);
    press(B_LFO);
    check("LFO twice: LFO, LFO 2", ui.spage == PG_LFO2);
    press(B_EDIT);

    /* the drums: choke groups, the second tone, the sweep */
    host_turn(EN_ALGO, -1);
    host_frame();
    drum_trig(4, 100);                           /* the open hat .. */
    render(2048);
    drum_trig(3, 100);                           /* .. choked by the closed one (both in group A) */
    render(1024);
    check("CHOKE: the closed hat fades the open hat out (group A)", !dv[4].on && dv[3].on);
    render(FS);
    snd.drum[3][DP_CHOKE] = 0;
    drum_trig(4, 100);
    render(1024);
    drum_trig(3, 100);
    render(1024);
    check("CHOKE OFF: both ring", dv[4].on && dv[3].on);
    render(FS);
    render(FS);
    snd.drum[0][DP_T2LVL] = 0;
    drum_trig(0, 100);
    render(2048);
    {
        int32_t a = peak(buf, 2048);
        render(FS);
        snd.drum[0][DP_T2LVL] = 127;
        drum_trig(0, 100);
        render(2048);
        check("TONE 2: a second tone adds to the kick", peak(buf, 2048) > a);
    }
    render(FS);
    render(FS);
    check("drums: back to exact silence", peak(buf, FS) == 0);
}

/* Cardbox's sounds as they were before the 128 presets (dbx_model.c then): presets 0..12 and kits 0..1 must load
 * exactly so, since songs store their numbers */
static const uint8_t OLD_SPRESET[5][NSP_OLD] = {
    {0, 1, 66, 12, 50, 0, 0, 10, 50, 50, 100, 64, 0, 50, 70, 30, 0, 45, 20, 30, 0, 60, 0, 0, 110, 70, 64, 0},
    {0, 0, 74, 24, 64, 0, 0, 30, 85, 40, 80, 80, 2, 60, 100, 50, 0, 60, 60, 50, 0, 70, 6, 0, 95, 64, 64, 0},
    {0, 0, 76, 24, 64, 8, 0, 0, 60, 20, 72, 64, 70, 80, 110, 85, 70, 90, 80, 85, 0, 30, 0, 20, 90, 40, 64, 0},
    {1, 0, 64, 36, 40, 0, 0, 0, 45, 60, 110, 90, 0, 45, 0, 40, 0, 40, 0, 40, 0, 60, 0, 0, 105, 90, 50, 0},
    {2, 3, 68, 36, 50, 0, 0, 0, 70, 20, 80, 90, 1, 70, 60, 55, 0, 65, 40, 55, 0, 75, 3, 0, 100, 80, 64, 0},
};
static const struct {
    uint8_t base, engine, ch[14][2];
} OLD_SPRESET_X[8] = {
    {4, EN_FM, {{SP_E1, 1}, {SP_E2, 30}, {SP_E3, 110}, {SP_CUT, 115}, {SP_RES, 0}, {SP_FENV, 64}, {SP_FA, 0},
                {SP_FD, 60}, {SP_FS, 0}, {SP_A, 0}, {SP_D, 78}, {SP_S, 40}, {SP_R, 62}, {0xFF, 0}}},
    {4, EN_FM, {{SP_E1, 6}, {SP_E2, 50}, {SP_E3, 90}, {SP_CUT, 127}, {SP_RES, 0}, {SP_FENV, 64}, {SP_FD, 85},
                {SP_FS, 0}, {SP_D, 98}, {SP_S, 0}, {SP_R, 88}, {0xFF, 0}}},
    {0, EN_FM, {{SP_E1, 1}, {SP_E2, 45}, {SP_E3, 100}, {SP_E4, 30}, {SP_CUT, 100}, {SP_RES, 10}, {SP_FENV, 64},
                {SP_FD, 42}, {SP_FS, 10}, {SP_S, 110}, {SP_R, 30}, {0xFF, 0}}},
    {3, EN_PLUCK, {{SP_E1, 84}, {SP_E2, 70}, {SP_E3, 30}, {SP_E4, 64}, {SP_CUT, 112}, {SP_RES, 0}, {SP_FENV, 64},
                   {SP_D, 0}, {SP_S, 127}, {SP_R, 40}, {0xFF, 0}}},
    {3, EN_PLUCK, {{SP_E1, 98}, {SP_E2, 46}, {SP_E3, 14}, {SP_E4, 84}, {SP_CUT, 100}, {SP_RES, 0}, {SP_FENV, 64},
                   {SP_D, 0}, {SP_S, 127}, {SP_R, 82}, {0xFF, 0}}},
    {1, EN_SUPER, {{SP_E1, 60}, {SP_E2, 64}, {SP_E3, 0}, {SP_CUT, 96}, {SP_RES, 20}, {SP_FENV, 74}, {SP_A, 4},
                   {SP_S, 110}, {SP_R, 60}, {SP_L2RATE, 40}, {SP_L2AMT, 10}, {SP_L2DEST, 1}, {0xFF, 0}}},
    {4, EN_ORGAN, {{SP_E1, 90}, {SP_E2, 127}, {SP_E3, 60}, {SP_E4, 30}, {SP_E5, 50}, {SP_E6, 30}, {SP_A, 0},
                   {SP_D, 0}, {SP_S, 127}, {SP_R, 12}, {SP_CUT, 127}, {SP_RES, 0}, {SP_FENV, 64}, {0xFF, 0}}},
    {4, EN_ORGAN, {{SP_E1, 127}, {SP_E2, 127}, {SP_E3, 0}, {SP_E4, 0}, {SP_E5, 84}, {SP_E6, 64}, {SP_A, 0},
                   {SP_D, 0}, {SP_S, 127}, {SP_R, 16}, {SP_CUT, 120}, {SP_RES, 0}, {SP_FENV, 64}, {0xFF, 0}}},
};
static void old_preset(uint32_t idx, uint8_t *s)   /* the old snd_load_preset's synth half */
{
    uint32_t p, x = idx >= 5u, b = x ? OLD_SPRESET_X[idx - 5u].base : idx;
    for (p = 0; p < NSP; p++)
        s[p] = SPAR[p].def;
    for (p = 0; p < NSP_OLD; p++)
        s[p] = OLD_SPRESET[b][p];
    snd_engine(s, x ? OLD_SPRESET_X[idx - 5u].engine : EN_ANALOG);
    if (x)
        for (p = 0; p < 14u && OLD_SPRESET_X[idx - 5u].ch[p][0] != 0xFFu; p++)
            s[OLD_SPRESET_X[idx - 5u].ch[p][0]] = OLD_SPRESET_X[idx - 5u].ch[p][1];
}

/* the presets: the old ones unchanged, every one in range, every kit sounds, every name fits */
static void presets(void)
{
    static const char *const OLD_NAME[13] = {"BASS", "LEAD", "PAD", "PLUCK", "KEYS", "E.PIANO", "BELL", "FM BASS",
                                             "GUITAR", "HARP", "SUPER", "ORGAN", "JAZZ ORG"};
    uint8_t want[NSP_STORED], got[NSP_STORED];
    uint32_t i, d, p, bad = 0, kits_ok = 1;
    char b[96];
    fresh();
    check("128 synth presets and 10 drum kits", NSPRESET == 128u && NKIT == 10u && NSPRESET_OLD == 13u);
    for (i = 0; i < NSPRESET_OLD; i++) {
        memset(want, 0, sizeof want);
        old_preset(i, want);
        snd_convert(want);                       /* (v0.6: an old engine plays as ANALOG or FM) */
        snd_load_preset(1, i);
        if (memcmp(want, snd.syn[0], NSP) || strcmp(SPRESET_NAME[i], OLD_NAME[i]))
            bad++, printf("  (preset %u %s differs from before)\n", (unsigned)i, SPRESET_NAME[i]);
    }
    check("presets 0..12: the sounds they were, old engines converted (songs store the number)", bad == 0u);
    snd_load_preset(L_DRUMS, 0);
    for (d = 0; d < NDRUM; d++)
        for (p = 0; p < NDP; p++)
            kits_ok &= snd.drum[d][p] == drum_def(d, p);
    snd_load_preset(L_DRUMS, 1);
    for (d = 0; d < NDRUM; d++)
        for (p = 0; p < NDP; p++)
            kits_ok &= snd.drum[d][p] == (p == DP_DECAY ? 40u : drum_def(d, p));
    check("kits ANALOG and TIGHT: exactly as before", kits_ok && !strcmp(KIT_NAME[0], "ANALOG") &&
                                                       !strcmp(KIT_NAME[1], "TIGHT"));
    for (i = 0, bad = 0; i < NSPRESET; i++) {     /* in range: a load check changes nothing */
        snd_load_preset(1, i);
        memcpy(got, snd.syn[0], sizeof got);
        snd_check();
        bad += memcmp(got, snd.syn[0], sizeof got) != 0 || snd.preset[1] != i;
    }
    check("every synth preset in range (the load check keeps it)", bad == 0u);
    for (i = 0, bad = 0; i < NKIT; i++) {        /* every kit: in range, and its kick and snare sound */
        int32_t k, sn;
        snd_load_preset(L_DRUMS, i);
        snd_check();
        bad += snd.preset[L_DRUMS] != i;
        set.lane = L_DRUMS;
        host_midi(0x99, 36, 110);
        render(4096);
        k = peak(buf, 4096);
        host_midi(0x99, 38, 110);
        render(4096);
        sn = peak(buf, 4096);
        snprintf(b, sizeof b, "kit %-8s: kick %d, snare %d", KIT_NAME[i], (int)k, (int)sn);
        check(b, k > 2000 && sn > 1000 && k <= 32767 && sn <= 32767);
        render(FS);                              /* (the tails away) */
    }
    check("every kit in range", bad == 0u);
    set.lane = 1;                                /* SYN 1's Sound view: every preset's name on screen and in the box */
    snd_load_preset(1, 0);
    press(B_EDIT);
    frames(2);
    for (i = 0, bad = 0; i < NSPRESET; i++) {
        host_clipped = 0;
        host_turn(EN_PRESET, 1);
        host_frame();
        app_redraw = 1;
        host_frame();
        bad += host_clipped != 0u;
        if (host_clipped)
            printf("  (preset %s: %s)\n", SPRESET_NAME[snd.preset[1]], host_clip_what);
    }
    check("PRESETS: all 128 in turn, round to the first again", snd.preset[1] == 0u);
    check("layout: every preset's name in the Sound view and the box, nothing cut", bad == 0u);
    host_turn(EN_PRESET, 14);
    frames(2);
    lint("a new preset in the Sound view", "build/shots/preset_new.png");
}

/* a sounds record from version 1 (8 drum and 32 synth bytes) loads into today's, the new parameters at defaults */
static void snd_migration(void)
{
    static snd_v1_t o;
    uint32_t i, l;
    fresh();
    memset(&o, 0, sizeof o);
    o.ver = 1;
    for (i = 0; i < NDRUM; i++)
        for (l = 0; l < 8u; l++)
            o.drum[i][l] = DPAR[l].def;
    o.drum[2][DP_TUNE] = 77;
    for (i = 0; i < NSYN; i++)
        for (l = 0; l < NSP_OLD; l++)
            o.syn[i][l] = OLD_SPRESET[i][l];
    o.syn[2][SP_CUT] = 11;
    o.preset[3] = 2;
    store_save(SLOT_SND, APP_ID, &o, sizeof o);
    model_load();
    check("sounds v1: loaded and converted (v2, the cut and tune kept)", snd.ver == SND_VER &&
                                                                          snd.syn[2][SP_CUT] == 11u &&
                                                                          snd.drum[2][DP_TUNE] == 77u);
    check("sounds v1: the new ones at defaults (ANALOG, hats choke, no tone 2)",
          snd.syn[2][SP_ENGINE] == EN_ANALOG && snd.drum[4][DP_CHOKE] == 1u && snd.drum[0][DP_T2LVL] == 0u &&
          snd.syn[0][SP_MDEST] == SPAR[SP_MDEST].def && snd.preset[3] == 2u);
}

/* ------------------------------------------------------------------- arp --- */
static uint32_t arp_seq(uint8_t *got, uint32_t n)   /* the next n notes SYN 1's arp plays (a block at a time) */
{
    uint32_t i = 0, step = arp[0].step, blocks;
    for (blocks = 0; i < n && blocks < 40000u; blocks++) {
        host_render(buf, CTL);
        if ((blocks & 15u) == 15u)
            host_frame();
        if (arp[0].step != step && arp[0].step) {   /* (0: the arp restarted, nothing played yet) */
            step = arp[0].step;
            got[i++] = arp[0].cur;
        }
    }
    for (; i < n; i++)
        got[i] = 0;
    return n;
}
static int seq_is(const uint8_t *got, const uint8_t *want, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        if (got[i] != want[i])
            return 0;
    return 1;
}
static void show_seq(const char *what, const uint8_t *got, uint32_t n)
{
    uint32_t i;
    printf("  (%s:", what);
    for (i = 0; i < n; i++)
        printf(" %u", got[i]);
    printf(")\n");
}
static void chord(int on)                        /* C4 E4 G4 over MIDI */
{
    host_midi(on ? 0x90 : 0x80, 60, on ? 100 : 0);
    host_midi(on ? 0x90 : 0x80, 64, on ? 100 : 0);
    host_midi(on ? 0x90 : 0x80, 67, on ? 100 : 0);
}

static void arp_test(void)
{
    static const uint8_t UP[6] = {60, 64, 67, 60, 64, 67}, DOWN[6] = {67, 64, 60, 67, 64, 60},
                         UPDN[6] = {60, 64, 67, 64, 60, 64}, OCT2[6] = {60, 64, 67, 72, 76, 79};
    uint8_t got[8], *a;
    fresh();
    set.metro = 0;
    set.loop_a = set.loop_b = 0;                 /* no loop: the song runs on */
    host_turn(EN_ALGO, 1);                       /* SYN 1 */
    host_frame();
    snd_load_preset(1, 3);                       /* a short PLUCK-ish analog sound */
    snd.syn[0][SP_LPITCH] = 0;
    press(B_ARP);
    check("ARP: the ARP view, its LED lit", ui.view == V_ARP && host_led[panel.btn[B_ARP]]);
    lint("ARP view", "build/shots/arp.png");
    host_turn(EN_K1, 1);
    host_frame();
    a = set.arp[1];
    check("KNOB 1: SYN 1's arp on (1/16, UP, 1 octave by default)", a[ARP_ON] == 1u && a[ARP_RATE] == 3u &&
                                                                       a[ARP_MODE] == ARP_UP && a[ARP_OCT] == 0u);
    chord(1);
    arp_seq(got, 6);
    show_seq("UP", got, 6);
    check("a chord held, stopped: UP plays C E G C E G, a 16th each", seq_is(got, UP, 6));
    host_turn(EN_K2, 1);                         /* DOWN */
    host_frame();
    arp_seq(got, 6);
    show_seq("DOWN", got, 6);
    check("MODE DOWN: G E C ..", got[0] == 67u || got[0] == 64u || got[0] == 60u);
    check("MODE DOWN: each step a note lower (round again from the top)",
          (got[1] == 67u && got[2] == 64u && got[3] == 60u) || (got[1] == 64u && got[2] == 60u && got[3] == 67u) ||
              (got[1] == 60u && got[2] == 67u && got[3] == 64u));
    (void)DOWN;
    a[ARP_MODE] = ARP_UPDN;
    chord(0);
    render(4096);
    check("all let go: the arp stops, the voice releases", sv[0].ast == 0u || sv[0].ast == 3u);
    chord(1);
    arp_seq(got, 6);
    show_seq("UP+DOWN", got, 6);
    check("UP+DOWN: C E G E C E", seq_is(got, UPDN, 6));
    chord(0);
    render(4096);
    a[ARP_MODE] = ARP_UP;
    a[ARP_OCT] = 1;
    chord(1);
    arp_seq(got, 6);
    show_seq("2 octaves", got, 6);
    check("OCTAVES 2: C E G and an octave up", seq_is(got, OCT2, 6));
    chord(0);
    render(4096);
    a[ARP_OCT] = 0;
    a[ARP_LATCH] = 1;                            /* LATCH: the chord stays after the keys let go */
    chord(1);
    render(2048);
    chord(0);
    arp_seq(got, 3);
    check("LATCH: it plays on with the keys up", got[0] && got[1] && got[2] && arp[0].n == 3u);
    host_midi(0x90, 62, 100);                    /* a new note after all were up: a new set */
    arp_seq(got, 3);
    check("LATCH: a new note replaces the chord", got[0] == 62u && got[1] == 62u && arp[0].n == 1u);
    host_midi(0x80, 62, 0);
    a[ARP_LATCH] = 0;
    render(4096);
    host_midi(0x90, 62, 100);
    host_midi(0x80, 62, 0);
    render(4096);

    /* with the transport: on the song's grid, and what it plays goes out on MIDI */
    while (host_midi_out(&(uint32_t){0}))
        ;
    press(B_PLAY);
    chord(1);
    render(FS / 2u);
    check("playing: the arp plays (and sends its notes on MIDI out)", out_has(PKT(0x90 | set.ch[1], 64)));
    chord(0);
    press(B_PLAY);
    render(FS / 2u);
    host_turn(EN_SELECT, 1);
    host_frame();
    lint("ARP view, page 2 (gate, latch, the pattern)", "build/shots/arp2.png");
    host_turn(EN_K1, -1);                        /* ARP off: the keys play the voice again */
    host_turn(EN_SELECT, -1);
    host_frame();
    host_turn(EN_K1, -1);
    host_frame();
    host_midi(0x90, 69, 100);
    render(4096);
    check("ARP off: a note plays straight", a[ARP_ON] == 0u && sv[0].note == 69u &&
                                                (sv[0].ast == 1u || sv[0].ast == 2u));
    host_midi(0x80, 69, 0);
    render(FS);
    render(FS);
    check("the arp and the voice: exact silence at the end", peak(buf, FS) == 0);
    press(B_ARP);
}

/* ------------------------------------------------------------- songs --- */
/* the song loader (HOME+ARP), the library in flash, the time signature, the SysEx dump, the opening's sounds */
static void load_demo(void)                      /* the loader's first row, EDIT twice */
{
    if (!ui.songs)
        combo_press(B_ARP);
    ui.ssel = 0;
    host_frame();
    press(B_EDIT);
    press(B_EDIT);
}

static uint32_t song_events(void)                /* every live event in the song, a cheap fingerprint */
{
    uint32_t c, i, h = 0;
    for (c = 0; c < NCLIPS; c++)
        if (clips[c].used)
            for (i = 0; i < clips[c].n; i++)
                if (clips[c].ev[i].vel)
                    h = h * 31u + clips[c].ev[i].tick * 7u + clips[c].ev[i].key + clips[c].lane * 1000u;
    return h;
}

static void songs_test(void)
{
    uint32_t h_demo, i, n, pk, got, len, sum, top, j;
    static uint8_t raw[NLIB * LIB_DATA];
    static uint8_t msg[90000];
    int r;
    fresh();

    /* the loader */
    combo_press(B_ARP);
    check("HOME+ARP: the song loader, titled SONGS, the ARP LED lit",
          ui.songs && str_eq(head_title(), "SONGS") && host_led[panel.btn[B_ARP]]);
    check("songs: an empty library, all 17 blocks free, rows DEMO and NEW",
          lib_free() == 17u && srow_n() == 2u && srow_song(0) == -1 && srow_song(1) == 0);
    host_png("build/shots/songs_empty.png");
    press(B_EDIT);
    check("songs: EDIT on the demo asks first (red tape), nothing loaded", pop_tape() && pl_at(1, 0) < 0);
    press(B_EDIT);
    check("songs: EDIT again loads the demo, the loader closes, the Arrangement",
          !ui.songs && ui.view == V_ARR && set.bpm == 112u && pl_at(1, 0) >= 0 && set.song == 0u);
    h_demo = song_events();

    /* store it as a new song */
    combo_press(B_ARP);
    ui.ssel = 1;                                 /* NEW */
    host_frame();
    press(B_SAVE);
    check("songs: SAVE on NEW stores the song in memory as SONG 01, in one block",
          lib[1].parts == 1u && lib_free() == 16u && set.song == 1u && ui.ssel == srow_of(1));
    check("songs: SONG 01 listed with its bars, tempo and meter",
          lib[1].bars == 8u && lib[1].bpm == 112u && lib[1].meter == MT_44 && srow_n() == 3u);
    lint("songs, one stored", "build/shots/songs.png");

    /* a second, in 3/4 at 90 */
    press(B_ARP);
    check("songs: ARP closes the loader", !ui.songs);
    set.bpm = 90;
    set.meter = MT_34;
    meter_now();
    clips[arr.pl[1][pl_at(1, 0)].clip - 1u].ev[0].key = 50;   /* a different song */
    combo_press(B_ARP);
    ui.ssel = (uint8_t)(srow_n() - 1u);          /* NEW */
    host_frame();
    press(B_SAVE);
    check("songs: a second song, SONG 02, 3/4 at 90", lib[2].parts && lib[2].meter == MT_34 && lib[2].bpm == 90u &&
                                                          set.song == 2u && lib_free() == 15u);
    /* load SONG 01 back */
    ui.ssel = (uint8_t)srow_of(1);
    host_frame();
    press(B_EDIT);
    press(B_EDIT);
    check("songs: SONG 01 loaded back exactly (its events, 112 BPM, 4/4, the bar 384 ticks)",
          song_events() == h_demo && set.bpm == 112u && set.meter == MT_44 && TPB == 384u && set.song == 1u &&
              !ui.songs);
    combo_press(B_ARP);
    ui.ssel = (uint8_t)srow_of(2);
    host_frame();
    press(B_EDIT);
    press(B_EDIT);
    check("songs: SONG 02 loaded (3/4: a bar of 288 ticks, its changed note)",
          set.meter == MT_34 && TPB == 288u && song_events() != h_demo && set.bpm == 90u);

    /* across a power cycle: the library stays, the working song too */
    press(B_SAVE);
    press(B_SAVE);
    check("SAVE on a library song: the working song and SONG 02's copy, a stamp says so",
          dirty == 0u && str_eq(ui.pop_t, "SONG 02 SAVED"));
    host_boot();
    frames(230);
    check("power cycle: the working song is SONG 02 in 3/4, the library has both",
          set.song == 2u && set.meter == MT_34 && TPB == 288u && (lib_scan(), lib[1].parts && lib[2].parts));

    /* overwrite asks, delete asks */
    combo_press(B_ARP);
    ui.ssel = (uint8_t)srow_of(1);
    host_frame();
    press(B_SAVE);
    check("songs: SAVE on SONG 01 asks first", pop_tape() && lib[1].bpm == 112u);
    press(B_SAVE);
    check("songs: SAVE again stores over it (the song in memory, now SONG 01)",
          lib[1].bpm == 90u && lib[1].meter == MT_34 && set.song == 1u && lib_free() == 15u);
    ui.ssel = (uint8_t)srow_of(2);
    host_frame();
    press(B_REC);
    check("songs: REC asks before deleting", pop_tape() && lib[2].parts);
    press(B_REC);
    check("songs: REC again deletes SONG 02, its block free", !lib[2].parts && lib_free() == 16u && srow_n() == 3u);

    /* a big song takes several blocks; the space runs out */
    press(B_ARP);
    song_clear();                                /* 4/4, 64 clips of 8 bars, every one full: 16 a synth lane */
    set.meter = MT_44;
    meter_now();
    for (i = 0; i < NCLIPS; i++) {
        int c = clip_new(1 + i % 4u, 8);
        uint32_t e;
        for (e = 0; e < CLIPEV; e++)
            clip_add((uint32_t)c, e * 24u, 40 + e % 40u, 100, 12);
        pl_new(1 + i % 4u, (uint32_t)c, (i / 4u) * 8u, 8);
    }
    combo_press(B_ARP);
    check("songs: a full song (64 clips of 126 notes) needs all 17 blocks", ui.s_need == 17u);
    ui.ssel = (uint8_t)(srow_n() - 1u);          /* NEW */
    host_frame();
    press(B_SAVE);
    check("songs: with SONG 01 there (16 free): no space for the copy, nothing written in the library",
          str_eq(ui.pop_t, "SAVED. NO SPACE FOR A SONG COPY") && lib_free() == 16u && lib[1].parts == 1u && !lib[2].parts);
    ui.ssel = (uint8_t)srow_of(1);
    host_frame();
    press(B_REC);
    press(B_REC);
    ui.ssel = (uint8_t)(srow_n() - 1u);
    host_frame();
    press(B_SAVE);
    check("songs: SONG 01 deleted, the full song fits: SONG 01 in 17 blocks, none free",
          lib[1].parts == 17u && lib_free() == 0u);
    check("songs: no NEW row while no block is free", srow_n() == 2u);
    lint("songs, the library full", "build/shots/songs_full.png");
    lib_load(1);
    for (i = 0, j = 0, n = 0; i < NCLIPS; i++) {
        n += clips[i].used;
        j += clips[i].used && clips[i].n == CLIPEV;
    }
    check("songs: the 17-block song loads back whole (64 clips, each full)", n == 64u && j == 64u);
    lib_delete(1);
    load_demo();
    check("songs: deleted, all 17 free again; the demo stored as SONG 01 takes 1",
          lib_free() == 17u && lib_store(1) == 0 && lib[1].parts == 1u);

    /* a save cut off: blocks of a newer, unfinished save do not hide the last whole one */
    {
        lib_head_t hd;
        memset(&hd, 0, sizeof hd);
        hd.magic = LIB_MAGIC;
        hd.song = 1;
        hd.part = 0;
        hd.nparts = 2;
        hd.gen = (uint16_t)(lib[1].gen + 1u);
        store_save(SLOT_LIB0 + 0u + (lib[1].slots & 1u ? 1u : 0u), APP_ID, &hd, LIB_HEAD);
        lib_scan();
        check("songs: half a newer save of SONG 01 left by a power loss: the whole older one still loads",
              lib[1].parts == 1u && lib_load(1) == 0 && set.bpm == 112u);
    }

    /* the time signature */
    fresh();
    host_press(B_GLO, 1);
    frames(30);
    host_turn(EN_SELECT, 1);
    host_frame();
    check("Global: the second row is TIME SIG, 4/4", ui.gsel == 1u && str_eq(GROW_NAME[1], "TIME SIG"));
    host_turn(EN_K1, -1);
    host_frame();
    check("Global: KNOB down turns it to 3/4, a bar 288 ticks", set.meter == MT_34 && TPB == 288u && TPBEAT == 96u);
    host_turn(EN_K1, -5);
    host_frame();
    check("Global: 2/4 is the first (the knob stops there)", set.meter == MT_24 && TPB == 192u);
    host_turn(EN_K1, 5);
    host_frame();
    check("Global: up through 4/4, 5/4, 6/4 to 7/4: a bar of 672 ticks", set.meter == MT_74 && TPB == 672u &&
          TPBEAT == 96u && TPB <= TPB_MAX);
    host_turn(EN_K1, 1);
    host_frame();
    check("Global: after 7/4 the eighths, 3/8: 144 ticks", set.meter == MT_38 && TPB == 144u && TPBEAT == 48u);
    host_turn(EN_K1, 2);
    host_frame();
    check("Global: 6/8: a bar of 288 ticks in eighths (48)", set.meter == MT_68 && TPB == 288u && TPBEAT == 48u);
    host_turn(EN_K1, 1);
    host_frame();
    check("Global: 7/8: 336 ticks, shown as 7/8", set.meter == MT_78 && TPB == 336u &&
          str_eq(METER_NAME[set.meter], "7/8"));
    host_turn(EN_K1, 20);
    host_frame();
    check("Global: 12/8 is the last (the knob stops there)", set.meter == MT_128 && TPB == 576u);
    {   /* every meter in the knob's order once, each bar a whole number of beats and within TPB_MAX */
        uint32_t m, seen = 0;
        for (m = 0; m < NMETER; m++)
            seen |= 1u << METER_ORDER[m];
        for (m = 0; m < NMETER && seen == (1u << NMETER) - 1u; m++)
            if ((uint32_t)METER_BEATS[m] * METER_UNIT[m] > TPB_MAX || (uint32_t)METER_BEATS[m] * METER_UNIT[m] < 144u)
                seen = 0;
        check("meters: TIME SIG's order holds each of the 14 once, every bar 144..672 ticks",
              NMETER == 14u && seen == (1u << NMETER) - 1u);
    }
    host_turn(EN_SELECT, 20);
    host_frame();
    check("Global: thirteen rows, the list scrolls to the last (KEY LIGHT)", ui.gsel == NGROWS - 1u && NGROWS == 13u &&
                                                                          global_top() == 5u);
    lint("Global, scrolled", "build/shots/global_scrolled.png");
    check("Global: KEY LIGHT is the last row, GLOW by default", str_eq(GROW_NAME[GR_KEYLIT], "KEY LIGHT") && !set.keyoff);    host_frame();
    check("KEY LIGHT GLOW: every key glows, a key not lit included", host_glow[14u] && host_glow[14u + 26u]);
    {
        uint32_t b, all = 1;
        for (b = 0; b < 14u; b++)
            all &= host_glow[b];
        check("KEY LIGHT GLOW: every button glows too", all == 1u);
    }
    host_turn(EN_K1, -1);
    host_frame();
    check("KEY LIGHT LIT ONLY: no key glows", set.keyoff == 1u && !host_glow[14u] && !host_glow[14u + 26u]);
    check("KEY LIGHT LIT ONLY: no button glows", !host_glow[0] && !host_glow[panel.btn[B_PLAY]] && !host_glow[13u]);
    host_turn(EN_K1, 1);
    host_frame();
    check("KEY LIGHT back to GLOW", !set.keyoff && host_glow[14u]);
    host_press(B_GLO, 0);
    host_frame();
    set.metro = 1;
    set.meter = MT_34;
    meter_now();
    set.bpm = 120;
    sq.start_tick = 0;
    sq.play_req = 1;
    for (n = 0, i = 0; i < 3u * FS / 2u / CTL; i++) {   /* 1.5 s: three beats a bar */
        app_audio(buf, CTL);
        n += sq.pos % TPB == 0u && sq.acc < (uint32_t)set.bpm * TPQ * CTL;
    }
    check("3/4 playing: the playhead past bar 1 at 1.5 s (a bar is 1.5 s at 120)", sq.pos >= 288u && sq.pos < 300u);
    set.meter = MT_44;                           /* while playing: the playhead keeps its place in the bar */
    app_audio(buf, CTL);
    check("time signature changed while playing: the playhead in the same bar, the bar 384",
          TPB == 384u && sq.pos / 384u == 1u && sq.pos % 384u < 20u);
    sq.stop_req = 1;
    app_audio(buf, CTL);

    /* the SysEx dump */
    load_demo();
    while (host_midi_out(&pk))
        ;
    combo_press(B_ARP);
    press(B_SEQ);
    check("songs: SEQ starts sending the song in memory", ui.sx_on);
    for (got = 0, i = 0; i < 4000u && (ui.sx_on || dumpq_r != dumpq_w); i++) {
        host_frame();
        render(704);
        while (host_midi_out(&pk) && got < sizeof msg - 3u) {
            uint32_t cin = pk & 15u, k = cin == 4u || cin == 7u ? 3u : cin == 6u ? 2u : cin == 5u ? 1u : 0u;
            for (j = 0; j < k; j++)
                msg[got++] = (uint8_t)(pk >> (8u + 8u * j));
        }
    }
    check("songs: the dump is one SysEx message: F0 7D 'CBX' 1 ... F7",
          got > 16u && msg[0] == 0xF0u && msg[1] == 0x7Du && msg[2] == 'C' && msg[5] == 1u && msg[got - 1u] == 0xF7u);
    {                                            /* the demo song as a .syx (SongMaker's importer reads it) */
        FILE *f = fopen("build/shots/demo_song.syx", "wb");
        if (f) {
            fwrite(msg, 1, got, f);
            fclose(f);
        }
    }
    len = msg[6] | (uint32_t)msg[7] << 7 | (uint32_t)msg[8] << 14;
    for (i = 9, n = 0, sum = 0; i + 2u < got && n < len;) {   /* unpack */
        top = msg[i++];
        for (j = 0; j < 7u && n < len; j++, n++) {
            raw[n] = (uint8_t)(msg[i++] | ((top >> j & 1u) << 7));
            sum += raw[n];
        }
    }
    memset(&lw, 0, sizeof lw);
    lw.count = 1;
    song_stream();
    check("songs: its data is the song stream, the length and the sum right",
          n == len && len == lw.size && (sum & 0x7Fu) == msg[got - 2u] && i == got - 2u);
    check("songs: the stream starts with the settings (its length, 112 BPM at byte 6)",
          (raw[0] | raw[1] << 8) == sizeof set && raw[2 + offsetof(set_t, bpm)] == 112u);
    r = ui.sx_on;
    check("songs: the send ends with a stamp, the loader still up", !r && ui.songs && str_eq(ui.pop_t, "SONG SENT"));

    /* the opening's sounds */
    host_nor_erase();
    memset((void *)fm1_in.enc_steps, 0, sizeof fm1_in.enc_steps);
    fm1_in.notes = fm1_in.buttons = 0;
    host_boot();
    for (n = 0, i = 0; i < 230u; i++) {
        uint8_t m;
        host_frame();
        m = sq.sfx_req;
        render(704);
        if (m)
            n++;
    }
    check("the opening makes its sounds (a hit on the deal, the turn, the shot, the title: 11)", n == 11u);
    render(FS / 2u);
    render(FS);
    check("the opening's sounds ring out to silence", peak(buf, FS) == 0);
}

/* SAVE opens the song loader on the song's own slot (else NEW SONG); SAVE there saves it into the library and as the
 * working song, and closes the loader. HOME+ARP opens the same loader to load (a save there keeps it up). */
static void save_test(void)
{
    uint32_t h, e, k;
    int c;
    fresh();
    load_demo();
    press(B_SAVE);
    check("SAVE: the song loader, on NEW SONG (the demo has no slot), nothing stored yet",
          ui.songs && ui.s_save && str_eq(head_title(), "SONGS") && srow_song(ui.ssel) == 0 && lib_free() == 17u);
    host_png("build/shots/save_loader.png");
    press(B_SAVE);
    check("SAVE again: into a free slot, SONG 01, and as the working song; back to the Arrangement",
          lib[1].parts == 1u && set.song == 1u && !dirty && !ui.songs && ui.view == V_ARR &&
              str_eq(ui.pop_t, "SONG 01 SAVED"));
    frames(120);                                 /* (the stamp gone) */
    host_press(B_HOME, 1);
    frames(40);
    check("HOME held in the Arrangement: its help", ui.help && ui.view == V_ARR);
    lint("the Arrangement's help (SAVE / HOME+ARP)", "build/shots/arr_help.png");
    host_press(B_HOME, 0);
    host_frame();

    /* its own slot: no question, stored over in place */
    set.bpm = 97;
    dirty |= DIRTY_SET;
    press(B_SAVE);
    check("SAVE on a library song: the loader on its own row", ui.songs && ui.ssel == srow_of(1) && srow_of(1) != 0u);
    press(B_SAVE);
    check("SAVE again: over its own slot at once (no question), the same one block, the loader closed",
          lib[1].bpm == 97u && lib_free() == 16u && !ui.songs && !dirty && str_eq(ui.pop_t, "SONG 01 SAVED"));

    /* a new song with another in the library: the next free number */
    song_clear();
    c = clip_new(2, 1);
    clip_add((uint32_t)c, 0, 60, 100, 48);
    pl_new(2, (uint32_t)c, 0, 1);
    press(B_SAVE);
    check("SAVE on a new song: the loader on NEW SONG", ui.songs && srow_song(ui.ssel) == 0);
    press(B_SAVE);
    check("SAVE again: SONG 02, SONG 01 untouched", lib[2].parts && set.song == 2u && lib[1].bpm == 97u && !ui.songs);

    /* over another song: asked first */
    press(B_SAVE);
    ui.ssel = (uint8_t)srow_of(1);
    host_frame();
    press(B_SAVE);
    check("SAVE on another song's row asks first, nothing stored", pop_tape() && ui.songs && lib[1].bpm == 97u);
    set.bpm = 101;                               /* (lib_store reads the settings: this marks SONG 01's new copy) */
    dirty |= DIRTY_SET;
    press(B_SAVE);
    check("SAVE again stores over it: SONG 01 is the song in memory now", lib[1].bpm == 101u && set.song == 1u &&
                                                                          !ui.songs);
    h = song_events();

    /* power-on: the working song back */
    power_cycle();
    check("power-on after SAVE: the working song (SONG 01, 101 BPM, its clip) back",
          set.song == 1u && set.bpm == 101u && song_events() == h && pl_at(2, 0) >= 0);

    /* closing it without a save writes nothing */
    press(B_SAVE);
    e = host_erases;
    press(B_ARP);
    check("SAVE, then ARP: the loader closed, nothing written", !ui.songs && host_erases == e);

    /* HOME+ARP: still the way to load; a save there keeps the loader up */
    combo_press(B_ARP);
    check("HOME+ARP: the loader on the song's row (to load)", ui.songs && !ui.s_save && ui.ssel == srow_of(1));
    ui.ssel = (uint8_t)(srow_n() - 1u);          /* NEW */
    host_frame();
    press(B_SAVE);
    check("HOME+ARP, SAVE on NEW: SONG 03, the loader still up", lib[3].parts && set.song == 3u && ui.songs);
    ui.ssel = (uint8_t)srow_of(2);
    host_frame();
    press(B_EDIT);
    press(B_EDIT);
    check("HOME+ARP, EDIT twice: SONG 02 loaded", set.song == 2u && !ui.songs && set.bpm != 101u);

    /* the library full: the loader on the first song, which asks before it is stored over */
    for (k = 4; k <= NSONG; k++)
        lib_store(k);
    song_clear();
    press(B_SAVE);
    check("SAVE with all 17 numbers used: no NEW row, the first song picked, a note says so",
          ui.songs && srow_song(ui.ssel) == 1 && str_eq(ui.pop_t, "NO FREE SLOT: STORE OVER ONE"));
    press(B_SAVE);
    check("... and SAVE there asks first", pop_tape() && ui.songs);
    press(B_ARP);
}

/* --------------------------------------------------------------- battery --- */
/* The chip stack: short-stacked (one chip, on battery) the song is saved for the player and BUSTED is set; with the
 * transport running it waits for STOP; losing the last chip saves again; the next power-on deals the BUSTED card
 * before the opening and forgets it; USB power starts a new hand. Screens in build/shots/batt_*.png */
static void batt_to(int32_t raw, uint32_t n)     /* the reading moves (averaged: a sample every 100 ms, 1/16), n
                                                  * main loop passes with the audio running (render: ~16 ms each) */
{
    host_adc[FM1_ADC_BATT] = raw;
    while (n--)
        render(704u);
}

static void battery(void)
{
    set_t s;
    uint32_t e;
    fresh();
    usb.config = 0;                              /* on battery */
    batt_to(700, 60);
    check("battery: three chips, on battery", batt_bars == 3 && !short_stacked());
    app_redraw = 1;
    host_frame();
    host_png("build/shots/batt_3chips.png");
    set.bpm = 99;
    dirty |= DIRTY_SET;
    press(B_PLAY);
    render(4096);
    check("battery: playing", sq.playing);
    host_erases = 0;
    batt_to(535, 500);                         /* (the average settles within 15 above it) */
    check("battery: short-stacked at one chip", batt_bars == 1 && short_stacked());
    check("short-stacked while playing: waits for STOP", host_erases == 0u && dirty && !set.BUSTED);
    press(B_PLAY);
    render(4096);
    check("short-stacked, stopped: the song saved, BUSTED set", host_erases > 0u && !dirty && set.BUSTED &&
                                                                  str_eq(ui.pop_t, "SHORT-STACKED: SONG SAVED"));
    {   /* the last chip flashes: drawn, then gone, then drawn */
        uint32_t a, b;
        fm1_ms = fm1_ms / 800u * 800u + 800u;
        app_redraw = 1;
        host_frame();
        host_png("build/shots/batt_short_stacked.png");
        a = host_fb[15u * 240u + 205u];
        fm1_ms += 400u;
        host_frame();
        b = host_fb[15u * 240u + 205u];
        check("the last chip flashes red", a == C_RED && b != C_RED);
    }
    e = host_erases;
    frames(300);
    check("short-stacked: saved once a chip", host_erases == e);
    set.bpm = 101;
    dirty |= DIRTY_SET;
    press(B_PLAY);
    render(4096);
    check("playing again", sq.playing);
    batt_to(500, 500);
    check("last chip gone: saved at once, even playing", batt_bars == 0 && host_erases > e && !dirty &&
                                                          str_eq(ui.pop_t, "LAST CHIP GONE: SONG SAVED"));
    press(B_PLAY);
    render(4096);
    fm1_ms = fm1_ms / 800u * 800u + 800u;        /* the flash's lit half: the empty place outlined */
    app_redraw = 1;
    host_frame();
    check("no chip left: a red outline where it stood", host_fb[15u * 240u + 200u] == C_RED);
    host_png("build/shots/batt_bust.png");
    /* the unit dies; at the next power-on (charging, say) the BUSTED card comes first */
    memset(&set, 0, sizeof set);
    host_boot();
    check("power-on after a bust: the BUSTED card", ui.splash && ui.busted && set.bpm == 101u && !set.BUSTED);
    memset(&s, 0, sizeof s);
    store_load(SLOT_SET, APP_ID, &s, sizeof s);
    check("the BUSTED card is dealt once (cleared in flash)", s.bpm == 101u && !s.BUSTED);
    frames(2);
    app_redraw = 1;
    host_frame();
    host_png("build/shots/batt_busted_card.png");
    check("the card shows BUSTED on paper", host_fb[120u * 240u + 30u] == C_PAPER);
    frames(170);
    check("then the opening, from its start", ui.splash && !ui.busted && fm1_ms - ui.splash_t0 < 200u);
    frames(230);
    check("then the song", !ui.splash);
    memset(&set, 0, sizeof set);
    host_boot();
    check("the power-on after that: no card", ui.splash && !ui.busted);
    frames(230);
    /* USB power: buying back in, gold chips stacking up; a new hand */
    set.BUSTED = 1;
    usb.config = 1;
    batt_to(700, 60);
    check("USB power: BUSTED goes with the next save", !set.BUSTED && (dirty & DIRTY_SET));
    fm1_ms = fm1_ms / 2000u * 2000u + 1500u;     /* charge phase 3: three gold chips */
    app_redraw = 1;
    host_frame();
    host_png("build/shots/batt_charging.png");
    check("charging: gold chips", host_fb[16u * 240u + 201u] == C_GOLD);
    host_adc[FM1_ADC_BATT] = 700;                /* back as the other tests had it */
    batt_raw = 0;
    batt_bars = -1;
    bust_saved = 4;
}

/* ------------------------------------------------------------------ demo --- */
/* a short song in every lane, then each screen of it, for docs/screenshots/ (the README's gallery) */
static void demo_shot(const char *name)
{
    char b[96];
    snprintf(b, sizeof b, "docs/screenshots/%s.png", name);
    app_redraw = 1;
    host_frame();
    host_png(b);
}

static void demo(void)
{
    uint32_t i;
    if (system("mkdir -p docs/screenshots"))
        return;
    host_nor_erase();
    memset((void *)fm1_in.enc_steps, 0, sizeof fm1_in.enc_steps);
    fm1_in.notes = fm1_in.buttons = 0;
    host_boot();
    frames(58);                                  /* the opening: cards in the air */
    host_png("docs/screenshots/01_opening_deal.png");
    frames(110);
    host_png("docs/screenshots/02_opening.png");
    frames(80);

    /* the demo song, from the song loader (HOME+ARP, its first row, EDIT twice) */
    press(B_HOME);                               /* (the opening ends; a tap from the Arrangement opens THE TABLE, */
    press(B_HOME);                               /* a second one comes back to the Arrangement) */
    combo_press(B_ARP);
    demo_shot("00_songs");
    press(B_EDIT);
    check("songs, the demo: asks first", str_eq(ui.pop_t, "LOAD THE DEMO SONG?") && pl_at(1, 0) < 0);
    press(B_EDIT);
    check("songs, EDIT again: the demo song (112 BPM, five lanes, SYN 2's arp on), to SAVE",
          set.bpm == 112u && pl_at(0, 0) >= 0 && pl_at(1, 0) >= 0 && pl_at(2, 4) >= 0 && pl_at(3, 0) >= 0 &&
              pl_at(4, 2) >= 0 && set.arp[2][ARP_ON] && dirty && ui.view == V_ARR);
    /* the Arrangement: 8 bars across, playing, the playhead on the ruler */
    set.lane = 4;
    set.cursor = 2;
    frames(60);
    demo_shot("03_arrangement");
    press(B_PLAY);
    for (i = 0; i < 4u; i++)
        render(FS);
    demo_shot("04_arrangement_playing");
    press(B_PLAY);
    render(FS / 2u);

    /* the Clip view: the E.PIANO's note cards, the piano roll, the drums */
    set.lane = 4;
    set.cursor = 2;
    set_view(V_CLIP);
    ui.ccur = 4u * T16;
    frames(20);
    demo_shot("05_note_cards");
    ui.ccur = 0;
    set.lane = 3;
    set.cursor = 0;
    set_view(V_CLIP);
    frames(20);
    demo_shot("06_note_cards_chord");
    set.lane = 4;
    set.cursor = 2;
    set_view(V_CLIP);
    zoom(13);                                    /* out of the cards: the roll, 2 bars */
    frames(30);
    ui.pop_until = 0;
    ui.ccur = 4u * T16;
    demo_shot("07_piano_roll");
    zoom(-13);
    frames(20);
    set.lane = L_DRUMS;
    set.cursor = 0;
    set_view(V_CLIP);
    zoom(8);                                     /* one bar across */
    frames(30);
    ui.pop_until = 0;
    demo_shot("08_drum_editor");

    /* the Sound view: engines and the deeper pages */
    set.lane = 1;
    set_view(V_SOUND);
    ui.spage = PG_ENGINE;
    demo_shot("09_sound_fm_engine");
    set.lane = 2;
    ui.spage = PG_ENGINE;
    snd.syn[1][SP_WAVE1] = W_SUPER;
    ui.spage = PG_OSC;
    demo_shot("10_sound_supersaw");
    set.lane = 4;
    ui.spage = PG_FILTER2;
    snd.syn[3][SP_FTYPE] = 3;
    snd.syn[3][SP_FDRIVE] = 40;
    snd.syn[3][SP_VCUT] = 50;
    demo_shot("11_sound_filter_modes");
    ui.spage = PG_MENV;
    snd.syn[3][SP_MAMT] = 96;
    demo_shot("12_sound_mod_env");
    set.lane = 3;
    snd_load_preset(3, 11);                      /* ORGAN: FM 1+2+3 */
    ui.spage = PG_ENGINE3;
    demo_shot("13_sound_organ");
    snd_load_preset(3, 2);
    set.lane = L_DRUMS;
    set.drum = 0;
    ui.dpage = 2;
    snd.drum[0][DP_SWEEP] = 92;
    snd.drum[0][DP_STIME] = 80;
    snd.drum[0][DP_NCOL] = 40;
    demo_shot("14_drum_sweep_choke");

    /* the arpeggiator */
    set.lane = 2;
    set_view(V_ARP);
    ui.apage = 0;
    demo_shot("15_arp");
    host_midi(0x90 | set.ch[2], 69, 100);
    host_midi(0x90 | set.ch[2], 72, 100);
    host_midi(0x90 | set.ch[2], 76, 100);
    render(8192);
    ui.apage = 1;
    demo_shot("16_arp_pattern");
    host_midi(0x80 | set.ch[2], 69, 0);
    host_midi(0x80 | set.ch[2], 72, 0);
    host_midi(0x80 | set.ch[2], 76, 0);
    render(FS);

    /* mixing, effects, scale, global, help, a dialog */
    set_view(V_MIX);
    set.lvl[3] = 80;
    set.pan[4] = 90;
    set.mute[2] = 0;
    ui.msel = 1;
    demo_shot("17_mixer");
    set_view(V_FX);
    set.lfx[2][0] = 70;
    ui.fpage = 0;
    demo_shot("18_fx_delay");
    ui.fpage = 2;
    set.lane = 3;
    demo_shot("18b_fx_reverb");
    set.lane = 0;
    ui.fpage = 0;
    set.root = 9;
    set.scale = SC_MINOR;
    set_view(V_SCL);
    demo_shot("19_scale_lock");
    set_view(V_ARR);
    ui.global = 1;
    demo_shot("20_global");
    ui.global = 0;
    set_view(V_CLIP);
    ui.help = 1;
    demo_shot("21_help");
    ui.help = 0;
    set_view(V_ARR);
    sparkle("SAVED");
    host_frame();
    demo_shot("22_saved");
}

/* ---------------------------------------------------------------- chords --- */
static int notes_are(const uint8_t *got, uint32_t n, uint32_t want_n, int a, int b, int c, int d)
{
    const int w[4] = {a, b, c, d};
    uint32_t i;
    if (n != want_n)
        return 0;
    for (i = 0; i < n; i++)
        if (got[i] != w[i])
            return 0;
    return 1;
}

static void chord_test(void)
{
    static const int TRI[7][3] = {{60, 64, 67}, {62, 65, 69}, {64, 67, 71}, {65, 69, 72},
                                  {67, 71, 74}, {69, 72, 76}, {71, 74, 77}};   /* C major's seven triads */
    static const uint8_t DEG[7] = {60, 62, 64, 65, 67, 69, 71};
    uint8_t nt[NCHORD], *ch;
    uint32_t n, i, ok;
    int c, e;
    fresh();
    set.metro = 0;
    set.loop_a = set.loop_b = 0;
    host_turn(EN_ALGO, 1);                       /* SYN 1, POLY */
    host_frame();
    snd.syn[0][SP_MODE] = 1;
    press(B_SCL);
    host_turn(EN_SELECT, 1);
    host_frame();
    check("SCL then SELECT: the CHORD page", ui.view == V_SCL && page_now() == 1u && str_eq(head_title(), "CHORD"));
    host_turn(EN_K1, 1);
    host_frame();
    ch = set.chord[1];
    check("KNOB 1: CHORD SCALE on SYN 1", ch[CH_MODE] == CM_SCALE && chord_on(1));
    set.scale = SC_MAJOR;
    set.root = 0;
    set.smode = SM_SNAP;                         /* (the keys as they are: key 7 is C4, key 9 D4) */
    for (i = 0, ok = 1; i < 7u; i++) {
        n = chord_notes(1, DEG[i], nt);
        ok &= notes_are(nt, n, 3, TRI[i][0], TRI[i][1], TRI[i][2], 0);
    }
    check("SCALE in C major: each degree its triad (D minor on D, B diminished on B)", ok);
    {
        static const int T[NCT][4] = {{60, 64, 67, 0}, {60, 64, 67, 71}, {60, 62, 67, 0},
                                      {60, 65, 67, 0}, {60, 64, 67, 69}, {60, 64, 67, 74}};
        static const uint8_t TN[NCT] = {3, 4, 3, 3, 4, 4};
        for (i = 0, ok = 1; i < NCT; i++) {
            ch[CH_TYPE] = (uint8_t)i;
            n = chord_notes(1, 60, nt);
            ok &= notes_are(nt, n, TN[i], T[i][0], T[i][1], T[i][2], T[i][3]);
        }
        check("TYPE: TRIAD 7TH SUS2 SUS4 6TH ADD9 on C (in C major)", ok);
        ch[CH_TYPE] = CT_7TH;
        n = chord_notes(1, 62, nt);
        check("TYPE 7TH on D in C major: D minor 7 (D F A C)", notes_are(nt, n, 4, 62, 65, 69, 72));
        ch[CH_TYPE] = CT_TRIAD;
    }
    ch[CH_INV] = 1;
    n = chord_notes(1, 60, nt);
    check("INVERSION 1ST: E G C", notes_are(nt, n, 3, 64, 67, 72, 0));
    ch[CH_INV] = 2;
    n = chord_notes(1, 60, nt);
    check("INVERSION 2ND: G C E", notes_are(nt, n, 3, 67, 72, 76, 0));
    ch[CH_INV] = 3;
    n = chord_notes(1, 60, nt);
    check("INVERSION 3RD on a triad: as the 2ND", notes_are(nt, n, 3, 67, 72, 76, 0));
    ch[CH_INV] = 0;
    ch[CH_VOIC] = CV_DROP2;
    n = chord_notes(1, 60, nt);
    check("VOICING DROP 2: the middle note an octave down (E C G)", notes_are(nt, n, 3, 52, 60, 67, 0));
    ch[CH_VOIC] = CV_WIDE;
    n = chord_notes(1, 60, nt);
    check("VOICING WIDE: the root an octave down", notes_are(nt, n, 3, 48, 64, 67, 0));
    ch[CH_VOIC] = CV_CLOSE;
    n = chord_notes(1, 126, nt);
    check("a chord at the top stays inside 0..127", n == 3u && nt[0] <= 127u && nt[1] <= 127u && nt[2] <= 127u);
    set.scale = SC_CHROM;
    n = chord_notes(1, 62, nt);
    check("SCALE with no scale: major (D F# A)", notes_are(nt, n, 3, 62, 66, 69, 0));

    /* MEMORY: hold C Eb G (keys 7, 10, 14) and PRESETS */
    host_turn(EN_K1, 1);
    host_frame();
    n = chord_notes(1, 62, nt);
    check("MEMORY before a shape is learned: a major triad", ch[CH_MODE] == CM_MEM && notes_are(nt, n, 3, 62, 66, 69, 0));
    fm1_in.notes = 1u << 7 | 1u << 10 | 1u << 14;
    render(2048);
    host_turn(EN_PRESET, 1);
    host_frame();
    fm1_in.notes = 0;
    render(4096);
    check("PRESETS with C Eb G held: the shape learned (3, 7)", ch[CH_N] == 3u && ch[CH_I1] == 3u && ch[CH_I2] == 7u);
    n = chord_notes(1, 62, nt);
    check("MEMORY: every key plays the shape on its note (D minor on D)", notes_are(nt, n, 3, 62, 65, 69, 0));
    ui.pop_until = 0;                            /* (the stamp gone: the page itself) */
    lint("Scale view, CHORD page (MEMORY, C minor learned)", "build/shots/chord.png");
    host_press(B_HOME, 1);                       /* its help card: ten rows */
    frames(40);
    check("HOME held in the Scale view: its help", ui.help && ui.view == V_SCL);
    lint("the Scale view's help (with the chord's rows)", "build/shots/chord_help.png");
    host_press(B_HOME, 0);
    host_frame();
    fm1_in.notes = 1u << 7;
    host_frame();
    fm1_in.notes = 0;
    host_frame();
    fm1_in.notes = 0;
    host_turn(EN_PRESET, 1);                     /* one key: not a chord */
    host_frame();
    check("PRESETS with one key: not learned (the shape kept)", ch[CH_N] == 3u && ch[CH_I2] == 7u);

    /* the keys: a chord on the voices */
    ch[CH_MODE] = CM_SCALE;
    set.scale = SC_MAJOR;
    fm1_in.notes = 1u << 7;                      /* C4 */
    render(4096);
    {
        uint32_t s, got = 0;
        for (s = 0; s < NVOICE; s++)
            if (sv[s].lane == 0u && (sv[s].ast == 1u || sv[s].ast == 2u))
                got |= sv[s].note == 60u ? 1u : sv[s].note == 64u ? 2u : sv[s].note == 67u ? 4u : 8u;
        check("one key with CHORD SCALE: C E G on three voices", got == 7u && voices_on(0) == 3u);
    }
    fm1_in.notes = 0;
    render(FS / 2u);
    check("the key let go: every note of its chord released", voices_on(0) == 0u);
    snd.syn[0][SP_MODE] = 0;                     /* MONO */
    n = chord_notes(1, 60, nt);
    check("a MONO lane: one note (the page says so)", n == 1u && nt[0] == 60u && !chord_on(1));
    app_redraw = 1;
    host_frame();
    check("CHORD page on MONO: MONO: CHORDS NEED POLY", str_eq(page_note(), "MONO: CHORDS NEED POLY"));
    snd.syn[0][SP_MODE] = 1;

    /* a take: the chord's notes are written */
    press(B_SCL);
    press(B_REC);
    press(B_PLAY);
    play_to(TPQ);
    fm1_in.notes = 1u << 9;                      /* D4: D F A in C major */
    play_to(2u * TPQ);
    fm1_in.notes = 0;
    play_to(TPB + TPQ / 2u);
    press(B_PLAY);
    press(B_REC);
    render(2048);
    c = cur_clip();
    {
        uint32_t k, got = 0, ticks = 1;
        uint16_t t0 = 0xFFFF;
        c = pl_at(1, 0) >= 0 ? (int)arr.pl[1][pl_at(1, 0)].clip - 1 : -1;
        for (k = 0; c >= 0 && k < clips[c].n; k++)
            if (clips[c].ev[k].vel) {
                got |= clips[c].ev[k].key == 62u ? 1u : clips[c].ev[k].key == 65u ? 2u : clips[c].ev[k].key == 69u ? 4u : 8u;
                if (t0 == 0xFFFF)
                    t0 = clips[c].ev[k].tick;
                ticks &= clips[c].ev[k].tick == t0 && clips[c].ev[k].len >= TPQ - T16;
            }
        check("a take with a chord key: D F A written, together, held as long", c >= 0 && got == 7u && ticks);
    }

    /* step input: the whole chord on the cursor's card, the same key again takes it out */
    set.cursor = 3;
    press(B_SEQ);
    ui.ccur = 0;
    tap_key(7);                                  /* C4 on bar 4 (empty): C E G */
    c = cur_clip();
    check("step input with CHORD: C E G at the cursor", c >= 0 && clip_find((uint32_t)c, 0, T16, 60) >= 0 &&
                                                         clip_find((uint32_t)c, 0, T16, 64) >= 0 &&
                                                         clip_find((uint32_t)c, 0, T16, 67) >= 0);
    ui.ccur = 0;
    tap_key(7);
    check("the same key again: its chord taken out", c >= 0 && clip_find((uint32_t)c, 0, T16, 60) < 0 &&
                                                         clip_find((uint32_t)c, 0, T16, 64) < 0 &&
                                                         clip_find((uint32_t)c, 0, T16, 67) < 0);
    press(B_SEQ);

    /* the arp over a chord: one key fills its held set */
    set.arp[1][ARP_ON] = 1;
    render(1024);
    fm1_in.notes = 1u << 7;
    render(2048);
    check("ARP on: one chord key holds C E G in the arp", arp[0].n == 3u);
    fm1_in.notes = 0;
    render(4096);
    set.arp[1][ARP_ON] = 0;
    render(FS);
    (void)e;

    /* stored: across a power cycle; an older record: CHORD OFF */
    ch[CH_MODE] = CM_MEM;
    dirty |= DIRTY_SET;
    model_save();
    power_cycle();
    check("chord settings across a power cycle (MEMORY, C minor)", set.chord[1][CH_MODE] == CM_MEM &&
                                                                     set.chord[1][CH_N] == 3u &&
                                                                     set.chord[1][CH_I2] == 7u);
    {
        set_t s = set;
        host_nor_erase();
        s.bpm = 101;
        store_save(SLOT_SET, APP_ID, &s, (uint32_t)offsetof(set_t, chord));
        power_cycle();
        check("settings from before chords and THE TABLE: CHORD OFF, the table empty, 1 BAR",
              set.bpm == 101u && set.chord[1][CH_MODE] == CM_OFF && set.chord[1][CH_N] == 0u &&
              set.tbl[0][0] == 0u && set.tq == TQ_BAR);
    }
    {
        set_t s = set;                           /* a damaged shape: dropped */
        host_nor_erase();
        s.chord[2][CH_MODE] = 9;
        s.chord[2][CH_N] = 3;
        s.chord[2][CH_I1] = 7;
        s.chord[2][CH_I2] = 4;                   /* (not rising) */
        s.tq = 40;
        store_save(SLOT_SET, APP_ID, &s, sizeof s);
        power_cycle();
        check("chord values out of range: OFF, the shape dropped; the quantize 1 BAR",
              set.chord[2][CH_MODE] == CM_OFF && set.chord[2][CH_N] == 0u && set.tq == TQ_BAR);
    }
}

/* ------------------------------------------------------------ Bluetooth --- */
static void bt_global(uint32_t row)              /* Global held, the cursor on a row */
{
    host_press(B_GLO, 1);
    frames(40);
    ui.gsel = (uint8_t)row;
    host_frame();
}

static void bt_test(void)
{
    uint32_t pkt, i, got;
    char b[16];
    fresh();
    host_bt_on = host_bt_started = host_bt_computer = host_bt_scanning = host_bt_dev_state = host_bt_fail = 0;
    host_bt_starts = 0;
    host_bt_ndev = 0;
    host_bt_dev_ok = 1;
    check("Bluetooth: off by default, the radio never started", !set.bt && !host_bt_starts && bt_state() == BT_OFF);
    bt_global(GR_BT);
    grow_text(b, GR_BT);
    check("Global BLUETOOTH: OFF", str_eq(b, "OFF") && str_eq(GROW_NAME[GR_BT], "BLUETOOTH"));
    host_turn(EN_K1, 1);
    host_frame();
    grow_text(b, GR_BT);
    check("KNOB 1 on BLUETOOTH: on, the radio started once, the row says ON",
          set.bt && host_bt_on && host_bt_starts == 1u && str_eq(b, "ON"));
    host_bt_computer = 1;
    frames(2);
    grow_text(b, GR_BT);
    check("a computer connects: ON: COMPUTER, and the dialog says so",
          str_eq(b, "ON: COMPUTER") && str_eq(ui.pop_t, "BLUETOOTH: COMPUTER IN"));
    lint("Global with Bluetooth on (a computer linked)", "build/shots/global_bt.png");
    host_press(B_GLO, 0);
    frames(100);

    /* MIDI both ways over the link */
    host_bt_nout = 0;
    set.lane = 1;
    host_frame();
    host_bt_midi(0x90u | set.ch[1], 60, 100);
    render(CTL * 8u);
    check("Bluetooth MIDI in: a note plays the selected lane", voices_on(0) >= 1u);   /* (synth 0: lane 1) */
    host_bt_midi(0x80u | set.ch[1], 60, 0);
    render(CTL * 8u);
    set.notes_out = 1;
    tap_key(WHITE[0]);
    render(CTL * 8u);
    for (i = 0, got = 0; i < host_bt_nout; i++)
        got |= (host_bt_out[i] >> 8 & 0xF0u) == 0x90u && (host_bt_out[i] >> 8 & 0x0Fu) == set.ch[1];
    check("Bluetooth MIDI out: a key's note on the lane's channel, beside USB", got);
    while (host_midi_out(&pkt))
        ;
    set.metro = 0;
    set.loop_a = set.loop_b = 0;
    set.clock = CLK_USB;
    host_bt_midi(0xFA, 0, 0);
    render(CTL);
    check("MIDI CLOCK USB: Bluetooth's START is not followed", !sq.playing);
    set.clock = CLK_BT;
    grow_text(b, 6);
    check("MIDI CLOCK: BLUETOOTH, the fourth source", str_eq(b, "BLUETOOTH") && NCLK == 4u);
    host_bt_midi(0xFA, 0, 0);
    render(CTL);
    check("MIDI CLOCK BLUETOOTH: its START plays from the top", sq.playing && sq.pos == 0u);
    for (i = 0; i < 24u; i++) {
        host_bt_midi(0xF8, 0, 0);
        render(CTL * 29u);
    }
    check("MIDI CLOCK BLUETOOTH: 24 clocks move the song a quarter", sq.pos == TPQ);
    host_bt_midi(0xFC, 0, 0);
    render(CTL);
    check("MIDI CLOCK BLUETOOTH: STOP stops", !sq.playing);
    set.clock = CLK_INT;

    /* a device: found while BT DEVICE is under the cursor, picked with a knob, connected once the knob rests */
    host_bt_computer = 0;
    host_bt_ndev = 2;
    str_cpy(host_bt_dev[0], "MICROKEY", sizeof host_bt_dev[0]);
    str_cpy(host_bt_dev[1], "PADS 25", sizeof host_bt_dev[1]);
    bt_global(GR_BTDEV);
    frames(2);
    grow_text(b, GR_BTDEV);
    check("BT DEVICE under the cursor: the scan runs, 2 FOUND: TURN", host_bt_scanning && str_eq(b, "2 FOUND: TURN"));
    host_turn(EN_K1, 2);
    host_frame();
    grow_text(b, GR_BTDEV);
    check("KNOB 1 +2: the second device picked, not yet connecting", str_eq(b, "PADS 25") && !host_bt_dev_state);
    host_turn(EN_K1, -1);
    frames(20);                                  /* 320 ms: the knob still moving in the hand */
    check("a pick turned past is not connected to", !host_bt_dev_state);
    frames(40);
    grow_text(b, GR_BTDEV);
    check("the knob at rest: MICROKEY connects, the row shows it, the scan stops",
          bt_device() == BT_DEV_READY && str_eq(b, "MICROKEY") && !host_bt_scanning &&
              str_eq(ui.pop_t, "BT DEVICE"));
    lint("Global: a Bluetooth device connected", "build/shots/global_bt_device.png");
    grow_text(b, GR_BT);
    check("BLUETOOTH: ON: DEVICE", str_eq(b, "ON: DEVICE"));
    host_bt_midi(0x90u | set.ch[set.lane], 64, 90);
    render(CTL * 8u);
    check("the device's notes play", set.lane == 1u && voices_on(0) >= 1u);
    host_bt_midi(0x80u | set.ch[set.lane], 64, 0);
    render(CTL * 8u);
    host_turn(EN_K1, -1);
    frames(60);
    check("KNOB to NONE: the device let go, the scan back", !host_bt_dev_state && host_bt_scanning &&
                                                           str_eq(ui.pop_t, "BLUETOOTH: DEVICE GONE"));
    host_bt_dev_ok = 0;                          /* a device that insists on pairing */
    host_turn(EN_K1, 2);
    frames(60);
    grow_text(b, GR_BTDEV);
    check("a device that wants pairing: NEEDS PAIRING", str_eq(b, "NEEDS PAIRING") && !host_bt_dev_state);
    host_bt_dev_ok = 1;
    host_press(B_GLO, 0);
    host_frame();
    check("GLO let go: the scan stops", !host_bt_scanning);

    /* the setting: the unit's, across a power cycle and a song load; a crashed run leaves it off */
    dirty |= DIRTY_SET;
    model_save();
    host_bt_on = host_bt_started = 0;
    power_cycle();
    check("BLUETOOTH ON across a power cycle: started after the opening", set.bt && host_bt_on && host_bt_starts == 2u);
    load_demo();
    check("the demo loaded: Bluetooth still on (the unit's setting)", set.bt == 1u);
    dirty |= DIRTY_SET;
    model_save();
    host_bt_on = host_bt_started = 0;
    memset(&set, 0, sizeof set);
    memset(&snd, 0, sizeof snd);
    memset(&arr, 0, sizeof arr);
    memset(clips, 0, sizeof clips);
    host_boot();
    bt_skipped = 1;                              /* (src/ble.c bt_boot: the last run crashed with the radio on) */
    frames(230);
    grow_text(b, GR_BT);
    check("after a crash with Bluetooth on: left off this run, said once", !host_bt_on && host_bt_starts == 2u &&
                                                                             str_eq(b, "OFF: IT CRASHED") &&
                                                                             str_eq(ui.pop_t, "BLUETOOTH LEFT OFF"));
    bt_global(GR_BT);
    host_turn(EN_K1, -1);
    host_frame();
    host_turn(EN_K1, 1);
    host_frame();
    check("turned off and on again: started", host_bt_on && host_bt_starts == 3u && !bt_skipped);
    host_turn(EN_K1, -1);
    host_frame();
    host_press(B_GLO, 0);
    host_frame();
    host_bt_nout = 0;
    tap_key(WHITE[0]);
    render(CTL * 8u);
    check("BLUETOOTH OFF: nothing sent to the link", !host_bt_on && !set.bt && host_bt_nout == 0u);
    {
        set_t s = set;                           /* a v0.4 record (it ends before tbl_hi): Bluetooth off */
        s.bt = 1;
        host_bt_on = host_bt_started = 0;
        store_save(SLOT_SET, APP_ID, &s, (uint32_t)offsetof(set_t, tbl_hi));
        power_cycle();
        check("a v0.4 settings record: Bluetooth off, the radio not started", !set.bt && !host_bt_on);
    }
}

/* ------------------------------------------------------------ USB host --- */
static void uhost_boot(uint32_t computer)        /* a power-on (the clock from 0), a computer on the port or not */
{
    memset(&set, 0, sizeof set);
    memset(&snd, 0, sizeof snd);
    memset(&arr, 0, sizeof arr);
    memset(clips, 0, sizeof clips);
    host_uh_on = 0;
    fm1_ms = 0;
    host_boot();
    usb.config = (uint8_t)computer;
}

static void uhost_test(void)
{
    char b[16];
    uint32_t sw;
    fresh();
    host_uh_on = 0;
    host_uh_dev[0] = 0;
    host_uh_news = 0;
    frames(400);
    check("USB HOST: off by default, the port stays the computer's", !set.uhost && !host_uh_on);
    bt_global(GR_UHOST);
    grow_text(b, GR_UHOST);
    check("Global USB HOST: OFF", str_eq(b, "OFF") && str_eq(GROW_NAME[GR_UHOST], "USB HOST"));
    host_turn(EN_K1, 1);
    host_frame();
    grow_text(b, GR_UHOST);
    check("KNOB 1 on USB HOST: the port a host, waiting: ON: NO DEVICE", set.uhost && host_uh_on && str_eq(b, "ON: NO DEVICE"));
    str_cpy(host_uh_dev, "Minilab3 MIDI", sizeof host_uh_dev);
    host_uh_news = UHOST_NEWS_MIDI;
    host_frame();
    grow_text(b, GR_UHOST);
    check("a controller plugged in: its name on the row and a card", str_eq(b, "Minilab3 MIDI") &&
                                                                       str_eq(ui.pop_t, "USB DEVICE"));
    lint("Global: a USB controller connected", "build/shots/global_usb_host.png");
    host_press(B_GLO, 0);
    frames(100);
    set.lane = 1;
    host_frame();
    host_midi(0x90u | set.ch[1], 62, 100);       /* (the controller's MIDI arrives as USB's, source 1) */
    render(CTL * 8u);
    check("the controller's note plays the selected lane", voices_on(0) >= 1u);
    host_midi(0x80u | set.ch[1], 62, 0);
    render(CTL * 8u);
    host_uh_dev[0] = 0;
    host_uh_news = UHOST_NEWS_LOST;
    host_frame();
    check("the controller unplugged: USB DEVICE GONE", str_eq(ui.pop_t, "USB DEVICE GONE"));
    host_uh_news = UHOST_NEWS_NOT_MIDI;
    host_frame();
    check("a device that is not MIDI: said so", str_eq(ui.pop_t, "USB: NOT A MIDI DEVICE"));
    bt_global(GR_UHOST);
    host_turn(EN_K1, -1);
    host_frame();
    host_press(B_GLO, 0);
    host_frame();
    check("USB HOST OFF: the port the computer's again", !set.uhost && !host_uh_on);

    /* power-on: always the computer's device first; host after 5 s only if no computer took the port */
    set.uhost = 1;
    dirty |= DIRTY_SET;
    model_save();
    uhost_boot(0);
    frames(200);                                 /* 3.2 s */
    sw = host_uh_switches;
    check("USB HOST ON, power-on: the computer's device for the first seconds", set.uhost && !host_uh_on);
    frames(150);                                 /* 5.6 s */
    check("... then the host, nothing on the port having taken it", host_uh_on && host_uh_switches == sw + 1u);
    uhost_boot(1);
    frames(400);
    grow_text(b, GR_UHOST);
    check("USB HOST ON, plugged into a computer: it stays the computer's (updates get in): WAIT: COMPUTER",
          set.uhost && !host_uh_on && str_eq(b, "WAIT: COMPUTER"));
    load_demo();
    check("the demo loaded: USB HOST still on (the unit's setting)", set.uhost == 1u);
    set.uhost = 0;
    dirty |= DIRTY_SET;
    model_save();
    usb.config = 1;
}

/* ------------------------------------------------------------ THE TABLE --- */
/* HOME+ALGO in the Clip view: the knobs edit one note of the chord at the cursor, or all of them */
static void notefocus_test(void)
{
    int c;
    int e60, e64, e67;
    fresh();
    set.lane = 1;
    c = clip_new(1, 1);
    clip_add((uint32_t)c, 0, 60, 100, TPQ);      /* C4 E4 G4 together on step 1, a quarter each */
    clip_add((uint32_t)c, 0, 64, 100, TPQ);
    clip_add((uint32_t)c, 0, 67, 100, TPQ);
    pl_new(1, (uint32_t)c, 0, 1);
    set.cursor = 0;
    set_view(V_CLIP);
    ui.ccur = 0;
    host_frame();
    host_turn(EN_K1, 12);                        /* no focus: the whole chord up an octave */
    host_frame();
    check("KNOB 1 with no focus: the chord moves as one (C5 E5 G5)", clip_find((uint32_t)c, 0, T16, 72) >= 0 &&
                                                                   clip_find((uint32_t)c, 0, T16, 76) >= 0 &&
                                                                   clip_find((uint32_t)c, 0, T16, 79) >= 0);
    host_press(B_HOME, 1);
    host_frame();
    host_turn(EN_ALGO, 1);                       /* HOME+ALGO: the top note */
    host_frame();
    host_press(B_HOME, 0);
    host_frame();
    check("HOME+ALGO: the top note is the focus (the cursor stays, the view stays)", ui.nfocus == 1u && ui.view == V_CLIP &&
                                                                                  ui.ccur == 0u);
    lint("Clip view, one note of the chord in focus", "build/shots/clip_focus.png");
    host_turn(EN_K1, -12);                       /* only G5 comes down an octave */
    host_frame();
    check("KNOB 1 with the top note in focus: G5 to G4, C5 and E5 stay", clip_find((uint32_t)c, 0, T16, 67) >= 0 &&
                                                                        clip_find((uint32_t)c, 0, T16, 72) >= 0 &&
                                                                        clip_find((uint32_t)c, 0, T16, 76) >= 0 &&
                                                                        clip_find((uint32_t)c, 0, T16, 79) < 0);
    host_press(B_HOME, 1);
    host_frame();
    host_turn(EN_ALGO, 2);                       /* the focus on: C4's neighbour from the top: C5 is 2nd, E5 3rd (E5 was 2nd) */
    host_frame();
    host_press(B_HOME, 0);
    host_frame();
    check("HOME+ALGO twice more: the 3rd note from the top, the lowest", ui.nfocus == 3u);
    e60 = clip_find((uint32_t)c, 0, T16, 67);
    e64 = clip_find((uint32_t)c, 0, T16, 72);
    e67 = clip_find((uint32_t)c, 0, T16, 76);
    host_turn(EN_K3, 3);                         /* the step length: x1 .. x4: the lowest note's alone */
    host_frame();
    check("KNOB 3 with the lowest in focus: only G4's length changes (the others a quarter)",
          clips[c].ev[e60].len == entry_len() && clips[c].ev[e64].len == TPQ && clips[c].ev[e67].len == TPQ);
    host_press(B_HOME, 1);
    host_frame();
    host_turn(EN_ALGO, -3);
    host_frame();
    host_press(B_HOME, 0);
    host_frame();
    check("HOME+ALGO back: ALL NOTES", ui.nfocus == 0u);
    host_turn(EN_K2, 2);
    host_frame();
    check("KNOB 2 with all: the velocity of all three", clips[c].ev[e60].vel == clips[c].ev[e64].vel &&
                                                         clips[c].ev[e64].vel == clips[c].ev[e67].vel &&
                                                         clips[c].ev[e60].vel > 100u);
    ui.nfocus = 2;
    host_turn(EN_SELECT, 1);
    host_frame();
    check("SELECT to another step: the focus is back to ALL", ui.nfocus == 0u);
}

/* the PRESET page: browse by style; PRESETS stays in the style; a sound edited to another engine does not throw the
 * list back to the start of ANALOG */
static void presetpage_test(void)
{
    uint32_t n, i, bass0;
    fresh();
    set.lane = 2;
    snd_load_preset(2, 0);
    set_view(V_SOUND);
    ui.spage = PG_PRESET;
    ui.pstyle = 0;
    app_redraw = 1;
    host_frame();
    lint("PRESET page, all sounds", "build/shots/preset_all.png");
    check("PRESET page: STYLE ALL, SOUND 1 of 128", pst_count(0) == 128u && pst_pos(0, 0) == 0);
    for (n = 0, i = 1; i <= NSTYLE; i++)
        n += pst_count(i);
    check("every preset has a style (the style lists add up to 128)", n == 128u);
    check("the styles: the old KEYS and E.PIANO are KEYS, SUPER is SUPER, FM BASS is BASS",
          SPRESET_STYLE[4] == 4u && SPRESET_STYLE[5] == 4u && SPRESET_STYLE[10] == 8u && SPRESET_STYLE[7] == 1u);
    host_turn(EN_K1, 2);                         /* STYLE: ALL -> BASS -> LEAD */
    host_frame();
    check("KNOB 1 on STYLE: LEAD, the sound untouched (still PRESET 1, shown as not in the style)",
          ui.pstyle == 2u && snd.preset[2] == 0u && ui.pabsent);
    lint("PRESET page, LEAD, the sound from another style", "build/shots/preset_lead_other.png");
    host_turn(EN_PRESET, 1);
    host_frame();
    check("PRESETS: goes into LEAD, at its first", SPRESET_STYLE[snd.preset[2]] == 2u &&
                                                   (int)snd.preset[2] == pst_nth(2, 0));
    host_turn(EN_PRESET, 1);
    host_frame();
    check("PRESETS again: LEAD's second", (int)snd.preset[2] == pst_nth(2, 1));
    lint("PRESET page, LEAD list", "build/shots/preset_lead.png");
    host_turn(EN_K2, 3);                         /* SOUND: three on in the style */
    host_frame();
    check("KNOB 2 on SOUND: three on, still LEAD", (int)snd.preset[2] == pst_nth(2, 4) && !ui.pabsent && ui.ppos == 4u);
    for (i = 0; i < pst_count(2); i++) {         /* the whole style in a lap: it wraps inside LEAD */
        host_turn(EN_PRESET, 1);
        host_frame();
        if (SPRESET_STYLE[snd.preset[2]] != 2u)
            break;
    }
    check("PRESETS all round LEAD never leaves it", i == pst_count(2) && (int)snd.preset[2] == pst_nth(2, 4));
    /* the user's case: SUPER (an ANALOG sound with the SUPER wave) -> edit the engine -> PRESETS */
    ui.pstyle = 8;                               /* SUPER */
    host_turn(EN_PRESET, 1);
    host_frame();
    bass0 = snd.preset[2];
    check("PRESETS in SUPER: a supersaw", SPRESET_STYLE[bass0] == 8u);
    snd.syn[1][SP_E1] = 10;                      /* an edit of the sound: the style it came from is the list's */
    host_turn(EN_PRESET, 1);
    host_frame();
    check("after an edit, PRESETS goes on to the next supersaw (not back to ANALOG)", SPRESET_STYLE[snd.preset[2]] == 8u &&
                                                                                   snd.preset[2] != bass0);
    ui.pstyle = 0;
    n = snd.preset[2];
    host_turn(EN_PRESET, -1);
    host_frame();
    check("STYLE ALL: PRESETS steps through all as before (one back)", snd.preset[2] == n - 1u);
}

/* the envelope pages draw the envelope: a longer attack moves the decay's start to the right (the case's pixels change) */
static void envview_test(void)
{
    uint32_t h0, h1, i;
    fresh();
    set.lane = 1;
    set_view(V_SOUND);
    ui.spage = PG_AENV;
    snd.syn[0][SP_A] = 10;
    snd.syn[0][SP_D] = 60;
    snd.syn[0][SP_S] = 70;
    snd.syn[0][SP_R] = 50;
    app_redraw = 1;
    host_frame();
    lint("AMP ENV page: the envelope drawn", "build/shots/env_amp.png");
    h0 = sound_sig(1);
    for (i = 0; i < 1u; i++)
        snd.syn[0][SP_A] = 100;
    h1 = sound_sig(1);
    app_redraw = 1;
    host_frame();
    lint("AMP ENV, a slow attack", "build/shots/env_amp_slow.png");
    check("the case's signature follows the attack", h0 != h1);
    ui.spage = PG_FENV;
    app_redraw = 1;
    host_frame();
    lint("FILT ENV page: the envelope drawn", "build/shots/env_filt.png");
    ui.spage = PG_MENV;
    app_redraw = 1;
    host_frame();
    lint("MOD ENV page: attack and decay drawn", "build/shots/env_mod.png");
}

/* HOME+SCL twice in the Clip view: the cursor's bar emptied, a note held in from before it cut at the bar line */
static void clearbar_test(void)
{
    int c;
    uint32_t i, live = 0;
    fresh();
    set.lane = 1;
    c = clip_new(1, 2);
    clip_add((uint32_t)c, 0, 60, 100, TPB / 2u);                   /* bar 1: stays */
    clip_add((uint32_t)c, TPB - TPQ, 64, 100, 2u * TPQ);           /* bar 1's last beat, held into bar 2 */
    clip_add((uint32_t)c, TPB, 67, 100, TPQ);                      /* bar 2, its first step */
    clip_add((uint32_t)c, TPB + TPQ, 72, 90, TPQ);                 /* bar 2, the second beat */
    pl_new(1, (uint32_t)c, 0, 2);
    set.cursor = 1;
    set_view(V_CLIP);
    ui.ccur = TPB + TPQ;                                           /* the cursor in bar 2 */
    host_frame();
    host_press(B_HOME, 1);
    host_frame();
    press(B_SCL);
    check("HOME+SCL once: asks, nothing cleared", ui.clr_armed && clip_find((uint32_t)c, TPB, 2u * TPB, -1) >= 0);
    press(B_SCL);
    host_press(B_HOME, 0);
    host_frame();
    for (i = 0; i < clips[c].n; i++)
        live += clips[c].ev[i].vel != 0;
    check("HOME+SCL twice: bar 2's notes gone, bar 1's two stay", live == 2u && clip_find((uint32_t)c, 0, TPB, 60) >= 0 &&
                                                                  clip_find((uint32_t)c, TPB, 2u * TPB, -1) < 0);
    {
        int e = clip_find((uint32_t)c, 0, TPB, 64);
        check("the note held in from bar 1 is cut where bar 2 starts", e >= 0 && clips[c].ev[e].len == TPQ);
    }
    check("still in the Clip view, the clip kept", ui.view == V_CLIP && cur_clip() == c);
    lint("Clip view after CLEAR BAR", "build/shots/clip_clearbar.png");
}

static void table_test(void)
{
    uint32_t l, ok, c0;
    int p;
    fresh();
    load_demo();
    render(2048);                                /* (the demo loads stopped; make sure) */
    if (sq.playing)
        press(B_PLAY);
    render(2048);
    set.metro = 0;
    combo_press(B_FX);
    check("HOME+FX: THE TABLE, the FX LED lit", ui.view == V_TBL && host_led[panel.btn[B_FX]] &&
                                                     str_eq(head_title(), "THE TABLE"));
    check("the demo deals THE TABLE: row 1 drums and bass, the lead not",
          set.tbl[0][0] && set.tbl[1][0] && !set.tbl[2][0] && set.tbl[2][2] && set.tbl[3][3] && set.tbl[4][3]);
    lint("THE TABLE (the demo's hands)", "build/shots/table.png");
    host_press(B_HOME, 1);
    frames(40);
    check("HOME held in THE TABLE: its help", ui.help && ui.view == V_TBL);
    lint("THE TABLE's help", "build/shots/table_help.png");
    host_press(B_HOME, 0);
    host_frame();
    check("HOME let go after the help: still THE TABLE", !ui.help && ui.view == V_TBL);
    host_press(B_HOME, 1);                       /* HOME + the first white key: row 1, the song starts */
    host_frame();
    tap_key(0);
    host_press(B_HOME, 0);
    host_frame();
    render(4096);
    check("HOME + a white key: the row launched, the song playing, THE TABLE still up",
          sq.playing && ui.view == V_TBL && sq.tb_mode[0] == TBM_CLIP && sq.tb_slot[0] == 1u &&
              sq.tb_mode[1] == TBM_CLIP && sq.tb_mode[2] == TBM_STOP && sq.tb_mode[3] == TBM_STOP);
    lint("THE TABLE playing row 1", "build/shots/table_play.png");
    c0 = sq.clock_out;
    set.loop_a = set.loop_b = 0;                 /* no loop: the song runs on */
    play_to(TPB + TPQ);
    ui.tsel = 2;                                 /* row 3; white key 4: the pad's slot there at the next bar */
    host_frame();
    tap_key(WHITE[3]);
    check("a white key: its slot queued, not yet playing (1 BAR)", sq.tb_q[3] == 3u && sq.tb_mode[3] == TBM_STOP);
    lint("THE TABLE with a slot queued", "build/shots/table_queued.png");
    play_to(2u * TPB - 8u);
    ok = sq.tb_mode[3] == TBM_STOP;
    play_to(2u * TPB + 4u);
    check("1 BAR: it fires on the bar line (bar 3)", ok && sq.tb_mode[3] == TBM_CLIP && sq.tb_slot[3] == 3u &&
                                                         sq.tb_lt[3] == sq.pos - 2u * TPB);
    set.tq = TQ_BEAT;
    ui.tsel = 3;                                 /* row 4; white key 5: the piano's slot there */
    host_frame();
    tap_key(WHITE[4]);
    play_to(sq.pos + 2u);
    ok = sq.tb_q[4] == 4u;
    play_to((sq.pos / TPBEAT + 1u) * TPBEAT + 2u);
    check("1 BEAT: it fires on the next beat", ok && sq.tb_mode[4] == TBM_CLIP && sq.tb_lt[4] == sq.pos % TPBEAT);
    set.tq = TQ_NOW;
    press(B_OCTDN);                              /* stop the piano now */
    render(CTL * 8u);
    check("OCT- with NOW: the lane stops at once", sq.tb_mode[4] == TBM_STOP);
    set.tq = TQ_BAR;
    press(B_OCTUP);
    render(CTL * 8u);
    ok = sq.tb_mode[0] == TBM_CLIP;
    play_to((sq.pos / TPB + 1u) * TPB + 2u);
    for (l = 0; l < NLANES; l++)
        ok &= sq.tb_mode[l] == TBM_ARR;
    check("OCT+: every lane back to the arrangement at the next bar", ok);
    check("the MIDI clock unbroken across the launches", sq.clock_out - c0 >= (sq.pos - TPB - TPQ) / 4u - 2u);
    {                                            /* an odd meter: 7/8 bars of 336 ticks */
        set.meter = MT_78;
        render(CTL * 8u);
        ui.tsel = 0;
        host_frame();
        tap_key(WHITE[0]);                       /* white key 1: the drums' slot 1 */
        play_to(sq.pos + 2u);
        p = (int)(sq.pos / 336u);
        play_to(((uint32_t)p + 1u) * 336u - 4u);
        ok = sq.tb_mode[0] == TBM_ARR;
        play_to(((uint32_t)p + 1u) * 336u + 2u);
        check("in 7/8: 1 BAR is 336 ticks, the launch on its line", ok && sq.tb_mode[0] == TBM_CLIP &&
                                                                       sq.pos % 336u == sq.tb_lt[0]);
        set.meter = MT_44;
        render(CTL * 8u);
    }
    press(B_PLAY);                               /* STOP: every lane the arrangement's */
    render(2048);
    for (l = 0, ok = 1; l < NLANES; l++)
        ok &= sq.tb_mode[l] == TBM_ARR && !sq.tb_q[l];
    check("STOP: every lane the arrangement's, nothing queued", ok && !sq.playing);

    /* filling slots */
    set.cursor = 4;                              /* bar 5: all five play there in the demo */
    ui.tsel = 5;
    combo_press(B_REC);
    for (l = 0, ok = 1; l < NLANES; l++)
        ok &= pl_at(l, 4) < 0 ? TBL(l, 5) == 0u : TBL(l, 5) == arr.pl[l][pl_at(l, 4)].clip;
    check("HOME+REC: the cursor's bar captured into the row (each lane's clip there)", ok);
    set.lane = 0;
    host_frame();
    combo_press(B_SAVE);
    ok = set.tbl[0][5] != 0u;
    combo_press(B_SAVE);
    check("HOME+SAVE twice: the slot empty, its clip kept (the song shows it)", ok && !set.tbl[0][5] &&
                                                                                 clips[set.tbl[0][0] - 1u].used);
    ui.tsel = 6;
    set.lane = 1;
    host_frame();
    host_turn(EN_K1, 1);
    host_frame();
    check("KNOB 1: an empty slot takes the lane's first clip", set.tbl[1][6] == arr.pl[1][pl_at(1, 0)].clip);
    host_turn(EN_K1, -1);
    host_frame();
    check("KNOB 1 back: EMPTY", set.tbl[1][6] == 0u);
    host_turn(EN_K2, -1);
    host_frame();
    check("KNOB 2: the launch quantize (1 BEAT)", set.tq == TQ_BEAT);
    host_turn(EN_K2, 1);
    host_frame();

    /* a performance into the arrangement: row 1 from bar 1, row 3 from bar 4, STOP in bar 6 */
    set.cursor = 0;
    set.countin = 0;
    press(B_REC);
    host_press(B_HOME, 1);
    host_frame();
    tap_key(0);
    host_press(B_HOME, 0);
    host_frame();
    play_to(2u * TPB + TPQ);
    host_press(B_HOME, 1);
    host_frame();
    tap_key(4);                                  /* row 3: everything, from bar 4 */
    host_press(B_HOME, 0);
    host_frame();
    play_to(5u * TPB + 2u * TPQ);
    press(B_PLAY);
    render(2048);
    {
        int d0 = pl_at(0, 0), d3 = pl_at(0, 3), l0 = pl_at(2, 0), l3 = pl_at(2, 3), pd = pl_at(3, 1);
        check("the performance: drums row 1 at bars 1..3, then row 3 from bar 4",
              d0 >= 0 && arr.pl[0][d0].start == 0u && arr.pl[0][d0].len == 3u &&
                  arr.pl[0][d0].clip == set.tbl[0][0] && d3 >= 0 && arr.pl[0][d3].start == 3u &&
                  arr.pl[0][d3].len == 3u && arr.pl[0][d3].clip == set.tbl[0][2]);
        check("the performance: the lead silent (a rest) then its slot from bar 4",
              l0 < 0 && l3 >= 0 && arr.pl[2][l3].start == 3u && arr.pl[2][l3].clip == set.tbl[2][2]);
        check("the performance: the pad's old placement gone under its rest", pd < 0);
        check("the performance: placements only, no new clips", song_clips() == 5u);
    }
    press(B_FX);                                 /* (FX: out of THE TABLE, to the Arrangement) */
    set.zoom = 12;                               /* 8 bars across */
    lint("Arrangement after a performance", "build/shots/table_recorded.png");
    combo_press(B_FX);
    press(B_REC);                                /* REC twice: the performance undone */
    press(B_REC);
    p = pl_at(3, 0);
    check("REC tapped twice: the performance undone (the pad's placement back, 8 bars)",
          p >= 0 && arr.pl[3][p].start == 0u && arr.pl[3][p].len == 8u && pl_at(2, 0) < 0 && pl_at(2, 4) >= 0);
    if (sq.rec)
        press(B_REC);

    /* a slot's take: REC, a key on an empty slot, play an eighth, REC after a bar and a half */
    ui.tsel = 7;
    host_frame();
    press(B_REC);
    tap_key(WHITE[1]);                           /* white key 2: the bass's slot 8 */
    check("REC + an empty slot: it records (the song starts)", ui.sr_on == 1u && set.tbl[1][7]);
    play_to(TPQ / 2u);
    fm1_in.notes = 1u << 7;                      /* C4, an eighth */
    play_to(TPQ);
    fm1_in.notes = 0;
    play_to(TPB + 2u * TPQ);
    lint("THE TABLE recording a slot", "build/shots/table_slotrec.png");
    press(B_REC);
    render(4096);
    {
        uint32_t c = set.tbl[1][7] - 1u, k, found = 0;
        for (k = 0; k < clips[c].n; k++)
            found |= clips[c].ev[k].vel && clips[c].ev[k].key == 60u && clips[c].ev[k].tick == TPQ / 2u &&
                     clips[c].ev[k].len >= TPQ / 2u - T16;
        check("the slot's take: 2 bars (a bar and a half, rounded up), C4 on its 1.1.3",
              clips[c].bars == 2u && found && !sq.rec && ui.sr_on != 1u);
        check("the slot's take: the arrangement untouched (bar 8 of the bass as it was)", pl_at(1, 7) >= 0 &&
                                                                                            arr.pl[1][pl_at(1, 7)].clip != c + 1u);
        play_to(sq.pos + 3u * TPB);
        check("the slot's take loops in its 2 bars", sq.tb_mode[1] == TBM_CLIP && sq.tb_lt[1] < 2u * TPB);
    }
    press(B_PLAY);
    render(2048);

    /* stored with the song: across a power cycle */
    dirty |= DIRTY_SET;
    model_save();
    {
        uint8_t keep[NSLN][8];
        memcpy(keep, set.tbl, sizeof keep);
        power_cycle();
        check("THE TABLE across a power cycle (and the clip only a slot holds)",
              !memcmp(keep, set.tbl, sizeof keep) && clips[set.tbl[1][7] - 1u].used);
    }
    /* HOME: a tap in the Arrangement opens THE TABLE, a tap there goes back */
    set_view(V_ARR);
    press(B_HOME);
    ok = ui.view == V_TBL && host_led[panel.btn[B_HOME]];
    press(B_HOME);
    check("HOME tapped: THE TABLE from the Arrangement, the Arrangement from THE TABLE", ok && ui.view == V_ARR);
    {                                            /* a menu closed goes back to the mode it was opened from */
        static const uint32_t menu[] = {B_EDIT, B_SCL, B_ARP, B_SEQ, B_GLO, B_HOME};
        uint32_t i, m, back_tbl = 1, back_arr = 1, lane0 = set.lane;
        for (m = 0; m < 2u; m++) {
            for (i = 0; i < sizeof menu / sizeof menu[0]; i++) {
                set_view(m ? V_ARR : V_TBL);
                set.lane = 1;                    /* (a synth lane: the ARP view is a synth lane's) */
                host_frame();
                press(menu[i] == B_HOME ? B_EDIT : menu[i]);   /* open it (HOME: from the Sound view) */
                ok = ui.view != V_ARR && ui.view != V_TBL;
                press(menu[i]);                  /* and close it */
                if (m)
                    back_arr &= ok && ui.view == V_ARR;
                else
                    back_tbl &= ok && ui.view == V_TBL;
            }
        }
        set.lane = (uint8_t)lane0;
        check("a menu closed (EDIT, SCL, ARP, SEQ, GLO, HOME) from THE TABLE: back to THE TABLE", back_tbl);
        check("a menu closed from the Arrangement: back to the Arrangement", back_arr);
        set_view(V_ARR);
    }

    /* SEQ in THE TABLE: an empty slot gets a new clip, and the Clip view edits that clip, not the song */
    press(B_HOME);
    set.lane = 2;
    ui.tsel = 6;
    host_frame();
    {
        uint32_t n0 = song_clips(), np = 0, np1 = 0, i, c;
        for (l = 0; l < NLANES; l++)
            for (i = 0; i < NPLACE; i++)
                np += arr.pl[l][i].clip != 0u;
        ok = !set.tbl[2][6];
        press(B_SEQ);
        c = set.tbl[2][6];
        check("SEQ on an empty slot: a new empty 1-bar clip in it, the Clip view on it",
              ok && c && clips[c - 1u].used && clips[c - 1u].bars == 1u && !clips[c - 1u].n &&
                  ui.view == V_CLIP && ui.tb_ed && cur_clip() == (int)c - 1 && song_clips() == n0 + 1u);
        tap_key(WHITE[2]);                       /* stopped: step entry */
        for (l = 0; l < NLANES; l++)
            for (i = 0; i < NPLACE; i++)
                np1 += arr.pl[l][i].clip != 0u;
        check("step entry on a slot's clip: the note in it, the arrangement untouched",
              clips[c - 1u].n == 1u && clips[c - 1u].ev[0].tick == 0u && np1 == np);
        lint("the Clip view on a slot's clip", "build/shots/table_slot_edit.png");
        press(B_SEQ);
        check("SEQ in a slot's clip: back to THE TABLE", ui.view == V_TBL && !ui.tb_ed);
        check("THE TABLE: white key 3 lit for the lead's slot in this row", host_led[14u + WHITE[2]]);
        press(B_SEQ);
        ok = ui.view == V_CLIP && cur_clip() == (int)c - 1 && song_clips() == n0 + 1u;
        press(B_SEQ);
        check("SEQ on a filled slot: its clip, no new one", ok && ui.view == V_TBL);
        tap_key(WHITE[2]);                       /* white key 3: the lead's slot in this row, the song starts */
        render(4096);
        check("white key 3: the lead launches the cursor row's slot", sq.playing && set.lane == 2u &&
                                                                         sq.tb_mode[2] == TBM_CLIP && sq.tb_slot[2] == 7u);
        for (l = 0, ok = 1; l < NLANES; l++)
            ok &= l == 2u || sq.tb_mode[l] == TBM_STOP;
        check("a launch from stopped: only it plays, the other lanes silent (not the arrangement)", ok);
        {                                        /* its key lit steady: on at two half beats in a row */
            uint32_t on0;
            play_to((sq.pos / TPBEAT + 1u) * TPBEAT + 2u);
            host_frame();
            on0 = host_led[14u + WHITE[2]];
            play_to(sq.pos + TPBEAT / 2u);
            host_frame();
            check("THE TABLE: a playing slot's key lit steady (no blinking)", on0 && host_led[14u + WHITE[2]]);
        }
        tap_key(WHITE[2]);                       /* pressed again: it stops at the next bar */
        check("a playing slot pressed again: its stop queued", sq.tb_q[2] == TB_STOP && sq.tb_mode[2] == TBM_CLIP);
        tap_key(WHITE[2]);
        ok = !sq.tb_q[2];
        tap_key(WHITE[2]);
        check("pressed while its stop waits: it plays on (and once more: the stop again)", ok && sq.tb_q[2] == TB_STOP);
        play_to((sq.pos / TPB + 1u) * TPB + 2u);
        check("the stop fires on the bar line: the lane silent", sq.tb_mode[2] == TBM_STOP && sq.playing);
        tap_key(WHITE[2]);
        play_to((sq.pos / TPB + 1u) * TPB + 2u);
        check("pressed once more: it launches again", sq.tb_mode[2] == TBM_CLIP && sq.tb_slot[2] == 7u);
        tap_key(WHITE[0]);                       /* the drums' slot 7 is empty: it says so, the lane stays silent */
        render(4096);
        check("an empty slot launched: the lane still silent", sq.tb_mode[0] == TBM_STOP);
        press(B_OCTUP);                          /* OCT+: the lanes back to the arrangement */
        play_to((sq.pos / TPB + 1u) * TPB + 2u);
        for (l = 0, ok = 1; l < NLANES; l++)
            ok &= sq.tb_mode[l] == TBM_ARR;
        check("OCT+ after it: every lane the arrangement's again", ok);
        press(B_PLAY);
        render(2048);
        press(B_HOME);                           /* (back to the Arrangement) */
    }

    /* sixteen rows, a page of eight on the screen */
    combo_press(B_FX);
    ui.tsel = 0;
    host_frame();
    host_turn(EN_SELECT, 30);                    /* SELECT stops at the last slot */
    host_frame();
    check("SELECT: the cursor reaches slot 16 and stops there", ui.tsel == NSLOT - 1u && NSLOT == 16u);
    host_turn(EN_SELECT, -4);                    /* slot 12, page 2 */
    host_frame();
    set.lane = 1;
    host_turn(EN_K1, 1);
    host_frame();
    check("KNOB 1 on slot 12: the bass's first clip, kept beside slots 1..8",
          ui.tsel == 11u && set.tbl_hi[1][3] == arr.pl[1][pl_at(1, 0)].clip && TBL(1, 11) == set.tbl_hi[1][3]);
    render(2048);
    lint("THE TABLE, page 2 (slots 9..16)", "build/shots/table_page2.png");
    host_press(B_HOME, 1);                       /* HOME + white key 4 on page 2: row 12, the song starts */
    host_frame();
    tap_key(WHITE[3]);
    host_press(B_HOME, 0);
    host_frame();
    render(4096);
    check("HOME + white key 4 on page 2: row 12 launched (the bass), the empty lanes stopped",
          sq.playing && sq.tb_mode[1] == TBM_CLIP && sq.tb_slot[1] == 12u && sq.tb_mode[0] == TBM_STOP);
    press(B_PLAY);
    render(2048);
    dirty |= DIRTY_SET;
    model_save();
    power_cycle();
    check("slot 12 across a power cycle", set.tbl_hi[1][3] == arr.pl[1][pl_at(1, 0)].clip);
    {
        set_t s = set;                           /* a v0.4 record (it ends after the launch quantize), over the
                                                  * one just saved: the clips stay, so slots 1..8 must too */
        uint32_t k;
        s.bpm = 103;
        store_save(SLOT_SET, APP_ID, &s, (uint32_t)offsetof(set_t, tbl_hi));
        power_cycle();
        for (l = 0, ok = 1; l < NSLN; l++)
            for (k = 0; k < 8u; k++)
                ok &= set.tbl_hi[l][k] == 0u;
        check("a v0.4 settings record: slots 1..8 kept, 9..16 empty", ok && set.bpm == 103u && set.tbl[0][0]);
    }
    ui.tsel = 0;
    if (ui.view == V_TBL)                        /* (a power cycle opens the Arrangement) */
        press(B_HOME);
    render(2048);

    combo_press(B_FX);
    ok = ui.view == V_TBL;
    combo_press(B_FX);
    check("HOME+FX twice: THE TABLE, then back to the Arrangement", ok && ui.view == V_ARR);
    press(B_FX);
    check("FX: the FX view (not THE TABLE)", ui.view == V_FX);
    press(B_FX);
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);            /* (a crash keeps the lines before it) */
    if (system("mkdir -p build/shots"))
        return 1;
    screens();
    sound();
    arrangement();
    auto_lane();
    swing();
    rec_length();
    finish_features();
    split_glue();
    editor_shots();
    fx_scale();
    engines();
    arp_test();
    snd_migration();
    presets();
    persistence();
    songs_test();
    save_test();
    demo();
    battery();
    chord_test();
    notefocus_test();
    presetpage_test();
    envview_test();
    clearbar_test();
    table_test();
    bt_test();
    uhost_test();
    puts(failed ? "APP TEST FAILED" : "app test passed");
    return failed ? 1 : 0;
}
