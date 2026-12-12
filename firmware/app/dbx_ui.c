/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Alex Wang */
/* Cardbox's main loop side: the views (Arrangement, Clip, Sound, FX, Scale, Mixer, and Global while GLO is held),
 * the panel's controls, the takes written into clips, the LEDs. docs/SPEC.md has the controls table this follows.
 *
 * The look is the heist deck (Design canvas "Cardbox Heist UI"): a high-stakes card table lit for a robbery. Ink
 * black, poker felt, off-white "bone" type and card faces, one gunshot red (REC, the playhead, warnings, the opening)
 * and gold for the cursor and what is on. The lanes are suits (dbx_model.c LANE_COL). No boxes: a value sits on a
 * poker chip on the felt rail (in the order of KNOB 1..4), a page is a card in a hand, a value shown for a moment
 * is a dealt card, good news a rubber stamp, a question red tape. Titles and values in Bebas Neue (AF_V T H W),
 * labels in Inter Tight (AF_S M). The suits and the opening's pictures are drawn at build time (heist_art.h).
 *
 * Drawing is lazy (platform.md): the screen is cut into areas, each with a signature of everything it shows; a frame
 * draws only the areas whose signature changed, all of them after app_redraw or a change of view. Animations are
 * signatures that change with time for a moment. The playhead lives in thin areas of its own (the rulers), so playing
 * redraws a few thousand pixels, not the screen (a full one costs ~75 ms). While the dialog box shows, the body
 * under it waits and is drawn whole when the box goes. */

enum { V_ARR, V_CLIP, V_SOUND, V_MIX, V_FX, V_SCL, V_ARP, V_TBL, NV };
static const char *const VIEW_NAME[NV] = {"ARRANGE", "CLIP", "SOUND", "MIXER", "FX", "SCALE", "ARP", "THE TABLE"};
enum { A_HEAD, A_B0, A_B1, A_B2, A_B3, A_POP, NA };
#include "heist_art.h"               /* the suits, the opening's pictures (tools/gen_heist_art.py) */
#define HEAD_H 26u
#define BODY_Y 28u
#define GRID_X 42                /* the Clip view's timeline: x 42 .. 234 */
#define CLIP_W 192
#define ARR_X 46                 /* the Arrangement's first bar */
#define ARR_W 192
#define LANE_H 31                /* six lanes (v0.6: the AUTO lane) under the ruler: 20 + 6 x 31 = 206 */
#define NGROWS 13u               /* Global's rows (eight on the screen, they scroll) */
#define GR_BT 9u                 /* ... BLUETOOTH */
#define GR_BTDEV 10u             /* ... BT DEVICE */
#define GR_UHOST 11u             /* ... USB HOST */
#define GR_KEYLIT 12u            /* ... KEY LIGHT */
#define HOLD_MS 400u
#define HELP_MS 500u
#define DTAP_MS 300u
#define POP_Y 150u               /* the dialog box: rows 150 .. 237 */
#define POP_H 88u

/* the theme: modern graphite (flat dark surfaces, soft white type, one teal accent, the lanes in clean saturated
 * hues); the ux tokens are set from it in ui_theme. The names are the roles' (TEAL: the brand colour) */
#define C_NIGHT RGB(11, 11, 13)          /* the background: ink */
#define C_BAR RGB(11, 11, 13)            /* the title bar (a hairline under it sets it apart) */
#define C_CARD RGB(28, 27, 30)           /* surfaces */
#define C_CARD_HI RGB(46, 44, 46)        /* a selected surface, tracks */
#define C_BORDER RGB(42, 42, 46)         /* hairlines, surface edges */
#define C_TEXT RGB(237, 230, 214)          /* bone */
#define C_TEXT_HI RGB(248, 244, 234)
#define C_MUTED RGB(150, 145, 136)         /* smoke */
#define C_DIM RGB(92, 90, 86)
#define C_TEAL RGB(212, 175, 90)         /* gold: values, what is on (the name is the old role's) */
#define C_TEAL_LT RGB(236, 210, 146)
#define C_TEAL_DK RGB(122, 98, 46)
#define C_CORAL RGB(224, 36, 46)         /* the shot red: the playhead, REC, warnings */
#define C_YELLOW RGB(240, 198, 84)       /* the cursor, the knob being turned */
#define C_WHITE RGB(255, 255, 255)
#define C_INK RGB(11, 11, 13)            /* dark text on the bright colours and on card faces */
/* the grid: 2 px for bars and beats (a 1 px dark line vanishes when the screen is shown scaled down, as the
 * emulator does), and a line between rows */
#define C_GRID_BAR RGB(64, 100, 82)      /* a bar line (every 4th bar in the Arrangement) */
#define C_GRID_BEAT RGB(38, 72, 57)      /* a beat (a bar in the Arrangement) */
#define C_GRID_SUB RGB(27, 58, 45)       /* a grid step (a beat in the zoomed Arrangement) */
#define C_GRID_ROW RGB(22, 50, 38)       /* between rows */
#define C_BAND RGB(15, 42, 31)
#define C_FELT RGB(15, 42, 31)           /* the rail and the mixer's table */
#define C_FELT_HI RGB(30, 64, 50)        /* a chip's empty track, a lit felt */
#define C_RAIL_TOP RGB(64, 54, 32)       /* the rail's brass edge */
#define C_DEEP RGB(90, 18, 22)           /* a card's back */
#define C_BACK_EDGE RGB(138, 58, 62)     /* its border, its lattice */
#define C_RED C_CORAL
#define C_GOLD C_TEAL           /* the felt: every other beat in the Clip view, the lanes' bands */

static struct {
    uint8_t apage;               /* the ARP view's page */
    uint8_t lpage;               /* the Scale view's page: 0 SCALE LOCK, 1 CHORD */
    /* THE TABLE (HOME+FX) */
    uint8_t tsel;                /* the slot (row) under the cursor; the lane is set.lane */
    uint8_t home_v;              /* the mode the menus go back to: V_ARR or V_TBL, whichever was last open */
    uint8_t tb_ed;               /* the Clip view shows the slot set.lane / tsel (SEQ in THE TABLE), not a placement */
    uint8_t sr_on;               /* a slot's take: 1 recording, 2 ended (its last notes still drain in), 0 none */
    uint8_t sr_lane, sr_slot, sr_clip, sr_fired;   /* where; its clip; its launch has fired (sr_m0 is set) */
    uint32_t sr_m0, sr_end;      /* sq.mono at its launch; its length in ticks once ended */
    int16_t pf_pl[NLANES];       /* the performance being written: each lane's growing placement, -1 none */
    int16_t pf_rest[NLANES];     /* a stopped lane: the next bar it clears, -1 none */
    uint8_t pf_was;              /* writing a performance at the last frame */
    uint8_t tclr_armed;          /* HOME+SAVE pressed once in THE TABLE: a second time empties the slot */
    uint32_t tclr_t;
    uint8_t view, global, help, splash, spage, dpage, fpage, gsel, msel, roll_base;
    uint8_t last_note;
    uint8_t cgrid, cspan, clen;  /* Clip view: grid (GRID_TICKS), zoom level (SPANQ), entry length in grid steps */
    uint8_t roll;                /* Clip view, a synth lane: the piano roll (0: the note cards) */
    uint8_t atgt;                /* Clip view, the AUTO lane: the target KNOB 1 picked (AT_*) */
    uint8_t auto_last[NAUTO];    /* the AUTO lane's take: the value written last per target (+1, 0 none) */
    uint32_t auto_t[NAUTO];      /* when each target was last turned by hand (auto_touch lets go after 300 ms) */
    uint8_t entry_pending;       /* a note was written: the cursor moves on when every key is up */
    uint8_t del_armed;           /* HOME+SAVE pressed once: a second time deletes the clip */
    uint8_t pstyle, ppos, pabsent;   /* Sound view, PRESET page: the style filter (0: ALL), the sound's place in it */
    uint8_t nfocus;              /* Clip view: which note at the cursor KNOB 1..3 edit (HOME+ALGO): 0 all of them (the
                                  * chord), 1 the highest, 2 the next one down ... (as the cards list them) */
    uint8_t clr_armed;           /* HOME+SCL pressed once (Clip view): a second time clears that bar */
    uint8_t songs;               /* the song loader is up (SAVE or HOME+ARP) */
    uint8_t s_save;              /* ... opened by SAVE: a save there closes it again */
    uint8_t ssel, s_arm, s_arm_row, s_need;   /* its row; the action asked (1 load, 2 store, 3 delete) on which row;
                                               * the blocks the song in memory takes */
    uint32_t s_arm_t;
    uint8_t sx_on, sx_tail, sx_pct;   /* the SysEx send: running, its end still in the ring, how far */
    uint32_t sx_total, sx_done, sx_sum, sx_t, sx_r;
    uint8_t new_armed;           /* HOME+EDIT pressed once: a second time clears the song */
    uint32_t new_t;
    uint8_t pop_shown;           /* the dialog box is on the screen */
    /* Bluetooth (Global's BLUETOOTH and BT DEVICE rows; bt_follow) */
    uint8_t bt_boot;             /* the power-on start done (or skipped) */
    uint8_t bt_scan;             /* the scan running for the BT DEVICE row */
    uint8_t bt_pend, bt_pick;    /* a device picked with a knob, waiting to connect: 0 NONE (let go), else found + 1 */
    uint32_t bt_pick_t;          /* when it was turned last */
    char bt_pick_name[BT_NAME_MAX + 1];
    uint8_t bt_link;             /* what was linked at the last frame: 0 none, 1 a computer, 2 a device */
    uint8_t uh_boot;             /* USB HOST's power-on switch done (or not wanted) */
    uint8_t anim_key;            /* the step that pops: its key, its tick, since when */
    uint16_t anim_tick;
    uint16_t ccur;               /* Clip view: the cursor, a tick in the clip */
    uint16_t cv0;                /* Clip view: the tick at its left edge (it scrolls with the cursor) */
    uint16_t csp16;              /* Clip view: its width now, ticks x16 (it glides to the zoom level's) */
    uint32_t a0t;                /* Arrangement: the tick at its left edge (to 128 bars of 12/8) */
    uint16_t avis16;             /* Arrangement: bars across now, x16 (it glides to the zoom level's) */
    int16_t azx, czx;            /* gliding: the x the cursor is held at (-1: not gliding) */
    int16_t copy_clip, copy_len;
    int16_t take_pl[NLANES];     /* the placement the current take made on each lane (extended as it goes on) */
    uint8_t take_end;            /* a recording pass has just ended: take_trim after its last notes are in */
    uint8_t rec_was;             /* recording at the last frame (a new pass starts new takes) */
    uint32_t zoom_t;             /* the zoom's last turn (the gauge shows for a second) */
    uint32_t splash_t0, splash_f; /* the opening: since when, the shot drawn last */
    uint8_t sfx_shot;            /* the opening: the shot after the last that made its sound */
    uint8_t busted;              /* the BUSTED card before the opening: 1 to draw, 2 drawn (since splash_t0) */
    uint8_t pop_good;            /* the message is good news (a red stamp) */
    uint8_t pop_kind;            /* the kind on screen: 0 a dealt card, 1 tape, 2 a stamp (each its own place) */
    uint8_t kf;                  /* the knob turned last (its chip rings gold for a second), since kf_t */
    uint32_t kf_t;
    uint32_t clr_t, del_t, glo_t, home_t, rec_tap_t, pop_until, spark_t0, anim_t0, last_buttons, last_notes;
    uint32_t sig[NA];
    uint32_t combo_used;         /* HOME held: a combination used, so its release does nothing more */
    char pop_t[40], pop_v[24];   /* the dialog box: a title (or a message) and a value ("" for a message) */
} ui;

static uint32_t hsh(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }

/* the performance FX (dbx_pfx.c, included after this file): HOME + KNOB 1..4 */
static void pfx_encoders(int32_t *kd);
static int pfx_panel(void);
static int auto_gs(void);
static void pfx_draw_body(int full);
static int pfx_any(void);
static void pfx_all_off(void);
static uint8_t pfxv[4];                          /* (dbx_pfx.c: the performance FX's knobs) */
#define H0 2166136261u

static void popup(const char *title, const char *val)   /* a value (or, val 0, a message) in the dialog box */
{
    ui.pop_good = 0;
    str_cpy(ui.pop_t, title, sizeof ui.pop_t);
    str_cpy(ui.pop_v, val ? val : "", sizeof ui.pop_v);
    ui.pop_until = fm1_ms + (val ? 1000u : 1600u);
}
static void toast(const char *s) { popup(s, 0); }
static void sparkle(const char *s)               /* good news: a message, its accent bar teal for a moment */
{
    toast(s);
    ui.spark_t0 = fm1_ms ? fm1_ms : 1u;
    ui.pop_good = 1;
}

static uint32_t str_hash(const char *s)
{
    uint32_t h = H0;
    while (*s)
        h = hsh(h, (uint8_t)*s++);
    return h;
}

static void sfmt(char *b, int32_t v, int plus)   /* signed decimal, "+" on request */
{
    if (plus && v > 0)
        *b++ = '+';
    fmt_int(b, v);
}

static void cat(char *d, const char *s, uint32_t n)   /* append */
{
    uint32_t k = str_len(d);
    str_cpy(d + k, s, n > k ? n - k : 0);
}

static void popup_num(const char *title, int32_t v, int plus, const char *unit)
{
    char b[24];
    sfmt(b, v, plus);
    if (unit)
        cat(b, unit, sizeof b);
    popup(title, b);
}

static void bars_text(char *b, uint32_t n)       /* "1 BAR", "4 BARS" */
{
    fmt_int(b, (int32_t)n);
    cat(b, n == 1u ? " BAR" : " BARS", 16);
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* --------------------------------------------------------- what is where --- */
/* Editing a slot's clip (ui.tb_ed): no placement is shown, so everything that works on one (its length, split, glue,
 * copy, delete, the playhead's bar) finds none, and the clip is the slot's. */
static int cur_pl(void) { return ui.tb_ed ? -1 : pl_at(set.lane, set.cursor); }
#define STEP_LANE() (set.lane == L_DRUMS || set.lane == L_AUTO)   /* the Clip view steps (no lengths, no roll) */

static int cur_clip(void)                        /* the clip under the cursor on the selected lane, -1: none */
{
    int p = cur_pl();
    if (ui.tb_ed) {
        uint32_t v = TBL(set.lane, ui.tsel % NSLOT);
        return v && v <= NCLIPS && clips[v - 1u].used ? (int)v - 1 : -1;
    }
    return p < 0 ? -1 : (int)arr.pl[set.lane][p].clip - 1;
}

/* The zoom is soft: four levels to each doubling, and the view glides to a new level over a few frames, the cursor
 * held where it was on the screen. Arrangement: 1 .. 64 bars across (set.zoom 0..24); Clip view: 1 beat .. 8 bars
 * (ui.cspan 0..20). Both views start where they like (a tick, not a whole bar or page) and scroll with their cursor,
 * a quarter of the view ahead of it. */
#define NZA 25u
#define NZC 21u                 /* the Clip view's levels (SPANQ) */
static const uint16_t ARR_VIS16[NZA] = {16,  19,  23,  27,  32,  38,  45,  54,  64,  76,  91,  108, 128,
                                        152, 181, 215, 256, 304, 362, 431, 512, 609, 724, 861, 1024};   /* bars x16 */
static uint32_t arr_vis(void) { return (ARR_VIS16[set.zoom % NZA] + 8u) / 16u; }   /* bars across (the level's) */
static uint32_t arr_viewt(void) { return (uint32_t)ui.avis16 * TPB / 16u; }         /* ticks across now */
static int32_t ax(uint32_t t)                    /* a tick of the song on the screen (left of ARR_X: before the view) */
{
    return ARR_X + ((int32_t)t - (int32_t)ui.a0t) * 16 * ARR_W / ((int32_t)ui.avis16 * (int32_t)TPB);
}
static int32_t arr_x(uint32_t bar) { return ax(bar * TPB); }
static uint32_t arr_first(void) { return ui.a0t / TPB; }   /* the first bar on the screen (maybe only its end) */
static int32_t arr_bar_w(void) { return 16 * ARR_W / (int32_t)ui.avis16; }   /* a bar's width in pixels */
static void arr_follow(void)
{
    int32_t v = (int32_t)arr_viewt(), m = v / 4, a = ui.a0t, c = (int32_t)set.cursor * (int32_t)TPB;
    if (m > v - (int32_t)TPB)
        m = v - (int32_t)TPB;
    if (ui.azx >= 0)                             /* gliding: the cursor stays at its x */
        a = c - (ui.azx - ARR_X) * (int32_t)ui.avis16 * (int32_t)TPB / (16 * ARR_W);
    if (c < a)
        a = c - m;
    if (c + (int32_t)TPB > a + v)
        a = c + (int32_t)TPB + m - v;
    ui.a0t = (uint32_t)clampi(a, 0, (int)(MAXBARS * TPB) - v);
}
static void arr_zoom(int32_t d)
{
    if (ui.azx < 0)
        ui.azx = (int16_t)clampi(arr_x(set.cursor), ARR_X, ARR_X + ARR_W - 1);
    set.zoom = (uint8_t)clampi(set.zoom + d, 0, NZA - 1);
    ui.zoom_t = fm1_ms ? fm1_ms : 1u;
}
static uint16_t glide(uint16_t cur, uint16_t tgt)   /* a third of the way there each frame */
{
    int32_t d = ((int32_t)tgt - (int32_t)cur) / 3;
    if (!d)
        d = tgt > cur ? 1 : tgt < cur ? -1 : 0;
    return (uint16_t)(cur + d);
}
/* the zoom knob: every detent, but at most two levels a frame */
static int32_t zoom_step(int32_t d) { return clampi(d, -2, 2); }
#define GAUGE_MS 1000u

static const char *const NOTE_NAMES[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static void note_name(char *b, uint32_t n)
{
    str_cpy(b, NOTE_NAMES[n % 12u], 4);
    fmt_int(b + str_len(b), (int32_t)(n / 12u) - 1);
}

static const char *pst_style_name(uint32_t style) { return style ? STYLE_NAME[(style - 1u) % NSTYLE] : "ALL"; }
static void param_text(char *b, const pdef_t *d, uint32_t v)
{
    switch (d->kind) {
    case K_BIP: sfmt(b, (int32_t)v - 64, 1); break;
    case K_SEMI: sfmt(b, (int32_t)v - 24, 1); break;
    case K_WAVE: str_cpy(b, WAVE_NAME[v % 5u], 12); break;
    case K_ALGO: str_cpy(b, ALGO_NAME[v & 3u], 12); break;
    case K_MODE: str_cpy(b, v ? "POLY" : "MONO", 12); break;
    case K_LFO: str_cpy(b, LFO_NAME[v % 3u], 12); break;
    case K_SYNC: str_cpy(b, DT_NAME[v % NDT], 12); break;
    case K_NOTE: str_cpy(b, NOTE_NAMES[v % 12u], 12); break;
    case K_SCALE: str_cpy(b, SC_NAME[v % NSC], 12); break;
    case K_SMODE: str_cpy(b, SM_NAME[v % NSM], 12); break;
    case K_ENGINE: str_cpy(b, ENG_NAME[v % NENG], 12); break;
    case K_FTYPE: str_cpy(b, FTYPE_NAME[v & 3u], 12); break;
    case K_MDEST: str_cpy(b, MDEST_NAME[v & 3u], 12); break;
    case K_LDEST: str_cpy(b, LDEST_NAME[v % 5u], 12); break;
    case K_RATIO: str_cpy(b, RATIO_NAME[v % NRATIO], 12); break;
    case K_ONOFF: str_cpy(b, v ? "ON" : "OFF", 12); break;
    case K_SUBOCT: str_cpy(b, v ? "-2 OCT" : "-1 OCT", 12); break;
    case K_CHOKE: str_cpy(b, CHOKE_NAME[v & 3u], 12); break;
    case K_AMODE: str_cpy(b, ARP_MODE_NAME[v % NAMODE], 12); break;
    case K_ARATE: str_cpy(b, ARP_RATE_NAME[v % NARATE], 12); break;
    case K_AOCT: fmt_int(b, (int32_t)(v & 3u) + 1); cat(b, v ? " OCTS" : " OCT", 12); break;
    case K_CMODE: str_cpy(b, CM_NAME[v % NCM], 12); break;
    case K_CTYPE: str_cpy(b, CT_NAME[v % NCT], 12); break;
    case K_CINV: str_cpy(b, CINV_NAME[v & 3u], 12); break;
    case K_CVOIC: str_cpy(b, CV_NAME[v % NCV], 12); break;
    case K_PSTYLE: str_cpy(b, pst_style_name(v), 12); break;
    case K_PSOUND:                                   /* its place in the list, -- for a sound from another style */
        if (ui.pabsent)
            str_cpy(b, "--", 12);
        else
            fmt_int(b, (int32_t)v + 1);
        break;
    default: fmt_int(b, (int32_t)v); break;
    }
}

/* ------------------------------------------------------------- the look --- */
static void ui_theme(void)                       /* the theme on the ux tokens (gfx.c) */
{
    palette_set(1u % NPALETTES);                 /* any colour palette (the GREY one is mono), then ours over it */
    ux.bg = C_NIGHT;
    ux.surf = C_CARD;
    ux.text = C_TEXT;
    ux.mid = C_MUTED;
    ux.dim = C_DIM;
    ux.line = C_BORDER;
    ux.theme = C_TEAL;
    ux.accent = C_YELLOW;
    ux.sel = C_TEAL;
    ux.tint = C_CARD_HI;
    ux.ink = C_INK;
    ux.raise = C_CARD_HI;
    ux.key = C_CARD_HI;
    ux.lane = C_BAND;
    ux.grid = C_GRID_SUB;
    ux.rec = C_CORAL;
    ux.light = 0;
    ux.mono = 0;
    ux.style = ST_FLAT;
    ux.gen++;                                    /* the text ramps follow */
}

/* a card: rounded, a t px edge */
static void card(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t fill, uint16_t edge, uint16_t under, int32_t t)
{
    cv_rrect(x, y, w, h, 6, edge, under);
    cv_rrect(x + t, y + t, w - 2 * t, h - 2 * t, 6 - t, fill, edge);
}

static void pill(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c, uint16_t under)   /* a rounded block */
{
    int32_t r = (w < h ? w : h) / 2;
    if (r > 4)
        r = 4;
    if (w >= 5 && h >= 5)
        cv_rrect(x, y, w, h, r, c, under);
    else if (w > 0 && h > 0)
        cv_rect(x, y, w, h, c);
}

static int fits_large(const char *s, int32_t w)  /* drawable in AF_L (its sparse glyphs) and narrow enough */
{
    const char *c;
    for (c = s; *c; c++)
        if (glyph_at(&AF_L, (uint8_t)*c) < 0)
            return 0;
    return text_w(&AF_L, s) <= w;
}

/* a slider: a 4 px rounded track, the amount filled in c (from the left, or from the middle for a bipolar value)
 * and a round thumb at the value. The thumb is 10 px, so the drawing reaches 3 px above and below the track. */
static void slider(int32_t x, int32_t y, int32_t w, uint32_t v, uint32_t max, int bip, uint16_t c, uint16_t under)
{
    int32_t px = x + (int32_t)(max ? (v > max ? max : v) * (uint32_t)w / max : 0u), a = x, z = px;
    cv_rrect(x, y, w, 4, 2, C_CARD_HI, under);
    if (bip) {                                   /* from the middle, a tick there */
        int32_t m = x + w / 2;
        a = px < m ? px : m;
        z = px < m ? m : px;
        cv_rect(m - 1, y - 2, 2, 8, C_DIM);
    }
    if (z - a >= 4)
        cv_rrect(a, y, z - a, 4, 2, c, C_CARD_HI);
    else if (z > a)
        cv_rect(a, y, z - a, 4, c);
    px = px < x + 5 ? x + 5 : px > x + w - 5 ? x + w - 5 : px;
    cv_rrect(px - 5, y - 3, 10, 10, 5, C_TEXT_HI, under);
}

/* a card's face and the lanes' marks: bone faces, and each lane's suit (heist_art.h SUIT10/14/20: joker, spade,
 * heart, diamond, club) drawn as an anti-aliased mask in c over `under` */
#define C_PAPER RGB(237, 230, 214)       /* a card's face */
static void suit_at(uint32_t l, int32_t x, int32_t y, uint32_t px, uint16_t c, uint16_t under)
{
    const uint8_t *mk;
    uint32_t sz;
    if (l >= L_AUTO) {                           /* the AUTO lane: no suit, a ramp and a step (automation) */
        int32_t s = px >= 20u ? 20 : px >= 14u ? 14 : 10, t = s >= 14 ? 2 : 1;
        (void)under;
        cv_line_t(x, y + s - 2, x + s / 2 - 1, y + 1, c, t);
        cv_rect(x + s / 2 - 1, y + 1, t, s / 2, c);
        cv_rect(x + s / 2 - 1, y + s / 2, s / 2 + 1, t, c);
        return;
    }
    mk = px >= 20u ? SUIT20[l % 5u] : px >= 14u ? SUIT14[l % 5u] : SUIT10[l % 5u];
    sz = px >= 20u ? 20u : px >= 14u ? 14u : 10u;
    cv_alpha(x, y, sz, sz, mk, ramp(c, under));
}

static int fits_in(const aafont_t *f, const char *s, int32_t w)   /* every glyph there and narrow enough */
{
    const char *c;
    for (c = s; *c; c++)
        if (glyph_at(f, (uint8_t)*c) < 0)
            return 0;
    return text_w(f, s) <= w;
}

/* the chips' arcs: a quarter sine in Q12, angles in 1/256 of a turn (0 = 3 o'clock, clockwise on the screen) */
static const int16_t SINQ[65] = {0, 101, 201, 301, 401, 501, 601, 700, 799, 897, 995, 1092, 1189, 1285, 1380, 1474,
    1567, 1660, 1751, 1842, 1931, 2019, 2106, 2191, 2276, 2359, 2440, 2520, 2598, 2675, 2751, 2824, 2896, 2967, 3035,
    3102, 3166, 3229, 3290, 3349, 3406, 3461, 3513, 3564, 3612, 3659, 3703, 3745, 3784, 3822, 3857, 3889, 3920, 3948,
    3973, 3996, 4017, 4036, 4052, 4065, 4076, 4085, 4091, 4095, 4096};
static int32_t isin(uint32_t a)
{
    a &= 255u;
    return a < 64u ? SINQ[a] : a < 128u ? SINQ[128u - a] : a < 192u ? -SINQ[a - 128u] : -SINQ[256u - a];
}
static int32_t icos(uint32_t a) { return isin(a + 64u); }
static int32_t rot_x(int32_t r, uint32_t a) { return (r * icos(a) + (icos(a) >= 0 ? 2048 : -2048)) / 4096; }
static int32_t rot_y(int32_t r, uint32_t a) { return (r * isin(a) + (isin(a) >= 0 ? 2048 : -2048)) / 4096; }

static void arc(int32_t cx, int32_t cy, int32_t r, uint32_t a0, uint32_t n, uint16_t c)   /* 3 px thick */
{
    uint32_t k;
    for (k = 0; k <= n; k++)
        cv_rect(cx + rot_x(r, a0 + k) - 1, cy + rot_y(r, a0 + k) - 1, 3, 3, c);
}

/* A poker chip for a knob (the Sound / FX / Scale / ARP rail): its rim arc the amount over 270 degrees (from the top
 * for a bipolar value), the body in the lane's suit colour with six edge spots, the value in its centre (a word too
 * wide sits on a plaque across the chip), the name under it; the knob being turned rings gold. 56 x 80 px */
static void chip(int32_t cx, int32_t cy, uint32_t v, uint32_t max, int bip, const char *txt, const char *label, int focus)
{
    uint16_t body = LANE_COL[set.lane], spot = set.lane <= 1u ? C_INK : C_TEXT_HI, under = C_FELT;
    uint32_t k, mx = max ? max : 1u, n;
    char lb[16];
    v = v > mx ? mx : v;
    arc(cx, cy, 26, 96u, 192u, C_FELT_HI);
    if (bip) {
        uint32_t h = mx / 2u ? mx / 2u : 1u;
        n = (v > h ? v - h : h - v) * 96u / h;
        if (n)
            arc(cx, cy, 26, v > h ? 192u : 192u - n, n, C_GOLD);
    } else if ((n = v * 192u / mx) != 0u)
        arc(cx, cy, 26, 96u, n, C_GOLD);
    if (focus) {
        cv_rrect(cx - 23, cy - 23, 46, 46, 23, C_YELLOW, under);
        under = C_YELLOW;
    }
    cv_rrect(cx - 21, cy - 21, 42, 42, 21, body, under);
    for (k = 0; k < 6u; k++) {
        uint32_t a = 21u + k * 43u;
        cv_rrect(cx + rot_x(18, a) - 2, cy + rot_y(18, a) - 2, 5, 5, 2, spot, body);
    }
    cv_rrect(cx - 15, cy - 15, 30, 30, 15, C_NIGHT, body);
    if (fits_in(&AF_V, txt, 28))
        cv_text_in(cx - 15, cy - 15 + CAP_IN(V, 30), 30, &AF_V, txt, C_TEXT_HI, C_NIGHT);
    else if (fits_in(&AF_S, txt, 28))
        cv_text_in(cx - 15, cy - 15 + CAP_IN(S, 30), 30, &AF_S, txt, C_TEXT_HI, C_NIGHT);
    else {                                       /* a word: on a plaque across the chip */
        int32_t w = text_w(&AF_S, txt);
        w = w > 52 ? 52 : w;
        cv_rrect(cx - w / 2 - 3, cy - 8, w + 6, 16, 4, C_NIGHT, body);
        cv_text_fit(cx - w / 2, cy - 8 + CAP_IN(S, 16), &AF_S, txt, C_TEXT_HI, C_NIGHT, w);
    }
    text_fit(lb, sizeof lb, label, &AF_S, 58);
    cv_text_in(cx - 30, cy + 29, 60, &AF_S, lb, focus ? C_YELLOW : C_MUTED, C_FELT);
}

/* a card's back: deep red, a lighter edge, a small diamond in the middle */
static void back_diamond(int32_t cx, int32_t cy, uint16_t c)
{
    int32_t k;
    for (k = -3; k <= 3; k++)
        cv_rect(cx - (3 - (k < 0 ? -k : k)), cy + k, 2 * (3 - (k < 0 ? -k : k)) + 1, 1, c);
}

/* ---------------------------------------------------------- the battery --- */
/* The battery's divider on ADC channel 3, averaged slowly (a sample every 100 ms, 1/16 of the way each), in 0..3 bars
 * by the stock firmware's thresholds (as felucca-bsp's plat_battery: 531 / 561 / 591, a bar moves 4 past one). The
 * FM-1 has no charger line: a USB host means power (and the battery charging), shown as a gold bolt. The percentage
 * is a rough guide from the same scale (a reading taken while charging reads high). */
static int32_t batt_raw, batt_bars = -1;
static uint32_t batt_t;
static int usb_power(void) { return usb.config && !usb.suspended; }
static void batt_poll(void)
{
    static const int16_t AT[3] = {531, 561, 591};
    int32_t b;
    if (batt_raw && fm1_ms - batt_t < 100u)
        return;
    batt_t = fm1_ms;
    b = fm1_adc_read(FM1_ADC_BATT);
    if (b <= 0)
        return;
    batt_raw = batt_raw ? batt_raw + (b - batt_raw) / 16 : b;
    if (batt_bars < 0)
        batt_bars = (batt_raw >= AT[0]) + (batt_raw >= AT[1]) + (batt_raw >= AT[2]);
    while (batt_bars < 3 && batt_raw >= AT[batt_bars] + 4)
        batt_bars++;
    while (batt_bars > 0 && batt_raw < AT[batt_bars - 1] - 4)
        batt_bars--;
}
static int32_t batt_pct(void)                    /* ~0..100, -1 not read yet */
{
    int32_t p = (batt_raw - 516) * 100 / (606 - 516);
    return batt_raw ? (p < 0 ? 0 : p > 100 ? 100 : p) : -1;
}
static uint32_t charge_phase(void) { return usb_power() ? fm1_ms / 500u % 4u : 0u; }
/* short-stacked: on battery with one chip (or none) left. The last chip flashes (400 ms on, 400 ms off) */
static int short_stacked(void) { return !usb_power() && batt_bars >= 0 && batt_bars <= 1; }
static uint32_t batt_blink(void) { return short_stacked() ? fm1_ms / 400u & 1u : 0u; }
static uint32_t batt_sig(void)
{
    return hsh(hsh(hsh(hsh((uint32_t)(batt_bars + 1), (uint32_t)(batt_pct() + 1)), usb_power()), charge_phase()),
               batt_blink());
}

/* The battery is the player's chip stack: 21 x 11, up to three chips seen edge on (19 x 3, a pitch of 4, from the
 * bottom up), one a bar. Bone on battery; short-stacked (one chip) it is red and flashes, and with none left a red
 * outline of a chip flashes where the stack stood. While USB powers the unit (and charges it) the player buys back
 * in: gold chips stack up one at a time, 0..3, every half second. Each chip has three spots on its edge. */
static void stack_chip(int32_t x, int32_t y, uint16_t c, uint16_t under)
{
    cv_rect(x, y, 19, 3, c);
    cv_rect(x + 3, y + 1, 2, 1, under);
    cv_rect(x + 9, y + 1, 2, 1, under);
    cv_rect(x + 14, y + 1, 2, 1, under);
}
static void draw_battery(int32_t x, int32_t y, uint16_t under)
{
    int usb = usb_power();
    uint32_t k, n = usb ? charge_phase() : batt_bars > 0 ? (uint32_t)batt_bars : 0u;
    uint16_t c = usb ? C_GOLD : short_stacked() ? C_RED : C_TEXT;
    if (batt_blink())                            /* the flash's dark half: the stack is gone for a moment */
        return;
    if (!usb && batt_bars == 0) {                /* bust: the place where the last chip stood */
        cv_rect(x, y + 8, 19, 1, c);
        cv_rect(x, y + 10, 19, 1, c);
        cv_rect(x, y + 8, 1, 3, c);
        cv_rect(x + 18, y + 8, 1, 3, c);
        return;
    }
    if (!usb && batt_bars < 0)                   /* not read yet: one muted chip */
        n = 1, c = C_MUTED;
    for (k = 0; k < n && k < 3u; k++)
        stack_chip(x + (k == 1u ? 2 : 0), y + 8 - (int32_t)k * 4, c, under);   /* the middle one a little off */
}

/* Short-stacked, the game says cash out: the song is saved for the player (model_save: what changed since the last
 * SAVE), once on reaching the last chip and once more on losing it, with BUSTED set so that the next opening deals
 * the BUSTED card (the unit may die before the player sees this one). On the last chip it waits for the transport
 * to stop (an erase fades the audio ~50 ms); with none left it saves at once, a dropout beats a lost song. USB power
 * starts a new hand: the next short stack saves again, and BUSTED goes (stored with the next save). */
static uint8_t bust_saved = 4;                   /* the chip count it last saved at; 4: not this hand */
static void short_stack(void)
{
    if (batt_bars < 0 || ui.splash)
        return;
    if (usb_power() || batt_bars >= 3) {
        if (usb_power() && set.BUSTED) {
            set.BUSTED = 0;
            dirty |= DIRTY_SET;
        }
        bust_saved = 4;
        return;
    }
    if (!short_stacked() || (uint32_t)batt_bars >= bust_saved || (batt_bars == 1 && (sq.playing || sq.rec)))
        return;
    bust_saved = (uint8_t)batt_bars;
    set.BUSTED = 1;
    dirty |= DIRTY_SET;
    if (model_save())
        toast("SHORT-STACKED: SAVE FAILED");
    else
        sparkle(batt_bars ? "SHORT-STACKED: SONG SAVED" : "LAST CHIP GONE: SONG SAVED");
}
static void draw_bolt(int32_t x, int32_t y, uint16_t c)   /* 7 x 15 */
{
    cv_line_t(x + 5, y, x + 1, y + 7, c, 2);
    cv_line_t(x + 1, y + 7, x + 6, y + 7, c, 2);
    cv_line_t(x + 6, y + 7, x + 2, y + 14, c, 2);
}

/* -------------------------------------------------------------- header --- */
static uint32_t pos_now(void) { return sq.playing ? sq.pos : (uint32_t)set.cursor * TPB; }

/* The MASTER pot's gauge: for a second after the pot moves, in every view, in the bar's position slot (over the
 * zoom's). master_poll (below, the hooks) sets them: the pot's position 0..4096 (linear, where the knob points, not
 * the squared gain) and when it last moved. */
static int32_t master_shown = -1;        /* the position the gauge shows (-1: boot, nothing yet) */
static uint32_t master_t;                /* fm1_ms of the last move (0: never) */

static int master_on(void) { return master_t && fm1_ms - master_t < GAUGE_MS; }

static int gauge_on(void)                        /* for a second after a zoom: the zoom's gauge in the bar */
{
    return ui.zoom_t && fm1_ms - ui.zoom_t < GAUGE_MS && !ui.global && !ui.help &&
           (ui.view == V_ARR || ui.view == V_CLIP);
}
static uint32_t gauge_level(uint32_t *n)         /* the level (0: zoomed in the most) of n */
{
    if (ui.view == V_ARR) {
        *n = NZA;
        return set.zoom;
    }
    if (!STEP_LANE()) {                          /* the note cards are the first notch */
        *n = NZC + 1u;
        return ui.roll ? ui.cspan + 1u : 0u;
    }
    *n = NZC;
    return ui.cspan;
}

static const char *page_title(void);

static const char *head_title(void)              /* the bar's title: the view's, or the page's where pages are cards */
{
    if (ui.help)
        return "HELP";
    if (ui.global)
        return "GLOBAL";
    if (ui.songs)
        return "SONGS";
    if (ui.view == V_SOUND || ui.view == V_FX || ui.view == V_SCL || ui.view == V_ARP)
        return page_title();
    return VIEW_NAME[ui.view];
}

static uint32_t head_sig(void)
{
    uint32_t p = pos_now();
    uint32_t h = hsh(hsh(hsh(hsh(hsh(H0, ui.view), ui.global), set.lane), ui.help), ui.songs);
    h = hsh(hsh(hsh(hsh(h, p / TPBEAT), str_hash(head_title())), batt_sig()), (sq.count + TPBEAT - 1u) / TPBEAT);
    if (master_on())
        h = hsh(hsh(h, 77u), (uint32_t)master_shown * 10u / 4096u);   /* its chips */
    else if (gauge_on()) {
        uint32_t n;
        h = hsh(h, gauge_level(&n) + 1u);
    }
    return hsh(hsh(hsh(h, sq.rec), sq.playing), (uint32_t)pfx_any());
}

static void draw_head(void)                      /* the bar: the lane's suit, the title, position, battery, transport */
{
    char b[16];
    uint32_t p = pos_now();
    const char *t = head_title();
    cv_begin(240, HEAD_H, C_BAR);
    cv_rect(0, HEAD_H - 1, 240, 1, C_BORDER);    /* a hairline, not a rule */
    if (pfx_any())                               /* a performance FX is on: the bar's edge in gold */
        cv_rect(0, HEAD_H - 2, 240, 2, C_TEAL);
    suit_at(set.lane, 5, 5, 14, LANE_COL[set.lane], C_BAR);
    cv_text(23, CAP_IN(M, 25), &AF_M, LANE_SHORT[set.lane], C_TEXT);
    if (master_on()) {                           /* MASTER: a speaker and ten chips, gold up to the knob */
        uint32_t k, on = (uint32_t)master_shown * 10u / 4096u;
        cv_rect(72, 10, 3, 5, C_TEXT);
        cv_line_t(75, 10, 79, 6, C_TEXT, 1);
        cv_line_t(75, 14, 79, 18, C_TEXT, 1);
        cv_rect(79, 6, 1, 13, C_TEXT);
        for (k = 0; k < 10u; k++)
            cv_rrect(84 + (int32_t)k * 7, 9, 6, 6, 3, k < on ? C_GOLD : C_CARD_HI, C_BAR);
    } else if (gauge_on()) {                     /* the zoom: a track, a gold marker (left: in) */
        uint32_t n, z = gauge_level(&n);
        int32_t x = 74 + (int32_t)z * 68 / (int32_t)(n - 1u);
        cv_rrect(74, 10, 76, 5, 2, C_CARD_HI, C_BAR);
        if (x > 76)
            cv_rrect(74, 10, x - 74 + 4, 5, 2, C_TEAL_DK, C_CARD_HI);
        if (n == NZC + 1u)                       /* the note cards' notch */
            cv_rect(76, 17, 3, 2, LANE_COL[set.lane]);
        pill(x, 7, 8, 11, C_GOLD, C_BAR);
    } else if (fits_in(&AF_T, t, 92))
        cv_text_in(64, CAP_IN(T, 25), 92, &AF_T, t, C_TEXT_HI, C_BAR);
    else
        cv_text_in(64, CAP_IN(M, 25), 92, &AF_M, t, C_TEXT_HI, C_BAR);
    if (sq.count) {                              /* the count-in: the beats to go, in red */
        b[0] = '-';
        fmt_int(b + 1, (int32_t)((sq.count + TPBEAT - 1u) / TPBEAT));
        cv_text_r(189, CAP_IN(M, 25), &AF_M, b, C_RED, C_BAR);
    } else {
        fmt_int(b, (int32_t)(p / TPB + 1u));
        cat(b, ".", sizeof b);
        fmt_int(b + str_len(b), (int32_t)(p % TPB / TPBEAT + 1u));
        cv_text_r(189, CAP_IN(M, 25), &AF_M, b, C_TEXT_HI, C_BAR);
    }
    if (usb_power())
        draw_bolt(191, 5, C_GOLD);
    draw_battery(200, 7, C_BAR);
    if (sq.rec)                                  /* the transport: a red dot, a gold triangle, a grey square */
        pill(227, 7, 10, 10, C_RED, C_BAR);
    else if (sq.playing) {
        uint32_t r;
        for (r = 0; r < 10u; r++)
            cv_rect(229, 7 + (int32_t)r, (int32_t)(r < 5u ? r + 1u : 10u - r), 1, C_GOLD);
    } else
        cv_rect(229, 8, 8, 8, C_DIM);
    cv_blit(0, 0);
}

/* --------------------------------------------------------- arrangement --- */
/* A timeline: each lane is a flat band with thin lines at the bars (brighter every four), clips are rounded blocks
 * in a dimmed lane colour with a solid strip of it along the top and their notes sketched in light dashes. Each
 * lane's chip has a line icon: four pads for the drums, or the synth's own waveform. The playhead is a red line with
 * a head on the ruler; when stopped, a yellow marker sits at the cursor; the loop is a teal span with end ticks. */

static void icon_drum(int32_t x, int32_t y, uint16_t c, uint16_t under)   /* four pads, 14 x 12 */
{
    cv_rrect(x, y, 6, 5, 2, c, under);
    cv_rrect(x + 8, y, 6, 5, 2, c, under);
    cv_rrect(x, y + 7, 6, 5, 2, c, under);
    cv_rrect(x + 8, y + 7, 6, 5, 2, c, under);
}

static void icon_wave(int32_t x, int32_t y, uint32_t wave, uint16_t c)   /* a waveform, 14 x 12 */
{
    int32_t i;
    switch (wave % 5u) {
    case W_SUPER:                                /* super: a saw and a fainter one behind it */
        cv_line_t(x + 2, y + 8, x + 7, y + 1, c, 1);
        cv_line_t(x + 7, y + 1, x + 7, y + 8, c, 1);
        cv_line_t(x + 7, y + 8, x + 13, y + 1, c, 1);
        cv_line_t(x, y + 10, x + 6, y + 3, c, 2);
        cv_line_t(x + 6, y + 3, x + 6, y + 10, c, 2);
        cv_line_t(x + 6, y + 10, x + 12, y + 3, c, 2);
        break;
    case 0:                                      /* saw */
        cv_line_t(x, y + 10, x + 6, y + 1, c, 2);
        cv_line_t(x + 6, y + 1, x + 6, y + 10, c, 2);
        cv_line_t(x + 6, y + 10, x + 13, y + 1, c, 2);
        break;
    case 1:                                      /* square */
        cv_rect(x, y + 1, 6, 2, c);
        cv_rect(x + 5, y + 1, 2, 10, c);
        cv_rect(x + 6, y + 9, 7, 2, c);
        cv_rect(x, y + 1, 2, 10, c);
        break;
    case 2:                                      /* triangle */
        cv_line_t(x, y + 10, x + 4, y + 1, c, 2);
        cv_line_t(x + 4, y + 1, x + 9, y + 10, c, 2);
        cv_line_t(x + 9, y + 10, x + 13, y + 1, c, 2);
        break;
    default:                                     /* sine: two humps of dots */
        for (i = 0; i < 14; i++) {
            static const int8_t SY[14] = {5, 3, 1, 1, 3, 5, 7, 9, 10, 10, 9, 7, 5, 4};
            cv_rect(x + i, y + SY[i], 1, 2, c);
        }
        break;
    }
}

static void lane_icon(uint32_t l, int32_t x, int32_t y, uint16_t c, uint16_t under)
{
    if (l >= L_AUTO)
        suit_at(l, x, y, 10, c, under);
    else if (l == L_DRUMS)
        icon_drum(x, y, c, under);
    else
        icon_wave(x, y, snd.syn[l - 1u][SP_WAVE1], c);
}

static uint32_t ruler_sig(void)
{
    uint32_t h = hsh(hsh(hsh(H0, ui.a0t), ui.avis16), set.cursor);
    h = hsh(hsh(h, set.loop_a), set.loop_b);
    return hsh(hsh(h, sq.playing ? (uint32_t)(ax(sq.pos) + 1000) : 0u), sq.playing);
}

static void flag(int32_t x, uint16_t c)          /* a loop end: a tick down to the span */
{
    cv_rect(x, 12, 2, 8, c);
}

static void marker(int32_t x, uint16_t c)        /* a head on the ruler: a small downward wedge centred on x, a stem */
{
    int32_t r;
    for (r = 0; r < 5; r++)
        cv_rect(x - 4 + r, 13 + r, 10 - 2 * r, 1, c);
    cv_rect(x, 18, 2, 2, c);
}

static void draw_ruler(void)                     /* bar numbers, beats, the loop, the playhead or the cursor's mark */
{
    uint32_t first = arr_first(), end = ui.a0t + arr_viewt(), b, n = 1, t;
    int32_t mx, bw = arr_bar_w(), x;
    char s[8];
    cv_begin(240, 20, C_NIGHT);
    if (bw >= 40)                                /* zoomed in: the beats */
        for (t = first * TPB; t < end; t += TPBEAT) {
            x = ax(t);
            if (x >= ARR_X && x <= 236)
                cv_rect(x, 17, 2, 3, t % TPB ? C_GRID_BEAT : C_MUTED);
        }
    while (n * (uint32_t)bw < 24u)               /* the bar numbers, at least 24 px apart */
        n *= 2u;
    for (b = first / n * n; b * TPB < end && b < MAXBARS; b += n) {
        x = arr_x(b);
        fmt_int(s, (int32_t)(b + 1u));
        if (x >= ARR_X && x + 4 + text_w(&AF_M, s) <= 240)
            cv_text(x + 4, 0, &AF_M, s, b == set.cursor ? C_YELLOW : C_DIM);
    }
    if (loop_on()) {
        int32_t a = arr_x(set.loop_a), e = arr_x(set.loop_b);
        a = a < ARR_X ? ARR_X : a;
        e = e > ARR_X + ARR_W ? ARR_X + ARR_W : e;
        if (a < e)
            cv_rect(a, 18, e - a, 2, C_TEAL);
        x = arr_x(set.loop_a);
        if (x >= ARR_X && x <= 229)
            flag(x, C_TEAL);
        x = arr_x(set.loop_b) - 2;
        if (x >= ARR_X && x <= ARR_X + ARR_W)
            flag(x > 229 ? 229 : x, C_CORAL);
    }
    if (sq.playing && sq.pos >= ui.a0t && sq.pos < end)   /* the playhead's head */
        mx = ax(sq.pos);
    else if (!sq.playing)
        mx = arr_x(set.cursor);
    else
        mx = -100;
    if (mx >= ARR_X - 4) {
        if (mx > 232)
            mx = 232;
        marker(mx < ARR_X ? ARR_X : mx, sq.playing ? C_CORAL : C_YELLOW);
    }
    cv_blit(0, BODY_Y);
}

static uint32_t lanes_sig(uint32_t l0, uint32_t l1)
{
    uint32_t h = hsh(hsh(hsh(hsh(H0, ui.a0t), ui.avis16), set.cursor), set.lane), l;
    h = hsh(hsh(h, model_gen), dsp_mute_mask);
    for (l = l0; l < l1; l++)
        h = hsh(hsh(h, l < NSLN ? set.mute[l] : 0u), l && l < NSLN ? snd.syn[l - 1u][SP_WAVE1] : 0u);
    return hsh(h, l0);
}

/* a placement's notes as light dots: base its first tick in the song, from .. to the part on the screen (in the
 * placement) */
static void draw_events(const clip_t *c, uint32_t lane, uint32_t base, uint32_t from_tick, uint32_t to_tick,
                        int32_t y, int32_t xmax, uint16_t ink)
{
    uint32_t i, ticks = (uint32_t)c->bars * TPB, rep;
    for (rep = from_tick / ticks * ticks; rep < to_tick; rep += ticks)
        for (i = 0; i < c->n; i++) {
            const ev_t *e = &c->ev[i];
            uint32_t at = rep + e->tick;
            int32_t x, yy;
            if (!e->vel || at < from_tick || at >= to_tick)
                continue;
            x = ax(base + at) + 4;
            if (x >= xmax - 3)
                continue;
            yy = lane == L_DRUMS  ? y + 9 + (int32_t)e->key * 2
                 : lane == L_AUTO ? y + 23 - (int32_t)((e->len - 1u) % 128u * 12u / AUTO_MAX[e->key % NAUTO])
                                  : y + 24 - (int32_t)(e->key % 12u);
            cv_rect(x, yy, 3, 1, ink);
        }
}

static void draw_lanes(uint32_t l0, uint32_t l1, uint32_t y0)
{
    uint32_t first = arr_first(), end = ui.a0t + arr_viewt(), l, b, i, t;
    int32_t bw = arr_bar_w();
    cv_begin(240, (l1 - l0) * LANE_H, C_NIGHT);
    for (l = l0; l < l1; l++) {
        int32_t y = (int32_t)(l - l0) * LANE_H, x0, x1, x;
        int sel = l == set.lane, muted = l < NSLN && (set.mute[l] || (dsp_mute_mask >> l & 1u));
        uint16_t col = muted ? ux_mix(C_NIGHT, LANE_COL[l], 30) : LANE_COL[l];
        uint16_t road = sel ? ux_mix(C_BAND, LANE_COL[l], 8) : C_BAND;
        char d[4];
        {                                        /* the lane's card: its suit and number; gold-edged when selected */
            uint16_t face = muted ? ux_mix(C_NIGHT, C_PAPER, 40) : C_PAPER, ink = muted ? ux_mix(face, SUIT_INK[l], 50) : SUIT_INK[l];
            if (sel)
                cv_rrect(9, y + 2, 26, LANE_H - 4, 5, C_YELLOW, C_NIGHT);
            cv_rrect(11, y + 4, 22, LANE_H - 8, 4, face, sel ? C_YELLOW : C_NIGHT);
            if (l == L_DRUMS || l == L_AUTO)     /* the joker and the AUTO lane: a mark alone */
                suit_at(l, 15, y + 9, 14, ink, face);
            else {                               /* a suit and its number side by side */
                suit_at(l, 13, y + 11, 10, ink, face);
                d[0] = (char)('0' + l);
                d[1] = 0;
                cv_text_in(23, y + 8, 10, &AF_S, d, C_INK, face);
            }
        }
        /* the band, thin lines at the bars (and the beats when zoomed in) */
        pill(ARR_X - 2, y + 4, ARR_W + 2, LANE_H - 8, road, C_NIGHT);
        if (bw >= 40)
            for (t = first * TPB; t < end; t += TPBEAT) {
                x = ax(t);
                if (t % TPB && x >= ARR_X && x <= 236)
                    cv_rect(x, y + 6, 1, LANE_H - 12, C_GRID_ROW);
            }
        for (b = bw < 7 ? first / 4u * 4u : first; b * TPB <= end; b += bw < 7 ? 4u : 1u) {
            x = arr_x(b);
            if (x < ARR_X || x > 236)
                continue;
            cv_rect(x, y + 6, 1, LANE_H - 12, b % 4u == 0u ? C_GRID_BEAT : C_GRID_SUB);
        }
        for (i = 0; i < NPLACE; i++) {           /* the clips: flat rounded blocks, a strip of colour on top */
            const place_t *p = &arr.pl[l][i];
            uint32_t a, e, s;
            int32_t w;
            if (!p->clip)
                continue;
            s = (uint32_t)p->start * TPB;
            a = s < ui.a0t ? ui.a0t : s;
            e = ((uint32_t)p->start + p->len) * TPB;
            e = e > end ? end : e;
            if (a >= e)
                continue;
            x0 = ax(a) + 1;
            x1 = ax(e) - 1;
            if (x1 > ARR_X + ARR_W - 1)
                x1 = ARR_X + ARR_W - 1;
            w = x1 - x0 > 2 ? x1 - x0 : 2;
            pill(x0, y + 7, w, LANE_H - 14, ux_mix(road, col, 34), road);   /* the body */
            if (w > 6)
                cv_rect(x0 + 2, y + 8, w - 4, 3, col);   /* the colour strip */
            else
                cv_rect(x0, y + 8, w, 3, col);
            draw_events(&clips[p->clip - 1u], l, s, a - s, e - s, y, x1, ux_mix(col, C_WHITE, 45));
        }
        if (sel) {                               /* the cursor: thin yellow corners on its bar */
            int32_t cx = arr_x(set.cursor), w = bw, yt = y + 2, yb = y + LANE_H - 4;
            if (cx < ARR_X)
                cx = ARR_X;
            if (w < 9)
                w = 9;
            if (cx + w > 240)
                w = 240 - cx;
            cv_rect(cx, yt, 7, 2, C_YELLOW);
            cv_rect(cx, yt, 2, 7, C_YELLOW);
            cv_rect(cx + w - 7, yt, 7, 2, C_YELLOW);
            cv_rect(cx + w - 2, yt, 2, 7, C_YELLOW);
            cv_rect(cx, yb, 7, 2, C_YELLOW);
            cv_rect(cx, yb - 5, 2, 7, C_YELLOW);
            cv_rect(cx + w - 7, yb, 7, 2, C_YELLOW);
            cv_rect(cx + w - 2, yb - 5, 2, 7, C_YELLOW);
        }
    }
    cv_blit(0, y0);
}

/* ---------------------------------------------------------------- clip --- */
/* The Clip view is a horizontal timeline of the clip under the Arrangement's cursor. Its own cursor (SELECT) moves by
 * the grid (ALGORITHM: 1/4 .. 1/64); the view is 1 beat .. 8 bars wide (PRESETS, in soft steps) and follows the cursor. With the
 * transport stopped, the keys write at the cursor (step record): a note, a chord, a drum pad; when every key is up the
 * cursor moves on by the entry length (KNOB 3, in grid steps), and past the clip's end the clip grows a bar (up to 8).
 * The same note or drum again at the cursor removes it. While playing, the keys play (and record when REC is armed).
 * Drums show four at a time (the page of the last pad played), the piano roll eight notes (the in-key rows lighter
 * when a scale is on). */
#define NGRID 5u
static const uint8_t GRID_TICKS[NGRID] = {96, 48, 24, 12, 6};
static const char *const GRID_NAME[NGRID] = {"1/4", "1/8", "1/16", "1/32", "1/64"};
static const uint16_t SPANQ[NZC] = {96,  114, 136, 161, 192,  228,  272,  323,  384,  457, 543,
                                    646, 768, 913, 1086, 1292, 1536, 1827, 2172, 2583, 3072};   /* 1 beat .. 8 bars */
#define ROLL_ROWS 8u
#define ROLL_H 22
#define DRUM_H 44
#define ANIM_MS 180u

static uint32_t grid_t(void) { return GRID_TICKS[ui.cgrid % NGRID]; }
static uint32_t span_goal(void) { return SPANQ[ui.cspan % NZC]; }   /* the level's width in ticks */
static uint32_t span_t(void) { return ui.csp16 / 16u; }             /* the width shown now (it glides) */
static uint32_t entry_len(void) { return (uint32_t)ui.clen * grid_t(); }
static uint32_t clip_ticks(int c) { return c < 0 ? TPB : (uint32_t)clips[c].bars * TPB; }
static uint32_t view0(void) { return ui.cv0; }
static uint32_t step_from(uint32_t step)         /* the first multiple of step at or after the view's left edge */
{
    return (ui.cv0 + step - 1u) / step * step;
}
static void clip_follow(void)                    /* like arr_follow: a quarter of the view ahead of the cursor */
{
    int32_t sp = (int32_t)span_t(), g = (int32_t)grid_t(), m = sp / 4, v = ui.cv0, c = ui.ccur;
    int32_t ct = (int32_t)clip_ticks(cur_clip());
    if (m > sp - g)
        m = sp - g > 0 ? sp - g : 0;
    if (ui.czx >= 0)                             /* gliding: the cursor stays at its x */
        v = c - (ui.czx - GRID_X) * (int32_t)ui.csp16 / (16 * CLIP_W);
    if (c < v)
        v = c - m;
    if (c + g > v + sp)
        v = c + g + m - sp;
    v = clampi(v, 0, ct > sp ? ct - sp : 0);
    if (c + g > v + sp)
        v = c + g - sp;
    ui.cv0 = (uint16_t)clampi(v, 0, c);
}
static int32_t clip_x(uint32_t t)                /* a tick of the clip on the screen (left of GRID_X: before the view) */
{
    return GRID_X + ((int32_t)t - (int32_t)ui.cv0) * 16 * CLIP_W / (int32_t)ui.csp16;
}
static void clip_zoom_start(void)                /* a zoom turn: hold the cursor where it is on the screen */
{
    if (ui.czx < 0)
        ui.czx = (int16_t)clampi(clip_x(ui.ccur), GRID_X, GRID_X + CLIP_W - 1);
    ui.zoom_t = fm1_ms ? fm1_ms : 1u;
}
static void clip_view_reset(void)                /* a fresh look: the level's width, the cursor a quarter in */
{
    ui.csp16 = (uint16_t)(span_goal() * 16u);
    ui.czx = -1;
    ui.cv0 = (uint16_t)clampi((int32_t)ui.ccur - (int32_t)span_t() / 4, 0, ui.ccur);
    clip_follow();
}

static int32_t anim_grow(uint32_t tick, uint32_t key)   /* the pixels a just-written step grows by: 3, 2, 1, 0 */
{
    uint32_t dt = fm1_ms - ui.anim_t0;
    if (!ui.anim_t0 || dt >= ANIM_MS || tick != ui.anim_tick || key != ui.anim_key)
        return 0;
    return 3 - (int32_t)(dt * 3u / ANIM_MS);
}
static uint32_t anim_phase(void)
{
    return ui.anim_t0 && fm1_ms - ui.anim_t0 < ANIM_MS ? (fm1_ms - ui.anim_t0) * 3u / ANIM_MS + 1u : 0u;
}

static void roll_follow(uint32_t note)           /* keep a note on the piano roll's rows */
{
    if (note < ui.roll_base)
        ui.roll_base = (uint8_t)note;
    if (note > ui.roll_base + ROLL_ROWS - 1u)
        ui.roll_base = (uint8_t)(note - (ROLL_ROWS - 1u));
}

static int play_tick(void)                       /* the playhead in the shown clip (a tick in it), -1: not in it */
{
    int p = cur_pl(), c;
    uint32_t bar;
    const place_t *pl;
    if (ui.tb_ed) {                              /* a slot's clip: where it is while THE TABLE plays that slot */
        c = cur_clip();
        if (!sq.playing || c < 0 || sq.tb_mode[set.lane] != TBM_CLIP || sq.tb_slot[set.lane] != ui.tsel + 1u)
            return -1;
        return (int)(sq.tb_lt[set.lane] % clip_ticks(c));
    }
    if (!sq.playing || p < 0)
        return -1;
    pl = &arr.pl[set.lane][p];
    c = (int)pl->clip - 1;
    bar = sq.pos / TPB;
    if (c < 0 || bar < pl->start || bar >= (uint32_t)pl->start + pl->len)
        return -1;
    return (int)(((bar - pl->start) % clips[c].bars) * TPB + sq.pos % TPB);
}

static uint32_t clip_sig(uint32_t part)
{
    uint32_t h = hsh(hsh(hsh(hsh(H0, part), set.lane), set.cursor), ui.ccur);
    h = hsh(hsh(hsh(hsh(h, model_gen), ui.cgrid), ui.cspan), ui.clen);
    h = hsh(hsh(h, ui.cv0), ui.csp16);
    h = hsh(hsh(hsh(hsh(h, ui.roll_base), (uint32_t)(cur_clip() + 1)), set.drum), ui.atgt);
    h = hsh(hsh(hsh(h, ui.tb_ed), ui.tsel), ui.nfocus);
    return hsh(hsh(hsh(hsh(h, anim_phase()), set.scale), set.root), set.lane ? fm1_in.notes : 0u);
}

static void pos_text(char *b, uint32_t t)        /* bar.beat.16th of a tick in the clip ("+": between 16ths) */
{
    char n[8];
    fmt_int(b, (int32_t)(t / TPB + 1u));
    cat(b, ".", 16);
    fmt_int(n, (int32_t)(t % TPB / TPBEAT + 1u));
    cat(b, n, 16);
    cat(b, ".", 16);
    fmt_int(n, (int32_t)(t % TPBEAT / T16 + 1u));
    cat(b, n, 16);
    if (t % T16)
        cat(b, "+", 16);
}

static void draw_clip_info(void)
{
    char b[40], t[16];
    int c = cur_clip();
    cv_begin(240, 24, C_NIGHT);
    b[0] = 0;
    if (ui.tb_ed) {                              /* a slot's clip: SLOT 3  CLIP 4  1.1.1 */
        str_cpy(b, "SLOT ", sizeof b);
        fmt_int(t, (int32_t)ui.tsel + 1);
        cat(b, t, sizeof b);
        cat(b, "  ", sizeof b);
    }
    if (c < 0)
        cat(b, "NEW  ", sizeof b);
    else {
        cat(b, "CLIP ", sizeof b);
        fmt_int(t, c + 1);
        cat(b, t, sizeof b);
        cat(b, "  ", sizeof b);
    }
    pos_text(t, ui.ccur);
    cat(b, t, sizeof b);
    cv_text(6, CAP_IN(M, 24), &AF_M, b, C_TEXT);
    str_cpy(b, GRID_NAME[ui.cgrid % NGRID], sizeof b);
    if (set.lane == L_AUTO) {                    /* the target its knobs set */
        cat(b, " ", sizeof b);
        cat(b, AUTO_NAME[ui.atgt % NAUTO], sizeof b);
    } else if (!STEP_LANE()) {                   /* (the step length: a synth note's; drums go one step) */
        cat(b, " x", sizeof b);
        fmt_int(t, ui.clen);
        cat(b, t, sizeof b);
    }
    cv_text_r(234, CAP_IN(M, 24), &AF_M, b, C_TEAL, C_NIGHT);
    cv_blit(0, BODY_Y);
}

static uint32_t cruler_sig(void)
{
    int pt = play_tick();
    uint32_t v0 = view0(), x = pt >= (int)v0 && (uint32_t)pt < v0 + span_t() ? (uint32_t)clip_x((uint32_t)pt) : 0u;
    return hsh(hsh(hsh(hsh(hsh(H0, x), v0), ui.csp16), (uint32_t)(cur_clip() + 1)), model_gen);
}

static void draw_cruler(void)                    /* beats and bars across the view, the clip's end, the playhead */
{
    uint32_t v0 = view0(), sp = span_t(), t, ct = clip_ticks(cur_clip()), step = T16;
    int pt = play_tick();
    cv_begin(240, 10, C_NIGHT);
    while (step * CLIP_W / sp < 5u)
        step *= 2u;
    for (t = step_from(step); t < v0 + sp; t += step)
        cv_rect(clip_x(t), t % TPB == 0u ? 0 : t % TPBEAT == 0u ? 4 : 6, 2, t % TPB == 0u ? 10 : t % TPBEAT == 0u ? 6 : 4,
                t >= ct ? C_DIM : t % TPB == 0u ? C_TEXT : C_MUTED);
    if (pt >= (int)v0 && (uint32_t)pt < v0 + sp)
        cv_rect(clip_x((uint32_t)pt) - 1, 0, 4, 10, C_CORAL);
    cv_blit(0, BODY_Y + 24u);
}

/* the Clip view's time: beats as bands that take turns (light, dark), the clip's end shaded, thin lines at the grid
 * steps where they fit and a brighter one at each bar */
static void draw_time_grid(int32_t h, uint32_t ct, int32_t y0, int32_t rows_h)
{
    uint32_t v0 = view0(), sp = span_t(), t, step = grid_t();
    (void)rows_h;
    for (t = v0 / TPBEAT * TPBEAT; t < v0 + sp; t += TPBEAT)   /* the beat bands */
        if ((t / TPBEAT) & 1u) {
            uint32_t a = t < v0 ? v0 : t, z = t + TPBEAT > v0 + sp ? v0 + sp : t + TPBEAT;
            cv_rect(clip_x(a), y0, clip_x(z) - clip_x(a), h, C_BAND);
        }
    while (step * CLIP_W / sp < 6u)
        step *= 2u;
    for (t = step_from(step); t < v0 + sp; t += step)
        if (t % TPB == 0u)
            cv_rect(clip_x(t), y0, 2, h, C_GRID_BAR);
        else if (t % TPBEAT == 0u)
            cv_rect(clip_x(t), y0, 1, h, C_GRID_BEAT);
        else
            cv_rect(clip_x(t), y0, 1, h, C_GRID_ROW);
    if (ct < v0 + sp) {
        int32_t x = ct > v0 ? clip_x(ct) : GRID_X;
        cv_rect(x, y0, GRID_X + CLIP_W - x, h, ux_mix(C_NIGHT, C_INK, 60));   /* past the clip's end: shaded */
        cv_rect(x, y0, 1, h, C_GRID_BAR);
    }
}

static void draw_cursor(int32_t h)               /* a yellow line, the grid step's width softly tinted */
{
    if (ui.ccur >= view0() && ui.ccur < view0() + span_t()) {
        int32_t x = clip_x(ui.ccur), w = (int32_t)(grid_t() * CLIP_W / span_t());
        if (w < 4)
            w = 4;
        if (x + w > GRID_X + CLIP_W)
            w = GRID_X + CLIP_W - x;
        cv_rect(x, 0, 2, h, C_YELLOW);
        cv_rect(x + w - 1, 0, 1, h, ux_mix(C_NIGHT, C_YELLOW, 35));
    }
}

/* a hit: a flat round dot, its colour by velocity, a soft ring when it is big enough */
static void gem(int32_t cx, int32_t cy, int32_t d, uint16_t c, uint16_t under)
{
    int32_t r = d / 2 > 8 ? 8 : d / 2;          /* (cv_rrect rounds up to 8 px) */
    if (d >= 10) {
        cv_rrect(cx - d / 2 - 2, cy - d / 2 - 2, d + 4, d + 4, r + 2 > 8 ? 8 : r + 2, ux_mix(under, c, 30), under);
        cv_rrect(cx - d / 2, cy - d / 2, d, d, r, c, ux_mix(under, c, 30));
    } else
        cv_rrect(cx - d / 2, cy - d / 2, d, d, r, c, under);
}

static void draw_drum_rows(uint32_t half, uint32_t y0)   /* two of the page's four drums: icons, a dot grid, gems */
{
    int c = cur_clip();
    uint32_t r0 = set.drum / 4u * 4u + half * 2u, r, i, v0 = view0(), sp = span_t(), t, step = grid_t();
    int32_t d = (int32_t)(grid_t() * CLIP_W / sp) - 4;
    cv_begin(240, 2u * DRUM_H, C_NIGHT);
    for (r = r0; r < r0 + 2u; r++)
        if (r == set.drum)
            cv_rect(0, (int32_t)(r - r0) * DRUM_H, 240, DRUM_H, C_CARD);
    draw_time_grid(2 * DRUM_H, clip_ticks(c), 0, DRUM_H);
    while (step * CLIP_W / sp < 6u)
        step *= 2u;
    for (r = r0; r < r0 + 2u; r++) {
        int32_t ry = (int32_t)(r - r0) * DRUM_H, sel = r == set.drum;
        cv_rect(0, ry + DRUM_H - 1, 240, 1, C_GRID_ROW);   /* the row's lower edge */
        if (sel)                                 /* the selected drum: a bar of the lane's colour */
            cv_rrect(2, ry + 8, 3, DRUM_H - 16, 1, LANE_COL[L_DRUMS], C_CARD);
        cv_text(11, ry + CAP_IN(M, DRUM_H), &AF_M, DRUM_SHORT[r], sel ? C_TEXT_HI : C_MUTED);
        for (t = step_from(step); t + step <= v0 + sp && t < clip_ticks(c); t += step)   /* the empty steps */
            cv_rect(clip_x(t) + (int32_t)(step * CLIP_W / sp) / 2 - 1, ry + DRUM_H / 2 - 1, 2, 2,
                    t % TPBEAT == 0u ? C_MUTED : C_DIM);
    }
    if (d < 6)
        d = 6;
    if (d > 16)
        d = 16;
    if (c >= 0)
        for (i = 0; i < clips[c].n; i++) {
            const ev_t *e = &clips[c].ev[i];
            int32_t g, cx, cy;
            if (!e->vel || e->key < r0 || e->key >= r0 + 2u || e->tick < v0 || e->tick + grid_t() > v0 + sp)
                continue;
            g = anim_grow(e->tick, e->key);
            cx = clip_x(e->tick) + (int32_t)(grid_t() * CLIP_W / sp) / 2;
            cy = (int32_t)(e->key - r0) * DRUM_H + DRUM_H / 2;
            if (cx < GRID_X + d / 2 + 2)
                cx = GRID_X + d / 2 + 2;
            gem(cx, cy, d + 2 * g > 16 ? 16 : d + 2 * g, ux_mix(C_NIGHT, LANE_COL[L_DRUMS], 45 + e->vel * 55 / 127),
                e->key == set.drum ? C_CARD : C_NIGHT);
        }
    draw_cursor(2 * DRUM_H);
    cv_blit(0, y0);
}

/* The AUTO lane's clip: four targets at a time (the page of the one KNOB 1 picked: the FX, the levels), each a row
 * with its locks as gems and the value they hold drawn as a step graph up to the next lock (or the clip's end) */
static void draw_auto_rows(uint32_t half, uint32_t y0)
{
    int c = cur_clip();
    uint32_t r0 = ui.atgt / 4u * 4u + half * 2u, r, i, j, v0 = view0(), sp = span_t(), ct = clip_ticks(c);
    uint16_t col = LANE_COL[L_AUTO];
    cv_begin(240, 2u * DRUM_H, C_NIGHT);
    for (r = r0; r < r0 + 2u; r++)
        if (r == ui.atgt)
            cv_rect(0, (int32_t)(r - r0) * DRUM_H, 240, DRUM_H, C_CARD);
    draw_time_grid(2 * DRUM_H, ct, 0, DRUM_H);
    for (r = r0; r < r0 + 2u; r++) {
        int32_t ry = (int32_t)(r - r0) * DRUM_H, sel = r == ui.atgt;
        uint16_t under = sel ? C_CARD : C_NIGHT;
        cv_rect(0, ry + DRUM_H - 1, 240, 1, C_GRID_ROW);
        if (r >= NAUTO)
            continue;
        if (sel)
            cv_rrect(2, ry + 8, 3, DRUM_H - 16, 1, col, C_CARD);
        cv_text(11, ry + CAP_IN(M, DRUM_H), &AF_M, AUTO_SHORT[r], sel ? C_TEXT_HI : C_MUTED);
        if (c < 0)
            continue;
        for (i = 0; i < clips[c].n; i++) {       /* each lock: its value held to the next one */
            const ev_t *e = &clips[c].ev[i];
            uint32_t to = ct, h;
            int32_t xa, xb;
            if (!e->vel || e->key != r)
                continue;
            for (j = 0; j < clips[c].n; j++) {
                const ev_t *f = &clips[c].ev[j];
                if (f->vel && f->key == r && f->tick > e->tick && f->tick < to)
                    to = f->tick;
            }
            if (to <= v0 || e->tick >= v0 + sp)
                continue;
            xa = e->tick < v0 ? GRID_X : clip_x(e->tick);
            xb = to >= v0 + sp ? GRID_X + CLIP_W : clip_x(to);
            h = (e->len - 1u) * (uint32_t)(DRUM_H - 14) / AUTO_MAX[r];
            if (xb > xa)
                cv_rect(xa, ry + DRUM_H - 6 - (int32_t)h, xb - xa, (int32_t)h + 1, ux_mix(under, col, 35));
            if (xb > xa)
                cv_rect(xa, ry + DRUM_H - 6 - (int32_t)h, xb - xa, 2, ux_mix(under, col, 80));
            if (e->tick >= v0)
                gem(xa + 3, ry + DRUM_H - 6 - (int32_t)h, 7, col, under);
        }
    }
    draw_cursor(2 * DRUM_H);
    cv_blit(0, y0);
}

static int key_held_for(uint32_t note)           /* a key down that plays this note (the keyboard lights it) */
{
    uint32_t k, keys = fm1_in.notes;
    for (k = 0; k < NKEYS; k++)
        if ((keys >> k & 1u) && key_map[k] == note)
            return 1;
    return 0;
}

static void draw_roll_rows(uint32_t r0, uint32_t y0)   /* four of the roll's eight rows, high notes on top */
{
    int c = cur_clip();
    uint32_t r, i, v0 = view0(), sp = span_t();
    cv_begin(240, 4u * ROLL_H, C_NIGHT);
    for (r = r0; r < r0 + 4u; r++) {             /* in-key rows lighter: the scale's, or the white keys */
        uint32_t note = (uint32_t)ui.roll_base + ROLL_ROWS - 1u - r;
        int lit = set.scale != SC_CHROM ? in_scale(note) : !((1u << (note % 12u)) & 0x54Au);
        if (lit)
            cv_rect(GRID_X, (int32_t)(r - r0) * ROLL_H, CLIP_W, ROLL_H, C_BAND);
    }
    draw_time_grid(4 * ROLL_H, clip_ticks(c), 0, ROLL_H);
    for (r = r0; r < r0 + 4u; r++) {             /* the keyboard down the left */
        uint32_t note = (uint32_t)ui.roll_base + ROLL_ROWS - 1u - r;
        int32_t ry = (int32_t)(r - r0) * ROLL_H, black = (int32_t)((1u << (note % 12u)) & 0x54Au) != 0;
        int held = key_held_for(note), root = set.scale != SC_CHROM && note % 12u == set.root;
        uint16_t wk = held ? LANE_COL[set.lane] : root ? C_TEAL_LT : RGB(214, 218, 226);
        cv_rect(0, ry, 38, ROLL_H, wk);          /* the white key's part of the row */
        if (!black && (note % 12u == 0u || note % 12u == 5u))
            cv_rect(0, ry + ROLL_H - 1, 38, 1, C_MUTED);   /* B|C and E|F: two white keys meet */
        if (black) {
            cv_rect(0, ry, 26, ROLL_H, held ? LANE_COL[set.lane] : root ? C_TEAL_DK : C_CARD);
        }
        if (note % 12u == 0u) {                  /* C: its name on the key */
            char nb[6];
            note_name(nb, note);
            cv_text_r(36, ry + CAP_IN(S, ROLL_H), &AF_S, nb, C_INK, wk);
        }
        cv_rect(38, ry, 2, ROLL_H, C_NIGHT);
        cv_rect(GRID_X, ry + ROLL_H - 1, CLIP_W, 1, note % 12u == 0u ? C_GRID_BEAT : C_GRID_ROW);
    }
    if (c >= 0)
        for (i = 0; i < clips[c].n; i++) {       /* the notes: flat capsules, brighter when louder */
            const ev_t *e = &clips[c].ev[i];
            int32_t row = (int32_t)ui.roll_base + (int32_t)ROLL_ROWS - 1 - (int32_t)e->key, x0, x1, g, yy, h;
            uint32_t a, z;
            uint16_t col, edge;
            if (!e->vel || row < (int32_t)r0 || row >= (int32_t)r0 + 4)
                continue;
            a = e->tick;
            z = (uint32_t)e->tick + e->len;
            if (z <= v0 || a >= v0 + sp)
                continue;
            g = anim_grow(e->tick, e->key);
            x0 = clip_x(a < v0 ? v0 : a) + 1;
            x1 = z > v0 + sp ? GRID_X + CLIP_W : clip_x(z);
            if (x1 - x0 < 7)
                x1 = x0 + 7;
            if (x1 > GRID_X + CLIP_W)
                x1 = GRID_X + CLIP_W;
            col = ux_mix(C_NIGHT, LANE_COL[set.lane], 50 + e->vel * 50 / 127);
            edge = ux_mix(col, C_INK, 55);
            yy = (row - (int32_t)r0) * ROLL_H + 3 - g;
            h = ROLL_H - 6 + 2 * g;
            pill(x0 - g, yy, x1 - x0 + 2 * g, h, edge, C_NIGHT);   /* a 1 px dark edge keeps neighbours apart */
            pill(x0 - g + 1, yy + 1, x1 - x0 + 2 * g - 2, h - 2, col, edge);
        }
    draw_cursor(4 * ROLL_H);
    cv_blit(0, y0);
}

/* ---------------------------------------------------------- note cards --- */
/* A synth clip's default display: five big cards, one per grid step, the cursor's in the middle (wider); while
 * playing, the playhead's. Each card: its position (on a beat), the notes that start in it as pills (louder:
 * brighter; the middle card's first note large), a velocity bar, and a ribbon at the bottom for as long as a note
 * sounds (it runs on into the next card when the note does). A step a note only holds through shows that note as a
 * ghost. Below: a map of the whole clip, its notes by pitch, the cards' window, the cursor and the playhead.
 * PRESETS zooms out of the cards into the piano roll (and back in). */
#define NCARD 5
#define CARD_Y 4
#define CARD_H 112
#define MAP_Y (BODY_Y + 148u)
static const int16_t CARD_X[NCARD] = {2, 45, 88, 155, 198};
static const int16_t CARD_W[NCARD] = {40, 40, 64, 40, 40};

static int cards_on(void) { return !STEP_LANE() && !ui.roll; }
static uint32_t card_mid(void)                   /* the middle card's step: the playhead's, else the cursor's */
{
    int pt = play_tick();
    uint32_t g = grid_t();
    return pt >= 0 ? (uint32_t)pt / g * g : ui.ccur;
}

/* a rest: an empty slot (a quiet surface with a hairline edge) and a short dash in the middle */
static void card_back(int32_t x, int32_t y, int32_t w, int32_t h)   /* a rest: a card face down */
{
    cv_rrect(x, y, w, h, 6, C_BACK_EDGE, C_NIGHT);
    cv_rrect(x + 2, y + 2, w - 4, h - 4, 5, C_DEEP, C_BACK_EDGE);
    if (w >= 14)
        back_diamond(x + w / 2, y + h / 2, C_BACK_EDGE);
}

static void draw_cards(void)
{
    int c = cur_clip(), pt = play_tick();
    uint32_t g = grid_t(), mid = card_mid(), ct = clip_ticks(c), i, k;
    uint16_t lc = set.lane == 1u ? C_MUTED : LANE_COL[set.lane], sc = SUIT_INK[set.lane];
    cv_begin(240, 124, C_NIGHT);
    for (i = 0; i < NCARD; i++) {
        int32_t st = (int32_t)mid + ((int32_t)i - 2) * (int32_t)g, x = CARD_X[i], w = CARD_W[i], y, j, cy, flip = 0;
        uint32_t t, nn = 0, ntail = 0, vmax = 0, shown;
        uint8_t keys[4], vels[4], tailkey = 0;
        uint16_t tks[4], face;
        int cont = 0, cursor, here;
        char b[12];
        if (st < 0)                              /* before the clip's start: nothing */
            continue;
        t = (uint32_t)st;
        if (t >= ct) {                           /* past its end: an empty place on the table */
            card(x, CARD_Y + 10, w, CARD_H - 10, C_NIGHT, C_BORDER, C_NIGHT, 1);
            continue;
        }
        if (c >= 0)
            for (k = 0; k < clips[c].n; k++) {
                const ev_t *e = &clips[c].ev[k];
                uint32_t z = (uint32_t)e->tick + e->len;
                if (!e->vel)
                    continue;
                if (e->tick >= t && e->tick < t + g) {   /* starts here: kept high to low */
                    if (nn < 4u) {
                        for (j = (int32_t)nn; j > 0 && keys[j - 1] < e->key; j--) {
                            keys[j] = keys[j - 1];
                            vels[j] = vels[j - 1];
                            tks[j] = tks[j - 1];
                        }
                        keys[j] = e->key;
                        vels[j] = e->vel;
                        tks[j] = e->tick;
                    }
                    nn++;
                    if (e->vel > vmax)
                        vmax = e->vel;
                    if (z > t + g)
                        cont = 1;
                } else if (e->tick < t && z > t) {   /* held through from before */
                    if (!ntail++)
                        tailkey = e->key;
                    if (z > t + g)
                        cont = 1;
                }
            }
        for (k = 0; k < nn && k < 4u; k++)       /* just written: the card flips over (3, 2, 1, 0) */
            if (anim_grow(tks[k], keys[k]) > flip)
                flip = anim_grow(tks[k], keys[k]);
        cursor = ui.ccur >= t && ui.ccur < t + g;
        here = pt >= 0 && (uint32_t)pt >= t && (uint32_t)pt < t + g;
        if (t % TPBEAT == 0u) {                     /* above the card, on a beat: bar.beat (a bar's first brighter) */
            char n[6];
            fmt_int(b, (int32_t)(t / TPB + 1u));
            cat(b, ".", sizeof b);
            fmt_int(n, (int32_t)(t % TPB / TPBEAT + 1u));
            cat(b, n, sizeof b);
            cv_text_in(x, CAP_IN(S, 12) - 1, w, &AF_S, b, t % TPB == 0u ? C_TEAL_LT : C_MUTED, C_NIGHT);
        }
        y = CARD_Y + (cursor ? 6 : 10);          /* the cursor's card is lifted off the table */
        cy = CARD_H - 10;
        if (flip) {                              /* the flip: narrower, the back first */
            int32_t fw = w * (4 - flip) / 4;
            if (flip == 3)
                card_back(x + (w - fw) / 2, y, fw, cy);
            else
                cv_rrect(x + (w - fw) / 2, y, fw, cy, 5, C_PAPER, C_NIGHT);
            continue;
        }
        if (!nn && !ntail) {                     /* a rest: face down */
            card_back(x, y, w, cy);
            if (cursor || here)
                cv_rect(x + 4, y + cy + 3, w - 8, 3, cursor ? C_YELLOW : C_CORAL);
            continue;
        }
        face = nn ? C_PAPER : ux_mix(C_NIGHT, C_PAPER, 55);   /* a note only held through: a faded card */
        {
            uint16_t edge = cursor ? C_YELLOW : here ? C_CORAL : ux_mix(face, C_INK, 18);
            cv_rrect(x, y, w, cy, 6, edge, C_NIGHT);
            cv_rrect(x + 2, y + 2, w - 4, cy - 4, 5, face, edge);
        }
        note_name(b, nn ? keys[0] : tailkey);    /* the index: the top note and the lane's suit */
        cv_text(x + 5, y + 6, &AF_S, b, nn ? sc : ux_mix(face, sc, 50));
        suit_at(set.lane, x + 5, y + 20, 10, nn ? sc : ux_mix(face, sc, 50), face);
        if (nn) {
            int32_t ny = y + 33;
            shown = i == 2u ? 2u : 3u;           /* the middle card: one large, one more */
            shown = nn < shown ? nn : shown;
            for (k = 0; k < shown; k++) {        /* the notes, louder ones brighter */
                uint16_t col = ux_mix(face, C_INK, 45 + vels[k] * 55 / 127);
                note_name(b, keys[k]);
                if (cursor && ui.nfocus == k + 1u)       /* the note KNOB 1..3 edit alone (HOME+ALGO): a gold bar */
                    cv_rect(x + 4, ny + 2, 3, i == 2u && k == 0u && fits_large(b, w - 8) ? 24 : 12, C_YELLOW);
                if (i == 2u && k == 0u && fits_large(b, w - 8)) {
                    cv_text_in(x + 2, ny, w - 4, &AF_L, b, col, face);
                    ny += 30;
                } else if (text_w(&AF_M, b) <= w - 8) {
                    cv_text_in(x + 2, ny, w - 4, &AF_M, b, col, face);
                    ny += 18;
                } else {
                    cv_text_in(x + 2, ny, w - 4, &AF_S, b, col, face);
                    ny += 15;
                }
            }
            if (nn > shown) {
                b[0] = '+';
                fmt_int(b + 1, (int32_t)(nn - shown));
                cv_text_r(x + w - 6, y + 6, &AF_S, b, ux_mix(face, C_INK, 55), face);   /* more: how many, top right */
            }
            cv_rrect(x + 6, y + cy - 16, w - 12, 3, 1, ux_mix(face, C_INK, 15), face);   /* the velocity */
            cv_rect(x + 6, y + cy - 16, (w - 12) * (int32_t)vmax / 127, 3, sc);
        }
        {                                        /* the length: a lane-coloured ribbon, on while it sounds */
            int32_t a = nn ? x + 6 : x, z = cont ? x + w + 3 : x + w - 6;
            if (z > 238)
                z = 238;
            if (z - a >= 5)
                cv_rrect(a, y + cy - 9, z - a, 4, 2, lc, face);
            else
                cv_rect(a, y + cy - 9, z - a, 4, lc);
        }
    }
    cv_blit(0, BODY_Y + 24u);
}

static uint32_t map_sig(void)
{
    int pt = play_tick();
    uint32_t ct = clip_ticks(cur_clip());
    return hsh(hsh(clip_sig(2), card_mid()), pt < 0 ? 0u : (uint32_t)pt * 224u / ct + 1u);
}

static void draw_minimap(void)                   /* the whole clip: its notes by pitch, the window, the cursor */
{
    int c = cur_clip(), pt = play_tick();
    uint32_t ct = clip_ticks(c), g = grid_t(), mid = card_mid(), k, bars = ct / TPB;
    int32_t lo = 127, hi = 0, range, wa, wz, xa, xz;
    const int32_t X0 = 8, W = 224, Y0 = 7, H = 30;
    uint16_t lc = LANE_COL[set.lane];
    cv_begin(240, 62, C_NIGHT);
    pill(2, 0, 236, 60, C_CARD, C_NIGHT);
    wa = (int32_t)mid - 2 * (int32_t)g;          /* the cards' window */
    wz = (int32_t)mid + 3 * (int32_t)g;
    wa = wa < 0 ? 0 : wa;
    wz = wz > (int32_t)ct ? (int32_t)ct : wz;
    xa = X0 + wa * W / (int32_t)ct;
    xz = X0 + wz * W / (int32_t)ct;
    cv_rect(xa, Y0 - 3, xz - xa < 3 ? 3 : xz - xa, H + 6, C_CARD_HI);
    for (k = 0; k <= bars; k++) {                /* the bars, numbered */
        int32_t x = X0 + (int32_t)(k * TPB) * W / (int32_t)ct;
        char b[6];
        cv_rect(x, Y0, 1, H, k == 0u || k == bars ? C_GRID_BEAT : C_GRID_ROW);
        if (k < bars) {
            fmt_int(b, (int32_t)k + 1);
            cv_text(x + 3, 41 + CAP_IN(S, 14), &AF_S, b, C_MUTED);
        }
    }
    if (c >= 0) {
        for (k = 0; k < clips[c].n; k++)
            if (clips[c].ev[k].vel) {
                lo = clips[c].ev[k].key < lo ? clips[c].ev[k].key : lo;
                hi = clips[c].ev[k].key > hi ? clips[c].ev[k].key : hi;
            }
        range = hi - lo;
        if (range < 12) {                        /* a narrow tune sits in the middle */
            lo = (lo + hi) / 2 - 6;
            range = 12;
        }
        for (k = 0; k < clips[c].n; k++) {
            const ev_t *e = &clips[c].ev[k];
            int32_t x, w, y;
            if (!e->vel)
                continue;
            x = X0 + (int32_t)e->tick * W / (int32_t)ct;
            w = (int32_t)e->len * W / (int32_t)ct;
            w = w < 2 ? 2 : w;
            if (x + w > X0 + W)
                w = X0 + W - x;
            y = Y0 + H - 3 - ((int32_t)e->key - lo) * (H - 3) / range;
            cv_rect(x, y, w, 3, ux_mix(C_NIGHT, lc, 50 + e->vel * 50 / 127));
        }
    }
    cv_rect(X0 + (int32_t)ui.ccur * W / (int32_t)ct, Y0 - 4, 2, H + 8, C_YELLOW);
    if (pt >= 0)
        cv_rect(X0 + pt * W / (int32_t)ct, Y0 - 4, 2, H + 8, C_CORAL);
    cv_blit(0, MAP_Y);
}

/* ------------------------------------------------- sound, FX and scale --- */
/* the three views of four-parameter pages share their drawing and their knobs */
static int spage_ok(uint32_t pg)                 /* a synth page this lane's engine shows */
{
    uint32_t e = set.lane == L_DRUMS ? EN_ANALOG : snd.syn[set.lane - 1u][SP_ENGINE] % NENG;
    if (pg == PG_OSC)
        return e == EN_ANALOG;
    if (pg == PG_ENGINE3)                        /* FM's algorithm */
        return e == EN_FM;
    if (pg == PG_ENGINE2)
        return ENG_PAR[e][3].name[0] != 0;
    return pg < NSPAGE;
}
static void spage_move(int32_t d)                /* SELECT: on by d pages, over the hidden ones */
{
    int32_t pg = ui.spage % NSPAGE;
    while (d) {
        int32_t q = pg + (d > 0 ? 1 : -1);
        while (q >= 0 && q < (int32_t)NSPAGE && !spage_ok((uint32_t)q))
            q += d > 0 ? 1 : -1;
        if (q < 0 || q >= (int32_t)NSPAGE)
            break;
        pg = q;
        d += d > 0 ? -1 : 1;
    }
    if (!spage_ok((uint32_t)pg))                 /* (the engine changed under it) */
        pg = PG_ENGINE;
    ui.spage = (uint8_t)pg;
}
static uint32_t spage_count(uint32_t upto)       /* shown pages before upto */
{
    uint32_t pg, n = 0;
    for (pg = 0; pg < upto && pg < NSPAGE; pg++)
        n += (uint32_t)spage_ok(pg);
    return n;
}

static uint32_t npages(void)
{
    if (ui.view == V_FX)
        return NFXPAGE;
    if (ui.view == V_ARP)
        return 2u;
    if (ui.view == V_SCL)
        return 2u;
    return set.lane == L_DRUMS ? NDPAGE : spage_count(NSPAGE);
}
static uint32_t page_now(void)
{
    if (ui.view == V_FX)
        return ui.fpage % NFXPAGE;
    if (ui.view == V_ARP)
        return ui.apage % 2u;
    if (ui.view == V_SCL)
        return ui.lpage % 2u;
    return set.lane == L_DRUMS ? ui.dpage % NDPAGE : ui.spage % NSPAGE;
}

/* ---- the PRESET page: browse the 128 sounds by style (BASS, LEAD, PAD, ...: SPRESET_STYLE, tools/gen_presets.py).
 * ui.pstyle is the filter (0: ALL); PRESETS and the SOUND chip step through the presets of that style only, in their
 * order, so the sound you are on stays in its own family. The filter is not stored (a view setting). */
static uint32_t pst_count(uint32_t style)        /* the presets in a style (0: all of them) */
{
    uint32_t i, n = 0;
    for (i = 0; i < NSPRESET; i++)
        n += !style || SPRESET_STYLE[i] == style;
    return n;
}
static int pst_nth(uint32_t style, uint32_t n)   /* the preset number of the style's n-th, -1 past the end */
{
    uint32_t i;
    for (i = 0; i < NSPRESET; i++)
        if ((!style || SPRESET_STYLE[i] == style) && n-- == 0u)
            return (int)i;
    return -1;
}
static int pst_pos(uint32_t style, uint32_t preset)   /* where a preset sits in the style's list, -1 if not in it */
{
    uint32_t i, n = 0;
    if (preset >= NSPRESET || (style && SPRESET_STYLE[preset] != style))
        return -1;
    for (i = 0; i < preset; i++)
        n += !style || SPRESET_STYLE[i] == style;
    return (int)n;
}
static void pst_sync(void)                       /* ui.ppos / ui.pabsent from the lane's preset and the filter */
{
    int q = pst_pos(ui.pstyle % (NSTYLE + 1u), snd.preset[set.lane] % NSPRESET);
    ui.pabsent = q < 0;
    ui.ppos = (uint8_t)(q < 0 ? 0 : q);
}
static void pst_step(int32_t d)                  /* the next (d > 0) or previous preset of the style: loaded */
{
    uint32_t st = ui.pstyle % (NSTYLE + 1u), n = pst_count(st), cur = snd.preset[set.lane] % NSPRESET;
    int q = pst_pos(st, cur);
    int32_t t;
    char t1[24];
    if (!n)
        return;
    if (q < 0)                                   /* the sound is from another style: in at the list's near end */
        t = d > 0 ? 0 : (int32_t)n - 1;
    else
        t = ((q + (d > 0 ? 1 : -1)) % (int32_t)n + (int32_t)n) % (int32_t)n;
    snd_load_preset(set.lane, (uint32_t)pst_nth(st, (uint32_t)t));
    str_cpy(t1, st ? STYLE_NAME[st - 1u] : "SOUND", sizeof t1);   /* "BASS 3 / 18" or "SOUND 14 / 128" */
    cat(t1, " ", sizeof t1);
    fmt_int(t1 + str_len(t1), st ? t + 1 : (int32_t)snd.preset[set.lane] + 1);
    cat(t1, " / ", sizeof t1);
    fmt_int(t1 + str_len(t1), (int32_t)n);
    popup(t1, SPRESET_NAME[snd.preset[set.lane]]);
    dirty |= DIRTY_SND;
    app_redraw = 1;
}

static uint8_t *param_ptr(uint32_t i, const pdef_t **d)   /* the page's i-th parameter, 0: none */
{
    uint32_t p = page_now() * 4u + i;
    if (ui.view == V_FX) {
        *d = &FXPAR[p];
        return p < 4u ? &set.dly[p] : p < 8u ? &set.lfx[set.lane][p - 4u] : p == 8u ? &set.rsend[set.lane]
                                                                                    : &set.rev[p - 9u];
    }
    if (ui.view == V_ARP) {                      /* a synth lane's arp */
        if (p >= NARP || set.lane == L_DRUMS)
            return 0;
        *d = &ARPPAR[p];
        return &set.arp[set.lane][p];
    }
    if (ui.view == V_SCL) {
        if (page_now() == 1u) {                  /* CHORD: the synth lane's */
            if (set.lane == L_DRUMS)
                return 0;
            *d = &CHPAR[i];
            return &set.chord[set.lane][i];
        }
        if (i >= 3u)
            return 0;
        *d = &SCLPAR[i];
        return i == 0u ? &set.root : i == 1u ? &set.scale : &set.smode;
    }
    if (set.lane == L_DRUMS) {
        if (p >= NDP)
            return 0;
        *d = &DPAR[p];
        return &snd.drum[set.drum][p];
    }
    p = SPAGE_P[page_now()][i];
    if (p == SP_PSTYLE || p == SP_PSOUND) {      /* the PRESET page: the style filter and the place in its list */
        static pdef_t pd_style = {"STYLE", NSTYLE, 0, K_PSTYLE}, pd_sound = {"SOUND", 1, 0, K_PSOUND};
        uint32_t n;
        ui.pstyle = (uint8_t)(ui.pstyle % (NSTYLE + 1u));
        pst_sync();
        if (p == SP_PSTYLE) {
            *d = &pd_style;
            return &ui.pstyle;
        }
        n = pst_count(ui.pstyle);
        pd_sound.max = (uint8_t)(n > 1u ? n - 1u : 1u);
        *d = &pd_sound;
        return &ui.ppos;
    }
    if (p >= NSP)
        return 0;
    *d = &SPAR[p];
    if (p >= SP_E1 && p < SP_E1 + NEP) {         /* an engine's own: its name, range and kind */
        *d = &ENG_PAR[snd.syn[set.lane - 1u][SP_ENGINE] % NENG][p - SP_E1];
        if (!(*d)->name[0])
            return 0;
    }
    return &snd.syn[set.lane - 1u][p];
}

static const char *page_title(void)
{
    if (ui.view == V_FX)
        return page_now() == 2u ? "REVERB" : page_now() ? "LANE FX" : "DELAY";
    if (ui.view == V_SCL)
        return page_now() ? "CHORD" : "SCALE LOCK";
    if (ui.view == V_ARP)
        return page_now() ? "ARP FEEL" : "ARPEGGIATOR";
    return set.lane == L_DRUMS ? DPAGE_NAME[page_now()] : SPAGE_NAME[page_now()];
}

static const char *page_note(void)               /* the info row's right side */
{
    if (ui.view == V_FX)
        return page_now() ? LANE_NAME[set.lane] : "ALL LANES";   /* (the reverb's send is this lane's) */
    if (ui.view == V_ARP)
        return LANE_NAME[set.lane];
    if (ui.view == V_SCL && page_now() == 1u)
        return set.lane == L_DRUMS                  ? "SYNTH LANES ONLY"
               : !snd.syn[set.lane - 1u][SP_MODE]   ? "MONO: CHORDS NEED POLY"
               : set.chord[set.lane][CH_MODE] == CM_OFF ? "ONE NOTE A KEY"
                                                    : LANE_NAME[set.lane];
    if (ui.view == V_SCL)
        return set.scale == SC_CHROM ? "ALL NOTES" : set.smode == SM_FOLD ? "ALL KEYS IN KEY" : "SNAP TO KEY";
    if (set.lane == L_DRUMS)
        return DRUM_NAME[set.drum];
    {                                            /* the preset's name, or the engine's once it has another */
        uint32_t pr = snd.preset[set.lane] % NSPRESET, e = snd.syn[set.lane - 1u][SP_ENGINE] % NENG;
        return eng_now(SPRESET_ENG[pr]) == e ? SPRESET_NAME[pr] : ENG_NAME[e];
    }
}

static uint32_t sound_sig(uint32_t part)
{
    uint32_t h = hsh(hsh(hsh(hsh(hsh(H0, part), set.lane), page_now()), set.drum), ui.view), i;
    const pdef_t *d;
    for (i = 0; i < 4u; i++) {
        uint8_t *v = param_ptr(i, &d);
        h = hsh(h, v ? *v : 0x100u);
    }
    if (ui.view == V_ARP && set.lane != L_DRUMS) /* the held notes (the preview shows them) */
        h = hsh(hsh(h, arp[set.lane - 1u].n), arp[set.lane - 1u].note[0] | arp[set.lane - 1u].note[1] << 8);
    if (ui.view == V_SCL && set.lane != L_DRUMS) {   /* the chord shown: the last key's, the learned shape, POLY */
        const uint8_t *c = set.chord[set.lane];
        h = hsh(hsh(hsh(h, ui.last_note), c[CH_N] | c[CH_I1] << 8 | c[CH_I2] << 16 | (uint32_t)c[CH_I3] << 24),
                snd.syn[set.lane - 1u][SP_MODE] + 2u * set.scale + 64u * set.root);
    }
    return hsh(h, snd.preset[set.lane]);
}

/* the pages: a hand of cards, backs up, the one shown face up and raised in gold (its title's first letter) */
static void draw_hand(void)
{
    uint32_t n = npages(), cur, i;
    int32_t step, x0, x;
    const char *t = page_title();
    char b[2];
    n = n ? n : 1u;
    cur = (set.lane != L_DRUMS && ui.view == V_SOUND ? spage_count(page_now()) : page_now()) % n;
    step = n > 10u ? 12 : 14;
    x0 = 120 - ((int32_t)(n - 1u) * step + 14) / 2;
    b[0] = t[0];
    b[1] = 0;
    cv_begin(240, 34, C_NIGHT);
    for (i = 0; i < n; i++) {
        if (i == cur)
            continue;
        x = x0 + (int32_t)i * step;
        cv_rrect(x, 12, 14, 19, 3, C_BACK_EDGE, C_NIGHT);
        cv_rrect(x + 1, 13, 12, 17, 2, C_DEEP, C_BACK_EDGE);
    }
    x = x0 + (int32_t)cur * step - 2;
    cv_rrect(x, 2, 18, 27, 3, C_YELLOW, C_NIGHT);
    cv_rrect(x + 2, 4, 14, 23, 2, C_PAPER, C_YELLOW);
    cv_text_in(x + 2, 4 + CAP_IN(S, 23), 14, &AF_S, b, C_INK, C_PAPER);
    cv_blit(0, BODY_Y);
}

static void draw_keyboard(int32_t x, int32_t y);
static void draw_arp_preview(int32_t x);
static void draw_arp_held(int32_t x);
static void draw_chord_case(void);

/* The envelope pages' case: the envelope drawn as its shape (AMP ENV, FILT ENV, MOD ENV; a synth lane). The times are
 * not to scale in seconds (a release of 8 s would push everything else off): each segment's width grows with its
 * knob, so what you turn is what moves, and the sustain is a level with a held stretch. Decay and release bend
 * as the voice's do (exponential: dbx_dsp.c env_step). */
static void draw_env_case(void)
{
    const uint8_t *p = snd.syn[set.lane - 1u];
    uint32_t pg = page_now(), a, d, su, rl;
    int32_t x0 = 18, y_top = 28, y_bot = 74, h = y_bot - y_top, x, xa, xd, xs, xr, yS, i, px, py;
    const uint16_t col = LANE_COL[set.lane];
    char b[24];
    if (pg == PG_AENV) {
        a = p[SP_A]; d = p[SP_D]; su = p[SP_S]; rl = p[SP_R];
    } else if (pg == PG_FENV) {
        a = p[SP_FA]; d = p[SP_FD]; su = p[SP_FS]; rl = p[SP_FR];
    } else {                                     /* MOD ENV: an attack, then a decay to nothing (no sustain) */
        a = p[SP_MA]; d = p[SP_MD]; su = 0; rl = 0;
    }
    cv_begin(240, 86, C_NIGHT);
    str_cpy(b, page_title(), sizeof b);
    cv_text_in(0, 4, 240, &AF_S, b, C_MUTED, C_NIGHT);
    pill(6, 20, 228, 64, C_CARD, C_NIGHT);
    cv_rect(x0 - 4, y_bot, 214, 1, C_GRID_BEAT);           /* the floor */
    xa = x0 + 4 + (int32_t)a * 44 / 127;
    xd = xa + 4 + (int32_t)d * 44 / 127;
    xs = pg == PG_MENV ? xd : xd + 26;
    xr = pg == PG_MENV ? xd : xs + 4 + (int32_t)rl * 44 / 127;
    yS = y_bot - (int32_t)su * h / 127;
    for (x = x0; x < xr; x++) {                          /* the fill under the curve, then the line over it */
        int32_t y;
        if (x < xa)
            y = y_bot - (x - x0) * h / (xa - x0 > 0 ? xa - x0 : 1);
        else if (x < xd) {
            int32_t f = (x - xa) * 16 / (xd - xa > 0 ? xd - xa : 1);   /* 0..16: the bend, 1 - (1 - f)^2 shaped */
            int32_t g = 16 - f;
            y = yS - (yS - y_top) * (g * g) / 256;
        } else if (x < xs)
            y = yS;
        else {
            int32_t f = (x - xs) * 16 / (xr - xs > 0 ? xr - xs : 1);
            int32_t g = 16 - f;
            y = y_bot - (yS < y_bot ? (y_bot - yS) * (g * g) / 256 : 0);
        }
        cv_rect(x, y, 1, y_bot - y, ux_mix(C_CARD, col, 22));
        if (x == x0) {
            px = x;
            py = y;
        }
        cv_line_t(px, py, x, y, col, 2);
        px = x;
        py = y;
    }
    for (i = 0; i < 4; i++) {                            /* the stage marks A D S R under the floor's line */
        static const char NAME[4][2] = {"A", "D", "S", "R"};
        int32_t mx = i == 0 ? xa : i == 1 ? xd : i == 2 ? xs : xr;
        if (pg == PG_MENV && i > 1)
            break;
        cv_rect(mx, y_top - 2, 1, y_bot - y_top + 2, ux_mix(C_CARD, C_MUTED, 40));
        cv_text(mx - 3, y_bot - 12, &AF_S, NAME[i], C_MUTED);
    }
    cv_blit(0, BODY_Y + 34u);
}

/* The PRESET page's case: the style's list of sounds, four rows with the lane's sound on the second (gold bar), each
 * row its style label, name and number. A sound from another style than the filter's is shown on its own above the
 * list ("NOT IN THIS STYLE"). Four rows of 15 px in a 64 px card: the card's edges stay clear (the lint). */
static void draw_preset_case(void)
{
    uint32_t st = ui.pstyle % (NSTYLE + 1u), n = pst_count(st), cur = snd.preset[set.lane] % NSPRESET, r;
    int q = pst_pos(st, cur), first;
    char b[32];
    cv_begin(240, 86, C_NIGHT);
    if (q < 0) {                                 /* the sound is from another style: say how to get in */
        str_cpy(b, "NOT IN ", sizeof b);
        cat(b, STYLE_NAME[st - 1u], sizeof b);
        cat(b, ": PRESETS GOES IN", sizeof b);
    } else {
        str_cpy(b, st ? STYLE_NAME[st - 1u] : "ALL", sizeof b);
        cat(b, "  ", sizeof b);
        fmt_int(b + str_len(b), (int32_t)n);
        cat(b, " SOUNDS", sizeof b);
    }
    cv_text_in(0, 4, 240, &AF_S, b, C_MUTED, C_NIGHT);
    pill(6, 20, 228, 64, C_CARD, C_NIGHT);
    first = q < 0 ? 0 : q - 1;                   /* the list's first shown row (the sound's own the second) */
    for (r = 0; r < 4u; r++) {
        int32_t y = 22 + (int32_t)r * 15;
        int pr = first + (int)r < 0 ? -1 : pst_nth(st, (uint32_t)(first + (int)r));
        int here = q >= 0 && first + (int)r == q;
        if (pr < 0)
            continue;
        if (here) {
            cv_rect(8, y, 224, 15, RGB(30, 26, 16));
            cv_rect(8, y, 3, 15, C_YELLOW);
        }
        cv_text(16, y + CAP_IN(S, 15), &AF_S, STYLE_NAME[SPRESET_STYLE[pr] - 1u], here ? C_YELLOW : C_MUTED);
        cv_text(70, y + CAP_IN(S, 15), &AF_S, SPRESET_NAME[pr], here ? C_TEXT_HI : C_TEXT);
        fmt_int(b, pr + 1);
        cv_text_r(228, y + CAP_IN(S, 15), &AF_S, b, here ? C_YELLOW : C_MUTED, here ? RGB(30, 26, 16) : C_CARD);
    }
    cv_blit(0, BODY_Y + 34u);
}

/* the case: what this page is about, its name large (the preset, the drum, the lanes the FX go to); the Scale view's
 * keyboard; the arp's pattern and held notes */
static void draw_case(void)
{
    char b[40];
    if (ui.view == V_SOUND && set.lane != L_DRUMS && page_now() >= PG_AENV && page_now() <= PG_MENV) {
        draw_env_case();
        return;
    }
    if (ui.view == V_SOUND && set.lane != L_DRUMS && page_now() == PG_PRESET) {
        draw_preset_case();
        return;
    }
    cv_begin(240, 86, C_NIGHT);
    if (ui.view == V_ARP) {
        pill(2, 0, 117, 86, C_CARD, C_NIGHT);
        draw_arp_preview(2);
        pill(121, 0, 117, 86, C_CARD, C_NIGHT);
        draw_arp_held(121);
    } else if (ui.view == V_SCL && page_now() == 1u) {
        draw_chord_case();
    } else if (ui.view == V_SCL) {
        cv_text_in(0, 4, 240, &AF_S, page_note(), C_MUTED, C_NIGHT);
        pill(62, 20, 116, 64, C_CARD, C_NIGHT);
        draw_keyboard(68, 25);
    } else {
        const char *big = page_note();
        if (ui.view == V_SOUND && set.lane != L_DRUMS) {
            uint32_t pr = snd.preset[set.lane] % NSPRESET;
            str_cpy(b, "PRESET ", sizeof b);
            fmt_int(b + str_len(b), (int32_t)pr + 1);
            cat(b, " / ", sizeof b);
            fmt_int(b + str_len(b), (int32_t)NSPRESET);
            cat(b, "  ", sizeof b);
            cat(b, ENG_NAME[snd.syn[set.lane - 1u][SP_ENGINE] % NENG], sizeof b);
        } else if (ui.view == V_SOUND) {
            str_cpy(b, "KIT ", sizeof b);
            cat(b, KIT_NAME[snd.preset[L_DRUMS] % NKIT], sizeof b);
        } else
            str_cpy(b, page_title(), sizeof b);
        cv_text_in(0, 6, 240, &AF_S, b, C_MUTED, C_NIGHT);
        if (fits_in(&AF_H, big, 228))
            cv_text_in(0, 24, 240, &AF_H, big, C_TEXT_HI, C_NIGHT);
        else if (fits_in(&AF_T, big, 228))
            cv_text_in(0, 36, 240, &AF_T, big, C_TEXT_HI, C_NIGHT);
        else
            cv_text_in(0, 40, 240, &AF_M, big, C_TEXT_HI, C_NIGHT);
    }
    cv_blit(0, BODY_Y + 34u);
}

static uint32_t kfocus(void) { return ui.kf_t && fm1_ms - ui.kf_t < GAUGE_MS ? ui.kf : 4u; }   /* 4: none */

/* the rail: four chips on the felt, in the order of KNOB 1..4 */
static void draw_rail(void)
{
    uint32_t i, fk = kfocus();
    cv_begin(240, 92, C_FELT);
    cv_rect(0, 0, 240, 2, C_RAIL_TOP);
    for (i = 0; i < 4u; i++) {
        const pdef_t *d;
        uint8_t *v = param_ptr(i, &d);
        int32_t cx = 30 + (int32_t)i * 60;
        char b[16];
        if (!v) {                                /* an empty place on the rail */
            arc(cx, 38, 26, 96u, 192u, C_FELT_HI);
            continue;
        }
        param_text(b, d, *v);
        chip(cx, 38, *v, d->max, d->kind == K_BIP, b, d->name, fk == i);
    }
    cv_blit(0, BODY_Y + 120u);
}

static void draw_keyboard(int32_t x, int32_t y)  /* one octave: the scale's notes teal, its root yellow */
{
    static const uint8_t WHITE_N[7] = {0, 2, 4, 5, 7, 9, 11}, BLACK_N[5] = {1, 3, 6, 8, 10}, BLACK_X[5] = {1, 2, 4, 5, 6};
    uint32_t i;
    for (i = 0; i < 7u; i++) {
        uint32_t n = WHITE_N[i];
        uint16_t c = n == set.root ? C_YELLOW : in_scale(n) ? C_TEAL : C_TEXT;
        pill(x + (int32_t)i * 15, y, 13, 54, c, C_CARD);
    }
    for (i = 0; i < 5u; i++) {
        uint32_t n = BLACK_N[i];
        uint16_t c = n == set.root ? C_YELLOW : in_scale(n) ? C_TEAL_DK : C_NIGHT;
        cv_rect(x + (int32_t)BLACK_X[i] * 15 - 5, y, 9, 33, C_CARD);
        pill(x + (int32_t)BLACK_X[i] * 15 - 4, y, 7, 31, c, C_CARD);
    }
}

/* the Scale view's CHORD page: what the lane's last key plays (its notes named, lit gold on an octave, the lowest
 * one red), and a hint for MEMORY before a shape is learned */
static void draw_chord_case(void)
{
    static const uint8_t WHITE_N[7] = {0, 2, 4, 5, 7, 9, 11}, BLACK_N[5] = {1, 3, 6, 8, 10}, BLACK_X[5] = {1, 2, 4, 5, 6};
    uint8_t nt[NCHORD];
    uint32_t n, i, lit = 0, lo;
    char b[32], nb[6];
    cv_text_in(0, 4, 240, &AF_S, page_note(), C_MUTED, C_NIGHT);
    pill(10, 20, 220, 64, C_CARD, C_NIGHT);
    if (set.lane == L_DRUMS) {
        cv_text_in(10, 44, 220, &AF_M, "PICK A SYNTH LANE: ALGO", C_DIM, C_CARD);
        return;
    }
    n = chord_notes(set.lane, ui.last_note, nt);
    lo = nt[0] % 12u;
    b[0] = 0;
    for (i = 0; i < n; i++) {
        note_name(nb, nt[i]);
        if (i)
            cat(b, " ", sizeof b);
        cat(b, nb, sizeof b);
        lit |= 1u << (nt[i] % 12u);
    }
    cv_text(20, 30, &AF_S, set.chord[set.lane][CH_MODE] == CM_MEM && set.chord[set.lane][CH_N] < 2u
                               ? "MEMORY: HOLD KEYS, PRESETS" : "THE LAST KEY PLAYS", C_MUTED);
    cv_text_fit(20, 50, &AF_T, b, C_TEXT_HI, C_CARD, 118);
    for (i = 0; i < 7u; i++) {                   /* an octave, the chord's notes lit */
        uint32_t k = WHITE_N[i];
        pill(146 + (int32_t)i * 11, 28, 10, 50, lit >> k & 1u ? (k == lo ? C_RED : C_TEAL) : C_TEXT, C_CARD);
    }
    for (i = 0; i < 5u; i++) {
        uint32_t k = BLACK_N[i];
        cv_rect(146 + (int32_t)BLACK_X[i] * 11 - 4, 28, 7, 30, C_CARD);
        pill(146 + (int32_t)BLACK_X[i] * 11 - 3, 28, 5, 28, lit >> k & 1u ? (k == lo ? C_RED : C_TEAL) : C_NIGHT,
             C_CARD);
    }
}

/* the ARP view's second page: the first eight steps of its pattern (on the notes held, else C E G), the notes held */
static void draw_arp_preview(int32_t x)
{
    const uint8_t *a = set.arp[set.lane];
    uint32_t n = 3u, oct = (uint32_t)(a[ARP_OCT] & 3u) + 1u, total, k, r = 0x2545u;
    uint8_t notes[NARPN];
    int32_t lo = 127, hi = 0, s;
    if (set.lane != L_DRUMS && arp[set.lane - 1u].n) {
        n = arp[set.lane - 1u].n;
        for (k = 0; k < n; k++)
            notes[k] = arp[set.lane - 1u].note[k];
    } else {
        notes[0] = 60;
        notes[1] = 64;
        notes[2] = 67;
    }
    if (a[ARP_MODE] != ARP_PLAYED)               /* by pitch, as the arp orders them */
        for (k = 1; k < n; k++) {
            uint8_t v = notes[k];
            uint32_t j = k;
            for (; j > 0u && notes[j - 1u] > v; j--)
                notes[j] = notes[j - 1u];
            notes[j] = v;
        }
    total = n * oct;
    for (k = 0; k < n; k++) {
        lo = notes[k] < lo ? notes[k] : lo;
        hi = notes[k] + 12 * (int32_t)(oct - 1u) > hi ? notes[k] + 12 * (int32_t)(oct - 1u) : hi;
    }
    cv_text(x + 9, 7, &AF_M, "PATTERN", C_MUTED);
    for (s = 0; s < 8; s++) {
        uint32_t idx, nt;
        int32_t h;
        switch (a[ARP_MODE]) {
        case ARP_DOWN: idx = total - 1u - (uint32_t)s % total; break;
        case ARP_UPDN: {
            uint32_t per = total > 1u ? 2u * total - 2u : 1u, q = (uint32_t)s % per;
            idx = q < total ? q : per - q;
            break;
        }
        case ARP_RAND:
            r = r * 1103515245u + 12345u;
            idx = (r >> 16) % total;
            break;
        default: idx = (uint32_t)s % total; break;
        }
        nt = notes[idx % n] + 12u * (idx / n);
        h = 8 + (hi > lo ? ((int32_t)nt - lo) * 40 / (hi - lo) : 20);
        pill(x + 9 + s * 13, 76 - h, 10, h, a[ARP_ON] ? LANE_COL[set.lane] : C_DIM, C_CARD);
    }
}
static void draw_arp_held(int32_t x)
{
    char b[24], nb[6];
    uint32_t k, n = set.lane != L_DRUMS ? arp[set.lane - 1u].n : 0u;
    cv_text(x + 9, 7, &AF_M, "HELD", C_MUTED);
    if (!n) {
        cv_text(x + 9, 36, &AF_M, set.lane == L_DRUMS ? "SYNTHS ONLY" : "PLAY A CHORD", C_DIM);
        return;
    }
    b[0] = 0;
    for (k = 0; k < n && k < 3u; k++) {
        note_name(nb, arp[set.lane - 1u].note[k]);
        if (k)
            cat(b, " ", sizeof b);
        cat(b, nb, sizeof b);
    }
    cv_text_fit(x + 9, 32, &AF_M, b, C_TEXT_HI, C_CARD, 100);
    if (n > 3u) {
        b[0] = '+';
        fmt_int(b + 1, (int32_t)(n - 3u));
        cv_text(x + 9, 54, &AF_M, b, C_MUTED);
    }
}

/* ---------------------------------------------------------------- mixer --- */
static uint32_t mix_sig(uint32_t part)
{
    uint32_t h = hsh(hsh(H0, part), ui.msel), l;
    for (l = 0; l < NSLN; l++)
        h = hsh(hsh(hsh(hsh(h, set.lvl[l]), set.pan[l]), set.mute[l]), set.solo[l]);
    for (l = 0; l < NDRUM; l++)
        h = hsh(hsh(h, snd.drum[l][DP_LEVEL]), snd.drum[l][DP_PAN]);
    return h;
}

static void pan_text(char *b, uint32_t pan)
{
    int32_t v = (int32_t)pan - 64;
    if (!v) {
        str_cpy(b, "C", 4);
        return;
    }
    str_cpy(b, v < 0 ? "L" : "R", 4);
    fmt_int(b + 1, v < 0 ? -v : v);
}

/* a level: a 6 px rounded track as tall as n of the old 7 px steps, filled from the bottom in col */
static void meter(int32_t x, int32_t y, uint32_t n, int32_t bw, uint32_t v, uint16_t col, uint16_t under)
{
    int32_t h = (int32_t)n * 7 - 2, f = (int32_t)(v > 127u ? 127u : v) * h / 127, cx = x + bw / 2 - 3;
    cv_rrect(cx, y, 6, h, 3, C_CARD_HI, under);
    if (f >= 6)
        cv_rrect(cx, y + h - f, 6, f, 3, col, C_CARD_HI);
    else if (f > 0)
        cv_rect(cx, y + h - f, 6, f, col);
}

/* a stack of chips: n of them, w wide, from the bottom row y up, with spots (the mixer's levels) */
static void chip_stack(int32_t x, int32_t y, int32_t w, uint32_t n, uint16_t c, uint16_t spot, uint16_t under)
{
    uint32_t k;
    for (k = 0; k < n; k++) {
        int32_t yy = y - (int32_t)k * 5;
        cv_rrect(x, yy, w, 4, 2, c, under);
        if (w >= 20) {
            cv_rect(x + 4, yy + 1, 3, 2, spot);
            cv_rect(x + w / 2 - 1, yy + 1, 3, 2, spot);
            cv_rect(x + w - 7, yy + 1, 3, 2, spot);
        }
    }
}

static void draw_mix_lanes(void)                 /* each lane: its suit, its level as a stack of its chips, pan, M S */
{
    uint32_t l;
    char b[8];
    cv_begin(240, 124, C_FELT);
    for (l = 0; l < NSLN; l++) {
        int32_t x = 1 + (int32_t)l * 48;
        int sel = ui.msel == l;
        uint16_t bg = sel ? C_FELT_HI : C_FELT, col = set.mute[l] ? ux_mix(bg, LANE_COL[l], 35) : LANE_COL[l];
        if (sel) {
            cv_rrect(x, 1, 46, 122, 6, C_YELLOW, C_FELT);
            cv_rrect(x + 2, 3, 42, 118, 5, bg, C_YELLOW);
        }
        suit_at(l, x + 16, 5, 14, LANE_COL[l], bg);
        chip_stack(x + 8, 62, 30, (set.lvl[l] * 8u + 63u) / 127u, col, l <= 1u ? C_INK : C_TEXT_HI, bg);
        fmt_int(b, set.lvl[l]);
        cv_text_in(x, 67, 46, &AF_V, b, C_TEXT, bg);
        pan_text(b, set.pan[l]);
        cv_text_in(x, 89, 46, &AF_S, b, C_MUTED, bg);
        pill(x + 6, 104, 15, 15, set.mute[l] ? C_RED : C_FELT_HI, bg);
        cv_text_in(x + 6, 104 + CAP_IN(S, 15), 15, &AF_S, "M", set.mute[l] ? C_INK : C_MUTED, set.mute[l] ? C_RED : C_FELT_HI);
        pill(x + 25, 104, 15, 15, set.solo[l] ? C_GOLD : C_FELT_HI, bg);
        cv_text_in(x + 25, 104 + CAP_IN(S, 15), 15, &AF_S, "S", set.solo[l] ? C_INK : C_MUTED, set.solo[l] ? C_GOLD : C_FELT_HI);
    }
    cv_blit(0, BODY_Y);
}

static void draw_mix_drums(void)                 /* the kit: eight short gold stacks */
{
    uint32_t d;
    cv_begin(240, 84, C_NIGHT);
    for (d = 0; d < NDRUM; d++) {
        int32_t x = 2 + (int32_t)d * 29;
        int sel = ui.msel == NSLN + d;
        if (sel)
            cv_rrect(x, 2, 28, 80, 5, C_YELLOW, C_NIGHT);
        cv_rrect(x + (sel ? 2 : 0), sel ? 4 : 2, sel ? 24 : 28, sel ? 76 : 80, 4, C_FELT, sel ? C_YELLOW : C_NIGHT);
        chip_stack(x + 4, 54, 20, (snd.drum[d][DP_LEVEL] * 6u + 63u) / 127u, C_GOLD, C_INK, C_FELT);
        cv_text_in(x, 62, 28, &AF_S, DRUM_SHORT[d], sel ? C_YELLOW : C_MUTED, C_FELT);
    }
    cv_blit(0, BODY_Y + 126u);
}

/* --------------------------------------------------------------- global --- */
static const char *const GROW_NAME[NGROWS] = {"TEMPO", "TIME SIG", "SWING", "QUANTIZE", "METRONOME",
                                              "COUNT-IN", "MIDI CLOCK", "NOTES OUT", "KEY VELO", "BLUETOOTH",
                                              "BT DEVICE", "USB HOST", "KEY LIGHT"};

/* Bluetooth MIDI (src/ble.c): BLUETOOTH turns it on and off (the unit's setting, set.bt) and says what is linked;
 * BT DEVICE finds BLE-MIDI devices (a keyboard, a controller) while the row is under the cursor, a knob picks one
 * (NONE first) and the pick connects once the knob rests (BT_PICK_MS: no connecting to every name turned past),
 * NONE lets the device go. One link at a time: while a device is connected a computer cannot connect. */
#define BT_PICK_MS 800u

static int bt_found_n(void)
{
    int n = 0;
    while (n < 16 && bt_found(n, 0))
        n++;
    return n;
}

static void bt_row_text(char *b)
{
    if (!set.bt)
        str_cpy(b, "OFF", 16);
    else if (bt_state() != BT_ON)
        str_cpy(b, bt_skipped ? "OFF: IT CRASHED" : "STARTING", 16);
    else if (bt_device() == BT_DEV_READY)
        str_cpy(b, "ON: DEVICE", 16);
    else
        str_cpy(b, bt_computer() ? "ON: COMPUTER" : "ON", 16);
}

static void btdev_row_text(char *b)
{
    int d = bt_device(), n;
    if (bt_state() != BT_ON)
        str_cpy(b, "--", 16);
    else if (ui.bt_pend)
        str_cpy(b, ui.bt_pick ? ui.bt_pick_name : "NONE", 16);
    else if (d == BT_DEV_READY)
        str_cpy(b, bt_device_name()[0] ? bt_device_name() : "CONNECTED", 16);
    else if (d == BT_DEV_CONNECTING)
        str_cpy(b, "CONNECTING", 16);
    else if (bt_device_needs_pairing())
        str_cpy(b, "NEEDS PAIRING", 16);
    else if (bt_device_failed())
        str_cpy(b, "FAILED", 16);
    else if (d == BT_DEV_SCANNING) {
        n = bt_found_n();
        if (!n)
            str_cpy(b, "SEARCHING", 16);
        else {
            fmt_int(b, n);
            cat(b, " FOUND: TURN", 16);
        }
    } else
        str_cpy(b, "NONE", 16);
}

static void enc_bt(int32_t d)                    /* KNOB on BLUETOOTH: on / off */
{
    set.bt = d > 0;
    if (!set.bt) {
        ui.bt_pend = 0;
        ui.bt_scan = 0;
    }
    bt_enable(set.bt);
    ui.bt_boot = 1;                              /* (a choice made: the power-on start has nothing left to do) */
}

static void enc_btdev(int32_t d)                 /* KNOB on BT DEVICE: NONE, then the devices found */
{
    int n = bt_found_n(), p;
    if (bt_state() != BT_ON) {
        toast("TURN BLUETOOTH ON");
        return;
    }
    p = clampi((ui.bt_pend ? ui.bt_pick : 0) + d, 0, n);
    ui.bt_pick = (uint8_t)p;
    ui.bt_pend = 1;
    ui.bt_pick_t = fm1_ms;
    if (p)
        bt_found(p - 1, ui.bt_pick_name);
    else
        ui.bt_pick_name[0] = 0;
}

/* USB HOST (src/uhost.c, usb_host.c): the port hosts a class-compliant USB-MIDI controller (a keyboard, pads) instead
 * of being the computer's. The FM-1 does not power the port: both sit on a powered hub or a powered OTG adapter. While
 * it hosts there is no computer (no DAW, no update over USB): USB HOST OFF gives the port back. Every run starts as
 * the computer's device; with USB HOST on, the port turns host UH_BOOT_MS after power-on unless a computer has taken
 * it by then (plugged into a computer, Cardbox stays its device, so an update can always get in). */
#define UH_BOOT_MS 5000u

static void uhost_row_text(char *b)
{
    int st = uhost_state();
    if (!set.uhost)
        str_cpy(b, "OFF", 16);
    else if (st == UHOST_READY)
        str_cpy(b, uhost_name()[0] ? uhost_name() : "CONNECTED", 16);
    else if (st == UHOST_WAITING)
        str_cpy(b, "ON: NO DEVICE", 16);
    else
        str_cpy(b, uhost_computer() ? "WAIT: COMPUTER" : "STARTING", 16);
}

static void enc_uhost(int32_t d)
{
    set.uhost = d > 0;
    uhost_enable(set.uhost);
    ui.uh_boot = 1;
}

static void uhost_follow(void)                   /* every frame: the power-on switch, the news */
{
    if (!ui.uh_boot && fm1_ms >= UH_BOOT_MS) {
        ui.uh_boot = 1;
        if (set.uhost && !uhost_computer())
            uhost_enable(1);
    }
    switch (uhost_news()) {
    case UHOST_NEWS_MIDI: popup("USB DEVICE", uhost_name()[0] ? uhost_name() : "CONNECTED"); break;
    case UHOST_NEWS_NOT_MIDI: toast("USB: NOT A MIDI DEVICE"); break;
    case UHOST_NEWS_LOW_SPEED: toast("USB: DEVICE TOO SLOW"); break;
    case UHOST_NEWS_LOST: toast("USB DEVICE GONE"); break;
    default: break;
    }
}

static void bt_follow(void)                      /* every frame: the power-on start, the scan, a pick, the news */
{
    uint32_t link;
    int want_scan;
    if (!ui.bt_boot && !ui.splash) {             /* power-on, after the opening (the radio's start mutes the sound for
                                                  * a moment) */
        ui.bt_boot = 1;
        if (set.bt && bt_skipped)
            popup("BLUETOOTH LEFT OFF", "IT CRASHED");
        else if (set.bt)
            bt_enable(1);
    }
    if (ui.bt_pend && fm1_ms - ui.bt_pick_t >= BT_PICK_MS) {
        ui.bt_pend = 0;
        if (!ui.bt_pick)
            bt_disconnect();
        else if (bt_connect(ui.bt_pick - 1u) != 0)
            toast("THAT DEVICE IS GONE");
    }
    want_scan = ui.global && ui.gsel == GR_BTDEV && bt_state() == BT_ON && bt_device() != BT_DEV_READY &&
                bt_device() != BT_DEV_CONNECTING;
    if (want_scan != ui.bt_scan) {
        ui.bt_scan = (uint8_t)want_scan;
        bt_scan(want_scan);
    }
    link = bt_device() == BT_DEV_READY ? 2u : bt_computer() ? 1u : 0u;
    if (link != ui.bt_link) {                    /* a link came or went: say so, whatever is on the screen */
        if (link == 2u)
            popup("BT DEVICE", bt_device_name()[0] ? bt_device_name() : "CONNECTED");
        else if (link == 1u)
            toast("BLUETOOTH: COMPUTER IN");
        else
            toast(ui.bt_link == 2u ? "BLUETOOTH: DEVICE GONE" : "BLUETOOTH: COMPUTER GONE");
        ui.bt_link = (uint8_t)link;
    }
}

static void grow_text(char *b, uint32_t r)
{
    switch (r) {
    case 0:
        if (set.clock != CLK_INT)
            str_cpy(b, "EXT ", 16);
        else
            b[0] = 0;
        if (set.clock != CLK_INT && !sq.ext_dt)
            cat(b, "--", 16);
        else
            fmt_int(b + str_len(b), set.bpm);
        cat(b, " BPM", 16);
        break;
    case 1: str_cpy(b, METER_NAME[set.meter % NMETER], 16); break;
    case 2: fmt_int(b, set.swing); cat(b, " %", 16); break;
    case 3: str_cpy(b, QUANT_NAME[set.quant], 16); break;
    case 4: str_cpy(b, set.metro ? "ON" : "OFF", 16); break;
    case 5: str_cpy(b, set.countin ? "1 BAR" : "OFF", 16); break;
    case 6: str_cpy(b, CLOCK_NAME[set.clock % NCLK], 16); break;
    case 7: str_cpy(b, set.notes_out ? "ON" : "OFF", 16); break;
    case 8: fmt_int(b, set.key_vel); break;
    case GR_BT: bt_row_text(b); break;
    case GR_BTDEV: btdev_row_text(b); break;
    case GR_UHOST: uhost_row_text(b); break;
    default: str_cpy(b, set.keyoff ? "LIT ONLY" : "GLOW", 16); break;   /* KEY LIGHT */
    }
}

static uint32_t global_top(void) { return ui.gsel >= 8u ? ui.gsel - 7u : 0u; }   /* eight rows in view */

static uint32_t global_sig(uint32_t part)
{
    uint32_t h = hsh(hsh(hsh(H0, part), ui.gsel), global_top()), r;
    char b[16];
    for (r = 0; r < NGROWS; r++) {
        grow_text(b, r);
        h = hsh(h, str_hash(b));
    }
    return h;
}

static void draw_global_rows(uint32_t r0, uint32_t y0)   /* the case file: four rows, the one you are on in gold */
{
    uint32_t r;
    char b[16];
    cv_begin(240, 92, C_NIGHT);
    for (r = r0; r < r0 + 4u; r++) {
        int32_t y = (int32_t)(r - r0) * 23;
        int sel = r == ui.gsel;
        uint16_t bg = sel ? RGB(30, 26, 16) : C_NIGHT;
        if (sel) {
            cv_rect(0, y, 240, 23, bg);
            cv_rect(0, y, 3, 23, C_YELLOW);
        }
        cv_text(12, y + CAP_IN(S, 23), &AF_S, GROW_NAME[r], sel ? C_YELLOW : C_MUTED);
        grow_text(b, r);
        if (fits_in(&AF_V, b, 150))
            cv_text_r(232, y + CAP_IN(V, 23), &AF_V, b, C_TEXT_HI, bg);
        else
            cv_text_r(232, y + CAP_IN(M, 23), &AF_M, b, C_TEXT_HI, bg);
    }
    cv_blit(0, y0);
}

static void draw_batt_row(void)                  /* the battery check: its level, and whether USB powers the unit */
{
    char b[16];
    int32_t p = batt_pct();
    cv_begin(240, 28, C_NIGHT);
    cv_rect(0, 0, 240, 1, C_BORDER);
    cv_text(12, CAP_IN(S, 28), &AF_S, "BATTERY", C_MUTED);
    draw_battery(76, 9, C_NIGHT);
    if (usb_power())
        draw_bolt(100, 7, C_GOLD);
    cv_text(112, CAP_IN(S, 28), &AF_S, usb_power() ? "USB POWER" : "ON BATTERY", usb_power() ? C_GOLD : C_MUTED);
    if (p < 0)
        str_cpy(b, "--", sizeof b);
    else {
        str_cpy(b, "~", sizeof b);
        fmt_int(b + 1, p);
        cat(b, " %", sizeof b);
    }
    cv_text_r(232, CAP_IN(M, 28), &AF_M, b, batt_bars >= 0 && batt_bars <= 1 && !usb_power() ? C_RED : C_TEXT_HI, C_NIGHT);
    cv_blit(0, 212);
}

/* ---------------------------------------------------------------- songs --- */
/* The song loader (SAVE, to save; HOME+ARP, to load): the built-in demo, the songs in the library (dbx_model.c, 17
 * blocks of flash), and a row to store the song in memory as a new one. SAVE opens it on the song's own row (else
 * NEW SONG). SELECT (or ALGO, KNOB 1) picks a row; EDIT loads it in place of the song in memory, SAVE saves the song
 * in memory there (a new number on the last row) and as the working song power-on loads, REC deletes it; each that
 * replaces or loses something asks first (red tape, the same button again; storing over the song's own row does
 * not). A save closes the loader when SAVE opened it. SEQ sends the song in memory over USB
 * as one SysEx message (OpenMelodies SongMaker imports it). Below the rows, the space: a chip a block, gold where a
 * song is (bright: the selected one's), how many are free and how many the song in memory needs. ARP, HOME or
 * HOME+ARP close it. */
#define SROWS 5u                 /* rows on the screen */
#define SROW_H 28

static uint32_t srow_n(void)                     /* the demo, each song, and NEW when a number and a block are free */
{
    uint32_t k, n = 1;
    for (k = 1; k <= NSONG; k++)
        n += lib[k].parts != 0u;
    return n + (lib_new_number() && lib_free() ? 1u : 0u);
}

static int srow_song(uint32_t r)                 /* the row's song: -1 the demo, 0 NEW, k a library song */
{
    uint32_t k, i = 0;
    if (r == 0u)
        return -1;
    for (k = 1; k <= NSONG; k++)
        if (lib[k].parts && ++i == r)
            return (int)k;
    return 0;
}

static uint32_t srow_of(uint32_t song)           /* the row a song is on (the demo's when it is not there) */
{
    uint32_t r, n = srow_n();
    if (!song)
        return 0;
    for (r = 1; r < n; r++)
        if (srow_song(r) == (int)song)
            return r;
    return 0;
}

static uint32_t srow_top(void)                   /* the first row on the screen: the selection kept in view */
{
    uint32_t n = srow_n();
    if (n <= SROWS || ui.ssel < SROWS / 2u)
        return 0;
    return ui.ssel - SROWS / 2u + SROWS > n ? n - SROWS : ui.ssel - SROWS / 2u;
}

static void song_name(char *b, uint32_t k)       /* "SONG 03" */
{
    str_cpy(b, "SONG ", 16);
    if (k < 10u)
        cat(b, "0", 16);
    fmt_int(b + str_len(b), (int32_t)k);
}

static void song_info(char *b, uint32_t k)       /* "8 BARS  112  4/4" */
{
    const lib_song_t *s = &lib[k];
    fmt_int(b, s->bars);
    cat(b, s->bars == 1u ? " BAR  " : " BARS  ", 32);
    fmt_int(b + str_len(b), s->bpm);
    cat(b, "  ", 32);
    cat(b, METER_NAME[s->meter % NMETER], 32);
}

static uint32_t songs_sig(uint32_t part)
{
    uint32_t h = hsh(hsh(hsh(H0, part + 300u), ui.ssel), srow_top()), k;
    h = hsh(hsh(h, set.song), lib_used);
    for (k = 1; k <= NSONG; k++)
        h = hsh(hsh(h, lib[k].gen), lib[k].parts);
    return hsh(h, ui.sx_pct + (ui.sx_on ? 1000u : 0u));
}

static void draw_song_rows(uint32_t from, uint32_t y0)   /* rows from .. from + 2 of the five on the screen */
{
    uint32_t r, top = srow_top(), n = srow_n(), rows = from ? SROWS - from : 3u;
    char b[32];
    cv_begin(240, (int32_t)rows * SROW_H, C_NIGHT);
    for (r = top + from; r < top + from + rows && r < n; r++) {
        int32_t y = (int32_t)(r - top - from) * SROW_H;
        int k = srow_song(r), sel = r == ui.ssel, here = k > 0 && (uint32_t)k == set.song;
        uint16_t bg = sel ? RGB(30, 26, 16) : C_NIGHT;
        if (sel) {
            cv_rect(0, y, 240, SROW_H, bg);
            cv_rect(0, y, 3, SROW_H, C_YELLOW);
        }
        if (k < 0) {
            suit_at(L_DRUMS, 10, y + 7, 14, C_GOLD, bg);
            str_cpy(b, "DEMO SONG", sizeof b);
        } else if (k == 0) {
            cv_rect(12, y + 13, 10, 2, C_TEAL_LT);
            cv_rect(16, y + 9, 2, 10, C_TEAL_LT);
            str_cpy(b, "NEW SONG", sizeof b);
        } else {
            pill(10, y + 7, 14, 14, here ? C_GOLD : C_CARD_HI, bg);
            song_name(b, (uint32_t)k);
        }
        cv_text(32, y + CAP_IN(V, SROW_H), &AF_V, b, sel ? C_YELLOW : C_TEXT_HI);
        if (k < 0)
            str_cpy(b, "BUILT IN  8 BARS  112", sizeof b);
        else if (k == 0)
            str_cpy(b, "SAVE: SAVE IT HERE", sizeof b);
        else
            song_info(b, (uint32_t)k);
        cv_text_r(232, y + CAP_IN(S, SROW_H), &AF_S, b, here ? C_GOLD : C_MUTED, bg);
    }
    cv_blit(0, y0);
}

static void draw_song_space(void)                /* the blocks: what is used, what is free, what this song needs */
{
    uint32_t i, k = ui.ssel < srow_n() && srow_song(ui.ssel) > 0 ? (uint32_t)srow_song(ui.ssel) : 0u, need;
    char b[40];
    cv_begin(240, 240 - BODY_Y - SROWS * SROW_H, C_NIGHT);
    cv_rect(0, 0, 240, 1, C_BORDER);
    for (i = 0; i < NLIB; i++) {
        uint16_t c = k && lib[k].slots >> i & 1u ? C_GOLD : lib_used >> i & 1u ? C_TEAL_DK : C_FELT_HI;
        cv_rrect(4 + (int32_t)i * 14, 6, 11, 9, 2, c, C_NIGHT);
    }
    if (ui.sx_on) {
        str_cpy(b, "SENDING OVER USB  ", sizeof b);
        fmt_int(b + str_len(b), (int32_t)ui.sx_pct);
        cat(b, " %", sizeof b);
        cv_text(6, 19 + CAP_IN(S, 14), &AF_S, b, C_GOLD);
    } else {
        fmt_int(b, (int32_t)lib_free());
        cat(b, " OF 17 BLOCKS FREE", sizeof b);
        cv_text(6, 19 + CAP_IN(S, 14), &AF_S, b, lib_free() ? C_TEXT : C_RED);
        need = ui.s_need;
        str_cpy(b, "THIS SONG ", sizeof b);
        fmt_int(b + str_len(b), (int32_t)need);
        cv_text_r(234, 19 + CAP_IN(S, 14), &AF_S, b, C_MUTED, C_NIGHT);
    }
    {                                            /* the buttons: four, each its name and what it does */
        static const char *const K[4] = {"EDIT", "SAVE", "REC", "SEQ"};
        static const char *const A[4] = {"LOAD", "SAVE HERE", "DELETE", "SEND OVER USB"};
        for (i = 0; i < 4u; i++) {               /* two a line */
            int32_t x = 6 + (int32_t)(i & 1u) * 118, y = 38 + (int32_t)(i >> 1) * 16;
            x = cv_text(x, y + CAP_IN(S, 14), &AF_S, K[i], C_TEAL);
            cv_text(x + 4, y + CAP_IN(S, 14), &AF_S, A[i], C_MUTED);
        }
    }
    cv_blit(0, BODY_Y + SROWS * SROW_H);
}

static void d_songs_a(void) { draw_song_rows(0, BODY_Y); }
static void d_songs_b(void) { draw_song_rows(3, BODY_Y + 3u * SROW_H); }   /* (rows 4 and 5) */

/* ------------------------------------------------------------ THE TABLE --- */
/* The launch view (HOME+FX): five lanes across (their suits on top), sixteen slots down shown a page of
 * eight at a time (the cursor's: SELECT past slot 8 turns the page), each a card on the felt. Empty: a faint outline with its number. A clip: face down (the deck's red back, its length in bars). Playing:
 * face up in the lane's colour, a ribbon along its bottom for how far it is. Queued: its edge flashes gold on the
 * half beat until it fires (a stop queued flashes the playing card red). The cursor's card has a gold edge. Under
 * it, a line: what the cursor holds, or the recording, and the launch quantize. */
#define TB_COL 40                /* six columns, the AUTO lane's the last */
#define TB_ROW 22
#define TB_HEAD 16

static uint32_t tb_blink(void) { return (sq.playing ? sq.pos / (TPBEAT / 2u) : fm1_ms / 250u) & 1u; }
static int tb_playing(uint32_t l, uint32_t s) { return sq.tb_mode[l] == TBM_CLIP && sq.tb_slot[l] == s + 1u; }

static uint32_t tb_progress(uint32_t l)          /* the playing clip's place, 0..34 (the ribbon's pixels) */
{
    uint32_t c = sq.tb_clip[l], len;
    if (!c || c > NCLIPS)
        return 0;
    len = (ui.sr_on == 1u && l == ui.sr_lane ? MAXCLIPBARS : (uint32_t)clips[c - 1u].bars) * TPB;
    return len ? sq.tb_lt[l] % len * (uint32_t)(TB_COL - 14) / len : 0u;
}

static uint32_t tb_page0(void) { return ui.tsel / NSLOT_PG * NSLOT_PG; }   /* the page's first slot */

static uint32_t table_sig(uint32_t part)         /* 0: the suits and the page's rows 1..4, 1: its rows 5..8 */
{
    uint32_t h = hsh(hsh(hsh(H0, part + 300u), set.lane), ui.tsel), l, s, blink = 0, s0 = tb_page0() + part * 4u;
    for (l = 0; l < NLANES; l++) {
        h = hsh(hsh(h, sq.tb_mode[l]), sq.tb_q[l]);
        for (s = s0; s < s0 + 4u; s++) {
            uint32_t c = TBL(l, s);
            h = hsh(h, c ? c + 256u * clips[(c - 1u) % NCLIPS].bars : 0u);
            if (tb_playing(l, s))
                h = hsh(h, 1000u + tb_progress(l));
            if (sq.tb_q[l] == s + 1u || (sq.tb_q[l] == TB_STOP && tb_playing(l, s)))
                blink = 1;
        }
    }
    return blink ? hsh(h, tb_blink() + 7u) : h;
}

static void draw_slot(uint32_t l, uint32_t s, int32_t x, int32_t y)
{
    const int32_t w = TB_COL - 6, h = TB_ROW - 2;
    uint32_t c = TBL(l, s);
    int cur = l == set.lane && s == ui.tsel, play = tb_playing(l, s), fl = tb_blink();
    char b[4];
    uint16_t edge;
    if (!c) {
        cv_rrect(x, y, w, h, 4, cur ? C_YELLOW : C_FELT_HI, C_FELT);
        cv_rrect(x + 1, y + 1, w - 2, h - 2, 3, C_FELT, cur ? C_YELLOW : C_FELT_HI);
        fmt_int(b, (int32_t)s + 1);              /* 1 .. 16: the number says which page this is */
        cv_text_in(x, y + CAP_IN(S, h), w, &AF_S, b, cur ? C_YELLOW : C_GRID_BAR, C_FELT);
        return;
    }
    fmt_int(b, clips[(c - 1u) % NCLIPS].bars);
    if (play) {                                  /* face up */
        edge = (sq.tb_q[l] == TB_STOP && fl) || (ui.sr_on == 1u && l == ui.sr_lane && s == ui.sr_slot) ? C_RED
               : cur                                                                               ? C_YELLOW
                                                                                                   : LANE_COL[l];
        cv_rrect(x, y, w, h, 4, edge, C_FELT);
        cv_rrect(x + 2, y + 2, w - 4, h - 4, 3, C_PAPER, edge);
        suit_at(l, x + 5, y + 5, 10, l == 1u ? C_INK : LANE_COL[l], C_PAPER);
        cv_text_r(x + w - 6, y + CAP_IN(S, h), &AF_S, b, C_INK, C_PAPER);
        cv_rect(x + 4, y + h - 5, (int32_t)tb_progress(l), 2, C_INK);
        return;
    }
    edge = sq.tb_q[l] == s + 1u ? (fl ? C_YELLOW : C_BACK_EDGE) : cur ? C_YELLOW : C_BACK_EDGE;
    cv_rrect(x, y, w, h, 4, edge, C_FELT);       /* face down */
    cv_rrect(x + 2, y + 2, w - 4, h - 4, 3, C_DEEP, edge);
    back_diamond(x + 11, y + h / 2, C_BACK_EDGE);
    cv_text_r(x + w - 7, y + CAP_IN(S, h), &AF_S, b, C_TEXT, C_DEEP);
}

static void draw_table_rows(uint32_t s0, int head)
{
    uint32_t l, s;
    int32_t top = head ? TB_HEAD : 0;
    cv_begin(240, (uint32_t)top + 4u * TB_ROW, C_FELT);
    if (head)
        for (l = 0; l < NLANES; l++) {           /* the suits: bright where THE TABLE has the lane */
            int32_t x = (int32_t)l * TB_COL;
            suit_at(l, x + TB_COL / 2 - 5, 2, 10, sq.tb_mode[l] ? LANE_COL[l] : ux_mix(C_FELT, LANE_COL[l], 45), C_FELT);
            if (l == set.lane)
                cv_rect(x + 8, 13, TB_COL - 16, 2, C_YELLOW);
        }
    for (s = s0; s < s0 + 4u; s++)
        for (l = 0; l < NLANES; l++)
            draw_slot(l, s, (int32_t)l * TB_COL + 3, top + (int32_t)(s - s0) * TB_ROW + 1);
    cv_blit(0, head ? BODY_Y : BODY_Y + TB_HEAD + 4u * TB_ROW);
}

static void d_table_a(void) { draw_table_rows(tb_page0(), 1); }
static void d_table_b(void) { draw_table_rows(tb_page0() + 4u, 0); }

static void table_info(char *b, uint32_t n, uint16_t *col)   /* the line under the table */
{
    uint32_t c = TBL(set.lane, ui.tsel);
    *col = C_MUTED;
    if (ui.sr_on == 1u) {
        str_cpy(b, ui.sr_fired ? "RECORDING SLOT " : "WAITING TO RECORD SLOT ", n);
        fmt_int(b + str_len(b), (int32_t)ui.sr_slot + 1);
        *col = C_RED;
        return;
    }
    if (sq.rec && sq.playing) {
        str_cpy(b, set.tq < TQ_BAR ? "REC: LAUNCHES ON BARS" : "REC: LAUNCHES INTO THE SONG", n);
        *col = C_RED;
        return;
    }
    str_cpy(b, "SLOT ", n);
    fmt_int(b + str_len(b), (int32_t)ui.tsel + 1);
    if (!c) {
        cat(b, sq.rec ? "  EMPTY: KEY RECORDS" : "  EMPTY", n);
        return;
    }
    cat(b, "  CLIP ", n);
    fmt_int(b + str_len(b), (int32_t)c);
    cat(b, "  ", n);
    bars_text(b + str_len(b), clips[c - 1u].bars);
    *col = C_TEXT;
}

static uint32_t tinfo_sig(void)
{
    char b[40];
    uint16_t col;
    table_info(b, sizeof b, &col);
    return hsh(hsh(str_hash(b), col), set.tq);
}

static void d_table_info(void)
{
    char b[40];
    uint16_t col;
    table_info(b, sizeof b, &col);
    cv_begin(240, 20, C_NIGHT);
    cv_text_fit(6, CAP_IN(S, 20), &AF_S, b, col, C_NIGHT, 170);
    cv_text_r(234, CAP_IN(S, 20), &AF_S, TQ_NAME[set.tq % NTQ], C_TEAL, C_NIGHT);
    cv_blit(0, BODY_Y + TB_HEAD + 8u * TB_ROW);  /* (rows 220 .. 239) */
}

/* ----------------------------------------------------------------- help --- */
/* hold HOME: what each control does in this view */
typedef struct {
    const char *k, *a;
} help_t;
static const help_t HELP_ARR[] = {
    {"SELECT / ALGO", "BAR / LANE"}, {"PRESETS", "ZOOM"}, {"KNOB 1/2", "LENGTH / MOVE"},
    {"KNOB 3/4", "LOOP START/END"}, {"HOME+SEQ/PLAY", "COPY / PASTE"}, {"HOME+REC", "MAKE UNIQUE"},
    {"HOME+OCT- / +", "SPLIT / GLUE"}, {"HOME+SAVE x2", "DELETE CLIP"}, {"HOME+EDIT x2", "NEW SONG"},
    {"SAVE / HOME+ARP", "SAVE / LOAD"},
};
static const help_t HELP_CLIP[] = {
    {"KEYS", "WRITE AT CURSOR"}, {"SAME KEY", "REMOVE IT"}, {"SELECT", "MOVE CURSOR"}, {"ALGO", "GRID"},
    {"PRESETS", "CARDS / ZOOM"}, {"KNOB 1/2", "NOTE / VELO"}, {"KNOB 3/4", "STEP / CLIP LEN"}, {"HOME+ALGO", "ONE NOTE / ALL"},
    {"HOME+SAVE x2", "DELETE CLIP"}, {"HOME+SCL x2", "CLEAR BAR"},
};
static const help_t HELP_AUTO[] = {             /* the Clip view on the AUTO lane */
    {"KNOB 1", "WHAT TO AUTOMATE"}, {"KNOB 2", "LOCK VALUE HERE"}, {"KEY", "LOCK IN / OUT"}, {"SELECT", "MOVE CURSOR"},
    {"ALGO", "GRID"}, {"KNOB 4", "CLIP LENGTH"}, {"REC+PLAY", "HOME+KNOB WRITES"}, {"", "MIXER LEVELS TOO"},
    {"HOME+SAVE x2", "DELETE CLIP"}, {"SEQ", "BACK"},
};
static const help_t HELP_SOUND[] = {
    {"SELECT", "PAGE"}, {"ALGO", "DRUM"}, {"PRESETS", "SOUND / KIT"}, {"KNOBS", "EDIT VALUES"},
    {"ENV / LFO", "ENVS / LFOS"}, {"ENGINE PAGE", "ANALOG / FM"}, {"PADS", "PICK DRUM"}, {"EDIT", "BACK"},
};
static const help_t HELP_MIX[] = {
    {"SELECT", "PICK STRIP"}, {"KNOB 1", "LEVEL"}, {"KNOB 2", "PAN"}, {"KNOB 3", "MUTE ON/OFF"},
    {"KNOB 4", "SOLO ON/OFF"}, {"HOME+LFO", "METRONOME"}, {"REC x2", "UNDO LAST TAKE"}, {"HOME+EDIT x2", "RESET MIXER"},
    {"GLO", "BACK"},
};
static const help_t HELP_FX[] = {
    {"SELECT", "DELAY/LANE/REVERB"}, {"ALGO", "LANE"}, {"KNOBS", "EDIT VALUES"}, {"DELAY", "TIME FEEDBACK"},
    {"", "TONE WIDTH"}, {"LANE FX", "SEND DRIVE"}, {"", "CRUSH LO-FI"}, {"REVERB", "SEND SIZE"},
    {"", "DAMP WIDTH"}, {"HOME+EDIT x2", "RESET ALL FX"}, {"FX", "BACK"},
};
static const help_t HELP_ARP[] = {
    {"KNOB 1", "ARP ON / OFF"}, {"KNOB 2", "MODE"}, {"KNOB 3", "RATE"}, {"KNOB 4", "OCTAVES"},
    {"SELECT", "PAGE: GATE LATCH"}, {"ALGO", "SYNTH LANE"}, {"KEYS / MIDI", "HOLD A CHORD"}, {"ARP", "BACK"},
};
static const help_t HELP_SCL[] = {
    {"KNOB 1", "ROOT NOTE"}, {"KNOB 2", "SCALE"}, {"KNOB 3", "SNAP / FOLD"}, {"SNAP", "NOTE BELOW"},
    {"FOLD", "ALL KEYS IN KEY"}, {"ALGO", "LANE (TO HEAR IT)"}, {"SELECT", "PAGE: CHORD"},
    {"CHORD PAGE", "A KEY, A CHORD"}, {"KEYS+PRESETS", "LEARN"}, {"SCL", "BACK"},
};
static const help_t HELP_TBL[] = {
    {"WHITE KEYS 1-5", "LANES IN ROW"}, {"HOME+KEY 1-8", "THE ROW"}, {"OCT- / OCT+", "STOP / ALL BACK"},
    {"SELECT/ALGO", "ROW / LANE"}, {"KNOB 1 / 2", "CLIP / QUANTIZE"}, {"KNOB 3 / 4", "LEVEL / REVERB"},
    {"SEQ", "EDIT / NEW CLIP"}, {"REC + KEY", "TAKE / INTO SONG"}, {"HOME+REC", "CAPTURE BAR"},
    {"HOME+SAVE x2", "EMPTY SLOT"},
};
#define HELP_N(a) (sizeof a / sizeof a[0])

static const help_t *help_rows(uint32_t *n)
{
    switch (ui.view) {
    case V_CLIP:
        if (set.lane == L_AUTO) {
            *n = HELP_N(HELP_AUTO);
            return HELP_AUTO;
        }
        *n = HELP_N(HELP_CLIP);
        return HELP_CLIP;
    case V_SOUND: *n = HELP_N(HELP_SOUND); return HELP_SOUND;
    case V_MIX: *n = HELP_N(HELP_MIX); return HELP_MIX;
    case V_FX: *n = HELP_N(HELP_FX); return HELP_FX;
    case V_SCL: *n = HELP_N(HELP_SCL); return HELP_SCL;
    case V_ARP: *n = HELP_N(HELP_ARP); return HELP_ARP;
    case V_TBL: *n = HELP_N(HELP_TBL); return HELP_TBL;
    default: *n = HELP_N(HELP_ARR); return HELP_ARR;
    }
}

static void draw_help_part(uint32_t part, uint32_t y0)   /* the rows in a card, five per part */
{
    uint32_t n, r;
    const help_t *h = help_rows(&n);
    cv_begin(240, 106, C_NIGHT);
    pill(2, 0, 236, 104, C_CARD, C_NIGHT);
    for (r = part * 5u; r < n && r < part * 5u + 5u; r++) {
        int32_t y = (int32_t)(r - part * 5u) * 20 + 3;
        cv_text(10, y + CAP_IN(M, 20), &AF_M, h[r].k, C_TEAL);
        cv_text_r(230, y + CAP_IN(M, 20), &AF_M, h[r].a, C_TEXT, C_CARD);
    }
    cv_blit(0, y0);
}

/* --------------------------------------------------------- dialog box --- */
#define SPARK_MS 800u
static uint32_t spark_phase(void)
{
    return ui.spark_t0 && fm1_ms - ui.spark_t0 < SPARK_MS ? (fm1_ms - ui.spark_t0) / 100u + 1u : 0u;
}
static uint32_t pop_sig(void) { return hsh(hsh(str_hash(ui.pop_t), str_hash(ui.pop_v)), ui.pop_good); }

static int pop_tape(void)                        /* a question that wants a second press ("SAVE AGAIN") */
{
    const char *p = ui.pop_v, *q = "AGAIN";
    for (; *p; p++) {
        uint32_t k = 0;
        while (q[k] && p[k] == q[k])
            k++;
        if (!q[k])
            return 1;
    }
    return 0;
}

static uint8_t pop_kind(void) { return ui.pop_v[0] ? (pop_tape() ? 1u : 0u) : 2u; }

static void two_lines(const char *s, int32_t y0, int32_t w, uint16_t fg, uint16_t bg)   /* M, split near the middle */
{
    char a[40], b[40];
    uint32_t n = str_len(s), i, cut = 0, best = 99;
    for (i = 1; i < n; i++)
        if (s[i] == ' ' && (i > n / 2u ? i - n / 2u : n / 2u - i) < best) {
            best = i > n / 2u ? i - n / 2u : n / 2u - i;
            cut = i;
        }
    if (!cut) {
        cv_text_fit((240 - w) / 2, y0 + 12, &AF_M, s, fg, bg, w);
        return;
    }
    str_cpy(a, s, cut + 1u);
    str_cpy(b, s + cut + 1u, sizeof b);
    cv_text_fit((240 - w) / 2, y0, &AF_M, a, fg, bg, w);
    cv_text_fit((240 - w) / 2, y0 + 22, &AF_M, b, fg, bg, w);
}

/* A message, by what it is: a value shown for a moment is a card dealt onto the table (its value large, its name
 * under it, the lane's suit in the corners); a question wanting a second press runs across the screen as red tape;
 * a notice is a rubber stamp, red for good news (SAVED), bone otherwise. Drawn over the view, which is drawn whole
 * again when it goes */
static void draw_pop(void)
{
    if (ui.pop_v[0] && !pop_tape()) {
        const int32_t W = 112, H = 150;
        char t[40];
        cv_begin((uint32_t)W, (uint32_t)H, C_NIGHT);
        cv_rrect(0, 0, W, H, 8, ux_mix(C_PAPER, C_INK, 30), C_NIGHT);
        cv_rrect(1, 1, W - 2, H - 2, 7, C_PAPER, ux_mix(C_PAPER, C_INK, 30));
        suit_at(set.lane, 7, 7, 14, SUIT_INK[set.lane], C_PAPER);
        suit_at(set.lane, W - 21, H - 21, 14, SUIT_INK[set.lane], C_PAPER);
        if (fits_in(&AF_H, ui.pop_v, W - 12))
            cv_text_in(0, 38, W, &AF_H, ui.pop_v, C_INK, C_PAPER);
        else if (fits_in(&AF_T, ui.pop_v, W - 12))
            cv_text_in(0, 52, W, &AF_T, ui.pop_v, C_INK, C_PAPER);
        else {
            text_fit(t, sizeof t, ui.pop_v, &AF_M, W - 12);
            cv_text_in(0, 58, W, &AF_M, t, C_INK, C_PAPER);
        }
        text_fit(t, sizeof t, ui.pop_t, &AF_S, W - 16);
        cv_text_in(0, 104, W, &AF_S, t, ux_mix(C_PAPER, C_INK, 65), C_PAPER);
        cv_blit(64, 46);
    } else if (ui.pop_v[0]) {
        cv_begin(240, 60, C_RED);
        cv_rect(0, 0, 240, 3, C_INK);
        cv_rect(0, 57, 240, 3, C_INK);
        if (fits_in(&AF_T, ui.pop_t, 228))
            cv_text_in(0, 7, 240, &AF_T, ui.pop_t, C_INK, C_RED);
        else
            cv_text_in(0, 10, 240, &AF_M, ui.pop_t, C_INK, C_RED);
        cv_text_in(0, 38, 240, &AF_S, ui.pop_v, C_INK, C_RED);
        cv_blit(0, 90);
    } else {
        uint16_t ink = ui.pop_good ? C_RED : C_TEXT;
        cv_begin(216, 76, C_NIGHT);
        cv_rrect(0, 0, 216, 76, 6, ink, C_NIGHT);
        cv_rrect(3, 3, 210, 70, 4, C_NIGHT, ink);
        cv_rrect(5, 5, 206, 66, 3, ink, C_NIGHT);
        cv_rrect(6, 6, 204, 64, 3, C_NIGHT, ink);
        if (fits_in(&AF_H, ui.pop_t, 196))
            cv_text_in(0, 10, 216, &AF_H, ui.pop_t, ink, C_NIGHT);
        else if (fits_in(&AF_T, ui.pop_t, 196))
            cv_text_in(0, 22, 216, &AF_T, ui.pop_t, ink, C_NIGHT);
        else {
            char a[40];
            text_fit(a, sizeof a, ui.pop_t, &AF_M, 400);
            two_lines(a, 14, 196, ink, C_NIGHT);
        }
        cv_blit(12, 82);
    }
}

/* --------------------------------------------------------------- splash --- */
/* The opening, a heist in six shots (Design canvas "Cardbox Heist UI", Opening): a card dealt face down; turned over,
 * the jack of spades, a spy; a hard cut to him aiming the pistol at you; the muzzle flash; the red burst in three
 * steps; then CARDBOX on red with the shot through its corner, and the five suits. 3.4 s, any key skips it. The
 * pictures are drawn at build time (tools/gen_heist_art.py, 16-colour runs); each shot is drawn once, in two strips
 * of 120 rows (~75 ms for the screen), the deal and the flip in steps of 60 ms. */
#define SPLASH_MS 3400u
static int32_t spl_y0;           /* the strip being drawn: rows spl_y0 .. +119 */

static void srect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c)   /* a rect, clipped to the strip */
{
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (x + w > 240)
        w = 240 - x;
    y -= spl_y0;
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (y + h > 120)
        h = 120 - y;
    if (w > 0 && h > 0)
        cv_rect(x, y, w, h, c);
}

static void img_strip(const himg_t *im, int32_t x, int32_t y)   /* a picture at (x, y): the strip's rows of it */
{
    uint32_t i, p = 0, w = im->w;
    int32_t top = spl_y0 - y, bot = top + 120;
    for (i = 0; i < im->n; i++) {
        uint32_t b = im->rle[i], run = (b & 15u) + 1u;
        uint16_t c = im->pal[b >> 4];
        while (run) {
            uint32_t row = p / w, col = p % w, k = w - col < run ? w - col : run;
            if ((int32_t)row >= bot)
                return;
            if ((int32_t)row >= top)
                srect(x + (int32_t)col, y + (int32_t)row, (int32_t)k, 1, c);
            p += k;
            run -= k;
        }
    }
}

static void sback(int32_t x, int32_t y, int32_t w, int32_t h)   /* the card's back, in the strip */
{
    int32_t yy, xx;
    if (w < 4)
        return;
    cv_rrect(x, y - spl_y0, w, h, 8, C_BACK_EDGE, C_NIGHT);
    cv_rrect(x + 3, y + 3 - spl_y0, w - 6, h - 6, 6, C_DEEP, C_BACK_EDGE);
    for (yy = y + 12; yy < y + h - 10; yy += 10)
        for (xx = x + 10 + ((yy - y) / 10 & 1) * 5; xx < x + w - 10; xx += 10)
            srect(xx, yy, 2, 2, C_BACK_EDGE);
    if (w >= 60) {
        cv_rrect(x + w / 2 - 18, y + h / 2 - 18 - spl_y0, 36, 36, 18, C_PAPER, C_DEEP);
        cv_text_in(x + w / 2 - 18, y + h / 2 - 18 - spl_y0 + CAP_IN(T, 36), 36, &AF_T, "CB", C_DEEP, C_PAPER);
    }
}

static uint32_t splash_shot(uint32_t t)          /* a number for each distinct picture of the opening */
{
    if (t < 480u)
        return t / 60u;                          /* 0 .. 7 the deal */
    if (t < 1080u)
        return 8u + (t - 480u) / 60u;            /* 8 .. 17 the turn */
    if (t < 1600u)
        return 20u;                              /* the close-up */
    if (t < 1760u)
        return 21u;                              /* bang */
    if (t < 2300u)
        return 22u + ((t - 1760u) / 150u > 2u ? 2u : (t - 1760u) / 150u);   /* the burst */
    return t < 2700u ? 30u : 31u;                /* the title, then the subtitle */
}

/* The opening's sounds: the drum voices (the kit in memory) on the shots, through the ISR (sq.sfx_req): a soft
 * hat as the card is dealt, a rim as it turns, a low tom on the close-up, kick, snare and clap together for the
 * shot, the hats and the high tom as it bursts, kick and open hat under the title, a rim for the subtitle. Each
 * shot sounds once, when it is first drawn (a skipped opening stops at once: the ISR plays what it was given). */
static void splash_sfx(uint32_t shot)
{
    static const struct { uint8_t shot, mask, vel; } SFX[] = {
        {0, 1u << 3, 55},  {4, 1u << 3, 40},  {8, 1u << 7, 80},  {13, 1u << 2, 50},
        {20, 1u << 5, 95}, {21, 7u, 127},      {22, 1u << 4, 100}, {23, 1u << 6, 90},
        {24, 1u << 5, 80}, {30, 1u << 0 | 1u << 4, 110}, {31, 1u << 7, 70},
    };
    uint32_t i;
    for (i = 0; i < sizeof SFX / sizeof SFX[0]; i++)
        if (SFX[i].shot == shot && ui.sfx_shot <= shot) {
            sq.sfx_vel = SFX[i].vel;
            RING_PUBLISH();
            sq.sfx_req = SFX[i].mask;
            ui.sfx_shot = (uint8_t)(shot + 1u);
        }
}

static void splash_strip(int32_t y0, uint32_t t)
{
    uint32_t s = splash_shot(t);
    spl_y0 = y0;
    cv_begin(240, 120, s >= 30u ? C_RED : C_NIGHT);
    if (s < 8u) {                                /* dealt from the right, slowing down */
        int32_t u = (int32_t)(t * 100u / 480u), e = 100 - (100 - u) * (100 - u) / 100;
        sback(240 - (240 - 55) * e / 100, 29, 130, 182);
    } else if (s < 12u) {                        /* turning: the back narrows */
        int32_t w = 130 * (int32_t)(12u - s) / 4;
        sback(120 - w / 2, 29, w, 182);
    } else if (s < 20u)
        img_strip(&IMG_SPYCARD, 55, 29);
    else if (s == 20u)
        img_strip(&IMG_SPYZOOM, 0, 0);
    else if (s == 21u)
        img_strip(&IMG_FLASH, 0, 0);
    else if (s < 30u)
        img_strip(IMG_BURST[s - 22u], 0, 0);
    else {                                       /* the title: the word, a bullet hole, the suits */
        uint32_t l;
        int32_t w = text_w(&AF_W, APP_NAME), x = 120 - w / 2;
        cv_text_in(0, 46 - y0, 240, &AF_W, APP_NAME, C_TEXT_HI, C_RED);
        cv_line_t(x + w + 4, 40 - y0, x + w - 6, 52 - y0, C_INK, 1);
        cv_line_t(x + w + 4, 40 - y0, x + w + 16, 46 - y0, C_INK, 1);
        cv_line_t(x + w + 4, 40 - y0, x + w + 10, 30 - y0, C_INK, 1);
        cv_rrect(x + w - 2, 34 - y0, 13, 13, 6, C_DEEP, C_RED);
        cv_rrect(x + w + 1, 37 - y0, 7, 7, 3, C_INK, C_DEEP);
        if (s == 31u) {
            cv_text_in(0, 148 - y0, 240, &AF_M, "CLIP GROOVEBOX", C_INK, C_RED);
            for (l = 0; l < NSLN; l++)
                suit_at(l, 120 - 59 + (int32_t)l * 24, 176 - y0, 14, C_INK, C_RED);
            cv_text_in(0, 202 - y0, 240, &AF_S, APP_VERSION, C_DEEP, C_RED);
        }
    }
    cv_blit(0, (uint32_t)y0);
}

/* The BUSTED card (BUST_MS before the opening, when the battery ran short last time and the song was saved for it:
 * set.BUSTED, short_stack): a card dealt face up on the felt, BUSTED in red over three spilled chips, and the good
 * news under them. Any press skips it, with the opening. A low tom sounds as it is dealt. */
#define BUST_MS 2600u
static void bust_strip(int32_t y0)
{
    static const int8_t SPILL[3][2] = {{-34, 0}, {-8, 7}, {20, -3}};   /* the chips, fallen: x, y from the middle */
    uint32_t i;
    cv_begin(240, 120, C_FELT);
    card(24, 22 - y0, 192, 196, C_PAPER, C_RED, C_FELT, 3);
    cv_text_in(24, 44 - y0, 192, &AF_W, "BUSTED", C_RED, C_PAPER);
    for (i = 0; i < 3u; i++) {                   /* a chip seen from above: a red disc, a bone ring, a red middle */
        int32_t cx = 120 + SPILL[i][0], cy = 128 + SPILL[i][1] - y0;
        cv_rrect(cx - 11, cy - 11, 22, 22, 11, C_RED, C_PAPER);
        cv_rrect(cx - 7, cy - 7, 14, 14, 7, C_PAPER, C_RED);
        cv_rrect(cx - 5, cy - 5, 10, 10, 5, C_RED, C_PAPER);
    }
    cv_text_in(24, 160 - y0, 192, &AF_M, "YOUR SONG WAS SAVED", C_INK, C_PAPER);
    cv_text_in(24, 186 - y0, 192, &AF_S, "CHARGE UP TO BUY BACK IN", C_MUTED, C_PAPER);
    cv_blit(0, (uint32_t)y0);
}
static void draw_bust(void)
{
    bust_strip(0);
    bust_strip(120);
}

static void draw_splash(void)
{
    uint32_t t = fm1_ms - ui.splash_t0 < SPLASH_MS ? fm1_ms - ui.splash_t0 : SPLASH_MS;
    splash_strip(0, t);
    splash_strip(120, t);
}

/* ------------------------------------------------------------- drawing --- */
static void area(uint32_t id, uint32_t sig, int full, void (*draw)(void))
{
    if (!full && ui.sig[id] == sig)
        return;
    ui.sig[id] = sig;
    draw();
}

static void d_ruler(void) { draw_ruler(); }
static void d_lanes_a(void) { draw_lanes(0, 3, BODY_Y + 20u); }
static void d_lanes_b(void) { draw_lanes(3, NLANES, BODY_Y + 20u + 3u * LANE_H); }
static void d_clip_info(void) { draw_clip_info(); }
static void d_cruler(void) { draw_cruler(); }
static void d_grid_a(void)
{
    if (set.lane == L_AUTO)
        draw_auto_rows(0, BODY_Y + 34u);
    else if (set.lane == L_DRUMS)
        draw_drum_rows(0, BODY_Y + 34u);
    else
        draw_roll_rows(0, BODY_Y + 34u);
}
static void d_grid_b(void)
{
    if (set.lane == L_AUTO)
        draw_auto_rows(1, BODY_Y + 34u + 2u * DRUM_H);
    else if (set.lane == L_DRUMS)
        draw_drum_rows(1, BODY_Y + 34u + 2u * DRUM_H);
    else
        draw_roll_rows(4, BODY_Y + 34u + 4u * ROLL_H);
}
static void d_global_a(void) { draw_global_rows(global_top(), BODY_Y); }
static void d_global_b(void) { draw_global_rows(global_top() + 4u, BODY_Y + 92u); }
static void d_help_a(void) { draw_help_part(0, BODY_Y + 2u); }
static void d_help_b(void) { draw_help_part(1, BODY_Y + 108u); }

static void draw_body(int full)
{
    if (pfx_panel()) {                           /* HOME + a knob: the performance FX's chips */
        pfx_draw_body(full);
        return;
    }
    if (ui.help) {
        uint32_t h = hsh(H0, ui.view);
        area(A_B0, h, full, d_help_a);
        area(A_B1, h + 1u, full, d_help_b);
        return;
    }
    if (ui.global) {
        area(A_B0, global_sig(0), full, d_global_a);
        area(A_B1, global_sig(1), full, d_global_b);
        area(A_B2, batt_sig(), full, draw_batt_row);
        return;
    }
    if (ui.songs) {
        area(A_B0, songs_sig(0), full, d_songs_a);
        area(A_B1, songs_sig(1), full, d_songs_b);
        area(A_B2, songs_sig(2) ^ ui.s_need, full, draw_song_space);
        return;
    }
    switch (ui.view) {
    case V_ARR:
        area(A_B0, ruler_sig(), full, d_ruler);
        area(A_B1, lanes_sig(0, 3), full, d_lanes_a);
        area(A_B2, lanes_sig(3, NLANES), full, d_lanes_b);
        break;
    case V_CLIP:
        area(A_B0, clip_sig(0), full, d_clip_info);
        if (cards_on()) {
            area(A_B1, hsh(clip_sig(1), card_mid()), full, draw_cards);
            area(A_B2, map_sig(), full, draw_minimap);
            break;
        }
        area(A_B1, cruler_sig(), full, d_cruler);
        area(A_B2, clip_sig(1), full, d_grid_a);
        area(A_B3, clip_sig(2), full, d_grid_b);
        break;
    case V_SOUND:
    case V_FX:
    case V_SCL:
    case V_ARP:
        area(A_B0, sound_sig(0), full, draw_hand);
        area(A_B1, sound_sig(1) ^ (ui.view == V_SCL ? hsh(set.root + 1u, set.scale) : 0u), full, draw_case);
        area(A_B2, hsh(sound_sig(2), kfocus()), full, draw_rail);
        break;
    case V_TBL:
        area(A_B0, table_sig(0), full, d_table_a);
        area(A_B1, table_sig(1), full, d_table_b);
        area(A_B2, tinfo_sig(), full, d_table_info);
        break;
    default:
        area(A_B0, mix_sig(0), full, draw_mix_lanes);
        area(A_B1, mix_sig(1), full, draw_mix_drums);
        break;
    }
}

static void draw_frame(int full)
{
    int pop = fm1_ms < ui.pop_until;
    ui.avis16 = glide(ui.avis16, ARR_VIS16[set.zoom % NZA]);   /* the zoom glides */
    if (ui.avis16 == ARR_VIS16[set.zoom % NZA])
        ui.azx = -1;
    ui.csp16 = glide(ui.csp16, (uint16_t)(span_goal() * 16u));
    if (ui.csp16 == span_goal() * 16u)
        ui.czx = -1;
    arr_follow();                                /* the views follow their cursors */
    if (ui.view == V_CLIP)
        clip_follow();
    if (ui.pop_shown && !pop) {                  /* the dialog box went: the body under it again */
        ui.pop_shown = 0;
        full = 1;
    }
    if (pop && ui.pop_shown && pop_kind() != ui.pop_kind)   /* another kind of message, elsewhere: the view first */
        full = 1;
    if (full)
        lcd_fill(0, HEAD_H, 240, 240 - HEAD_H, C_NIGHT);
    area(A_HEAD, head_sig(), full, draw_head);
    if (pop && ui.pop_shown && !full) {          /* the box is up: only it follows (the body waits) */
        area(A_POP, pop_sig(), 0, draw_pop);
        return;
    }
    draw_body(full);
    if (pop) {
        area(A_POP, pop_sig(), 1, draw_pop);
        ui.pop_shown = 1;
        ui.pop_kind = pop_kind();
    }
}

/* ------------------------------------------------------------- takes --- */
/* Undo of the last take (REC tapped twice): when a pass of recording starts, the arrangement is copied; each clip
 * the take changes is copied before its first change (or noted as free when the take made it). Undo puts them back
 * exactly, as long as nothing else was edited since (model_gen as the take left it) and the take touched at most
 * UNDO_CLIPS clips. */
#define UNDO_CLIPS 8u
static clip_t undo_clip[UNDO_CLIPS] __attribute__((section(".pool")));
static struct {
    arr_t arr;
    uint8_t idx[UNDO_CLIPS], fresh[UNDO_CLIPS], n, ok, over;
    uint32_t gen;                /* model_gen after the take's last change */
} undo;

static void undo_begin(void)
{
    memcpy(&undo.arr, &arr, sizeof arr);
    undo.n = 0;
    undo.over = 0;
    undo.ok = 1;
    undo.gen = model_gen;
}
static void undo_touch(uint32_t c, int fresh)    /* clip c is about to change (fresh: the take just made it) */
{
    uint32_t i;
    if (!undo.ok)
        return;
    for (i = 0; i < undo.n; i++)
        if (undo.idx[i] == c)
            return;
    if (undo.n >= UNDO_CLIPS) {
        undo.over = 1;
        return;
    }
    undo.idx[undo.n] = (uint8_t)c;
    undo.fresh[undo.n] = (uint8_t)fresh;
    if (!fresh)
        memcpy(&undo_clip[undo.n], &clips[c], sizeof(clip_t));
    undo.n++;
}
static void undo_take(void)
{
    uint32_t i;
    if (!undo.ok || undo.gen != model_gen) {
        toast(undo.ok ? "EDITED SINCE: NO UNDO" : "NOTHING TO UNDO");
        return;
    }
    if (undo.over) {
        toast("TAKE TOO BIG TO UNDO");
        return;
    }
    for (i = 0; i < undo.n; i++) {               /* the clips first emptied (a block may be reading them), then back */
        uint32_t c = undo.idx[i];
        clips[c].n = 0;
        RING_PUBLISH();
        if (undo.fresh[i])
            clips[c].used = 0;
        else {
            uint8_t n = undo_clip[i].n;
            undo_clip[i].n = 0;
            memcpy(&clips[c], &undo_clip[i], sizeof(clip_t));
            RING_PUBLISH();
            clips[c].n = n;
        }
        dirty |= DIRTY_CLIP(c);
    }
    memcpy(&arr, &undo.arr, sizeof arr);
    arr_gen++;
    model_gen++;
    dirty |= DIRTY_ARR;
    undo.ok = 0;
    for (i = 0; i < NLANES; i++)
        ui.take_pl[i] = -1;
    ui.rec_was = 0;                              /* still recording: a new take from here */
    sparkle("TAKE UNDONE");
}

/* A take is as long as the recording, not only as its notes: its clip grows bar by bar to cover `bar` (rests,
 * a note held over the bar line), while the placement shows the whole clip, stays within 8 bars and the lane is free
 * there. 1: the take covers bar. (It used to grow only when a note landed in the very next bar, so a take ending in
 * rests came out short and looped early, a rest bar split it in two, and a long note was cut to the clip.) */
static int take_grow(uint32_t lane, uint32_t bar)
{
    int t = ui.take_pl[lane];
    place_t *tp;
    if (t < 0)
        return 0;
    tp = &arr.pl[lane][t];
    while (tp->clip && (uint32_t)tp->start + tp->len <= bar && clips[tp->clip - 1u].bars == tp->len &&
           tp->len < MAXCLIPBARS && pl_free_range(lane, tp->start, tp->len + 1u, t)) {
        undo_touch(tp->clip - 1u, 0);
        clips[tp->clip - 1u].bars++;
        tp->len++;
        arr_gen++;
        model_gen++;
        dirty |= DIRTY_ARR | DIRTY_CLIP(tp->clip - 1u);
        undo.gen = model_gen;
    }
    return tp->clip && bar >= tp->start && bar < (uint32_t)tp->start + tp->len;
}

/* Every frame: while recording, each lane's take follows the playhead, a beat behind it (a STOP pressed just after
 * the downbeat of the next bar does not add an empty one). A new pass (PLAY or REC again) starts new takes. */
static void take_follow(void)
{
    uint32_t l, pos = sq.pos;
    int rec = sq.rec && sq.playing;
    if (rec && !ui.rec_was) {
        for (l = 0; l < NLANES; l++)
            ui.take_pl[l] = -1;
        undo_begin();
    }
    if (!rec && ui.rec_was)
        ui.take_end = 1;                         /* trimmed after rec_drain: STOP's held notes go in first */
    ui.rec_was = (uint8_t)rec;
    if (!rec || pos < TPBEAT || (loop_on() && pos < (uint32_t)set.loop_a * TPB + TPBEAT))
        return;
    for (l = 0; l < NLANES; l++)
        if (ui.take_pl[l] >= 0 && (pos - TPBEAT) / TPB >= arr.pl[l][ui.take_pl[l]].start)
            take_grow(l, (pos - TPBEAT) / TPB);
}

/* A pass has ended (STOP, REC off): each take it made loses its empty bars at the end, down to the bar of its last
 * note (a held note counts to where it lets go), at least one bar. The take followed the playhead, so a STOP pressed
 * a beat or more into the next bar left an empty bar to remove by hand. Only a clip this take alone shows, and not
 * in a loop. */
static void take_trim(void)
{
    uint32_t l, c, i, last, e;
    place_t *tp;
    ui.take_end = 0;
    if (loop_on())
        return;                                  /* (a take in a loop keeps the whole loop) */
    for (l = 0; l < NLANES; l++) {
        if (ui.take_pl[l] < 0)
            continue;
        tp = &arr.pl[l][ui.take_pl[l]];
        if (!tp->clip)
            continue;
        c = tp->clip - 1u;
        if (clips[c].bars != tp->len || clip_users(c) != 1)
            continue;
        last = 0;
        for (i = 0; i < clips[c].n; i++) {
            const ev_t *ev = &clips[c].ev[i];
            if (!ev->vel)
                continue;
            e = (ev->tick + (l != L_AUTO && ev->len > 1u ? ev->len - 1u : 0u)) / TPB + 1u;
            if (e > last)
                last = e;
        }
        if (!last || last >= clips[c].bars)
            continue;
        undo_touch(c, 0);
        clips[c].bars = (uint8_t)last;
        tp->len = (uint8_t)last;
        arr_gen++;
        model_gen++;
        dirty |= DIRTY_ARR | DIRTY_CLIP(c);
        undo.gen = model_gen;
    }
}

/* A slot's take (THE TABLE: REC, then a key on an empty slot): its notes go into the slot's clip, timed from the
 * launch on the clock that never wraps (sq.mono), so the loop going round does not move them; quantized as set. A
 * hit just before the launch (its pre-roll) lands on its first tick; past its end (8 bars, or the length it got)
 * it is dropped. */
static void sr_note(const rec_t *r)
{
    uint32_t q = QUANT_TICKS[set.quant], lim = ui.sr_on == 1u ? MAXCLIPBARS * TPB : ui.sr_end, t, c = ui.sr_clip;
    int32_t rel = (int32_t)(r->mono - ui.sr_m0);
    if (rel < -(int32_t)(PRE_UNITS * 256u * set.bpm * TPQ / CLK_THR) - (int32_t)q)
        return;                                  /* (well before the launch) */
    t = rel < 0 ? 0u : ((uint32_t)rel + q / 2u) / q * q;
    if (t >= lim || !clips[c].used)
        return;
    if (clip_add(c, t, r->key, r->vel ? r->vel : 100u,
                 r->lane == L_DRUMS ? 0u : r->lane == L_AUTO ? r->len : r->len < 1u ? 1u : r->len > lim - t ? lim - t : r->len) < 0)
        toast("CLIP FULL");
}

static void rec_one(const rec_t *rp);
static void rec_drain(void)                      /* what the ISR recorded, quantized into clips */
{
    while (rq_r != rq_w) {
        rec_t r = recq[rq_r % RQ];
        RING_PUBLISH();
        rq_r++;
        rec_one(&r);
    }
}

/* one event of a take into its clip: what the ISR recorded, or an AUTO lane's move (auto_live) */
static void rec_one(const rec_t *rp)
{
    rec_t r = *rp;
    {
        uint32_t q = r.lane == L_AUTO ? 12u : QUANT_TICKS[set.quant], abs, bar, lt, c, maxlen;
        int pi;
        if (r.lane >= NLANES)
            return;
        if (ui.sr_on && r.lane == ui.sr_lane) {  /* a slot's take */
            if (ui.sr_fired)
                sr_note(&r);
            return;
        }
        if (ui.view == V_TBL)
            return;                              /* (THE TABLE: only a slot's take records) */
        abs = (r.abs + q / 2u) / q * q;
        if (loop_on() && abs >= (uint32_t)set.loop_b * TPB)
            abs = (uint32_t)set.loop_a * TPB + abs - (uint32_t)set.loop_b * TPB;
        bar = abs / TPB;
        if (bar >= MAXBARS)
            return;
        pi = pl_at(r.lane, bar);
        if (pi < 0) {
            if (ui.take_pl[r.lane] >= 0 && bar >= arr.pl[r.lane][ui.take_pl[r.lane]].start &&
                take_grow(r.lane, bar))
                pi = ui.take_pl[r.lane];         /* the take goes on: its clip grows to here */
            else {
                int nc = clip_new(r.lane, 1);
                if (nc < 0) {
                    toast("ALL 64 CLIPS USED");
                    return;
                }
                undo_touch((uint32_t)nc, 1);
                pi = pl_new(r.lane, (uint32_t)nc, bar, 1);
                if (pi < 0) {
                    clips[nc].used = 0;
                    toast("NO ROOM ON THIS LANE");
                    return;
                }
                ui.take_pl[r.lane] = (int16_t)pi;
            }
        }
        if (r.lane != L_DRUMS && r.lane != L_AUTO && pi == ui.take_pl[r.lane] && r.len > 1u)
            take_grow(r.lane, (abs + r.len - 1u) / TPB);   /* a note held over bar lines: the take reaches its end */
        c = arr.pl[r.lane][pi].clip - 1u;
        lt = ((bar - arr.pl[r.lane][pi].start) % clips[c].bars) * TPB + abs % TPB;
        maxlen = (uint32_t)clips[c].bars * TPB;
        undo_touch(c, 0);
        if (clip_add(c, lt, r.key, r.vel ? r.vel : 100u,
                     r.lane == L_DRUMS ? 0u : r.lane == L_AUTO ? r.len : r.len < 1u ? 1u : r.len > maxlen ? maxlen : r.len) < 0)
            toast("CLIP FULL");
        undo.gen = model_gen;
    }
}

/* ------------------------------------------------------ split and glue --- */
/* HOME+OCT-: the clip under the cursor cut in two at the cursor's bar. The left part keeps its clip (shortened when
 * nothing else shows it); the right part gets a copy turned so it starts where the cut was, cut to its length.
 * HOME+OCT+: the clip under the cursor and the one right after it on the lane become one clip (up to 8 bars, up to
 * CLIPEV notes), each bar as it played. */
static void clip_split_here(void)
{
    int p = cur_pl(), nc;
    place_t *pl;
    uint32_t c, b, o, k = set.cursor, rlen, lim, i;
    if (p < 0) {
        toast("NO CLIP HERE TO SPLIT");
        return;
    }
    pl = &arr.pl[set.lane][p];
    c = pl->clip - 1u;
    b = clips[c].bars;
    if (k == pl->start) {
        toast("MOVE THE CURSOR PAST THE CLIP'S FIRST BAR");
        return;
    }
    o = (k - pl->start) % b;
    rlen = (uint32_t)pl->start + pl->len - k;
    nc = clip_new(set.lane, rlen < b ? rlen : b);
    if (nc < 0) {
        toast("ALL 64 CLIPS USED");
        return;
    }
    lim = (uint32_t)clips[nc].bars * TPB;
    for (i = 0; i < clips[c].n; i++) {           /* the copy, turned to start at the cut */
        const ev_t *e = &clips[c].ev[i];
        uint32_t t = (e->tick + b * TPB - o * TPB) % (b * TPB);
        if (e->vel && t < lim)
            clip_add((uint32_t)nc, t, e->key, e->vel, e->len && e->len > lim - t ? lim - t : e->len);
    }
    pl->len = (uint8_t)(k - pl->start);
    if (pl_new(set.lane, (uint32_t)nc, k, rlen) < 0) {
        pl->len = (uint8_t)(pl->len + rlen);     /* (no placement left: undone) */
        clips[nc].used = 0;
        toast("NO ROOM ON THIS LANE");
        return;
    }
    if (clip_users(c) == 1 && pl->len < clips[c].bars)
        clips[c].bars = pl->len;
    arr_gen++;
    model_gen++;
    dirty |= DIRTY_ARR | DIRTY_CLIP(c);
    sparkle("SPLIT IN TWO");
}

static void clip_glue_next(void)
{
    int p = cur_pl(), q, nc;
    uint32_t start, l1, total, bar, i;
    if (p < 0) {
        toast("NO CLIP HERE TO GLUE");
        return;
    }
    start = arr.pl[set.lane][p].start;
    l1 = arr.pl[set.lane][p].len;
    q = start + l1 < MAXBARS ? pl_at(set.lane, start + l1) : -1;
    if (q < 0 || arr.pl[set.lane][q].start != start + l1) {
        toast("NO CLIP RIGHT AFTER THIS ONE");
        return;
    }
    total = l1 + arr.pl[set.lane][q].len;
    if (total > MAXCLIPBARS) {
        toast("GLUED IT WOULD BE OVER 8 BARS");
        return;
    }
    nc = clip_new(set.lane, total);
    if (nc < 0) {
        toast("ALL 64 CLIPS USED");
        return;
    }
    for (bar = 0; bar < total; bar++) {          /* each bar as it played */
        const place_t *src = bar < l1 ? &arr.pl[set.lane][p] : &arr.pl[set.lane][q];
        const clip_t *sc = &clips[src->clip - 1u];
        uint32_t sb = (bar < l1 ? bar : bar - l1) % sc->bars;
        for (i = 0; i < sc->n; i++) {
            const ev_t *e = &sc->ev[i];
            uint32_t t;
            if (!e->vel || e->tick < sb * TPB || e->tick >= (sb + 1u) * TPB)
                continue;
            t = bar * TPB + e->tick - sb * TPB;
            if (clip_add((uint32_t)nc, t, e->key, e->vel,
                         e->len && e->len > total * TPB - t ? total * TPB - t : e->len) < 0) {
                clips[nc].used = 0;
                toast("TOO MANY NOTES TO GLUE");
                return;
            }
        }
    }
    pl_delete(set.lane, (uint32_t)p);
    pl_delete(set.lane, (uint32_t)q);
    pl_new(set.lane, (uint32_t)nc, start, total);
    sparkle("GLUED TOGETHER");
}

/* --------------------------------------------------- THE TABLE: actions --- */
static void tb_queue(uint32_t l, uint32_t v)     /* a slot (v: slot + 1), TB_STOP or TB_HOME at the next launch point */
{
    if (!sq.playing && !sq.play_req && v > NSLOT) {   /* stopped: nothing plays to stop */
        sq.tb_q[l] = 0;
        return;
    }
    sq.tb_q[l] = (uint8_t)v;
    if (!sq.playing && !sq.play_req) {           /* stopped: the song starts from the cursor, the launch with it, and
                                                  * only what is launched plays: every other lane starts stopped (not
                                                  * the arrangement's; OCT+ hands them back). Keys pressed before the
                                                  * first tick replace their lane's stop with their slot. */
        uint32_t o;
        for (o = 0; o < NLANES; o++)
            if (!sq.tb_q[o])
                sq.tb_q[o] = TB_STOP;
        sq.start_tick = (uint32_t)set.cursor * TPB;
        sq.play_req = 1;
    }
}

static void tb_slot_rec(uint32_t l, uint32_t s)  /* REC armed, a key on an empty slot: a new clip recorded there */
{
    int c = clip_new(l, MAXCLIPBARS);            /* (8 bars while it records; its length when it ends) */
    char b[24];
    if (c < 0) {
        toast("ALL 64 CLIPS USED");
        return;
    }
    TBL(l, s) = (uint8_t)(c + 1);
    dirty |= DIRTY_SET;
    ui.sr_on = 1;
    ui.sr_lane = (uint8_t)l;
    ui.sr_slot = (uint8_t)s;
    ui.sr_clip = (uint8_t)c;
    ui.sr_fired = 0;
    ui.sr_end = 0;
    sq.tb_recl[l] = 1;
    tb_queue(l, s + 1u);
    str_cpy(b, "RECORDING SLOT ", sizeof b);
    fmt_int(b + str_len(b), (int32_t)s + 1);
    toast(b);
}

/* REC again (or STOP, or leaving THE TABLE): the slot's take ends. Its length: the bars it ran, rounded up, but a
 * bar only begun (less than a beat of it) does not count, as with a take; 1 .. 8 bars. It loops from there. */
static void tb_slot_rec_end(void)
{
    uint32_t l = ui.sr_lane, c = ui.sr_clip, el, bars;
    char b[24];
    if (ui.sr_on != 1u)
        return;
    sq.tb_recl[l] = 0;
    if (!ui.sr_fired) {                          /* it never started: the slot empty again */
        if (sq.tb_q[l] == ui.sr_slot + 1u)
            sq.tb_q[l] = 0;
        TBL(l, ui.sr_slot) = 0;
        if (!clip_users(c))
            clips[c].used = 0;
        ui.sr_on = 0;
        toast("NOTHING RECORDED");
        return;
    }
    el = sq.mono - ui.sr_m0;
    bars = el / TPB + (el % TPB >= TPBEAT ? 1u : 0u);
    bars = bars < 1u ? 1u : bars > MAXCLIPBARS ? MAXCLIPBARS : bars;
    clips[c].bars = (uint8_t)bars;
    dirty |= DIRTY_CLIP(c) | DIRTY_SET;
    model_gen++;
    ui.sr_end = bars * TPB;
    ui.sr_on = 2;                                /* its held notes still drain in (rec_flush) */
    ui.tclr_t = fm1_ms;
    str_cpy(b, "SLOT ", sizeof b);
    fmt_int(b + str_len(b), (int32_t)ui.sr_slot + 1);
    cat(b, ": ", sizeof b);
    bars_text(b + str_len(b), bars);
    sparkle(b);
}

static void tb_launch_slot(uint32_t l, uint32_t s)
{
    ui.tsel = (uint8_t)s;
    if (TBL(l, s) && sq.playing && tb_playing(l, s)) {   /* playing: pressed again stops it at the next launch
                                                              * point (pressed while that stop waits: it plays on) */
        if (sq.tb_q[l] == TB_STOP) {
            sq.tb_q[l] = 0;
            toast("PLAYS ON");
        } else {
            tb_queue(l, TB_STOP);
            toast("LANE STOPS");
        }
    } else if (TBL(l, s))
        tb_queue(l, s + 1u);
    else if (sq.rec)
        tb_slot_rec(l, s);
    else
        toast("EMPTY: SEQ, KNOB 1 OR REC FILLS IT");
}

/* SEQ in THE TABLE: the cursor slot's clip in the Clip view, to draw or step in (an empty slot gets a new, empty
 * one-bar clip first, held by the slot alone: HOME+SAVE twice empties it again). SEQ there goes back to THE TABLE. */
static void set_view(uint32_t v);
static void tb_edit(void)
{
    uint32_t l = set.lane, s = ui.tsel % NSLOT;
    if (ui.sr_on == 1u) {
        toast("RECORDING: REC ENDS IT");
        return;
    }
    if (!TBL(l, s)) {
        int c = clip_new(l, 1);
        if (c < 0) {
            toast("ALL 64 CLIPS USED");
            return;
        }
        TBL(l, s) = (uint8_t)(c + 1);
        dirty |= DIRTY_SET;
        model_gen++;
    }
    ui.tb_ed = 1;                                /* (first: set_view puts the cursor and the roll on its clip) */
    set_view(V_CLIP);
}

static void tb_scene(uint32_t s)                 /* a row: every lane's slot in it (an empty one stops its lane) */
{
    uint32_t l, any = 0;
    for (l = 0; l < NLANES; l++)
        any |= TBL(l, s);
    if (!any) {
        toast("THIS ROW IS EMPTY");
        return;
    }
    for (l = 0; l < NLANES; l++)
        tb_queue(l, TBL(l, s) ? s + 1u : TB_STOP);
    for (l = 0; l < NLANES; l++)                 /* (stopped: the stops are dropped, the slots start the song) */
        if (!TBL(l, s) && !sq.playing)
            sq.tb_q[l] = TB_STOP;
    ui.tsel = (uint8_t)s;                        /* (no dialog: the cards turning over are the answer) */
}

static void tb_capture(void)                     /* HOME+REC: the arrangement's cursor bar into the cursor's row */
{
    uint32_t l, n = 0;
    char b[32];
    for (l = 0; l < NLANES; l++) {
        int p = pl_at(l, set.cursor);
        TBL(l, ui.tsel) = (uint8_t)(p >= 0 ? arr.pl[l][p].clip : 0u);
        n += p >= 0;
    }
    dirty |= DIRTY_SET;
    model_gen++;
    if (!n) {
        toast("NOTHING PLAYS AT THE CURSOR'S BAR");
        return;
    }
    str_cpy(b, "BAR ", sizeof b);
    fmt_int(b + str_len(b), (int32_t)set.cursor + 1);
    cat(b, " INTO ROW ", sizeof b);
    fmt_int(b + str_len(b), (int32_t)ui.tsel + 1);
    sparkle(b);
}

static void tb_clear(void)                       /* HOME+SAVE twice: the cursor's slot empty (its clip stays if shown) */
{
    uint32_t l = set.lane, v = TBL(l, ui.tsel);
    if (!v) {
        toast("THIS SLOT IS EMPTY");
        return;
    }
    if (!ui.tclr_armed || fm1_ms - ui.tclr_t >= 3000u) {
        ui.tclr_armed = 1;
        ui.tclr_t = fm1_ms;
        popup(clip_users(v - 1u) < 2 ? "EMPTY IT? ITS CLIP GOES" : "EMPTY THIS SLOT?", "SAVE AGAIN");
        ui.pop_until = fm1_ms + 3000u;
        return;
    }
    ui.tclr_armed = 0;
    if (tb_playing(l, ui.tsel))
        tb_queue(l, TB_STOP);
    TBL(l, ui.tsel) = 0;
    if (!clip_users(v - 1u)) {                   /* only the slot held it */
        clips[v - 1u].n = 0;
        RING_PUBLISH();
        clips[v - 1u].used = 0;
        dirty |= DIRTY_CLIP(v - 1u);
    }
    dirty |= DIRTY_SET;
    model_gen++;
    toast("SLOT EMPTIED");
}

static void tb_pick(int32_t d)                   /* KNOB 1: the cursor slot's clip, EMPTY then the lane's in order */
{
    uint32_t l = set.lane, v = TBL(l, ui.tsel);
    char b[24];
    if (v && clip_users(v - 1u) < 2) {
        toast("ONLY THIS SLOT HOLDS IT: HOME+SAVE x2");
        return;
    }
    while (d) {
        int32_t c = (int32_t)v - 1;
        do
            c += d > 0 ? 1 : -1;
        while (c >= 0 && c < (int32_t)NCLIPS && (!clips[c].used || clips[c].lane != l));
        if (c >= (int32_t)NCLIPS)
            break;                               /* (the last one: it stays) */
        v = c < 0 ? 0u : (uint32_t)c + 1u;
        d += d > 0 ? -1 : 1;
        if (!v)
            break;
    }
    TBL(l, ui.tsel) = (uint8_t)v;
    dirty |= DIRTY_SET;
    model_gen++;
    str_cpy(b, "SLOT ", sizeof b);
    fmt_int(b + str_len(b), (int32_t)ui.tsel + 1);
    if (!v)
        popup(b, "EMPTY");
    else {
        char t[24];
        str_cpy(t, "CLIP ", sizeof t);
        fmt_int(t + str_len(t), (int32_t)v);
        cat(t, " ", sizeof t);
        bars_text(t + str_len(t), clips[v - 1u].bars);
        popup(b, t);
    }
}

/* ------------------------------------------------------------ the AUTO lane --- */
/* Its targets' values as the knobs and faders have them: what a new lock starts from */
static uint32_t auto_now(uint32_t k)
{
    return k < AT_LVL0 ? pfxv[k] : set.lvl[(k - AT_LVL0) % NSLN];
}

/* A target turned by hand (HOME + a knob, a lane's level in the Mixer or THE TABLE): the hand wins over the lane while
 * it turns (auto_touch, let go 300 ms after: auto_follow), and with the AUTO lane selected, REC armed and the song
 * playing, the move is written into the AUTO lane where the playhead is, as a take (rec_one: a clip there, or a new
 * one that grows bar by bar). A value is written once a 1/32 (the same tick again updates it), and only when it
 * changed. */
static void auto_live(uint32_t k, uint32_t v)
{
    rec_t r;
    if (k >= NAUTO)
        return;
    auto_touch = (uint16_t)(auto_touch | 1u << k);
    auto_v[k] = 0xFFu;                           /* (the ISR leaves it alone while touched) */
    ui.auto_t[k] = fm1_ms ? fm1_ms : 1u;
    if (set.lane != L_AUTO || !sq.rec || !sq.playing || sq.count || ui.auto_last[k] == v + 1u)
        return;
    ui.auto_last[k] = (uint8_t)(v + 1u);
    memset(&r, 0, sizeof r);
    r.lane = L_AUTO;
    r.key = (uint8_t)k;
    r.vel = 127;
    r.len = (uint16_t)(v + 1u);
    r.abs = sq.pos;
    r.mono = sq.mono;
    rec_one(&r);
}

static void auto_follow(void)                    /* every frame: hands let go; a new pass writes every value again */
{
    uint32_t k;
    for (k = 0; k < NAUTO; k++)
        if (ui.auto_t[k] && fm1_ms - ui.auto_t[k] >= 300u) {
            ui.auto_t[k] = 0;
            auto_touch = (uint16_t)(auto_touch & ~(1u << k));
        }
    if (!(sq.rec && sq.playing))
        memset(ui.auto_last, 0, sizeof ui.auto_last);
}

static int auto_clip_here(void)                  /* the AUTO clip under the cursor, made (one bar) if there is none */
{
    int c = cur_clip();
    if (c >= 0)
        return c;
    c = clip_new(L_AUTO, 1);
    if (c < 0) {
        toast("ALL 64 CLIPS USED");
        return -1;
    }
    if (ui.tb_ed) {
        TBL(L_AUTO, ui.tsel % NSLOT) = (uint8_t)(c + 1);
        dirty |= DIRTY_SET;
    } else if (pl_new(L_AUTO, (uint32_t)c, set.cursor, 1) < 0) {
        clips[c].used = 0;
        toast("NO ROOM HERE");
        return -1;
    } else
        ui.ccur = (uint16_t)(ui.ccur % TPB);
    return c;
}

static void auto_show(uint32_t k, uint32_t v)    /* a value as the FX chips and the Mixer show it */
{
    char b[12];
    if (k == AT_GLITCH)
        str_cpy(b, v == 0u ? "OFF" : v == 1u ? "1/8" : v == 2u ? "1/16" : v == 3u ? "1/32" : "1/64", sizeof b);
    else if (k == AT_FILTER)
        str_cpy(b, v == 64u ? "OFF" : v < 64u ? "LP " : "HP ", sizeof b);
    else
        b[0] = 0;
    if (k != AT_GLITCH && !(k == AT_FILTER && v == 64u))
        fmt_int(b + str_len(b), (int32_t)(k == AT_FILTER ? (v < 64u ? 64u - v : v - 64u) : v));
    popup(AUTO_NAME[k], b);
}

/* KNOB 2 in an AUTO clip: the target's lock at the cursor, made from the knob's or fader's value if there is none */
static void auto_lock(int32_t d)
{
    int c, e;
    uint32_t k = ui.atgt % NAUTO, v;
    if (sq.playing)                              /* (playing: the clip is the take's, as the keys) */
        return;
    c = auto_clip_here();
    if (c < 0)
        return;
    e = clip_find((uint32_t)c, ui.ccur, ui.ccur + grid_t(), (int)k);
    v = e >= 0 ? clips[c].ev[e].len - 1u : auto_now(k);
    v = (uint32_t)clampi((int)v + (k == AT_GLITCH ? (d > 0 ? 1 : -1) : d * 2), 0, AUTO_MAX[k]);
    if (e >= 0) {
        clips[c].ev[e].len = (uint16_t)(v + 1u);
        dirty |= DIRTY_CLIP(c);
        model_gen++;
    } else
        clip_add((uint32_t)c, ui.ccur, k, 127, v + 1u);
    auto_show(k, v);
}

/* a key in an AUTO clip (stopped): the target's lock at the cursor goes, or one comes at the knob's or fader's value */
static void auto_toggle(void)
{
    int c = auto_clip_here(), e;
    uint32_t k = ui.atgt % NAUTO;
    if (c < 0)
        return;
    e = clip_find((uint32_t)c, ui.ccur, ui.ccur + grid_t(), (int)k);
    if (e >= 0) {
        clips[c].ev[e].vel = 0;
        dirty |= DIRTY_CLIP(c);
        model_gen++;
        toast("LOCK REMOVED");
        return;
    }
    clip_add((uint32_t)c, ui.ccur, k, 127, auto_now(k) + 1u);
    ui.anim_t0 = fm1_ms ? fm1_ms : 1u;
    ui.anim_tick = ui.ccur;
    ui.anim_key = (uint8_t)k;
    ui.entry_pending = 1;
    auto_show(k, auto_now(k));
}

static void enc_table(uint32_t k, int32_t d)
{
    uint32_t l = set.lane;
    if (k >= 2u && l >= NSLN) {                  /* the AUTO lane has no level or send */
        popup("AUTO LANE", "NO LEVEL OR SEND");
        return;
    }
    if (k == 0u)
        tb_pick(d);
    else if (k == 1u) {
        set.tq = (uint8_t)clampi(set.tq + d, 0, NTQ - 1);
        popup("LAUNCH", TQ_NAME[set.tq]);
    } else if (k == 2u) {
        set.lvl[l] = (uint8_t)clampi(set.lvl[l] + d, 0, 127);
        auto_live(AT_LVL0 + l, set.lvl[l]);
        popup_num(LANE_NAME[l], set.lvl[l], 0, " LEVEL");
    } else {
        set.rsend[l] = (uint8_t)clampi(set.rsend[l] + d, 0, 127);
        popup_num(LANE_NAME[l], set.rsend[l], 0, " REVERB");
    }
    dirty |= DIRTY_SET;
}

/* The performance into the arrangement (REC armed and playing, lanes launched from THE TABLE): each launch writes
 * a linked placement of its clip at the bar it starts (the next bar line for a launch between them), which grows
 * bar by bar while it plays (a beat behind the playhead, as a take); a stop writes a rest (clears the bars it
 * passes); handing a lane back writes nothing more. What the lane held there is cut where the performance reaches
 * it (a placement starting under it goes). A clip playing when recording begins is written from its next pass. */
static void pf_clear(uint32_t l, uint32_t bar, int except)
{
    uint32_t i;
    for (i = 0; i < NPLACE; i++) {
        place_t *p = &arr.pl[l][i];
        if (!p->clip || (int)i == except || bar < p->start || bar >= (uint32_t)p->start + p->len)
            continue;
        if (p->start < bar)
            p->len = (uint8_t)(bar - p->start);
        else {
            undo_touch(p->clip - 1u, 0);         /* (pl_delete may free it: undo gives it back) */
            pl_delete(l, i);
        }
        arr_gen++;
        model_gen++;
        dirty |= DIRTY_ARR;
    }
}

static void pf_start(uint32_t l, uint32_t c, uint32_t bar)
{
    int i;
    char b[24];
    if (bar >= MAXBARS || c >= NCLIPS || !clips[c].used)
        return;
    pf_clear(l, bar, -1);
    i = pl_new(l, c, bar, 1);
    if (i < 0) {
        str_cpy(b, "FULL TABLE: ", sizeof b);
        cat(b, LANE_NAME[l], sizeof b);
        toast(b);
        return;
    }
    ui.pf_pl[l] = (int16_t)i;
    undo.gen = model_gen;
}

static void pf_event(const tbe_t *e)
{
    uint32_t l = e->lane, bar = e->pos / TPB + (e->pos % TPB ? 1u : 0u);
    if (l >= NLANES)
        return;
    if ((e->what & TB_WRAP) && !(e->what & 0x80u)) {   /* a clip started over */
        const place_t *p = ui.pf_pl[l] >= 0 ? &arr.pl[l][ui.pf_pl[l]] : 0;
        if ((p && p->clip && bar >= p->start) || e->pos % TPB || !sq.tb_clip[l])
            return;                              /* written already (it loops), or not on a bar line */
        pf_start(l, sq.tb_clip[l] - 1u, bar);
        return;
    }
    ui.pf_pl[l] = -1;
    ui.pf_rest[l] = -1;
    if (e->what >= 1u && e->what <= NSLOT && TBL(l, e->what - 1u))
        pf_start(l, TBL(l, e->what - 1u) - 1u, bar);
    else if (e->what == TB_STOP)
        ui.pf_rest[l] = (int16_t)bar;
}

static void pf_grow(void)                        /* every frame: the placements reach the playhead (a beat behind) */
{
    uint32_t pos = sq.pos, cur = pos / TPB, tgt = pos % TPB < TPBEAT && cur ? cur - 1u : cur, l;
    int ch = 0;
    for (l = 0; l < NLANES; l++) {
        if (ui.pf_pl[l] >= 0) {
            place_t *p = &arr.pl[l][ui.pf_pl[l]];
            if (!p->clip) {
                ui.pf_pl[l] = -1;
                continue;
            }
            while (tgt >= p->start && (uint32_t)p->start + p->len <= tgt && (uint32_t)p->start + p->len < MAXBARS) {
                pf_clear(l, (uint32_t)p->start + p->len, ui.pf_pl[l]);
                p->len++;
                ch = 1;
            }
        }
        if (ui.pf_rest[l] >= 0) {
            if (tgt + 1u < (uint32_t)ui.pf_rest[l])
                ui.pf_rest[l] = (int16_t)(loop_on() ? set.loop_a : 0u);   /* (the loop went round) */
            while ((uint32_t)ui.pf_rest[l] <= tgt && (uint32_t)ui.pf_rest[l] < MAXBARS) {
                pf_clear(l, (uint32_t)ui.pf_rest[l], -1);
                ui.pf_rest[l]++;
            }
        }
    }
    if (ch) {
        arr_gen++;
        model_gen++;
        dirty |= DIRTY_ARR;
    }
    undo.gen = model_gen;
}

static void table_follow(void)                   /* every frame: THE TABLE's launches, its takes, the performance */
{
    uint32_t l;
    int pf = sq.rec && sq.playing && !sq.count && ui.sr_on != 1u;
    if (pf && !ui.pf_was)                        /* a performance begins: lanes stopped now write rests from here */
        for (l = 0; l < NLANES; l++) {
            ui.pf_pl[l] = -1;
            ui.pf_rest[l] = (int16_t)(sq.tb_mode[l] == TBM_STOP ? sq.pos / TPB : -1);
        }
    while (tbe_r != tbe_w) {
        tbe_t e = tbeq[tbe_r % TBQ];
        RING_PUBLISH();
        tbe_r++;
        if (ui.sr_on == 1u && e.lane == ui.sr_lane && e.what == ui.sr_slot + 1u && !ui.sr_fired) {
            ui.sr_fired = 1;                     /* the slot's take starts now */
            ui.sr_m0 = e.mono;
        }
        if (pf)
            pf_event(&e);
    }
    if (pf)
        pf_grow();
    else if (ui.pf_was)
        for (l = 0; l < NLANES; l++)
            ui.pf_pl[l] = ui.pf_rest[l] = -1;
    ui.pf_was = (uint8_t)pf;
    if (ui.sr_on == 1u && !sq.playing && !sq.play_req && ui.sr_fired)
        tb_slot_rec_end();                       /* STOP ends a slot's take */
    if (ui.sr_on == 2u && fm1_ms - ui.tclr_t > 200u)
        ui.sr_on = 0;                            /* its last notes are in */
}

/* ------------------------------------------------------------- controls --- */
static uint32_t back_view(void) { return ui.home_v == V_TBL ? V_TBL : V_ARR; }   /* a menu closed: its mode */

static void set_view(uint32_t v)
{
    ui.nfocus = 0;
    if (set.lane >= NSLN && (v == V_SOUND || v == V_FX || v == V_SCL || v == V_ARP)) {
        toast("AUTO LANE: NO SOUND OR FX");      /* (it moves the FX and levels: its clips are its pages) */
        return;
    }
    if (ui.view == V_TBL && v != V_TBL && ui.sr_on == 1u) {   /* leaving THE TABLE ends a slot's take */
        tb_slot_rec_end();
        sq.rec = 0;
    }
    if (v == V_ARR || v == V_TBL)
        ui.home_v = (uint8_t)v;                  /* (the menus go back to it) */
    if (v != V_CLIP)
        ui.tb_ed = 0;                            /* (a slot's clip is shown only until the Clip view is left) */
    if (v == V_CLIP) {                           /* the cursor where the Arrangement's cursor is in the clip */
        int p = cur_pl(), c = cur_clip(), i;
        ui.ccur = p < 0 ? 0 : (uint16_t)((set.cursor - arr.pl[set.lane][p].start) % clips[c].bars * TPB);
        ui.entry_pending = 0;
        clip_view_reset();
        if (c >= 0 && !STEP_LANE())              /* the roll on the clip's first note */
            for (i = 0; i < (int)clips[c].n; i++)
                if (clips[c].ev[i].vel) {
                    ui.roll_base = (uint8_t)clampi(clips[c].ev[i].key - 3, 0, 127 - (int)ROLL_ROWS + 1);
                    break;
                }
    }
    ui.view = (uint8_t)v;
    ui.pop_until = 0;                            /* a new screen: the last one's dialog box goes */
    app_redraw = 1;
}

static int clip_grow(int c)                      /* the shown clip one bar longer (step record past its end) */
{
    int p = cur_pl();
    place_t *pl = p < 0 ? 0 : &arr.pl[set.lane][p];
    if (ui.tb_ed) {                              /* a slot's clip: no placement to make room in */
        if (clips[c].bars >= MAXCLIPBARS)
            return 0;
        clips[c].bars++;
        model_gen++;
        dirty |= DIRTY_CLIP(c);
        return 1;
    }
    if (!pl || clips[c].bars >= MAXCLIPBARS || pl->len != clips[c].bars ||
        !pl_free_range(set.lane, pl->start, pl->len + 1u, p))
        return 0;
    clips[c].bars++;
    pl->len++;
    arr_gen++;
    model_gen++;
    dirty |= DIRTY_ARR | DIRTY_CLIP(c);
    return 1;
}

static void cursor_step(int32_t steps)           /* SELECT: by the grid, inside the clip */
{
    int32_t t = (int32_t)ui.ccur + steps * (int32_t)grid_t(), end = (int32_t)clip_ticks(cur_clip());
    ui.ccur = (uint16_t)clampi(t, 0, end - (int)grid_t());
}

static void entry_advance(void)                  /* after a step-recorded note: on by the entry length */
{
    int c = cur_clip();
    uint32_t t = ui.ccur + (STEP_LANE() ? grid_t() : entry_len());   /* a hit has no length: drums go one
                                                                              * grid step (the step length is a synth
                                                                              * note's, shared by the lanes: a long one
                                                                              * threw the drum cursor to the end) */
    if (c >= 0 && t >= clip_ticks(c) && !clip_grow(c))
        t = 0;                                   /* the clip cannot grow: round to its start */
    ui.ccur = (uint16_t)t;
}

/* a key (synth: its notes, a chord with CHORD on; drums: a pad) at the cursor. Its first note there already: the
 * notes it would write are removed instead (the same key again takes its chord out). */
static void step_enter_n(const uint8_t *key, uint32_t n)
{
    int c = cur_clip(), e;
    uint32_t i;
    if (c < 0 && ui.tb_ed) {                     /* an empty slot (ALGO went to another lane): a new clip in it */
        c = clip_new(set.lane, 1);
        if (c < 0) {
            toast("ALL 64 CLIPS USED");
            return;
        }
        TBL(set.lane, ui.tsel % NSLOT) = (uint8_t)(c + 1);
        dirty |= DIRTY_SET;
    } else if (c < 0) {                          /* an empty bar: a new one-bar clip here */
        c = clip_new(set.lane, 1);
        if (c < 0) {
            toast("ALL 64 CLIPS USED");
            return;
        }
        if (pl_new(set.lane, (uint32_t)c, set.cursor, 1) < 0) {
            clips[c].used = 0;
            toast("NO ROOM HERE");
            return;
        }
        ui.ccur = (uint16_t)(ui.ccur % TPB);     /* the note where the cursor is in the bar (it used to go to the
                                                  * bar's first step: a new lane's first note always landed on 1) */
    }
    if (clip_find((uint32_t)c, ui.ccur, ui.ccur + grid_t(), key[0]) >= 0) {   /* already there: removed, the cursor
                                                                                * stays */
        for (i = 0; i < n; i++)
            if ((e = clip_find((uint32_t)c, ui.ccur, ui.ccur + grid_t(), key[i])) >= 0)
                clips[c].ev[e].vel = 0;
        dirty |= DIRTY_CLIP(c);
        model_gen++;
        return;
    }
    if (set.lane == L_DRUMS)
        clip_add((uint32_t)c, ui.ccur, key[0], set.key_vel, 0);
    else {
        uint32_t len = entry_len(), room = clip_ticks(c) - ui.ccur;
        for (i = 0; i < n; i++)
            if (clip_find((uint32_t)c, ui.ccur, ui.ccur + grid_t(), key[i]) < 0)
                clip_add((uint32_t)c, ui.ccur, key[i], set.key_vel, len < room ? len : room);
        roll_follow(key[0]);
    }
    ui.anim_t0 = fm1_ms ? fm1_ms : 1u;           /* the new step pops */
    ui.anim_tick = ui.ccur;
    ui.anim_key = key[0];
    ui.entry_pending = 1;
}

static void step_enter(uint32_t key)
{
    uint8_t k = (uint8_t)key;
    step_enter_n(&k, 1);
}

/* PRESETS in the CHORD page: the keys held become the lane's MEMORY shape (two to four notes, lowest first) */
static void chord_learn(void)
{
    uint32_t keys = fm1_in.notes & ((1u << NKEYS) - 1u), n = 0, k, i, j;
    int32_t v[NCHORD];
    uint8_t *c = set.chord[set.lane];
    char b[32], nb[6];
    if (set.lane == L_DRUMS)
        return;
    for (k = 0; k < NKEYS && n < NCHORD; k++)
        if (keys >> k & 1u) {
            for (j = 0; j < n && v[j] != key_map[k]; j++)
                ;
            if (j == n)                          /* (two keys on one note with FOLD or SNAP: once) */
                v[n++] = key_map[k];
        }
    if (n < 2u) {
        toast("HOLD 2 TO 4 KEYS, THEN PRESETS");
        return;
    }
    sort_notes(v, n);
    if (v[n - 1u] - v[0] > 48) {
        toast("SPREAD OVER 4 OCTAVES: TOO WIDE");
        return;
    }
    c[CH_N] = (uint8_t)n;
    for (i = 0; i < NCHORD - 1u; i++)
        c[CH_I1 + i] = (uint8_t)(i + 1u < n ? v[i + 1u] - v[0] : 0);
    c[CH_MODE] = CM_MEM;
    ui.last_note = (uint8_t)v[0];
    dirty |= DIRTY_SET;
    str_cpy(b, "LEARNED ", sizeof b);
    for (i = 0; i < n; i++) {
        note_name(nb, (uint32_t)v[i]);
        cat(b, i ? " " : "", sizeof b);
        cat(b, nb, sizeof b);
    }
    sparkle(b);
}

/* The notes that start at the cursor (the grid's width), highest first as the cards list them: their event indexes
 * into ix (at most 8); returns how many. A chord is one card of several notes. */
static uint32_t cursor_notes(int c, uint8_t *ix)
{
    uint32_t k, n = 0, j;
    if (c < 0)
        return 0;
    for (k = 0; k < clips[c].n && n < 8u; k++) {
        const ev_t *e = &clips[c].ev[k];
        if (!e->vel || e->tick < ui.ccur || e->tick >= ui.ccur + grid_t())
            continue;
        for (j = n; j > 0 && clips[c].ev[ix[j - 1]].key < e->key; j--)
            ix[j] = ix[j - 1];
        ix[j] = (uint8_t)k;
        n++;
    }
    return n;
}
/* the event the knobs edit alone, or -1 for every note at the cursor (nfocus 0, or the cursor has fewer notes) */
static int focus_event(int c)
{
    uint8_t ix[8];
    uint32_t n = cursor_notes(c, ix);
    if (!ui.nfocus || n < 2u || set.lane == L_DRUMS || set.lane == L_AUTO)
        return -1;
    return ix[(ui.nfocus > n ? n : ui.nfocus) - 1u];
}
/* HOME+ALGO in the Clip view: which note of the chord at the cursor KNOB 1 (pitch), 2 (velocity) and 3 (length)
 * change: ALL (the chord moves as one: its octave, its velocity) .. each note alone (a longer bass note under a
 * chord, the top note up a third). */
static void focus_step(int32_t d)
{
    uint8_t ix[8];
    uint32_t n = cursor_notes(cur_clip(), ix);
    char b[24], nb[8];
    if (n < 2u || set.lane == L_DRUMS || set.lane == L_AUTO) {
        popup("EDITING", n ? "THE NOTE" : "NO NOTES HERE");
        return;
    }
    ui.nfocus = (uint8_t)clampi((int)(ui.nfocus > n ? n : ui.nfocus) + d, 0, (int)n);
    if (!ui.nfocus) {
        popup("EDITING", "ALL NOTES");
        return;
    }
    note_name(nb, clips[cur_clip()].ev[ix[ui.nfocus - 1u]].key);
    str_cpy(b, nb, sizeof b);
    cat(b, "  ", sizeof b);
    fmt_int(b + str_len(b), ui.nfocus);
    cat(b, " OF ", sizeof b);
    fmt_int(b + str_len(b), (int32_t)n);
    popup("ONE NOTE", b);
}

static void enc_clip(uint32_t k, int32_t d)      /* KNOBS: the events at the cursor (the grid's width), the length */
{
    int c = cur_clip();
    uint32_t i, t1 = ui.ccur + grid_t();
    char b[16];
    if (set.lane == L_AUTO && k < 3u) {          /* the AUTO lane: the target, its lock at the cursor */
        if (k == 0u) {
            ui.atgt = (uint8_t)clampi(ui.atgt + d, 0, NAUTO - 1);
            popup("AUTOMATE", AUTO_NAME[ui.atgt]);
        } else if (k == 1u)
            auto_lock(d);
        else
            popup("AUTO: STEP LENGTH", "1 STEP");
        return;
    }
    if (k == 2u && set.lane == L_DRUMS) {        /* KNOB 3 on drums: nothing (a hit has no length; one step each) */
        popup("DRUMS: STEP LENGTH", "1 STEP");
        return;
    }
    if (k == 2u) {                               /* KNOB 3: the entry length, and the notes at the cursor */
        ui.clen = (uint8_t)clampi(ui.clen + d, 1, 32);
        str_cpy(b, "x", sizeof b);
        fmt_int(b + 1, ui.clen);
        cat(b, " ", sizeof b);
        cat(b, GRID_NAME[ui.cgrid % NGRID], sizeof b);
        popup("STEP LENGTH", b);
    }
    if (c < 0)
        return;
    if (k == 3u) {                               /* KNOB 4: the clip's length in bars (its placement follows) */
        int p = cur_pl();
        clips[c].bars = (uint8_t)clampi((int)clips[c].bars + d, 1, MAXCLIPBARS);
        if (p >= 0 && arr.pl[set.lane][p].len < clips[c].bars &&
            pl_free_range(set.lane, arr.pl[set.lane][p].start, clips[c].bars, p))
            arr.pl[set.lane][p].len = clips[c].bars;
        if (ui.ccur >= clip_ticks(c))
            ui.ccur = (uint16_t)(clip_ticks(c) - grid_t());
        arr_gen++;
        dirty |= DIRTY_ARR;
        bars_text(b, clips[c].bars);
        popup("CLIP LENGTH", b);
    } else {
        int fo = focus_event(c);                 /* HOME+ALGO picked one note of the chord: only it, else all */
        for (i = 0; i < clips[c].n; i++) {
            ev_t *e = &clips[c].ev[i];
            if (!e->vel || e->tick < ui.ccur || e->tick >= t1 || (fo >= 0 && (int)i != fo))
                continue;
            if (k == 0u && set.lane != L_DRUMS) {   /* KNOB 1: transpose */
                e->key = (uint8_t)clampi(e->key + d, 0, 127);
                roll_follow(e->key);
                note_name(b, e->key);
                popup("NOTE", b);
            } else if (k == 1u) {                /* KNOB 2: velocity */
                e->vel = (uint8_t)clampi(e->vel + d * 4, 1, 127);
                popup_num("VELOCITY", e->vel, 0, 0);
            } else if (k == 2u && set.lane != L_DRUMS)
                e->len = (uint16_t)clampi((int)entry_len(), 1, (int)(clip_ticks(c) - e->tick));
        }
    }
    dirty |= DIRTY_CLIP(c);
    model_gen++;
}

static void enc_arr(uint32_t k, int32_t d)
{
    int p = cur_pl();
    place_t *pl = p < 0 ? 0 : &arr.pl[set.lane][p];
    char b[16];
    if (k == 0u) {                               /* KNOB 1: the placement's length (the clip loops in it) */
        if (!pl) {
            if (d > 0) {
                int c = clip_new(set.lane, 1);
                if (c >= 0 && pl_new(set.lane, (uint32_t)c, set.cursor, 1) < 0)
                    clips[c].used = 0;
                else if (c >= 0)
                    popup("NEW CLIP", "1 BAR");
            }
            return;
        }
        if (d > 0 && !pl_free_range(set.lane, pl->start, pl->len + (uint32_t)d, p))
            return;
        if ((int)pl->len + d < 1)
            return;
        pl->len = (uint8_t)((int)pl->len + d);
        bars_text(b, pl->len);
        popup("CLIP LENGTH", b);
    } else if (k == 1u) {                        /* KNOB 2: move it */
        int ns;
        if (!pl)
            return;
        ns = clampi((int)pl->start + d, 0, (int)(MAXBARS - pl->len));
        if (!pl_free_range(set.lane, (uint32_t)ns, pl->len, p))
            return;
        set.cursor = (uint8_t)clampi((int)set.cursor + ns - (int)pl->start, 0, MAXBARS - 1);
        pl->start = (uint8_t)ns;
        popup_num("MOVE CLIP TO BAR", ns + 1, 0, 0);
    } else if (k == 2u) {
        set.loop_a = (uint8_t)clampi((int)set.loop_a + d, 0, MAXBARS - 1);
        dirty |= DIRTY_SET;
        popup_num("LOOP START BAR", set.loop_a + 1, 0, 0);
        return;
    } else {
        set.loop_b = (uint8_t)clampi((int)set.loop_b + d, 0, MAXBARS);
        dirty |= DIRTY_SET;
        if (loop_on())
            popup_num("LOOP END AFTER BAR", set.loop_b, 0, 0);
        else
            popup("LOOP", "OFF");
        return;
    }
    arr_gen++;
    model_gen++;
    dirty |= DIRTY_ARR;
}

static void enc_sound(uint32_t k, int32_t d)     /* the Sound, FX and Scale views' knobs */
{
    const pdef_t *pd;
    uint8_t *v = param_ptr(k, &pd);
    if (!v)
        return;
    if (pd->kind == K_PSTYLE) {                  /* the filter only: the sound stays until SOUND or PRESETS moves it */
        ui.pstyle = (uint8_t)clampi((int)*v + d, 0, NSTYLE);
        popup("STYLE", pst_style_name(ui.pstyle));
        app_redraw = 1;
        return;
    }
    if (pd->kind == K_PSOUND) {                  /* the next sounds of the style (each one loaded as it is passed) */
        for (; d; d += d > 0 ? -1 : 1)
            pst_step(d);
        return;
    }
    *v = (uint8_t)clampi((int)*v + d, 0, pd->max);
    if (ui.view == V_SOUND && set.lane != L_DRUMS && v == &snd.syn[set.lane - 1u][SP_ENGINE]) {
        snd_engine(snd.syn[set.lane - 1u], *v);   /* another engine: its own parameters from their defaults */
        popup("ENGINE", ENG_NAME[*v % NENG]);
        app_redraw = 1;
    }
    dirty |= ui.view == V_SOUND ? DIRTY_SND : DIRTY_SET;
}

static void enc_mix(uint32_t k, int32_t d)
{
    char t[24], b[8];
    static const char *const WHAT[4] = {" LEVEL", " PAN", " MUTE", " SOLO"};
    if (ui.msel < NSLN) {
        uint32_t l = ui.msel;
        str_cpy(t, LANE_NAME[l], sizeof t);
        if (k == 0u) {
            set.lvl[l] = (uint8_t)clampi(set.lvl[l] + d * 2, 0, 127);
            auto_live(AT_LVL0 + l, set.lvl[l]);
        } else if (k == 1u)
            set.pan[l] = (uint8_t)clampi(set.pan[l] + d * 2, 0, 127);
        else if (k == 2u)
            set.mute[l] = d > 0;
        else
            set.solo[l] = d > 0;
        dirty |= DIRTY_SET;
        cat(t, WHAT[k], sizeof t);
        if (k == 0u)
            fmt_int(b, set.lvl[l]);
        else if (k == 1u)
            pan_text(b, set.pan[l]);
        else
            str_cpy(b, (k == 2u ? set.mute[l] : set.solo[l]) ? "ON" : "OFF", sizeof b);
        popup(t, b);
    } else {
        uint32_t dr = ui.msel - NSLN;
        if (k > 1u)
            return;
        str_cpy(t, DRUM_NAME[dr], sizeof t);
        cat(t, WHAT[k], sizeof t);
        if (k == 0u) {
            snd.drum[dr][DP_LEVEL] = (uint8_t)clampi(snd.drum[dr][DP_LEVEL] + d * 2, 0, 127);
            fmt_int(b, snd.drum[dr][DP_LEVEL]);
        } else {
            snd.drum[dr][DP_PAN] = (uint8_t)clampi(snd.drum[dr][DP_PAN] + d * 2, 0, 127);
            pan_text(b, snd.drum[dr][DP_PAN]);
        }
        dirty |= DIRTY_SND;
        popup(t, b);
    }
}

static void enc_global(int32_t d)
{
    switch (ui.gsel) {
    case 0: set.bpm = (uint8_t)clampi(set.bpm + d, 40, 240); break;
    case 1: {                                    /* the song's meter, in METER_ORDER: the ISR moves the playhead */
        int o = 0, i;
        for (i = 0; i < (int)NMETER; i++)
            if (METER_ORDER[i] == set.meter)
                o = i;
        set.meter = METER_ORDER[clampi(o + d, 0, NMETER - 1)];
        meter_now();
        model_gen++;
        break;
    }
    case 2: set.swing = (uint8_t)clampi(set.swing + d, 50, 75); break;
    case 3: set.quant = (uint8_t)clampi(set.quant + d, 0, NQ - 1); break;
    case 4: set.metro = d > 0; break;
    case 5: set.countin = d > 0; break;
    case 6: set.clock = (uint8_t)clampi(set.clock + d, 0, NCLK - 1); break;
    case 7: set.notes_out = d > 0; break;
    case 8: set.key_vel = (uint8_t)clampi(set.key_vel + d * 2, 1, 127); break;
    case GR_BT: enc_bt(d); break;
    case GR_BTDEV: enc_btdev(d); return;         /* (not a setting: nothing to save) */
    case GR_UHOST: enc_uhost(d); break;
    default: set.keyoff = d < 0; break;          /* KEY LIGHT: GLOW (the default) or LIT ONLY */
    }
    dirty |= DIRTY_SET;
}

static void encoders(void)
{
    int32_t sel = panel_enc(EN_SELECT), alg = panel_enc(EN_ALGO), pre = panel_enc(EN_PRESET), kd[4];
    uint32_t k;
    for (k = 0; k < 4u; k++)
        kd[k] = panel_enc(EN_K1 + k);
    pfx_encoders(kd);                            /* with HOME held the knobs are the performance FX (used up) */
    if (ui.songs) {
        int32_t m = sel + alg + kd[0];
        if (m) {
            ui.ssel = (uint8_t)clampi(ui.ssel + m, 0, (int)srow_n() - 1);
            ui.s_arm = 0;
        }
        return;
    }
    if (ui.global) {
        if (sel)
            ui.gsel = (uint8_t)clampi(ui.gsel + sel, 0, NGROWS - 1);
        for (k = 0; k < 4u; k++)
            if (kd[k])
                enc_global(kd[k]);
        return;
    }
    switch (ui.view) {
    case V_TBL:
        if (sel)
            ui.tsel = (uint8_t)clampi(ui.tsel + sel, 0, NSLOT - 1);
        if (alg && ui.sr_on != 1u) {             /* (a slot's take keeps its lane) */
            set.lane = (uint8_t)clampi(set.lane + alg, 0, NLANES - 1);
            dirty |= DIRTY_SET;
        }
        for (k = 0; k < 4u; k++)
            if (kd[k])
                enc_table(k, kd[k]);
        break;
    case V_ARR:
        if (sel)
            set.cursor = (uint8_t)clampi(set.cursor + sel, 0, MAXBARS - 1);
        if (alg)
            set.lane = (uint8_t)clampi(set.lane + alg, 0, NLANES - 1);
        pre = zoom_step(pre);
        if (pre)
            arr_zoom(pre);
        for (k = 0; k < 4u; k++)
            if (kd[k])
                enc_arr(k, kd[k]);
        if (sel | alg | pre)
            dirty |= DIRTY_SET;
        break;
    case V_CLIP:
        if (sel) {
            cursor_step(sel);
            ui.nfocus = 0;                       /* (a new card: all its notes again) */
        }
        if (alg && panel_held(B_HOME) && set.lane != L_AUTO && set.lane != L_DRUMS) {   /* HOME+ALGO: the note the knobs edit */
            ui.combo_used = 1;
            focus_step(alg);
            alg = 0;
        }
        if (alg) {                               /* the grid; the cursor onto it */
            ui.cgrid = (uint8_t)clampi(ui.cgrid + alg, 0, NGRID - 1);
            ui.ccur = (uint16_t)(ui.ccur / grid_t() * grid_t());
            popup("GRID", GRID_NAME[ui.cgrid]);
        }
        pre = zoom_step(pre);
        if (pre) {                               /* the zoom: (a synth's note cards,) 1 beat .. 8 bars, soft steps */
            int was_cards = cards_on();
            int z = (!STEP_LANE() ? (ui.roll ? ui.cspan + 1 : 0) : ui.cspan) + pre;
            clip_zoom_start();
            if (!STEP_LANE()) {
                z = clampi(z, 0, NZC);
                ui.roll = (uint8_t)(z > 0);
                ui.cspan = (uint8_t)(z > 0 ? z - 1 : 0);
            } else
                ui.cspan = (uint8_t)clampi(z, 0, NZC - 1);
            if (was_cards != cards_on()) {       /* cards <-> roll: another layout, no glide */
                app_redraw = 1;
                clip_view_reset();
            }
        }
        for (k = 0; k < 4u; k++)
            if (kd[k])
                enc_clip(k, kd[k]);
        break;
    case V_SOUND:
    case V_FX:
    case V_SCL:
    case V_ARP:
        if (sel) {
            if (ui.view == V_FX)
                ui.fpage = (uint8_t)clampi(ui.fpage + sel, 0, NFXPAGE - 1);
            else if (ui.view == V_ARP)
                ui.apage = (uint8_t)clampi(ui.apage + sel, 0, 1);
            else if (ui.view == V_SCL)
                ui.lpage = (uint8_t)clampi(ui.lpage + sel, 0, 1);
            else if (set.lane == L_DRUMS)
                ui.dpage = (uint8_t)clampi(ui.dpage + sel, 0, NDPAGE - 1);
            else
                spage_move(sel);
        }
        if (alg) {
            if (ui.view == V_FX || ui.view == V_SCL)
                set.lane = (uint8_t)clampi(set.lane + alg, 0, NSLN - 1);
            else if (ui.view == V_ARP)
                set.lane = (uint8_t)clampi(set.lane + alg, 1, NSLN - 1);   /* the synth lanes */
            else if (set.lane == L_DRUMS)
                set.drum = (uint8_t)clampi(set.drum + alg, 0, NDRUM - 1);
        }
        if (pre && ui.view == V_SCL && page_now() == 1u)
            chord_learn();                       /* the keys held: the MEMORY shape */
        if (pre && ui.view == V_SOUND) {
            if (set.lane != L_DRUMS) {           /* the synth lanes: on within the PRESET page's style */
                pst_step(pre);
            } else {
                uint32_t n = NKIT;
                char t[24];                      /* "KIT 3 / 10": where it is in the list */
                snd_load_preset(set.lane, (snd.preset[set.lane] + n + (uint32_t)(pre > 0 ? 1 : -1)) % n);
                str_cpy(t, "KIT ", sizeof t);
                fmt_int(t + str_len(t), (int32_t)snd.preset[set.lane] + 1);
                cat(t, " / ", sizeof t);
                fmt_int(t + str_len(t), (int32_t)n);
                popup(t, KIT_NAME[snd.preset[set.lane]]);
                dirty |= DIRTY_SND;
            }
        }
        for (k = 0; k < 4u; k++)
            if (kd[k]) {
                enc_sound(k, kd[k]);
                ui.kf = (uint8_t)k;
                ui.kf_t = fm1_ms ? fm1_ms : 1u;
            }
        break;
    default:
        if (sel)
            ui.msel = (uint8_t)clampi(ui.msel + sel, 0, NSLN + NDRUM - 1);
        for (k = 0; k < 4u; k++)
            if (kd[k])
                enc_mix(k, kd[k]);
        break;
    }
}

/* ------------------------------------------------------ songs: actions --- */
static void songs_open(void)
{
    lib_scan();
    lib_compact();
    ui.s_need = (uint8_t)lib_blocks();
    ui.songs = 1;
    ui.s_arm = 0;
    ui.s_save = 0;
    ui.ssel = (uint8_t)srow_of(set.song);
    ui.pop_until = 0;
    app_redraw = 1;
}

/* SAVE: the loader, to pick where the song goes (a second SAVE stores it there, songs_button). The cursor starts on
 * the song's own row when it is a library song, else on NEW SONG; with the library full (no NEW row) on the first
 * song, which asks before it is stored over. */
static void songs_open_save(void)
{
    uint32_t n;
    songs_open();
    ui.s_save = 1;
    n = srow_n();
    if (set.song && srow_of(set.song))
        return;
    if (srow_song(n - 1u) == 0)
        ui.ssel = (uint8_t)(n - 1u);
    else if (n > 1u) {
        ui.ssel = 1;
        toast("NO FREE SLOT: STORE OVER ONE");
    }
}

static void songs_close(void)
{
    ui.songs = 0;
    ui.s_save = 0;
    ui.s_arm = 0;
    ui.pop_until = 0;
    app_redraw = 1;
}

static int songs_ask(uint32_t what, const char *q, const char *again)   /* 1: asked (wait for the second press) */
{
    if (ui.s_arm == what && ui.s_arm_row == ui.ssel && fm1_ms - ui.s_arm_t < 3000u) {
        ui.s_arm = 0;
        return 0;
    }
    ui.s_arm = (uint8_t)what;
    ui.s_arm_row = ui.ssel;
    ui.s_arm_t = fm1_ms;
    popup(q, again);
    ui.pop_until = fm1_ms + 3000u;
    return 1;
}

static void songs_loaded(const char *msg)        /* a song in memory now: the Arrangement on it, from the top */
{
    uint32_t l;
    ui.a0t = 0;
    ui.avis16 = ARR_VIS16[set.zoom % NZA];
    ui.copy_clip = -1;
    for (l = 0; l < NLANES; l++)
        ui.take_pl[l] = -1;
    songs_close();
    set_view(V_ARR);
    sparkle(msg);
}

static void dump_start(void);

static void songs_button(uint32_t b)             /* a button in the loader */
{
    int k = srow_song(ui.ssel);
    char t[32];
    if (b == B_ARP) {
        songs_close();
        return;
    }
    if (ui.sx_on) {
        toast("SENDING: WAIT A MOMENT");
        return;
    }
    if (b == B_EDIT) {                           /* load */
        if (k < 0) {
            if (songs_ask(1, "LOAD THE DEMO SONG?", "EDIT AGAIN"))
                return;
            sq.stop_req = 1;
            demo_song();
            songs_loaded("DEMO LOADED: PLAY!");
        } else if (k == 0) {
            if (songs_ask(1, "START A NEW SONG?", "EDIT AGAIN"))
                return;
            sq.stop_req = 1;
            song_new();
            pfx_all_off();
            songs_loaded("NEW SONG");
        } else {
            song_name(t, (uint32_t)k);
            cat(t, "?", sizeof t);
            if (songs_ask(1, dirty ? "LOAD IT? UNSAVED CHANGES GO" : "LOAD THIS SONG?", "EDIT AGAIN"))
                return;
            sq.stop_req = 1;
            if (lib_load((uint32_t)k) == -1) {
                toast("NO SUCH SONG");
                return;
            }
            song_name(t, (uint32_t)k);
            cat(t, lr.err ? " (DAMAGED)" : " LOADED", sizeof t);
            songs_loaded(t);
        }
    } else if (b == B_SAVE) {                    /* save: the song in memory here, and as the working song */
        uint32_t to = k > 0 ? (uint32_t)k : lib_new_number();
        int r, w;
        if (k < 0) {
            toast("THE DEMO IS BUILT IN");
            return;
        }
        if (!to) {
            toast("ALL 17 SONG NUMBERS USED");
            return;
        }
        /* over another song: asked first; over its own (the song came from there) or on NEW: at once */
        if (k > 0 && (uint32_t)k != set.song && songs_ask(2, "STORE OVER THIS SONG?", "SAVE AGAIN"))
            return;
        r = lib_store(to);
        w = model_save();                        /* the working song too (power-on loads it): even if r failed */
        ui.s_need = (uint8_t)lib_blocks();
        if (w)
            toast("SAVE FAILED");
        else if (r)
            toast(r == -1 ? "SAVED. NO SPACE FOR A SONG COPY" : "SAVED. SONG COPY FAILED");
        else {
            ui.ssel = (uint8_t)srow_of(to);
            if (ui.s_save)                       /* (SAVE opened it: back to work) */
                songs_close();
            song_name(t, to);
            cat(t, " SAVED", sizeof t);
            sparkle(t);
        }
    } else if (b == B_REC) {                     /* delete */
        if (k <= 0) {
            toast(k < 0 ? "THE DEMO IS BUILT IN" : "PICK A SONG TO DELETE");
            return;
        }
        if (songs_ask(3, "DELETE THIS SONG?", "REC AGAIN"))
            return;
        if (lib_delete((uint32_t)k))
            toast("DELETE FAILED");
        else {
            ui.ssel = (uint8_t)clampi(ui.ssel, 0, (int)srow_n() - 1);
            toast("SONG DELETED");
        }
    } else if (b == B_SEQ)
        dump_start();
}

/* SEQ in the loader: the song in memory to the USB host as one SysEx message, for OpenMelodies SongMaker:
 *   F0 7D 'C' 'B' 'X' 01  len (3 bytes, 7 bits each, low first)  data  sum  F7
 * data: the song stream (song_stream) in groups of up to 7 bytes, each group a byte of their top bits (bit i: the
 * i-th byte's) then their low 7 bits; sum: the stream's bytes added, & 0x7F. 0x7D is the id for non-commercial use.
 * The main loop makes it a window at a time (the stream again each frame, the part not sent yet copied out) into
 * the ring the audio ISR sends from (sysex_block, dbx_seq.c: a few packets a block, as room in the USB ring allows),
 * so a song of any size goes without a buffer of its size; 2 s without progress (no USB host listening) stops it. */
#define DUMPWIN 224u               /* stream bytes a frame: 32 groups of 7 */
static uint8_t dump_win[DUMPWIN];
static uint32_t dump_win_at, dump_win_n, dump_pos;

static void dump_sink(const uint8_t *p, uint32_t n)   /* the stream's bytes in [dump_win_at, + dump_win_n) to dump_win */
{
    uint32_t a = dump_pos, e = dump_pos + n, lo = dump_win_at, hi = dump_win_at + dump_win_n;
    if (e > lo && a < hi) {
        uint32_t from = a > lo ? a : lo, to = e < hi ? e : hi;
        memcpy(dump_win + (from - lo), p + (from - a), to - from);
    }
    dump_pos = e;
}

static int dump_push(uint8_t v)                    /* a byte into the ISR's ring (the caller checked room) */
{
    dumpq[dumpq_w % DUMPQ] = v;
    RING_PUBLISH();
    dumpq_w++;
    return 1;
}

static uint32_t dump_room(void) { return DUMPQ - (dumpq_w - dumpq_r); }

static void dump_start(void)
{
    static const uint8_t HEAD[6] = {0xF0, 0x7D, 'C', 'B', 'X', 1};
    uint32_t i;
    lib_compact();
    memset(&lw, 0, sizeof lw);
    lw.count = 1;
    song_stream();
    ui.sx_total = lw.size;
    ui.sx_done = 0;
    ui.sx_sum = 0;
    ui.sx_pct = 0;
    ui.sx_t = fm1_ms;
    ui.sx_r = dumpq_r;
    if (sq.playing)
        sq.stop_req = 1;                         /* (no notes inside the message: transport stopped, notes held back) */
    dump_active = 1;
    for (i = 0; i < 6u; i++)
        dump_push(HEAD[i]);
    dump_push((uint8_t)(ui.sx_total & 0x7Fu));
    dump_push((uint8_t)(ui.sx_total >> 7 & 0x7Fu));
    dump_push((uint8_t)(ui.sx_total >> 14 & 0x7Fu));
    ui.sx_on = 1;
}

static void dump_frame(void)                       /* the next window of the song into the ring */
{
    uint32_t want, g, i;
    if (ui.sx_tail && dumpq_r == dumpq_w) {
        ui.sx_tail = 0;
        dump_active = 0;
    }
    if (!ui.sx_on)
        return;
    if (dumpq_r != ui.sx_r) {
        ui.sx_r = dumpq_r;
        ui.sx_t = fm1_ms;
    } else if (fm1_ms - ui.sx_t > 2000u) {
        ui.sx_on = 0;
        dump_active = 0;
        dumpq_w = dumpq_r;                           /* (what is left goes: the ISR only reads the ring) */
        toast("SEND STOPPED: NO USB HOST");
        return;
    }
    if (ui.sx_done >= ui.sx_total) {             /* the end, once the data is all in */
        if (dump_room() >= 2u) {
            dump_push((uint8_t)(ui.sx_sum & 0x7Fu));
            dump_push(0xF7);
            ui.sx_on = 0;
            ui.sx_pct = 100;
            ui.sx_tail = 1;                      /* dump_active off once the ISR has sent it all */
            sparkle("SONG SENT");
        }
        return;
    }
    g = dump_room() / 8u;
    if (!g)
        return;
    want = g * 7u > DUMPWIN ? DUMPWIN : g * 7u;
    if (want > ui.sx_total - ui.sx_done)
        want = ui.sx_total - ui.sx_done;
    dump_win_at = ui.sx_done;
    dump_win_n = want;
    dump_pos = 0;
    memset(&lw, 0, sizeof lw);
    lw.sink = dump_sink;
    song_stream();
    for (i = 0; i < want; i += 7u) {
        uint32_t n = want - i < 7u ? want - i : 7u, j, top = 0;
        for (j = 0; j < n; j++) {
            top |= (uint32_t)(dump_win[i + j] >> 7) << j;
            ui.sx_sum += dump_win[i + j];
        }
        dump_push((uint8_t)top);
        for (j = 0; j < n; j++)
            dump_push(dump_win[i + j] & 0x7Fu);
    }
    ui.sx_done += want;
    ui.sx_pct = (uint8_t)(ui.sx_done * 100u / (ui.sx_total ? ui.sx_total : 1u));
}

/* HOME+SCL twice in the Clip view: the bar the cursor is in is emptied (every event that starts in it goes, and a
 * note from before it that runs on into it ends where the bar starts), the rest of the clip stays. Asked first: it is
 * the one edit here that takes many notes at once. */
static void clip_clear_bar(void)
{
    int c = cur_clip();
    uint32_t b, t0, t1, i, n = 0;
    clip_t *k;
    if (ui.view != V_CLIP || c < 0) {
        toast("OPEN A CLIP FIRST");
        return;
    }
    b = ui.ccur / TPB;
    if (!ui.clr_armed || fm1_ms - ui.clr_t >= 3000u) {
        char t[24];
        ui.clr_armed = 1;
        ui.clr_t = fm1_ms;
        str_cpy(t, "CLEAR BAR ", sizeof t);
        fmt_int(t + str_len(t), (int32_t)b + 1);
        cat(t, "?", sizeof t);
        popup(t, "HOME+SCL AGAIN");
        ui.pop_until = fm1_ms + 3000u;
        return;
    }
    ui.clr_armed = 0;
    k = &clips[c];
    t0 = b * TPB;
    t1 = t0 + TPB;
    undo_touch((uint32_t)c, 0);
    for (i = 0; i < k->n; i++) {
        ev_t *e = &k->ev[i];
        if (!e->vel)
            continue;
        if (e->tick >= t0 && e->tick < t1) {
            e->vel = 0;
            n++;
        } else if (k->lane != L_DRUMS && k->lane != L_AUTO && e->tick < t0 && (uint32_t)e->tick + e->len > t0) {
            e->len = (uint16_t)(t0 - e->tick);   /* (cut where the bar starts) */
            n++;
        }
    }
    clip_compact((uint32_t)c);
    undo.gen = model_gen;
    dirty |= DIRTY_CLIP((uint32_t)c);
    ui.entry_pending = 0;
    app_redraw = 1;
    if (n)
        toast("BAR CLEARED");
    else
        toast("BAR WAS EMPTY");
}

static void combo(uint32_t b)                    /* HOME held + b */
{
    int p = cur_pl();
    ui.combo_used = 1;
    if (ui.songs && b != B_ARP && b != B_LFO)
        return;                                  /* (the loader is up: its own buttons only) */
    if (b == B_ENV) {                            /* the performance FX, all off (any view) */
        pfx_all_off();
        return;
    }
    if (b == B_SCL) {                            /* the Clip view: clear the cursor's bar */
        clip_clear_bar();
        return;
    }
    if (b == B_FX) {                             /* THE TABLE, open and close */
        set_view(ui.view == V_TBL ? V_ARR : V_TBL);
        return;
    }
    if (ui.view == V_TBL && b != B_LFO && b != B_ARP && b != B_EDIT) {   /* its own (no clip edits from here) */
        if (b == B_REC)
            tb_capture();
        else if (b == B_SAVE)
            tb_clear();
        return;
    }
    if (b == B_LFO) {                            /* the metronome, from any view */
        set.metro = !set.metro;
        dirty |= DIRTY_SET;
        if (set.metro)
            sparkle("CLICK ON");
        else
            toast("CLICK OFF");
        return;
    }
    if (b == B_OCTDN) {
        clip_split_here();
    } else if (b == B_OCTUP) {
        clip_glue_next();
    } else if (b == B_SEQ) {
        if (p < 0) {
            toast("NO CLIP HERE TO COPY");
            return;
        }
        ui.copy_clip = (int16_t)(arr.pl[set.lane][p].clip - 1u);
        ui.copy_len = arr.pl[set.lane][p].len;
        toast("CLIP COPIED");
    } else if (b == B_PLAY) {
        if (ui.copy_clip < 0)
            toast("COPY A CLIP FIRST: HOME+SEQ");
        else if (clips[ui.copy_clip].lane != set.lane || !clips[ui.copy_clip].used)
            toast("THAT CLIP IS ON ANOTHER LANE");
        else if (pl_new(set.lane, (uint32_t)ui.copy_clip, set.cursor, (uint32_t)ui.copy_len) < 0)
            toast("NO ROOM HERE");
        else
            sparkle("PASTED (LINKED)");
    } else if (b == B_REC) {
        int c;
        if (p < 0)
            return;
        c = (int)arr.pl[set.lane][p].clip - 1;
        if (clip_users((uint32_t)c) < 2) {
            toast("ALREADY UNIQUE");
            return;
        }
        c = clip_clone((uint32_t)c);
        if (c < 0) {
            toast("ALL 64 CLIPS USED");
            return;
        }
        arr.pl[set.lane][p].clip = (uint8_t)(c + 1);
        arr_gen++;
        model_gen++;
        dirty |= DIRTY_ARR;
        toast("MADE UNIQUE");
    } else if (b == B_EDIT) {                    /* a new song (asked first); in the Mixer and FX views: their reset */
        uint32_t l;
        int fx = ui.view == V_FX, mx = ui.view == V_MIX;
        if (!ui.new_armed || fm1_ms - ui.new_t >= 3000u) {
            ui.new_armed = 1;
            ui.new_t = fm1_ms;
            popup(mx ? "RESET MIXER?" : fx ? "RESET ALL FX?" : "NEW SONG?", "HOME+EDIT AGAIN");
            ui.pop_until = fm1_ms + 3000u;
            return;
        }
        ui.new_armed = 0;
        if (mx || fx) {                          /* levels 100, centre, no mute or solo (and the performance FX
                                                  * off) / the delay, reverb, lane FX and sends at their defaults */
            if (mx) {
                mix_reset();
                pfx_all_off();
            } else
                fx_reset();
            dirty |= DIRTY_SET;
            app_redraw = 1;
            sparkle(mx ? "MIXER RESET" : "FX RESET");
            return;
        }
        sq.stop_req = 1;
        song_new();
        pfx_all_off();
        ui.a0t = 0;
        ui.copy_clip = -1;
        for (l = 0; l < NLANES; l++)
            ui.take_pl[l] = -1;
        set_view(V_ARR);
        sparkle("SONG CLEARED");
    } else if (b == B_ARP) {                     /* the song loader (the demo is its first row) */
        if (ui.songs)
            songs_close();
        else
            songs_open();
    } else if (b == B_SAVE) {
        if (p < 0) {
            toast("NO CLIP HERE TO DELETE");
            return;
        }
        if (!ui.del_armed || fm1_ms - ui.del_t >= 3000u) {
            ui.del_armed = 1;
            ui.del_t = fm1_ms;
            popup("DELETE THIS CLIP?", "SAVE AGAIN");
            ui.pop_until = fm1_ms + 3000u;
            return;
        }
        ui.del_armed = 0;
        pl_delete(set.lane, (uint32_t)p);
        if (ui.view == V_CLIP)
            set_view(V_ARR);
        toast("CLIP DELETED");
    }
}

static void buttons(void)
{
    uint32_t now = fm1_in.buttons, pressed = now & ~ui.last_buttons, released = ui.last_buttons & ~now, b;
    ui.last_buttons = now;
    if (pressed && ui.splash) {                  /* any press ends the splash */
        ui.splash = 0;
        sq.sfx_req = 0;
        app_redraw = 1;
    }
    /* GLO: held = Global, a tap = the Mixer */
    if (pressed & panel_mask(B_GLO))
        ui.glo_t = fm1_ms;
    if (panel_held(B_GLO) && !ui.global && fm1_ms - ui.glo_t >= HOLD_MS) {
        ui.global = 1;
        ui.pop_until = 0;
        app_redraw = 1;
    }
    if (released & panel_mask(B_GLO)) {
        if (ui.global)
            ui.global = 0;
        else {
            ui.view = (uint8_t)(ui.view == V_MIX ? back_view() : V_MIX);
            ui.tb_ed = 0;                        /* (not through set_view: the slot's clip let go here too) */
        }
        ui.pop_until = 0;
        app_redraw = 1;
    }
    /* HOME: a tap = the Arrangement (from the Arrangement: THE TABLE, and back), held = this view's help, with
     * another button = a combination */
    if (pressed & panel_mask(B_HOME)) {
        ui.combo_used = 0;
        ui.home_t = fm1_ms;
    }
    if (panel_held(B_HOME) && !ui.help && !ui.combo_used && fm1_ms - ui.home_t >= HELP_MS) {
        ui.help = 1;
        ui.pop_until = 0;
        app_redraw = 1;
    }
    if (released & panel_mask(B_HOME)) {
        if (ui.help) {
            ui.help = 0;
            app_redraw = 1;
        } else if (!ui.combo_used && ui.songs)
            songs_close();
        else if (!ui.combo_used)                 /* the two modes in turn; from a menu, back to its mode */
            set_view(ui.view == V_ARR ? V_TBL : ui.view == V_TBL ? V_ARR : back_view());
    }
    for (b = 0; b < NB; b++) {
        if (!(pressed & panel_mask(b)) || b == B_GLO || b == B_HOME)
            continue;
        if (panel_held(B_HOME) &&
            (b == B_SEQ || b == B_PLAY || b == B_REC || b == B_SAVE || b == B_OCTDN || b == B_OCTUP ||
             b == B_ARP || b == B_LFO || b == B_EDIT || b == B_FX ||
             b == B_ENV || b == B_SCL)) {
            if (ui.help) {
                ui.help = 0;
                app_redraw = 1;
            }
            combo(b);
            continue;
        }
        if (ui.songs && b != B_PLAY) {           /* the loader's buttons (PLAY still plays) */
            songs_button(b);
            continue;
        }
        switch (b) {
        case B_PLAY:
            if (sq.playing)
                sq.stop_req = 1;
            else {
                sq.start_tick = (uint32_t)set.cursor * TPB;   /* from the cursor (the Clip view: its cursor) */
                if (ui.view == V_CLIP && cur_pl() >= 0)
                    sq.start_tick += ui.ccur % TPB;
                sq.play_req = 1;
            }
            break;
        case B_REC:
            if (ui.sr_on == 1u)
                tb_slot_rec_end();               /* THE TABLE: a slot's take ends (and REC goes off) */
            if (fm1_ms - ui.rec_tap_t < DTAP_MS) {
                undo_take();
                ui.rec_tap_t = 0;
            } else
                ui.rec_tap_t = fm1_ms;
            sq.rec = !sq.rec;
            if (sq.rec) {
                uint32_t l;
                for (l = 0; l < NLANES; l++)
                    ui.take_pl[l] = -1;
            }
            break;
        case B_SEQ:                              /* THE TABLE: the slot's clip (a new one in an empty slot), and back */
            if (ui.view == V_TBL)
                tb_edit();
            else
                set_view(ui.view == V_CLIP ? (ui.tb_ed ? V_TBL : back_view()) : V_CLIP);
            break;
        case B_EDIT: set_view(ui.view == V_SOUND ? back_view() : V_SOUND); break;
        case B_FX: set_view(ui.view == V_TBL ? V_ARR : ui.view == V_FX ? back_view() : V_FX); break;
        case B_SCL: set_view(ui.view == V_SCL ? back_view() : V_SCL); break;
        case B_ENV:
        case B_LFO:
            if (set.lane == L_DRUMS)
                ui.dpage = b == B_ENV ? 0 : 1;
            else
                ui.spage = b == B_ENV ? (ui.spage >= PG_AENV && ui.spage < PG_MENV ? ui.spage + 1 : PG_AENV)
                                      : (ui.spage == PG_LFO ? PG_LFO2 : PG_LFO);   /* AMP, FILT, MOD / LFO, LFO 2 */
            if (ui.view != V_SOUND)
                set_view(V_SOUND);
            else
                app_redraw = 1;
            break;
        case B_OCTDN:
        case B_OCTUP:
            if (ui.view == V_TBL && ui.sr_on != 1u) {   /* THE TABLE: stop the lane / every lane back */
                uint32_t l;
                if (b == B_OCTDN) {
                    tb_queue(set.lane, TB_STOP);
                    toast(sq.playing ? "LANE STOPS" : "STOPPED");
                } else {
                    for (l = 0; l < NLANES; l++)
                        tb_queue(l, TB_HOME);
                    toast("ALL BACK TO THE SONG");
                }
                break;
            }
            set.oct = (uint8_t)clampi(set.oct + (b == B_OCTUP ? 1 : -1), 0, 6);
            popup_num("OCTAVE", (int32_t)set.oct - 3, 1, 0);
            dirty |= DIRTY_SET;
            break;
        case B_SAVE:                             /* the loader, on the song's slot (or NEW): SAVE again saves */
            songs_open_save();
            break;
        case B_ARP:
            if (ui.view != V_ARP && (set.lane == L_DRUMS || set.lane == L_AUTO)) {
                set.lane = 1;                    /* the arp is a synth lane's */
                dirty |= DIRTY_SET;
            }
            set_view(ui.view == V_ARP ? back_view() : V_ARP);
            break;
        default: break;
        }
    }
}

static void keys(void)
{
    uint32_t now = fm1_in.notes, pressed = now & ~ui.last_notes, k;
    int entry = ui.view == V_CLIP && !ui.global && !ui.songs && !sq.playing;   /* stopped in the Clip view: step record */
    ui.last_notes = now;
    if (pressed && ui.splash) {
        ui.splash = 0;
        app_redraw = 1;
    }
    if (ui.view == V_TBL && !ui.global && !ui.songs && ui.sr_on != 1u) {   /* THE TABLE: the white keys launch */
        while (pressed) {
            int s;
            k = (uint32_t)__builtin_ctz(pressed);
            pressed &= pressed - 1u;
            s = step_of_key(k);
            if (s < 0 || s >= (int)NSLOT_PG)
                continue;
            if (panel_held(B_HOME)) {            /* HOME + a white key 1..8: that row of the page shown (the
                                                  * cursor's: rows 1..8 or 9..16) */
                s += (int)tb_page0();
                ui.combo_used = 1;
                if (ui.help) {
                    ui.help = 0;
                    app_redraw = 1;
                }
                tb_scene((uint32_t)s);
            } else if (s < (int)NLANES) {        /* white key 1..5: that lane's slot in the cursor's row (and the
                                                  * lane selected: OCT-, the knobs and a slot's take are its) */
                if (set.lane != (uint32_t)s) {
                    set.lane = (uint8_t)s;
                    dirty |= DIRTY_SET;
                }
                tb_launch_slot((uint32_t)s, ui.tsel);
            }
        }
        return;
    }
    while (pressed) {
        k = (uint32_t)__builtin_ctz(pressed);
        pressed &= pressed - 1u;
        if (set.lane == L_AUTO) {                /* any key: the target's lock at the cursor, in or out */
            if (entry)
                auto_toggle();
            continue;
        }
        if (set.lane == L_DRUMS) {
            int d = pad_of_key(k);
            if (d < 0)
                continue;
            set.drum = (uint8_t)d;
            if (entry)
                step_enter((uint32_t)d);
        } else {
            uint8_t nt[NCHORD];
            uint32_t n = chord_notes(set.lane, key_map[k], nt);   /* (a chord with the lane's CHORD on) */
            ui.last_note = (uint8_t)key_map[k];
            if (entry)
                step_enter_n(nt, n);
        }
    }
    if (ui.entry_pending && !now) {              /* the chord is complete: on to the next step */
        ui.entry_pending = 0;
        if (entry)
            entry_advance();
    }
}

static void leds(void)
{
    uint32_t k;
    int c = cur_clip();
#define LED(b, on) fm1_led_key(panel.btn[b], (on) ? 1 : 0)
    LED(B_PLAY, sq.playing);
    LED(B_REC, sq.rec);
    LED(B_HOME, ui.view == V_ARR || ui.view == V_TBL);
    LED(B_SEQ, ui.view == V_CLIP);
    LED(B_EDIT, ui.view == V_SOUND);
    LED(B_GLO, ui.view == V_MIX || ui.global);
    LED(B_SAVE, dirty != 0);
    LED(B_ENV, ui.view == V_SOUND && set.lane != L_DRUMS && ui.spage >= PG_AENV && ui.spage <= PG_MENV);
    LED(B_LFO, ui.view == V_SOUND && set.lane != L_DRUMS && (ui.spage == PG_LFO || ui.spage == PG_LFO2));
    LED(B_OCTDN, set.oct < 3u);
    LED(B_OCTUP, set.oct > 3u);
    LED(B_FX, ui.view == V_FX || ui.view == V_TBL);
    LED(B_SCL, ui.view == V_SCL || set.scale != SC_CHROM);
    LED(B_ARP, ui.songs || ui.view == V_ARP || (set.lane != L_DRUMS && set.lane < NSLN && set.arp[set.lane][ARP_ON]));
#undef LED
    for (k = 0; k < 14u; k++)                    /* the buttons glow too (KEY LIGHT), as the keys do: the whole
                                                  * panel can be found in the dark, the lit ones still stand out */
        fm1_led_key_dim(k, !set.keyoff);
    for (k = 0; k < NKEYS; k++) {
        int on = (int)(fm1_in.notes >> k & 1u);
        if (ui.view == V_CLIP && c >= 0) {       /* what is at the cursor lights its key */
            int key = set.lane == L_AUTO ? -1 : set.lane == L_DRUMS ? pad_of_key(k) : (int)key_map[k];
            if (key >= 0)
                on |= clip_find((uint32_t)c, ui.ccur, ui.ccur + grid_t(), key) >= 0;
        } else if (ui.view == V_SCL && set.scale != SC_CHROM && set.smode == SM_SNAP)
            on |= in_scale(KEY0 + k);            /* the Scale view: the keys in key lit */
        else if (ui.view == V_TBL && ui.sr_on != 1u) {   /* THE TABLE: keys 1..5 the cursor row's filled slots,
                                                          * lit steady (no blinking: the cards show what plays) */
            int l = step_of_key(k);
            if (l >= 0 && l < (int)NLANES && TBL(l, ui.tsel % NSLOT))
                on = 1;
        }
        fm1_led_key(14u + k, on);
        fm1_led_key_dim(14u + k, !set.keyoff);   /* every key glows under the lit ones (KEY LIGHT) */
    }
}

/* ------------------------------------------------------------ the MASTER pot --- */
/* The pot is the output level, as in Felucca (its master.c, fm1-base's APP_GAIN): read once a frame (a conversion
 * is a few µs), smoothed by 1/8 a frame in x16 fixed point (~0.13 s to settle; the ADC's last bit jitters), a dead
 * band of 24 at each end so fully down is silence and fully up is full level on any unit, then squared for an
 * audio taper (half way round ~ -12 dB). The result goes to the render as dsp_master_q12 (dbx_dsp.c), which ramps
 * to it across a block. `first` takes the reading as it is (boot: no fade from full to wherever the pot sits). */
static int32_t master_knob;              /* the pot, 0..1023 x 16 */

static void clock_follow(void)                   /* following a clock: its tempo as the song's (not stored) */
{
    uint32_t dt = sq.ext_dt, bpm;
    if (set.clock == CLK_INT || !dt)
        return;
    bpm = ((uint32_t)FS * 60u / 24u + dt / 2u) / dt;
    if (bpm >= 40u && bpm <= 240u)
        set.bpm = (uint8_t)bpm;
}

static void master_poll(int first)
{
    int32_t a = fm1_adc_read(FM1_ADC_MASTER), pos;
    if (a < 0)
        return;                                  /* the converter timed out: keep the last level */
    master_knob = first ? a * 16 : master_knob + (a * 16 - master_knob) / 8;
    pos = (master_knob / 16 - 24) * 4096 / (1023 - 48);
    pos = pos < 0 ? 0 : pos > 4096 ? 4096 : pos;
    dsp_master_q12 = (uint32_t)(pos * pos) >> 12;
    if (first || master_shown < 0)
        master_shown = pos;                      /* boot: where it sits, no gauge */
    else {
        int32_t d = pos - master_shown;
        if (d < 0)
            d = -d;
        if (d > (master_on() ? 8 : 48)) {        /* a turn (> ~1 % of the travel) wakes it; then it follows closely */
            master_shown = pos;
            master_t = fm1_ms ? fm1_ms : 1u;
        }
    }
}

/* ------------------------------------------------------------- the hooks --- */
static void app_init(void)
{
    uint32_t l;
    master_poll(1);
    ui_theme();
    model_load();
    key_map_build();
    memset(&ui, 0, sizeof ui);
    ui.splash = 1;
    ui.splash_t0 = fm1_ms;
    ui.roll_base = 57;                           /* A3 .. E4 on screen */
    ui.cgrid = 2;                                /* 1/16 */
    ui.cspan = 8;                                /* one bar across */
    ui.csp16 = (uint16_t)(span_goal() * 16u);
    ui.avis16 = ARR_VIS16[set.zoom % NZA];
    ui.azx = ui.czx = -1;
    ui.clen = 1;
    ui.last_note = 60;
    ui.copy_clip = -1;
    for (l = 0; l < NLANES; l++)
        ui.take_pl[l] = ui.pf_pl[l] = ui.pf_rest[l] = -1;
    seq_init();
    if (set.BUSTED) {                            /* the battery ran out last time: the card first, then forgotten */
        set.BUSTED = 0;
        store_save(SLOT_SET, APP_ID, &set, sizeof set);   /* (just loaded: nothing unsaved goes with it) */
        ui.busted = 1;
        draw_bust();
    } else
        draw_splash();
}

static void app_frame(void)
{
    int full;
    buttons();
    keys();
    encoders();
    auto_follow();                               /* (the AUTO lane: hands let go) */
    take_follow();                               /* (first: a new pass starts new takes before its notes go in) */
    table_follow();                              /* (a slot's take starts before its notes go in) */
    rec_drain();
    if (ui.take_end)
        take_trim();                             /* (a pass ended: its takes' empty bars at the end go) */
    master_poll(0);
    batt_poll();
    short_stack();
    clock_follow();
    dump_frame();
    bt_follow();
    uhost_follow();
    key_map_build();                             /* the octave or the scale may have moved */
    sq.lane = set.lane;
    sq.keys_play = ui.view != V_TBL || ui.sr_on == 1u;   /* THE TABLE: the keys launch (but play a slot's take) */
    sq.no_take = ui.view == V_TBL && !ui.sr_on;
    if (!fm1_led_anim_on())                      /* the power-on show has the LEDs until it ends */
        leds();
    if (ui.splash && ui.busted) {                /* the BUSTED card, then the opening from its start */
        if (fm1_ms - ui.splash_t0 < BUST_MS) {
            if (ui.busted == 1u) {
                sq.sfx_vel = 90;
                RING_PUBLISH();
                sq.sfx_req = 1u << 5;            /* a low tom */
                ui.busted = 2;
            }
            if (app_redraw) {
                app_redraw = 0;
                draw_bust();
            }
            return;
        }
        ui.busted = 0;
        ui.splash_t0 = fm1_ms;
        ui.splash_f = 0;
    }
    if (ui.splash) {                             /* the opening: a frame every ~33 ms */
        uint32_t t = fm1_ms - ui.splash_t0;
        if (t < SPLASH_MS) {
            if (splash_shot(t) + 1u != ui.splash_f || app_redraw) {
                ui.splash_f = splash_shot(t) + 1u;
                splash_sfx(splash_shot(t));
                app_redraw = 0;
                draw_splash();
            }
            return;
        }
        ui.splash = 0;
        sq.sfx_req = 0;                          /* (a hit the ISR has not taken yet is not played after it) */
        app_redraw = 1;
    }
    if (app_redraw)                              /* the platform drew with its own palette: ours again */
        ui_theme();
    full = app_redraw;
    app_redraw = 0;
    draw_frame(full);
}

static const char *app_fault_name(void) { return APP_NAME " CRASH"; }
