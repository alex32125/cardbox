/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Alex Wang */
/* Cardbox's data: the lanes, the sound parameters, the settings, the clips and the arrangement, and the records they
 * are kept in (store.c). Main loop code, except where noted: the audio ISR (dbx_seq.c) only reads this state, and the
 * edits here are ordered so a block that reads mid-edit sees the old or the new value, never a pointer out of range
 * (events are appended before the count moves, freed clips keep their events until reused).
 *
 * The song is an arrangement of NLANES lanes over MAXBARS bars of 4/4 at TPQ ticks per quarter. A lane holds
 * placements (a clip at a start bar for a length in bars, the clip looping inside it); a clip is a 1..8 bar loop of
 * events. Several placements may share a clip (linked: editing it edits all). */

#define NLANES 5u                /* DRUMS, SYN1..SYN4 */
#define L_DRUMS 0u
#define NDRUM 8u
#define NSYN 4u
#define TPQ 96u                  /* ticks per quarter: MIDI clock (24 PPQN) x 4 */
#define TPB (TPQ * 4u)           /* ticks per bar (4/4 only) */
#define T16 (TPQ / 4u)           /* ticks per 16th */
#define MAXBARS 128u
#define MAXCLIPBARS 8u
#define CLIPEV 126u              /* events per clip: 4 clips fill one 4 KB record (4 x 1012 = 4048 <= 4076) */
#define NCLIPS 64u
#define NPLACE 64u               /* placements per lane */

static const char *const LANE_NAME[NLANES] = {"DRUMS", "SYN 1", "SYN 2", "SYN 3", "SYN 4"};
static const char *const LANE_SHORT[NLANES] = {"DRM", "S1", "S2", "S3", "S4"};
/* the lanes are suits (the heist look, dbx_ui.c): the joker plays drums, spades, hearts, diamonds and clubs the synths,
 * a four-colour deck so no two share a colour. LANE_COL is each suit's bright tone on the dark table (dark text on it),
 * SUIT_INK its tone printed on a card's off-white face */
static const uint16_t LANE_COL[NLANES] = {RGB(212, 175, 90), RGB(237, 230, 214), RGB(224, 36, 46), RGB(76, 141, 255),
                                          RGB(47, 179, 107)};
static const uint16_t SUIT_INK[NLANES] = {RGB(184, 137, 46), RGB(11, 11, 13), RGB(200, 30, 39), RGB(31, 95, 209),
                                          RGB(23, 128, 74)};
static const char *const DRUM_NAME[NDRUM] = {"KICK", "SNARE", "CLAP", "CL HAT", "OP HAT", "LO TOM", "HI TOM", "RIM"};
static const char *const DRUM_SHORT[NDRUM] = {"BD", "SD", "CP", "CH", "OH", "LT", "HT", "RM"};
static const uint8_t DRUM_GM[NDRUM] = {36, 38, 39, 42, 46, 45, 50, 37};   /* MIDI in and out: the GM drum map */

/* ---------------------------------------------------------- parameters --- */
/* every sound parameter is a byte 0..max; kinds say how it is shown */
enum { K_NUM, K_BIP, K_WAVE, K_MODE, K_LFO, K_SEMI, K_ENGINE, K_FTYPE, K_MDEST, K_LDEST, K_RATIO, K_ONOFF, K_SUBOCT,
       K_CHOKE };
typedef struct {
    const char *name;
    uint8_t max, def, kind;
} pdef_t;

enum {
    DP_TUNE, DP_DECAY, DP_TONE, DP_LEVEL,
    DP_SNAP, DP_DRIVE, DP_PAN, DP_VELO,
    DP_SWEEP, DP_STIME, DP_NCOL, DP_CHOKE,
    DP_T2LVL, DP_T2PITCH,
    NDP
};
#define NDP_STORED 16u           /* room to grow in the record */
static const pdef_t DPAR[NDP] = {
    {"TUNE", 127, 64, K_BIP}, {"DECAY", 127, 64, K_BIP}, {"TONE", 127, 64, K_NUM}, {"LEVEL", 127, 100, K_NUM},
    {"SNAP", 127, 40, K_NUM}, {"DRIVE", 127, 0, K_NUM}, {"PAN", 127, 64, K_BIP}, {"VELO", 127, 64, K_NUM},
    {"SWEEP", 127, 64, K_BIP}, {"SWP TIME", 127, 64, K_BIP}, {"NOISE COL", 127, 64, K_BIP}, {"CHOKE", 3, 0, K_CHOKE},
    {"TONE 2", 127, 0, K_NUM}, {"T2 PITCH", 127, 64, K_BIP},
};
static const char *const CHOKE_NAME[4] = {"OFF", "A", "B", "C"};
static uint8_t drum_def(uint32_t d, uint32_t p)  /* the hats choke each other (group A) */
{
    return p == DP_CHOKE && (d == 3u || d == 4u) ? 1u : DPAR[p].def;
}

enum {
    SP_WAVE1, SP_WAVE2, SP_DETUNE, SP_COARSE,
    SP_MIX, SP_NOISE, SP_MODE, SP_GLIDE,
    SP_CUT, SP_RES, SP_FENV, SP_KEYTRK,
    SP_A, SP_D, SP_S, SP_R,
    SP_FA, SP_FD, SP_FS, SP_FR,
    SP_LSHAPE, SP_LRATE, SP_LPITCH, SP_LCUT,
    SP_LEVEL, SP_VELO, SP_PW, SP_LPW,
    /* version 2 */
    SP_ENGINE, SP_E1, SP_E2, SP_E3, SP_E4, SP_E5, SP_E6, SP_E7,   /* the engine and its own seven (ENG_PAR) */
    SP_FTYPE, SP_FDRIVE, SP_VCUT,
    SP_MA, SP_MD, SP_MAMT, SP_MDEST,
    SP_L2SHAPE, SP_L2RATE, SP_L2AMT, SP_L2DEST,
    NSP
};
#define NSP_OLD 28u              /* version 1's */
#define NSP_STORED 64u           /* room to grow in the record */
#define NEP 7u                   /* an engine's own parameters */
static const pdef_t SPAR[NSP] = {
    {"WAVE 1", 3, 0, K_WAVE}, {"WAVE 2", 3, 1, K_WAVE}, {"DETUNE", 127, 70, K_BIP}, {"COARSE", 48, 24, K_SEMI},
    {"OSC MIX", 127, 40, K_NUM}, {"NOISE", 127, 0, K_NUM}, {"MODE", 1, 0, K_MODE}, {"GLIDE", 127, 0, K_NUM},
    {"CUTOFF", 127, 80, K_NUM}, {"RESO", 127, 30, K_NUM}, {"ENV AMT", 127, 90, K_BIP}, {"KEY TRK", 127, 64, K_NUM},
    {"ATTACK", 127, 0, K_NUM}, {"DECAY", 127, 60, K_NUM}, {"SUSTAIN", 127, 90, K_NUM}, {"RELEASE", 127, 50, K_NUM},
    {"F ATTACK", 127, 0, K_NUM}, {"F DECAY", 127, 55, K_NUM}, {"F SUST", 127, 30, K_NUM}, {"F REL", 127, 50, K_NUM},
    {"LFO WAVE", 2, 0, K_LFO}, {"LFO RATE", 127, 60, K_NUM}, {"> PITCH", 127, 0, K_NUM}, {"> CUTOFF", 127, 0, K_NUM},
    {"LEVEL", 127, 100, K_NUM}, {"VELO", 127, 64, K_NUM}, {"PW", 127, 64, K_NUM}, {"> PW", 127, 0, K_NUM},
    {"ENGINE", 4, 0, K_ENGINE}, {"E1", 127, 0, K_NUM}, {"E2", 127, 0, K_NUM}, {"E3", 127, 0, K_NUM},
    {"E4", 127, 0, K_NUM}, {"E5", 127, 0, K_NUM}, {"E6", 127, 0, K_NUM}, {"E7", 127, 0, K_NUM},
    {"TYPE", 3, 0, K_FTYPE}, {"DRIVE", 127, 0, K_NUM}, {"VEL>CUT", 127, 0, K_NUM},
    {"M ATTACK", 127, 0, K_NUM}, {"M DECAY", 127, 50, K_NUM}, {"M AMOUNT", 127, 64, K_BIP}, {"M DEST", 3, 1, K_MDEST},
    {"LFO2 WAVE", 2, 0, K_LFO}, {"LFO2 RATE", 127, 70, K_NUM}, {"LFO2 AMT", 127, 0, K_NUM}, {"LFO2 DEST", 4, 1, K_LDEST},
};
static const char *const WAVE_NAME[4] = {"SAW", "SQUARE", "TRI", "SINE"};
static const char *const LFO_NAME[3] = {"TRI", "SQUARE", "S+H"};
static const char *const FTYPE_NAME[4] = {"LOW 2P", "HIGH", "BAND", "LOW 4P"};
static const char *const MDEST_NAME[4] = {"PITCH", "CUTOFF", "PW", "TIMBRE"};
static const char *const LDEST_NAME[5] = {"PITCH", "CUTOFF", "PW", "LEVEL", "TIMBRE"};

/* the engines: what makes the sound before the filter. Each has up to seven parameters of its own (SP_E1 ..), and
 * TIMBRE (a mod destination) moves its main one: ANALOG the osc mix, FM the index, PLUCK the damping, SUPERSAW the
 * spread, ORGAN the 4' drawbar */
enum { EN_ANALOG, EN_FM, EN_PLUCK, EN_SUPER, EN_ORGAN, NENG };
static const char *const ENG_NAME[NENG] = {"ANALOG", "FM", "PLUCK", "SUPERSAW", "ORGAN"};
static const pdef_t ENG_PAR[NENG][NEP] = {
    {{"SUB", 127, 0, K_NUM}, {"SUB OCT", 1, 0, K_SUBOCT}, {"SYNC", 1, 0, K_ONOFF}, {"RING", 127, 0, K_NUM},
     {"", 0, 0, 0}, {"", 0, 0, 0}, {"", 0, 0, 0}},
    {{"RATIO", 15, 1, K_RATIO}, {"INDEX", 127, 40, K_NUM}, {"IDX ENV", 127, 100, K_BIP}, {"FEEDBACK", 127, 0, K_NUM},
     {"FINE", 127, 64, K_BIP}, {"", 0, 0, 0}, {"", 0, 0, 0}},
    {{"RING", 127, 80, K_NUM}, {"BRIGHT", 127, 80, K_NUM}, {"PICK", 127, 30, K_NUM}, {"BODY", 127, 64, K_NUM},
     {"", 0, 0, 0}, {"", 0, 0, 0}, {"", 0, 0, 0}},
    {{"SPREAD", 127, 50, K_NUM}, {"CENTER", 127, 64, K_NUM}, {"SUB", 127, 0, K_NUM}, {"", 0, 0, 0},
     {"", 0, 0, 0}, {"", 0, 0, 0}, {"", 0, 0, 0}},
    {{"16'", 127, 90, K_NUM}, {"8'", 127, 127, K_NUM}, {"4'", 127, 60, K_NUM}, {"2'", 127, 30, K_NUM},
     {"PERC", 127, 40, K_NUM}, {"VIBRATO", 127, 30, K_NUM}, {"", 0, 0, 0}},
};
#define NRATIO 16u
static const char *const RATIO_NAME[NRATIO] = {"x0.5", "x1", "x1.5", "x2", "x2.5", "x3", "x3.5", "x4",
                                               "x5", "x6", "x7", "x8", "x9", "x10", "x12", "x14"};

/* the Sound view's pages of four (SELECT turns them; 0xFF: an empty cell) */
enum { PG_ENGINE, PG_ENGINE2, PG_OSC, PG_MIX, PG_FILTER, PG_FILTER2, PG_AENV, PG_FENV, PG_MENV, PG_LFO, PG_LFO2,
       PG_OUT, NSPAGE };
static const char *const SPAGE_NAME[NSPAGE] = {"ENGINE", "ENGINE 2", "OSC", "MIX", "FILTER", "FILTER 2",
                                               "AMP ENV", "FILT ENV", "MOD ENV", "LFO", "LFO 2", "OUTPUT"};
static const uint8_t SPAGE_P[NSPAGE][4] = {
    {SP_ENGINE, SP_E1, SP_E2, SP_E3}, {SP_E4, SP_E5, SP_E6, SP_E7}, {SP_WAVE1, SP_WAVE2, SP_DETUNE, SP_COARSE},
    {SP_MIX, SP_NOISE, SP_MODE, SP_GLIDE}, {SP_CUT, SP_RES, SP_FENV, SP_KEYTRK}, {SP_FTYPE, SP_FDRIVE, SP_VCUT, 0xFF},
    {SP_A, SP_D, SP_S, SP_R}, {SP_FA, SP_FD, SP_FS, SP_FR}, {SP_MA, SP_MD, SP_MAMT, SP_MDEST},
    {SP_LSHAPE, SP_LRATE, SP_LPITCH, SP_LCUT}, {SP_L2SHAPE, SP_L2RATE, SP_L2AMT, SP_L2DEST},
    {SP_LEVEL, SP_VELO, SP_PW, SP_LPW},
};
#define SPAGE_ENV PG_AENV
#define SPAGE_LFO PG_LFO
static const char *const DPAGE_NAME[4] = {"DRUM", "SHAPE", "SWEEP", "TONE 2"};
#define NDPAGE 4u

/* the sounds record (slot 1) */
#define SND_VER 2u               /* 2: 16 drum and 64 synth parameter bytes (1: 8 and 32) */
typedef struct {
    uint32_t ver;
    uint8_t drum[NDRUM][NDP_STORED];
    uint8_t syn[NSYN][NSP_STORED];
    uint8_t preset[NLANES];      /* the built-in preset each lane started from (its name on screen) */
} snd_t;
typedef struct {                 /* version 1, read back and converted */
    uint32_t ver;
    uint8_t drum[NDRUM][8];
    uint8_t syn[NSYN][32];
    uint8_t preset[NLANES];
} snd_v1_t;
static snd_t snd;

/* built-in starting sounds: 128 synth presets and 10 drum kits (NSPRESET, NKIT), written in tools/gen_presets.py
 * as changes over the defaults above; build/gen/dbx_presets.h is its output. Their numbers are stored (snd.preset):
 * the first 13 presets and 2 kits are the ones from before, unchanged, and new ones only ever go at the end. */
#include "dbx_presets.h"

static uint8_t sp_get(uint32_t lane, uint32_t p)          /* lane's parameter p (drum lane: the selected drum's) */
{
    return snd.syn[lane - 1u][p];
}

static void snd_engine(uint8_t *p, uint32_t e)   /* an engine, its own parameters at their defaults */
{
    uint32_t j;
    p[SP_ENGINE] = (uint8_t)(e % NENG);
    for (j = 0; j < NEP; j++)
        p[SP_E1 + j] = ENG_PAR[e % NENG][j].def;
}

static void snd_load_preset(uint32_t lane, uint32_t idx)   /* the defaults, the engine, then the preset's changes */
{
    uint32_t p, d, c;
    if (lane == L_DRUMS) {
        idx %= NKIT;
        for (d = 0; d < NDRUM; d++)
            for (p = 0; p < NDP; p++)
                snd.drum[d][p] = drum_def(d, p);
        for (c = KIT_AT[idx]; c < KIT_AT[idx + 1u]; c++)
            for (d = 0; d < NDRUM; d++)
                if (KIT_CH[c][0] == 0xFFu || KIT_CH[c][0] == d)
                    snd.drum[d][KIT_CH[c][1]] = KIT_CH[c][2];
    } else {
        uint8_t *s = snd.syn[lane - 1u];
        idx %= NSPRESET;
        for (p = 0; p < NSP; p++)
            s[p] = SPAR[p].def;
        snd_engine(s, SPRESET_ENG[idx]);
        for (c = SPRESET_AT[idx]; c < SPRESET_AT[idx + 1u]; c++)
            s[SPRESET_CH[c][0]] = SPRESET_CH[c][1];
    }
    snd.preset[lane] = (uint8_t)idx;
}

static void snd_defaults(void)
{
    uint32_t l;
    memset(&snd, 0, sizeof snd);
    snd.ver = SND_VER;
    snd_load_preset(L_DRUMS, 0);
    for (l = 0; l < NSYN; l++)
        snd_load_preset(l + 1u, l);              /* SYN1 bass, SYN2 lead, SYN3 pad, SYN4 pluck */
}

static void snd_check(void)                      /* after a load: version 1 converted, every value in range */
{
    uint32_t i, l;
    if (snd.ver == 1u) {
        static snd_v1_t o;
        memcpy(&o, &snd, sizeof o);
        snd_defaults();
        for (i = 0; i < NDRUM; i++)
            for (l = 0; l < 8u; l++)
                snd.drum[i][l] = o.drum[i][l];
        for (i = 0; i < NSYN; i++)
            for (l = 0; l < NSP_OLD; l++)
                snd.syn[i][l] = o.syn[i][l];
        memcpy(snd.preset, o.preset, sizeof snd.preset);
    } else if (snd.ver != SND_VER)
        snd_defaults();
    snd.ver = SND_VER;
    for (i = 0; i < NDRUM; i++)
        for (l = 0; l < NDP; l++)
            snd.drum[i][l] = snd.drum[i][l] > DPAR[l].max ? drum_def(i, l) : snd.drum[i][l];
    for (i = 0; i < NSYN; i++) {
        uint8_t *p = snd.syn[i];
        for (l = 0; l < NSP; l++)
            p[l] = p[l] > SPAR[l].max ? SPAR[l].def : p[l];
        for (l = 0; l < NEP; l++)
            if (p[SP_E1 + l] > ENG_PAR[p[SP_ENGINE]][l].max)
                p[SP_E1 + l] = ENG_PAR[p[SP_ENGINE]][l].def;
    }
    for (l = 0; l < NLANES; l++)
        snd.preset[l] = (uint8_t)(snd.preset[l] % (l == L_DRUMS ? NKIT : NSPRESET));
}

/* --------------------------------------------------------- settings --- */
enum { Q_8, Q_16, Q_32, Q_16T, Q_OFF, NQ };
static const char *const QUANT_NAME[NQ] = {"1/8", "1/16", "1/32", "1/16T", "OFF"};
static const uint8_t QUANT_TICKS[NQ] = {48, 24, 12, 16, 1};
enum { CLK_INT, CLK_USB, CLK_TRS, NCLK };
static const char *const CLOCK_NAME[NCLK] = {"INTERNAL", "USB", "TRS"};

#define SET_VER 3u               /* 3: zoom 0..24, four to each doubling: 1..64 bars across (2: 0..6, 1: 0..3 = 8..64) */
typedef struct {
    uint32_t ver;
    uint8_t bpm, swing, quant, metro;           /* 40..240, 50..75 %, Q_*, 0/1 */
    uint8_t countin, clock, notes_out, key_vel; /* 0/1, CLK_*, 0/1, 1..127 */
    uint8_t lane, drum, oct, zoom;              /* selected lane / drum, octave 0..6 (3 = 0), zoom 0..24 */
    uint8_t cursor, loop_a, loop_b, _r0;        /* cursor bar; loop bars [a, b), b <= a: no loop */
    uint8_t ch[NLANES];                         /* MIDI channel per lane, 0..15 */
    uint8_t lvl[NLANES], pan[NLANES], mute[NLANES], solo[NLANES];
    /* appended (a shorter, older record leaves these at their defaults) */
    uint8_t dly[4];                             /* the delay: DT_* time, feedback, tone, width (FXP_*) */
    uint8_t lfx[NLANES][4];                     /* per lane: delay send, drive, crush, lo-fi */
    uint8_t root, scale, smode, _r1;            /* scale lock: root 0..11 (C..B), SC_*, SM_* */
    uint8_t arp[NLANES][8];                     /* per lane (synths): ARP_* (dbx_seq.c) */
    uint8_t rev[4];                             /* the reverb: size, damp, width, _ (FXPAR[9..11]) */
    uint8_t rsend[NLANES];                      /* per lane: reverb send */
} set_t;

/* the FX and Scale views' parameters, in the order of their pages (dbx_ui.c) */
enum { DT_16, DT_8, DT_8D, DT_4, DT_4D, DT_2, NDT };
static const char *const DT_NAME[NDT] = {"1/16", "1/8", "1/8 DOT", "1/4", "1/4 DOT", "1/2"};
static const uint8_t DT_SIXTEENTHS[NDT] = {1, 2, 3, 4, 6, 8};
enum { K_SYNC = K_CHOKE + 1, K_NOTE, K_SCALE, K_SMODE, K_AMODE, K_ARATE, K_AOCT };
/* page 1 DELAY (all lanes), page 2 LANE FX (this lane), page 3 REVERB (its send this lane's, the room all lanes') */
#define NFXPAGE 3u
static const pdef_t FXPAR[12] = {
    {"TIME", NDT - 1, DT_8D, K_SYNC}, {"FEEDBACK", 127, 55, K_NUM}, {"TONE", 127, 80, K_NUM}, {"WIDTH", 127, 100, K_NUM},
    {"DELAY SEND", 127, 0, K_NUM}, {"DRIVE", 127, 0, K_NUM}, {"CRUSH", 127, 0, K_NUM}, {"LO-FI", 127, 0, K_NUM},
    {"SEND", 127, 0, K_NUM}, {"SIZE", 127, 70, K_NUM}, {"DAMP", 127, 60, K_NUM}, {"WIDTH", 127, 110, K_NUM},
};
enum { SC_CHROM, SC_MAJOR, SC_MINOR, SC_DORIAN, SC_PENTA, SC_PENTAM, SC_BLUES, SC_HARM, NSC };
static const char *const SC_NAME[NSC] = {"OFF", "MAJOR", "MINOR", "DORIAN", "PENTA", "PENTA MIN", "BLUES",
                                         "HARMONIC"};
static const uint16_t SC_MASK[NSC] = {0xFFF, 0xAB5, 0x5AD, 0x6AD, 0x295, 0x4A9, 0x4E9, 0x9AD};   /* bit k: root + k */
enum { SM_SNAP, SM_FOLD, NSM };
static const char *const SM_NAME[NSM] = {"SNAP", "FOLD"};
static const pdef_t SCLPAR[3] = {{"ROOT", 11, 0, K_NOTE}, {"SCALE", NSC - 1, SC_CHROM, K_SCALE}, {"KEYS", NSM - 1, SM_FOLD, K_SMODE}};
/* the arpeggiator, per synth lane (the ARP view: two pages) */
enum { ARP_ON, ARP_MODE, ARP_RATE, ARP_OCT, ARP_GATE, ARP_LATCH, NARP };
enum { ARP_UP, ARP_DOWN, ARP_UPDN, ARP_RAND, ARP_PLAYED, NAMODE };
static const char *const ARP_MODE_NAME[NAMODE] = {"UP", "DOWN", "UP+DOWN", "RANDOM", "AS PLAYED"};
#define NARATE 6u
static const char *const ARP_RATE_NAME[NARATE] = {"1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32"};
static const pdef_t ARPPAR[NARP] = {
    {"ARP", 1, 0, K_ONOFF}, {"MODE", NAMODE - 1, ARP_UP, K_AMODE}, {"RATE", NARATE - 1, 3, K_ARATE},
    {"OCTAVES", 3, 0, K_AOCT}, {"GATE", 127, 80, K_NUM}, {"LATCH", 1, 0, K_ONOFF},
};
static set_t set;

static void set_defaults(void)
{
    uint32_t l;
    memset(&set, 0, sizeof set);
    set.ver = SET_VER;
    set.bpm = 120;
    set.swing = 50;
    set.quant = Q_16;
    set.metro = 1;
    set.notes_out = 1;
    set.key_vel = 100;
    set.oct = 3;
    set.zoom = 8;                               /* 4 bars across */
    set.loop_a = 0;
    set.loop_b = 4;
    for (l = 0; l < NLANES; l++) {
        set.ch[l] = l == L_DRUMS ? 9u : (uint8_t)(l - 1u);
        set.lvl[l] = 100;
        set.pan[l] = 64;
        set.lfx[l][0] = FXPAR[4].def;
        set.lfx[l][1] = FXPAR[5].def;
        set.lfx[l][2] = FXPAR[6].def;
        set.lfx[l][3] = FXPAR[7].def;
        set.rsend[l] = FXPAR[8].def;
    }
    for (l = 0; l < 4u; l++)
        set.dly[l] = FXPAR[l].def;
    for (l = 0; l < 3u; l++)
        set.rev[l] = FXPAR[9u + l].def;
    for (l = 0; l < NLANES * NARP; l++)
        set.arp[l / NARP][l % NARP] = ARPPAR[l % NARP].def;
    set.root = 0;
    set.scale = SC_CHROM;
    set.smode = SM_FOLD;
}

static uint8_t clamp_u8(uint32_t v, uint32_t lo, uint32_t hi, uint32_t def)
{
    return (uint8_t)(v < lo || v > hi ? def : v);
}

static void set_check(void)                     /* every loaded value in range (another version, a damaged one) */
{
    uint32_t l, i;
    set.bpm = clamp_u8(set.bpm, 40, 240, 120);
    set.swing = clamp_u8(set.swing, 50, 75, 50);
    set.quant = clamp_u8(set.quant, 0, NQ - 1u, Q_16);
    set.metro = set.metro != 0;
    set.countin = set.countin != 0;
    set.clock = clamp_u8(set.clock, 0, NCLK - 1u, CLK_INT);
    set.notes_out = set.notes_out != 0;
    set.key_vel = clamp_u8(set.key_vel, 1, 127, 100);
    set.lane = clamp_u8(set.lane, 0, NLANES - 1u, 0);
    set.drum = clamp_u8(set.drum, 0, NDRUM - 1u, 0);
    set.oct = clamp_u8(set.oct, 0, 6, 3);
    if (set.ver < 2u)                           /* version 1 counted zoom from 8 bars across */
        set.zoom = (uint8_t)(set.zoom + 3u);
    if (set.ver < 3u)                           /* version 2 counted one zoom level to each doubling */
        set.zoom = (uint8_t)(set.zoom > 6u ? 255u : set.zoom * 4u);
    set.ver = SET_VER;
    set.zoom = clamp_u8(set.zoom, 0, 24, 8);
    set.cursor = clamp_u8(set.cursor, 0, MAXBARS - 1u, 0);
    set.loop_a = clamp_u8(set.loop_a, 0, MAXBARS - 1u, 0);
    set.loop_b = clamp_u8(set.loop_b, 0, MAXBARS, 4);
    for (l = 0; l < NLANES; l++) {
        set.ch[l] &= 15u;
        set.lvl[l] = clamp_u8(set.lvl[l], 0, 127, 100);
        set.pan[l] = clamp_u8(set.pan[l], 0, 127, 64);
        set.mute[l] = set.mute[l] != 0;
        set.solo[l] = set.solo[l] != 0;
        for (i = 0; i < 4u; i++)
            set.lfx[l][i] = clamp_u8(set.lfx[l][i], 0, FXPAR[4u + i].max, FXPAR[4u + i].def);
        set.rsend[l] = clamp_u8(set.rsend[l], 0, FXPAR[8].max, FXPAR[8].def);
    }
    for (i = 0; i < 3u; i++)
        set.rev[i] = clamp_u8(set.rev[i], 0, FXPAR[9u + i].max, FXPAR[9u + i].def);
    set.rev[3] = 0;
    for (i = 0; i < 4u; i++)
        set.dly[i] = clamp_u8(set.dly[i], 0, FXPAR[i].max, FXPAR[i].def);
    set.root = clamp_u8(set.root, 0, 11, 0);
    set.scale = clamp_u8(set.scale, 0, NSC - 1u, SC_CHROM);
    set.smode = clamp_u8(set.smode, 0, NSM - 1u, SM_FOLD);
    for (l = 0; l < NLANES; l++)
        for (i = 0; i < NARP; i++)
            set.arp[l][i] = clamp_u8(set.arp[l][i], 0, ARPPAR[i].max, ARPPAR[i].def);
}

static int loop_on(void) { return set.loop_b > set.loop_a; }

/* ------------------------------------------------------------ scale lock --- */
static int in_scale(uint32_t note)
{
    return (int)((SC_MASK[set.scale % NSC] >> ((note + 12u - set.root) % 12u)) & 1u);
}

/* the note each of the 27 keys plays on a synth lane, for an octave shift (set.oct, 3 = none): chromatic; SNAP, a key
 * off the scale plays the scale's note below it; FOLD, the keys are the scale's notes one after another from the
 * first one at or above F3 (so every key is in key: 27 keys are about four octaves of a seven-note scale). Built in
 * the main loop, read by the ISR (a byte each: no torn values) */
static uint8_t key_map[27];
static void key_map_build(void)
{
    int32_t base = 53 + 12 * ((int32_t)set.oct - 3), n = base;
    uint32_t k;
    if (set.scale != SC_CHROM && set.smode == SM_FOLD)
        while (n < 127 && !in_scale((uint32_t)n))
            n++;
    for (k = 0; k < 27u; k++) {
        int32_t note = base + (int32_t)k;
        if (set.scale != SC_CHROM) {
            if (set.smode == SM_FOLD) {
                note = n;
                for (n++; n < 127 && !in_scale((uint32_t)n); n++)
                    ;
            } else
                while (note > 0 && !in_scale((uint32_t)note))
                    note--;
        }
        key_map[k] = (uint8_t)(note < 0 ? 0 : note > 127 ? 127 : note);
    }
}

/* ------------------------------------------------------ clips, placements --- */
typedef struct {
    uint16_t tick;               /* in the clip, 0 .. bars * TPB - 1 */
    uint8_t key;                 /* drum 0..7, or a MIDI note */
    uint8_t vel;                 /* 1..127; 0: deleted (skipped until the clip is compacted) */
    uint16_t len;                /* synth notes: ticks (>= 1); drums: 0 */
    uint16_t _r;
} ev_t;
typedef struct {
    uint8_t lane, bars, n, used;
    ev_t ev[CLIPEV];
} clip_t;
_Static_assert(sizeof(clip_t) == 1012, "4 clips per record");
typedef struct {
    uint8_t clip;                /* clip index + 1; 0: a free slot (all-zero is empty) */
    uint8_t start, len;          /* bars */
} place_t;

static clip_t clips[NCLIPS] __attribute__((section(".pool")));
#define ARR_VER 1u
typedef struct {
    uint32_t ver;
    place_t pl[NLANES][NPLACE];
} arr_t;
static arr_t arr;
static volatile uint8_t arr_gen;  /* bumped on every arrangement edit: the ISR looks its placements up again */
static uint32_t model_gen;        /* bumped on every clip or arrangement edit: the screens' signatures include it */

/* what changed since the last SAVE: 1 settings, 2 sounds, 4 arrangement, bits 8.. the clip records */
static uint32_t dirty;
#define DIRTY_SET 1u
#define DIRTY_SND 2u
#define DIRTY_ARR 4u
#define DIRTY_CLIP(c) (8u << ((c) / 4u))

static int pl_at(uint32_t lane, uint32_t bar)    /* the placement covering bar, -1: none */
{
    uint32_t i;
    for (i = 0; i < NPLACE; i++) {
        const place_t *p = &arr.pl[lane][i];
        if (p->clip && bar >= p->start && bar < (uint32_t)p->start + p->len)
            return (int)i;
    }
    return -1;
}

static int pl_free_range(uint32_t lane, uint32_t start, uint32_t len, int except)   /* 1: no other placement */
{
    uint32_t i;
    if (!len || start + len > MAXBARS)
        return 0;
    for (i = 0; i < NPLACE; i++) {
        const place_t *p = &arr.pl[lane][i];
        if (p->clip && (int)i != except && start < (uint32_t)p->start + p->len && p->start < start + len)
            return 0;
    }
    return 1;
}

static int clip_users(uint32_t c)                /* placements that show clip c */
{
    uint32_t l, i;
    int n = 0;
    for (l = 0; l < NLANES; l++)
        for (i = 0; i < NPLACE; i++)
            n += arr.pl[l][i].clip == c + 1u;
    return n;
}

static int clip_new(uint32_t lane, uint32_t bars)   /* a free clip, emptied; -1: all used */
{
    uint32_t c;
    for (c = 0; c < NCLIPS; c++)
        if (!clips[c].used) {
            clips[c].n = 0;                      /* first: a block still reading an old clip sees it empty */
            RING_PUBLISH();
            clips[c].lane = (uint8_t)lane;
            clips[c].bars = (uint8_t)bars;
            clips[c].used = 1;
            dirty |= DIRTY_CLIP(c); model_gen++;
            return (int)c;
        }
    return -1;
}

static int pl_new(uint32_t lane, uint32_t c, uint32_t start, uint32_t len)   /* -1: no room */
{
    uint32_t i;
    if (!pl_free_range(lane, start, len, -1))
        return -1;
    for (i = 0; i < NPLACE; i++)
        if (!arr.pl[lane][i].clip) {
            arr.pl[lane][i].start = (uint8_t)start;
            arr.pl[lane][i].len = (uint8_t)len;
            RING_PUBLISH();
            arr.pl[lane][i].clip = (uint8_t)(c + 1u);
            arr_gen++;
            dirty |= DIRTY_ARR; model_gen++;
            return (int)i;
        }
    return -1;
}

static void pl_delete(uint32_t lane, uint32_t i)
{
    uint32_t c = arr.pl[lane][i].clip;
    if (!c)
        return;
    arr.pl[lane][i].clip = 0;
    arr_gen++;
    dirty |= DIRTY_ARR; model_gen++;
    if (!clip_users(c - 1u)) {                   /* the last one: the clip is free again */
        clips[c - 1u].used = 0;
        dirty |= DIRTY_CLIP(c - 1u);
    }
    model_gen++;
}

static void clip_compact(uint32_t c)             /* drop deleted events (vel 0) */
{
    clip_t *k = &clips[c];
    uint32_t i, j = 0;
    for (i = 0; i < k->n; i++)
        if (k->ev[i].vel)
            k->ev[j++] = k->ev[i];
    k->n = (uint8_t)j;
    model_gen++;
}

/* an event into clip c: a drum hit on the same tick updates the one there; -1: full */
static int clip_add(uint32_t c, uint32_t tick, uint32_t key, uint32_t vel, uint32_t len)
{
    clip_t *k = &clips[c];
    uint32_t i;
    if (tick >= (uint32_t)k->bars * TPB)
        return -1;
    if (k->lane == L_DRUMS)
        for (i = 0; i < k->n; i++)
            if (k->ev[i].vel && k->ev[i].tick == tick && k->ev[i].key == key) {
                k->ev[i].vel = (uint8_t)vel;
                dirty |= DIRTY_CLIP(c); model_gen++;
                return (int)i;
            }
    if (k->n >= CLIPEV)
        clip_compact(c);
    if (k->n >= CLIPEV)
        return -1;
    i = k->n;
    k->ev[i].tick = (uint16_t)tick;
    k->ev[i].key = (uint8_t)key;
    k->ev[i].len = (uint16_t)len;
    k->ev[i].vel = (uint8_t)vel;
    RING_PUBLISH();                              /* the event whole before the count shows it to the ISR */
    k->n = (uint8_t)(i + 1u);
    dirty |= DIRTY_CLIP(c); model_gen++;
    return (int)i;
}

static int clip_find(uint32_t c, uint32_t t0, uint32_t t1, int key)   /* an event starting in [t0, t1) */
{
    const clip_t *k = &clips[c];
    uint32_t i;
    for (i = 0; i < k->n; i++)
        if (k->ev[i].vel && k->ev[i].tick >= t0 && k->ev[i].tick < t1 && (key < 0 || k->ev[i].key == (uint32_t)key))
            return (int)i;
    return -1;
}

static int clip_clone(uint32_t c)                /* a copy of clip c in a new slot (make unique) */
{
    int d = clip_new(clips[c].lane, clips[c].bars);
    if (d >= 0) {
        memcpy(clips[d].ev, clips[c].ev, sizeof clips[c].ev);
        clips[d].n = clips[c].n;
    }
    return d;
}

/* ------------------------------------------------------------- the store --- */
#define SLOT_SET 0u
#define SLOT_SND 1u
#define SLOT_ARR 2u
#define SLOT_CLIP0 3u            /* 16 records of 4 clips: slots 3..18 */
#define CLIPS_PER_SLOT 4u

static void clip_check(clip_t *k)
{
    uint32_t i, bars = k->bars;
    if (!k->used || k->lane >= NLANES || bars < 1u || bars > MAXCLIPBARS || k->n > CLIPEV) {
        memset(k, 0, sizeof *k);
        return;
    }
    for (i = 0; i < k->n; i++) {
        ev_t *e = &k->ev[i];
        if (e->tick >= bars * TPB || e->vel > 127u || (k->lane == L_DRUMS ? e->key >= NDRUM : e->key > 127u))
            e->vel = 0;                          /* dropped at the next compaction */
        if (k->lane != L_DRUMS && (e->len < 1u || e->len > bars * TPB))
            e->len = T16;
    }
    k->used = 1;
}

static void model_defaults(void)
{
    set_defaults();
    snd_defaults();
    memset(&arr, 0, sizeof arr);
    arr.ver = ARR_VER;
    memset(clips, 0, sizeof clips);
    arr_gen++;
}

static void model_load(void)                     /* defaults, then each record over them, checked */
{
    uint32_t s, l, i, c;
    model_defaults();
    if (store_load(SLOT_SET, APP_ID, &set, sizeof set) < 8)
        set_defaults();
    set_check();
    if (store_load(SLOT_SND, APP_ID, &snd, sizeof snd) < 8)
        snd_defaults();
    snd_check();
    for (s = 0; s < NCLIPS / CLIPS_PER_SLOT; s++)
        if (store_load(SLOT_CLIP0 + s, APP_ID, &clips[s * CLIPS_PER_SLOT], CLIPS_PER_SLOT * sizeof(clip_t)) !=
            (int32_t)(CLIPS_PER_SLOT * sizeof(clip_t)))
            memset(&clips[s * CLIPS_PER_SLOT], 0, CLIPS_PER_SLOT * sizeof(clip_t));
    for (c = 0; c < NCLIPS; c++)
        clip_check(&clips[c]);
    if (store_load(SLOT_ARR, APP_ID, &arr, sizeof arr) != (int32_t)sizeof arr)
        memset(&arr, 0, sizeof arr);
    arr.ver = ARR_VER;
    for (l = 0; l < NLANES; l++)                 /* a placement must show a live clip of its lane, inside the song */
        for (i = 0; i < NPLACE; i++) {
            place_t *p = &arr.pl[l][i];
            if (!p->clip)
                continue;
            c = p->clip - 1u;
            if (c >= NCLIPS || !clips[c].used || clips[c].lane != l || p->start >= MAXBARS || !p->len ||
                (uint32_t)p->start + p->len > MAXBARS)
                p->clip = 0;
        }
    for (c = 0; c < NCLIPS; c++)                 /* a clip no placement shows is free */
        if (clips[c].used && !clip_users(c))
            clips[c].used = 0;
    arr_gen++;
    dirty = 0;
}

static int model_save(void)                      /* everything that changed; 0 = saved */
{
    uint32_t s;
    int err = 0;
    if (dirty & DIRTY_SET)
        err |= store_save(SLOT_SET, APP_ID, &set, sizeof set);
    if (dirty & DIRTY_SND)
        err |= store_save(SLOT_SND, APP_ID, &snd, sizeof snd);
    if (dirty & DIRTY_ARR)
        err |= store_save(SLOT_ARR, APP_ID, &arr, sizeof arr);
    for (s = 0; s < NCLIPS / CLIPS_PER_SLOT; s++)
        if (dirty & DIRTY_CLIP(s * CLIPS_PER_SLOT)) {
            uint32_t c;
            for (c = s * CLIPS_PER_SLOT; c < (s + 1u) * CLIPS_PER_SLOT; c++)
                if (clips[c].used)
                    clip_compact(c);
            err |= store_save(SLOT_CLIP0 + s, APP_ID, &clips[s * CLIPS_PER_SLOT], CLIPS_PER_SLOT * sizeof(clip_t));
        }
    if (!err)
        dirty = 0;
    return err ? -1 : 0;
}

/* --------------------------------------------------------- a new song --- */
/* HOME+EDIT twice: every clip and placement gone, the loop back to bars 1..4, the cursor home. The sounds, the
 * mixer, the tempo and Global's settings stay. Nothing is stored until SAVE (the whole project is marked to be), so a
 * song cleared by mistake is still in flash until then. The clips are emptied first: a block may be reading them */
static void song_clear(void)
{
    uint32_t c, l, i;
    for (c = 0; c < NCLIPS; c++)
        clips[c].n = 0;
    RING_PUBLISH();
    for (l = 0; l < NLANES; l++)
        for (i = 0; i < NPLACE; i++)
            arr.pl[l][i].clip = 0;
    for (c = 0; c < NCLIPS; c++)
        clips[c].used = 0;
    arr_gen++;
    model_gen++;
    set.loop_a = 0;
    set.loop_b = 4;
    set.cursor = 0;
    dirty = ~0u >> 13;                           /* all of it, for SAVE */
}

/* ------------------------------------------------------------- the demo --- */
/* the built-in demo song (HOME+ARP twice): 8 bars at 112 BPM, a loop over all of it. Drums: a one-bar beat; SYN 1:
 * an FM BASS line; SYN 2: a SUPERSAW lead through the arp (UP+DOWN, two octaves) from bar 5; SYN 3: PAD chords (A
 * minor, F); SYN 4: an E.PIANO tune on bars 3..6; reverb on all but the bass. It replaces the song in memory (the MIDI and Global setup kept);
 * SAVE keeps it. */
static void demo_song(void)
{
    static const uint8_t BASS[8][2] = {{0, 45}, {6, 45}, {8, 48}, {12, 45}, {16, 41}, {22, 41}, {24, 43}, {28, 40}};
    static const uint8_t MEL[10][3] = {{0, 69, 2}, {2, 72, 2}, {4, 76, 4}, {10, 74, 2}, {12, 72, 2},
                                       {16, 71, 2}, {18, 72, 2}, {20, 74, 6}, {28, 72, 2}, {30, 69, 2}};
    static const uint8_t PAD[2][3] = {{57, 60, 64}, {53, 57, 60}};
    uint8_t ch[NLANES], keep[4] = {set.clock, set.notes_out, set.key_vel, set.countin};
    int c;
    uint32_t i, k;
    memcpy(ch, set.ch, sizeof ch);
    model_defaults();
    memcpy(set.ch, ch, sizeof ch);
    set.clock = keep[0];
    set.notes_out = keep[1];
    set.key_vel = keep[2];
    set.countin = keep[3];
    set.bpm = 112;
    set.metro = 0;
    set.loop_a = 0;
    set.loop_b = 8;
    set.zoom = 12;                               /* 8 bars across */
    c = clip_new(L_DRUMS, 1);                    /* a beat */
    for (i = 0; i < 16u; i++) {
        if (i == 0u || i == 6u || i == 8u)
            clip_add((uint32_t)c, i * T16, 0, 120, 0);
        if (i == 4u || i == 12u)
            clip_add((uint32_t)c, i * T16, 1, 110, 0);
        if (i % 2u == 0u && i != 14u)
            clip_add((uint32_t)c, i * T16, 3, i % 4u ? 70 : 95, 0);
        if (i == 14u)
            clip_add((uint32_t)c, i * T16, 4, 90, 0);
        if (i == 12u)
            clip_add((uint32_t)c, i * T16, 2, 80, 0);
    }
    pl_new(L_DRUMS, (uint32_t)c, 0, 8);
    snd_load_preset(1, 7);                       /* FM BASS */
    c = clip_new(1, 2);
    for (i = 0; i < 8u; i++)
        clip_add((uint32_t)c, BASS[i][0] * T16, BASS[i][1], 110, 2u * T16);
    pl_new(1, (uint32_t)c, 0, 8);
    snd_load_preset(2, 10);                      /* SUPER, through the arp */
    set.arp[2][ARP_ON] = 1;
    set.arp[2][ARP_MODE] = ARP_UPDN;
    set.arp[2][ARP_OCT] = 1;
    c = clip_new(2, 2);
    for (k = 0; k < 2u; k++)
        for (i = 0; i < 3u; i++)
            clip_add((uint32_t)c, k * TPB, PAD[k][i] + 12u, 90, TPB - T16);
    pl_new(2, (uint32_t)c, 4, 4);
    snd_load_preset(3, 2);                       /* PAD */
    c = clip_new(3, 2);
    for (k = 0; k < 2u; k++)
        for (i = 0; i < 3u; i++)
            clip_add((uint32_t)c, k * TPB, PAD[k][i], 80, TPB - 8u);
    pl_new(3, (uint32_t)c, 0, 8);
    snd_load_preset(4, 5);                       /* E.PIANO, a tune */
    c = clip_new(4, 2);
    for (i = 0; i < 10u; i++)
        clip_add((uint32_t)c, MEL[i][0] * T16, MEL[i][1], 70u + (i * 13u) % 50u, MEL[i][2] * T16);
    pl_new(4, (uint32_t)c, 2, 4);
    set.rsend[L_DRUMS] = 12;                     /* a room round it all: a touch on the drums, more on the */
    set.rsend[2] = 40;                           /* lead, the pad and the piano, the bass dry */
    set.rsend[3] = 55;
    set.rsend[4] = 50;
    arr_gen++;
    model_gen++;
    dirty = ~0u >> 13;                           /* all of it, for SAVE */
}
