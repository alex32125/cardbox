/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Alex Wang */
/* The performance FX, the main loop's side (docs/SPEC.md "Performance FX"): HOME held + KNOB 1..4, in any view,
 * sets GLITCH, FILTER, STOP and THROW on the whole mix (the sound is dbx_dsp.c pfx_run, dly_throw). A knob turned
 * with HOME held counts as a combination (the help card closes, HOME's release does not go to the Arrangement), and
 * while HOME stays held the body shows the four as chips. The values stay where they are left; HOME + ENV turns all
 * four off. They are a live gesture: not stored, off at power-on. The ISR takes pfx_req once a block. */

enum { PFX_GLITCH, PFX_FILTER, PFX_STOP, PFX_THROW };
#define PFX_MID 64u                  /* FILTER: the middle is off */
static uint8_t pfxv[4] = {0, PFX_MID, 0, 0};
static uint8_t pfx_shown;            /* the chips are up (HOME held after a knob turn) */
static uint8_t pfx_kf = 4u;          /* the knob turned last (its chip rings gold), 4: none */

static const char *const PFX_NAME[4] = {"GLITCH", "FILTER", "STOP", "THROW"};
static const char *const PFX_GL[5] = {"OFF", "1/8", "1/16", "1/32", "1/64"};

static int pfx_any(void)
{
    return pfxv[PFX_GLITCH] || pfxv[PFX_FILTER] != PFX_MID || pfxv[PFX_STOP] || pfxv[PFX_THROW];
}

static void pfx_publish(void)
{
    uint32_t k;
    for (k = 0; k < 4u; k++)
        pfx_req[k] = pfxv[k];
}

static void pfx_all_off(void)                    /* HOME + ENV */
{
    pfxv[PFX_GLITCH] = pfxv[PFX_STOP] = pfxv[PFX_THROW] = 0;
    pfxv[PFX_FILTER] = PFX_MID;
    pfx_publish();
    toast("PERFORMANCE FX OFF");
}

/* the knobs, every frame (dbx_ui.c encoders): with HOME held they are the FX (and are used up here) */
static void pfx_encoders(int32_t *kd)
{
    uint32_t k;
    int held = panel_held(B_HOME);
    if (!held && pfx_shown) {                    /* HOME let go: the view again */
        pfx_shown = 0;
        pfx_kf = 4u;
        app_redraw = 1;
    }
    pfx_arm = (uint8_t)(held || pfx_any() || (sq.playing && auto_gs()));   /* the buffer fills while a slice could
                                                  * be wanted (an AUTO clip with GLITCH or STOP in the song too) */
    if (!held)
        return;
    for (k = 0; k < 4u; k++) {
        int32_t d = kd[k], v = pfxv[k];
        if (!d)
            continue;
        kd[k] = 0;
        switch (k) {
        case PFX_GLITCH: v = clampi(v + (d > 0 ? 1 : -1), 0, 4); break;   /* one length a detent */
        case PFX_FILTER: v = clampi(v + d * 2, 0, 127); break;            /* (even steps: the middle is reached) */
        default: v = clampi(v + d * 3, 0, 127); break;
        }
        pfxv[k] = (uint8_t)v;
        auto_live(k, (uint32_t)v);               /* (the hand wins over the AUTO lane; REC on it: written) */
        pfx_kf = (uint8_t)k;
        ui.combo_used = 1;                       /* a combination: HOME's release does nothing more */
        if (ui.help || !pfx_shown) {
            ui.help = 0;
            pfx_shown = 1;
            app_redraw = 1;
        }
    }
    pfx_publish();
}

static int pfx_panel(void) { return pfx_shown && panel_held(B_HOME); }

static int auto_gs(void)                          /* an AUTO clip in the song sets GLITCH or STOP (cached by model_gen) */
{
    static uint32_t gen = 0xFFFFFFFFu;
    static uint8_t has;
    uint32_t c, i;
    if (gen != model_gen) {
        gen = model_gen;
        has = 0;
        for (c = 0; c < NCLIPS && !has; c++)
            if (clips[c].used && clips[c].lane == L_AUTO)
                for (i = 0; i < clips[c].n; i++)
                    if (clips[c].ev[i].vel && (clips[c].ev[i].key == AT_GLITCH || clips[c].ev[i].key == AT_STOP))
                        has = 1;
    }
    return has;
}

static void pfx_value(char *b, uint32_t k)       /* what a chip shows */
{
    uint32_t v = pfxv[k];
    switch (k) {
    case PFX_GLITCH: str_cpy(b, PFX_GL[v % 5u], 8); break;
    case PFX_FILTER: str_cpy(b, v == PFX_MID ? "OFF" : v < PFX_MID ? "LP" : "HP", 8); break;
    case PFX_STOP:
        if (!v)
            str_cpy(b, "OFF", 8);
        else {                                   /* 1.5 s .. 0.1 s, as dbx_dsp.c pfx_stop_go: 15^(-(v-1)/126) */
            uint32_t ms = 1500u << 8, i;
            for (i = 1; i < v; i++)
                ms = ms * 251u / 256u;           /* (15^(-1/126) ~ 0.97874 ~ 250.6/256) */
            ms = ((ms >> 8) + 50u) / 100u;       /* tenths */
            b[0] = (char)('0' + ms / 10u);
            b[1] = '.';
            b[2] = (char)('0' + ms % 10u);
            b[3] = 'S';
            b[4] = 0;
        }
        break;
    default:
        if (!v)
            str_cpy(b, "OFF", 8);
        else
            fmt_int(b, (int32_t)((v * 100u + 63u) / 127u));
        break;
    }
}

static uint32_t pfx_sig(void)
{
    return hsh(hsh(hsh(hsh(hsh(hsh(H0, 0x9F1u), pfxv[0]), pfxv[1]), pfxv[2]), pfxv[3]), pfx_kf + set.lane * 8u);
}

static void pfx_draw_card(void)                  /* what the four do, as the help card lays out its rows */
{
    static const struct { const char *k, *a; } ROW[5] = {
        {"GLITCH", "BEAT REPEAT"}, {"FILTER", "LOW < OFF > HIGH"}, {"STOP", "TAPE STOP"},
        {"THROW", "INTO THE DELAY"}, {"HOME+ENV", "ALL OFF"}};
    uint32_t r;
    cv_begin(240, 106, C_NIGHT);
    pill(2, 0, 236, 104, C_CARD, C_NIGHT);
    for (r = 0; r < 5u; r++) {
        int32_t y = (int32_t)r * 20 + 3;
        int on = r < 4u && (r == PFX_FILTER ? pfxv[r] != PFX_MID : pfxv[r] != 0u);
        cv_text(10, y + CAP_IN(M, 20), &AF_M, ROW[r].k, r < 4u && !on ? C_MUTED : C_TEAL);
        cv_text_r(230, y + CAP_IN(M, 20), &AF_M, ROW[r].a, C_TEXT, C_CARD);
    }
    cv_blit(0, BODY_Y + 2u);
}

static void pfx_draw_rail(void)                  /* the four chips on the felt, KNOB 1..4 */
{
    uint32_t k;
    cv_begin(240, 92, C_FELT);
    cv_rect(0, 0, 240, 2, C_RAIL_TOP);
    for (k = 0; k < 4u; k++) {
        char b[8];
        uint32_t mx = k == PFX_GLITCH ? 4u : k == PFX_FILTER ? 128u : 127u;   /* (128: the middle shows no arc) */
        pfx_value(b, k);
        chip(30 + (int32_t)k * 60, 38, pfxv[k], mx, k == PFX_FILTER, b, PFX_NAME[k], pfx_kf == k);
    }
    cv_blit(0, BODY_Y + 120u);
}

static void pfx_draw_body(int full)              /* dbx_ui.c draw_body, while pfx_panel() */
{
    uint32_t h = pfx_sig();
    area(A_B0, h, full, pfx_draw_card);
    area(A_B1, h + 1u, full, pfx_draw_rail);
}
