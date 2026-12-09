/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Alex Wang */
/* Cardbox's data: the lanes, the sound parameters, the settings, the clips and the arrangement, and the records they
 * are kept in (store.c). Main loop code, except where noted: the audio ISR (dbx_seq.c) only reads this state, and the
 * edits here are ordered so a block that reads mid-edit sees the old or the new value, never a pointer out of range
 * (events are appended before the count moves, freed clips keep their events until reused).
 *
 * The song is an arrangement of NLANES lanes over MAXBARS bars at TPQ ticks per quarter, in the song's time signature
 * (set.meter: a bar is TPB ticks, its beat TPBEAT). A lane holds
 * placements (a clip at a start bar for a length in bars, the clip looping inside it); a clip is a 1..8 bar loop of
 * events. Several placements may share a clip (linked: editing it edits all). */

#define NLANES 6u                /* the arrangement's lanes: DRUMS, SYN1..SYN4, AUTO */
#define NSLN 5u                  /* the lanes that sound (DRUMS, SYN1..SYN4): what the mixer, FX, MIDI channels,
                                  * arps and chords have a value for, in the records as v0.5 stored them */
#define L_DRUMS 0u
#define L_AUTO 5u                /* the automation lane (v0.6): its clips move the performance FX and the lane levels
                                  * (AUTO_*, dbx_seq.c auto_event); it never sounds and has no mixer strip */
#define NDRUM 8u
#define NSYN 4u
#define TPQ 96u                  /* ticks per quarter: MIDI clock (24 PPQN) x 4 */
#define T16 (TPQ / 4u)           /* ticks per 16th */
/* the time signature (Global: TIME SIG, set.meter, per song): the beats a bar and the beat's length, 2/4 .. 7/4
 * and 3/8 .. 12/8. A bar is TPB ticks (144 .. 672), a beat TPBEAT (a quarter, or an eighth in x/8); an odd x/8 bar
 * ends on an eighth, which the export carries as it is (a MIDI file's bar is any number of eighths). Set by the
 * audio ISR when the song's meter changes (meter_take, dbx_seq.c: the playhead moves with it), and before the audio
 * starts (meter_now); the main loop only reads them. The stored values are indexes: append only (the first six
 * are from v0.2; METER_ORDER is the order TIME SIG shows them in). */
enum { MT_44, MT_34, MT_24, MT_54, MT_68, MT_128,
       MT_64, MT_74, MT_38, MT_58, MT_78, MT_98, MT_108, MT_118, NMETER };
static const char *const METER_NAME[NMETER] = {"4/4", "3/4", "2/4", "5/4", "6/8", "12/8",
                                               "6/4", "7/4", "3/8", "5/8", "7/8", "9/8", "10/8", "11/8"};
static const uint8_t METER_BEATS[NMETER] = {4, 3, 2, 5, 6, 12, 6, 7, 3, 5, 7, 9, 10, 11};
static const uint8_t METER_UNIT[NMETER] = {96, 96, 96, 96, 48, 48, 96, 96, 48, 48, 48, 48, 48, 48};   /* ticks a beat */
static const uint8_t METER_ORDER[NMETER] = {MT_24, MT_34, MT_44, MT_54, MT_64, MT_74, MT_38,
                                            MT_58, MT_68, MT_78, MT_98, MT_108, MT_118, MT_128};
#define TPB_MAX 672u
static volatile uint32_t tpb_now = 384u, tpbeat_now = 96u;
#define TPB tpb_now              /* ticks per bar, in the song's meter */
#define TPBEAT tpbeat_now        /* ticks per beat (the metronome, the beat lines, bar.beat) */
#define MAXBARS 128u
#define MAXCLIPBARS 8u
#define CLIPEV 126u              /* events per clip: 4 clips fill one 4 KB record (4 x 1012 = 4048 <= 4076) */
#define NCLIPS 64u
#define NPLACE 64u               /* placements per lane */

static const char *const LANE_NAME[NLANES] = {"DRUMS", "SYN 1", "SYN 2", "SYN 3", "SYN 4", "AUTO"};
static const char *const LANE_SHORT[NLANES] = {"DRM", "S1", "S2", "S3", "S4", "AU"};
/* the lanes are suits (the heist look, dbx_ui.c): the joker plays drums, spades, hearts, diamonds and clubs the synths,
 * a four-colour deck so no two share a colour. LANE_COL is each suit's bright tone on the dark table (dark text on it),
 * SUIT_INK its tone printed on a card's off-white face */
static const uint16_t LANE_COL[NLANES] = {RGB(212, 175, 90), RGB(237, 230, 214), RGB(224, 36, 46), RGB(76, 141, 255),
                                          RGB(47, 179, 107), RGB(176, 122, 240)};   /* AUTO: violet, no suit */
static const uint16_t SUIT_INK[NLANES] = {RGB(184, 137, 46), RGB(11, 11, 13), RGB(200, 30, 39), RGB(31, 95, 209),
                                          RGB(23, 128, 74), RGB(118, 64, 184)};
/* the AUTO lane's targets: an event's key (its value + 1 in len, 1..128). The four performance FX as HOME + KNOB 1..4
 * sets them (GLITCH 0..4, FILTER 0..127 with 64 off, STOP and THROW 0..127), then the five lanes' levels 0..127 */
enum { AT_GLITCH, AT_FILTER, AT_STOP, AT_THROW, AT_LVL0, NAUTO = AT_LVL0 + NSLN };
static const char *const AUTO_NAME[NAUTO] = {"GLITCH", "FILTER", "STOP", "THROW", "DRM LVL", "S1 LVL", "S2 LVL",
                                             "S3 LVL", "S4 LVL"};
static const char *const AUTO_SHORT[NAUTO] = {"GL", "FL", "ST", "TH", "DR", "S1", "S2", "S3", "S4"};
static const uint8_t AUTO_MAX[NAUTO] = {4, 127, 127, 127, 127, 127, 127, 127, 127};
static const char *const DRUM_NAME[NDRUM] = {"KICK", "SNARE", "CLAP", "CL HAT", "OP HAT", "LO TOM", "HI TOM", "RIM"};
static const char *const DRUM_SHORT[NDRUM] = {"BD", "SD", "CP", "CH", "OH", "LT", "HT", "RM"};
static const uint8_t DRUM_GM[NDRUM] = {36, 38, 39, 42, 46, 45, 50, 37};   /* MIDI in and out: the GM drum map */

/* ---------------------------------------------------------- parameters --- */
/* every sound parameter is a byte 0..max; kinds say how it is shown */
enum { K_NUM, K_BIP, K_WAVE, K_MODE, K_LFO, K_SEMI, K_ENGINE, K_FTYPE, K_MDEST, K_LDEST, K_RATIO, K_ONOFF, K_SUBOCT,
       K_CHOKE, K_ALGO };
#define SP_PSTYLE 0xE0u          /* the PRESET page's two chips (not parameters: dbx_ui.c param_ptr) */
#define SP_PSOUND 0xE1u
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
    /* v0.6: appended (0 in every older record, which is the sound it had) */
    SP_ALGO,                     /* FM: how its three operators are wired (ALGO_NAME) */
    NSP
};
#define NSP_OLD 28u              /* version 1's */
#define NSP_STORED 64u           /* room to grow in the record */
#define NEP 7u                   /* an engine's own parameters */
static const pdef_t SPAR[NSP] = {
    {"WAVE 1", 4, 0, K_WAVE}, {"WAVE 2", 3, 1, K_WAVE}, {"DETUNE", 127, 70, K_BIP}, {"COARSE", 48, 24, K_SEMI},
    {"OSC MIX", 127, 40, K_NUM}, {"NOISE", 127, 0, K_NUM}, {"MODE", 1, 0, K_MODE}, {"GLIDE", 127, 0, K_NUM},
    {"CUTOFF", 127, 80, K_NUM}, {"RESO", 127, 30, K_NUM}, {"ENV AMT", 127, 90, K_BIP}, {"KEY TRK", 127, 64, K_NUM},
    {"ATTACK", 127, 0, K_NUM}, {"DECAY", 127, 60, K_NUM}, {"SUSTAIN", 127, 90, K_NUM}, {"RELEASE", 127, 50, K_NUM},
    {"F ATTACK", 127, 0, K_NUM}, {"F DECAY", 127, 55, K_NUM}, {"F SUST", 127, 30, K_NUM}, {"F REL", 127, 50, K_NUM},
    {"LFO WAVE", 2, 0, K_LFO}, {"LFO RATE", 127, 60, K_NUM}, {"> PITCH", 127, 0, K_NUM}, {"> CUTOFF", 127, 0, K_NUM},
    {"LEVEL", 127, 100, K_NUM}, {"VELO", 127, 64, K_NUM}, {"PW", 127, 64, K_NUM}, {"> PW", 127, 0, K_NUM},
    {"ENGINE", 1, 0, K_ENGINE},     /* ANALOG, FM (NENG_ON) */ {"E1", 127, 0, K_NUM}, {"E2", 127, 0, K_NUM}, {"E3", 127, 0, K_NUM},
    {"E4", 127, 0, K_NUM}, {"E5", 127, 0, K_NUM}, {"E6", 127, 0, K_NUM}, {"E7", 127, 0, K_NUM},
    {"TYPE", 3, 0, K_FTYPE}, {"DRIVE", 127, 0, K_NUM}, {"VEL>CUT", 127, 0, K_NUM},
    {"M ATTACK", 127, 0, K_NUM}, {"M DECAY", 127, 50, K_NUM}, {"M AMOUNT", 127, 64, K_BIP}, {"M DEST", 3, 1, K_MDEST},
    {"LFO2 WAVE", 2, 0, K_LFO}, {"LFO2 RATE", 127, 70, K_NUM}, {"LFO2 AMT", 127, 0, K_NUM}, {"LFO2 DEST", 4, 1, K_LDEST},
    {"ALGO", 3, 0, K_ALGO},
};
/* WAVE 1 only: SUPER, seven detuned saws (the old SUPERSAW engine as an oscillator: SPREAD and CENTER on ENGINE 2) */
static const char *const WAVE_NAME[5] = {"SAW", "SQUARE", "TRI", "SINE", "SUPER"};
#define W_SUPER 4u
/* FM's algorithms: operator 1 the carrier, 2 the modulator (RATIO, INDEX, FEEDBACK, FINE), 3 a second one (OP3
 * RATIO, OP3 INDEX). 0 is the two-operator FM of v0.5 while OP3 INDEX is 0; in PAIR and ADD an operator that is not
 * modulating sounds, its INDEX its level (ADD: three sines, the organ's drawbars) */
static const char *const ALGO_NAME[4] = {"3>2>1", "2+3>1", "2>1 + 3", "1+2+3"};
static const char *const LFO_NAME[3] = {"TRI", "SQUARE", "S+H"};
static const char *const FTYPE_NAME[4] = {"LOW 2P", "HIGH", "BAND", "LOW 4P"};
static const char *const MDEST_NAME[4] = {"PITCH", "CUTOFF", "PW", "TIMBRE"};
static const char *const LDEST_NAME[5] = {"PITCH", "CUTOFF", "PW", "LEVEL", "TIMBRE"};

/* the engines: what makes the sound before the filter. Each has up to seven parameters of its own (SP_E1 ..), and
 * TIMBRE (a mod destination) moves its main one: ANALOG the osc mix (the spread while WAVE 1 is SUPER), FM the index.
 * v0.6 plays two, a subtractive and an FM synth with every part on a page; PLUCK, SUPERSAW and ORGAN were engines
 * before it and their values are still in saved songs and in the presets' tables: snd_convert turns them into the
 * nearest ANALOG or FM sound as they load (their numbers are never reused). */
enum { EN_ANALOG, EN_FM, EN_PLUCK, EN_SUPER, EN_ORGAN, NENG };
#define NENG_ON 2u               /* the engines ENGINE offers (ANALOG, FM) */
static const char *const ENG_NAME[NENG] = {"ANALOG", "FM", "PLUCK", "SUPERSAW", "ORGAN"};
static const pdef_t ENG_PAR[NENG][NEP] = {
    {{"SUB", 127, 0, K_NUM}, {"SUB OCT", 1, 0, K_SUBOCT}, {"SYNC", 1, 0, K_ONOFF}, {"RING", 127, 0, K_NUM},
     {"SPREAD", 127, 50, K_NUM}, {"CENTER", 127, 64, K_NUM}, {"", 0, 0, 0}},
    {{"RATIO", 15, 1, K_RATIO}, {"INDEX", 127, 40, K_NUM}, {"IDX ENV", 127, 100, K_BIP}, {"FEEDBACK", 127, 0, K_NUM},
     {"FINE", 127, 64, K_BIP}, {"OP3 RATIO", 15, 3, K_RATIO}, {"OP3 INDEX", 127, 0, K_NUM}},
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
enum { PG_PRESET, PG_ENGINE, PG_ENGINE2, PG_ENGINE3, PG_OSC, PG_MIX, PG_FILTER, PG_FILTER2, PG_AENV, PG_FENV, PG_MENV, PG_LFO, PG_LFO2,
       PG_OUT, NSPAGE };
static const char *const SPAGE_NAME[NSPAGE] = {"PRESET", "ENGINE", "ENGINE 2", "FM ALGO", "OSC", "MIX", "FILTER", "FILTER 2",
                                               "AMP ENV", "FILT ENV", "MOD ENV", "LFO", "LFO 2", "OUTPUT"};
static const uint8_t SPAGE_P[NSPAGE][4] = {
    {SP_PSTYLE, SP_PSOUND, 0xFF, 0xFF}, {SP_ENGINE, SP_E1, SP_E2, SP_E3}, {SP_E4, SP_E5, SP_E6, SP_E7}, {SP_ALGO, 0xFF, 0xFF, 0xFF}, {SP_WAVE1, SP_WAVE2, SP_DETUNE, SP_COARSE},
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
    uint8_t preset[NSLN];        /* the built-in preset each lane started from (its name on screen) */
} snd_t;
typedef struct {                 /* version 1, read back and converted */
    uint32_t ver;
    uint8_t drum[NDRUM][8];
    uint8_t syn[NSYN][32];
    uint8_t preset[NSLN];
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

/* an engine v0.6 no longer has, as the nearest ANALOG or FM sound (a saved song's, or a preset's from the table):
 * PLUCK a saw and a square through a plucked envelope (its RING the decay at the same -40 dB, BRIGHT the cutoff and a
 * filter envelope's snap, PICK the pulse width); SUPERSAW the SUPER wave with its SPREAD and CENTER and the sub an
 * octave down; ORGAN FM's 1+2+3 (three sines: 8' the carrier, 16' and 4' at x0.5 and x2 by their drawbars against
 * it; 2' and the percussion go) with its vibrato on LFO 1 when that is free. */
static uint8_t clamp127(int32_t v) { return (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v); }
static uint32_t eng_now(uint32_t e)              /* the engine an old one plays as */
{
    return e == EN_ORGAN || e == EN_FM ? EN_FM : EN_ANALOG;
}
static void snd_convert(uint8_t *p)
{
    uint32_t e = p[SP_ENGINE];
    uint8_t e1 = p[SP_E1], e2 = p[SP_E2], e3 = p[SP_E3], e6 = p[SP_E6];
    if (e < NENG_ON || e >= NENG)
        return;
    if (e == EN_PLUCK) {
        int32_t d = 55 + (int32_t)e1 * 76 / 130;  /* ptime(D) = 0.05 s x 2^(RING x 7.6/127): the string's ring */
        int32_t c = 40 + (int32_t)e2 * 2 / 3;
        snd_engine(p, EN_ANALOG);
        p[SP_WAVE1] = 0;
        p[SP_WAVE2] = 1;
        p[SP_MIX] = 30;
        p[SP_PW] = clamp127(64 - (int32_t)e3 / 3);
        p[SP_A] = 0;
        p[SP_D] = clamp127(d);
        p[SP_S] = 0;
        p[SP_R] = p[SP_R] < p[SP_D] ? p[SP_R] : p[SP_D];
        p[SP_CUT] = clamp127((p[SP_CUT] < c ? p[SP_CUT] : c) - 10);
        p[SP_FENV] = clamp127(76 + (int32_t)e2 / 5);
        p[SP_FA] = 0;
        p[SP_FD] = clamp127(d - 18);
        p[SP_FS] = 0;
        p[SP_FR] = p[SP_R];
    } else if (e == EN_SUPER) {
        snd_engine(p, EN_ANALOG);
        p[SP_WAVE1] = W_SUPER;
        p[SP_MIX] = 0;
        p[SP_E1] = (uint8_t)(e3 * 3u / 4u);      /* the sub: 0.6 of full there, 0.8 here */
        p[SP_E5] = e1;
        p[SP_E6] = e2;
    } else {                                     /* ORGAN */
        uint32_t ref = e2 ? e2 : 127u;
        snd_engine(p, EN_FM);
        p[SP_ALGO] = 3;
        p[SP_E1] = 0;                            /* x0.5: 16' */
        p[SP_E2] = clamp127((int32_t)(e1 * 127u / ref));
        p[SP_E3] = 64;                           /* no index envelope: the drawbars stay */
        p[SP_E6] = 3;                            /* x2: 4' */
        p[SP_E7] = clamp127((int32_t)(e3 * 127u / ref));
        if (e6 && !p[SP_LPITCH]) {               /* the vibrato: 6.5 Hz, a third of a semitone at the top */
            p[SP_LSHAPE] = 0;
            p[SP_LRATE] = 103;
            p[SP_LPITCH] = (uint8_t)(1u + e6 / 40u);
        }
    }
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
        snd_convert(s);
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
        snd_convert(p);                          /* (before the range check, which would reset it to ANALOG) */
        for (l = 0; l < NSP; l++)
            p[l] = p[l] > SPAR[l].max ? SPAR[l].def : p[l];
        for (l = 0; l < NEP; l++)
            if (p[SP_E1 + l] > ENG_PAR[p[SP_ENGINE]][l].max)
                p[SP_E1 + l] = ENG_PAR[p[SP_ENGINE]][l].def;
    }
    for (l = 0; l < NSLN; l++)
        snd.preset[l] = (uint8_t)(snd.preset[l] % (l == L_DRUMS ? NKIT : NSPRESET));
}

/* --------------------------------------------------------- settings --- */
enum { Q_8, Q_16, Q_32, Q_16T, Q_OFF, NQ };
static const char *const QUANT_NAME[NQ] = {"1/8", "1/16", "1/32", "1/16T", "OFF"};
static const uint8_t QUANT_TICKS[NQ] = {48, 24, 12, 16, 1};
enum { CLK_INT, CLK_USB, CLK_TRS, CLK_BT, NCLK };   /* = midi_in_take's sources (1 USB, 2 TRS, 3 Bluetooth) */
static const char *const CLOCK_NAME[NCLK] = {"INTERNAL", "USB", "TRS", "BLUETOOTH"};

#define SET_VER 3u               /* 3: zoom 0..24, four to each doubling: 1..64 bars across (2: 0..6, 1: 0..3 = 8..64) */
typedef struct {
    uint32_t ver;
    uint8_t bpm, swing, quant, metro;           /* 40..240, 50..75 %, Q_*, 0/1 */
    uint8_t countin, clock, notes_out, key_vel; /* 0/1, CLK_*, 0/1, 1..127 */
    uint8_t lane, drum, oct, zoom;              /* selected lane / drum, octave 0..6 (3 = 0), zoom 0..24 */
    uint8_t cursor, loop_a, loop_b, meter;      /* cursor bar; loop bars [a, b), b <= a: no loop; MT_* (was 0) */
    uint8_t ch[NSLN];                         /* MIDI channel per lane, 0..15 */
    uint8_t lvl[NSLN], pan[NSLN], mute[NSLN], solo[NSLN];
    /* appended (a shorter, older record leaves these at their defaults) */
    uint8_t dly[4];                             /* the delay: DT_* time, feedback, tone, width (FXP_*) */
    uint8_t lfx[NSLN][4];                     /* per lane: delay send, drive, crush, lo-fi */
    uint8_t root, scale, smode, song;           /* scale lock: root 0..11 (C..B), SC_*, SM_*; the library's song
                                                 * number this one is (1..NSONG, 0: none; was 0) */
    uint8_t arp[NSLN][8];                     /* per lane (synths): ARP_* (dbx_seq.c) */
    uint8_t rev[4];                             /* the reverb: size, damp, width (FXPAR[9..11]), then BUSTED */
    uint8_t rsend[NSLN];                      /* per lane: reverb send */
    uint8_t chord[NSLN][8];                   /* per lane (synths): CH_* (chord input, below; 0: OFF) */
    uint8_t tbl[NSLN][8];                     /* THE TABLE: per lane, slots 1..8: a clip index + 1, 0: empty */
    uint8_t tq, _tr[3];                         /* THE TABLE's launch quantize (TQ_*), spare */
    uint8_t tbl_hi[NSLN][8];                  /* THE TABLE: per lane, slots 9..16 (appended in v0.5: an older
                                                 * record loads with them empty). Read both through TBL() */
    uint8_t bt;                                 /* Bluetooth MIDI on (1) or off (0, the default) */
    uint8_t uhost;                              /* USB HOST: the port hosts a USB-MIDI controller (1) or is the
                                                 * computer's (0, the default) */
    uint8_t keyoff, _bt;                        /* KEY LIGHT (v0.7): 0 every key glows dimly, as the lit ones stand out
                                                 * (the default, and every older record's 0), 1 only the lit ones.
                                                 * bt, uhost and keyoff are the unit's, not the song's: a library
                                                 * load or the demo keeps them (v0.5) */
    uint8_t tbl_auto[16];                       /* THE TABLE: the AUTO lane's slots 1..16 (v0.6: an older record
                                                 * loads with them empty). Read through TBL() */
} set_t;
/* The reverb's spare byte (0 in every record before v0.3) is the busted flag: the battery ran short and the song
 * was saved for it (dbx_ui.c short_stack), so the next opening deals the BUSTED card first. It is not the song's:
 * a library song's load keeps the unit's own (lib_load) and SongMaker's import reads only size, damp and width. */
#define BUSTED rev[3]

/* the FX and Scale views' parameters, in the order of their pages (dbx_ui.c) */
enum { DT_16, DT_8, DT_8D, DT_4, DT_4D, DT_2, NDT };
static const char *const DT_NAME[NDT] = {"1/16", "1/8", "1/8 DOT", "1/4", "1/4 DOT", "1/2"};
static const uint8_t DT_SIXTEENTHS[NDT] = {1, 2, 3, 4, 6, 8};
enum { K_SYNC = K_ALGO + 1, K_NOTE, K_SCALE, K_SMODE, K_AMODE, K_ARATE, K_AOCT, K_CMODE, K_CTYPE, K_CINV, K_CVOIC,
       K_PSTYLE, K_PSOUND };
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
/* chord input, per synth lane (the Scale view's page 2): one key plays a chord. CH_N and CH_I1..3 are the shape
 * MEMORY learned: how many notes (0: none yet, else 2..4) and the others' distances above its lowest */
enum { CH_MODE, CH_TYPE, CH_INV, CH_VOIC, CH_N, CH_I1, CH_I2, CH_I3, NCHB };
enum { CM_OFF, CM_SCALE, CM_MEM, NCM };
enum { CT_TRIAD, CT_7TH, CT_SUS2, CT_SUS4, CT_6TH, CT_ADD9, NCT };
enum { CV_CLOSE, CV_DROP2, CV_WIDE, NCV };
static const char *const CM_NAME[NCM] = {"OFF", "SCALE", "MEMORY"};
static const char *const CT_NAME[NCT] = {"TRIAD", "7TH", "SUS2", "SUS4", "6TH", "ADD9"};
static const char *const CINV_NAME[4] = {"ROOT", "1ST", "2ND", "3RD"};
static const char *const CV_NAME[NCV] = {"CLOSE", "DROP 2", "WIDE"};
static const pdef_t CHPAR[4] = {
    {"CHORD", NCM - 1, CM_OFF, K_CMODE}, {"TYPE", NCT - 1, CT_TRIAD, K_CTYPE}, {"INVERT", 3, 0, K_CINV},
    {"VOICING", NCV - 1, CV_CLOSE, K_CVOIC},
};
#define NCHORD 4u                /* notes a chord at most: a lane's own voice and three of the four shared */
/* THE TABLE (dbx_ui.c, dbx_seq.c tb_tick): sixteen slots a lane, shown a page of eight at a time; the launch
 * quantize. Slots 1..8 live in set.tbl where v0.4 stored them, 9..16 in set.tbl_hi at the record's end (stored
 * formats are append-only), so every slot is reached through TBL(lane, slot) */
#define NSLOT 16u
#define NSLOT_PG 8u              /* slots on one page of the grid (and HOME + white keys 1..8) */
#define TBL(l, s)                                                                                                  \
    (*((l) >= L_AUTO     ? &set.tbl_auto[(s) % NSLOT]                                                                  \
       : (s) < NSLOT_PG ? &set.tbl[l][s]                                                                              \
                        : &set.tbl_hi[l][((s) - NSLOT_PG) % NSLOT_PG]))
enum { TQ_NOW, TQ_BEAT, TQ_BAR, TQ_2BAR, TQ_4BAR, NTQ };
static const char *const TQ_NAME[NTQ] = {"NOW", "1 BEAT", "1 BAR", "2 BARS", "4 BARS"};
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
    for (l = 0; l < NSLN; l++) {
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
    for (l = 0; l < NSLN * NARP; l++)
        set.arp[l / NARP][l % NARP] = ARPPAR[l % NARP].def;
    set.root = 0;
    set.scale = SC_CHROM;
    set.smode = SM_FOLD;
    set.tq = TQ_BAR;                            /* (the chords OFF and the table empty: zeros) */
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
    set.bt = set.bt != 0;
    set.uhost = set.uhost != 0;
    set.keyoff = set.keyoff != 0;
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
    for (l = 0; l < NSLN; l++) {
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
    set.BUSTED = set.BUSTED != 0;
    for (i = 0; i < 4u; i++)
        set.dly[i] = clamp_u8(set.dly[i], 0, FXPAR[i].max, FXPAR[i].def);
    set.root = clamp_u8(set.root, 0, 11, 0);
    set.scale = clamp_u8(set.scale, 0, NSC - 1u, SC_CHROM);
    set.smode = clamp_u8(set.smode, 0, NSM - 1u, SM_FOLD);
    set.meter = clamp_u8(set.meter, 0, NMETER - 1u, MT_44);
    set.song = clamp_u8(set.song, 0, 17, 0);
    for (l = 0; l < NSLN; l++)
        for (i = 0; i < NARP; i++)
            set.arp[l][i] = clamp_u8(set.arp[l][i], 0, ARPPAR[i].max, ARPPAR[i].def);
    for (l = 0; l < NSLN; l++) {                 /* (the table's slots are checked against the clips: model_fix) */
        uint8_t *c = set.chord[l];
        for (i = 0; i < 4u; i++)
            c[i] = clamp_u8(c[i], 0, CHPAR[i].max, CHPAR[i].def);
        if (c[CH_N] < 2u || c[CH_N] > NCHORD || !c[CH_I1] || c[CH_I1] > 48u ||
            (c[CH_N] > 2u && (c[CH_I2] <= c[CH_I1] || c[CH_I2] > 48u)) ||
            (c[CH_N] > 3u && (c[CH_I3] <= c[CH_I2] || c[CH_I3] > 48u)))
            c[CH_N] = c[CH_I1] = c[CH_I2] = c[CH_I3] = 0;   /* no shape learned (or a damaged one) */
    }
    set.tq = clamp_u8(set.tq, 0, NTQ - 1u, TQ_BAR);
}

static int loop_on(void) { return set.loop_b > set.loop_a; }

static void meter_now(void)                      /* the bar and beat for set.meter, before the audio runs */
{
    uint32_t m = set.meter < NMETER ? set.meter : 0u;
    tpbeat_now = METER_UNIT[m];
    tpb_now = (uint32_t)METER_BEATS[m] * METER_UNIT[m];
}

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

/* ---------------------------------------------------------- chord input --- */
/* The notes one key plays on a synth lane with its CHORD on (the Scale view's page 2; dbx_seq.c key_down for the
 * keys, dbx_ui.c step_enter_n for step input). SCALE stacks the song's scale from the key (the scale's degrees: so
 * the chord's quality is the key's, D minor on D in C major); without a scale, and MEMORY before a shape is
 * learned, the chords are major. Then the inversion (the lowest notes an octave up) and the voicing (DROP 2: the
 * second from the top an octave down; WIDE: the lowest an octave down), every note kept inside 0..127. A pure
 * function of the settings: the ISR and the main loop both call it (a byte each, no torn values); at most NCHORD
 * notes, in out[], lowest first. A MONO lane plays one note: its one voice could not hold a chord. */
static const uint8_t CT_STEPS[NCT][4] = {{0, 2, 4, 0xFF}, {0, 2, 4, 6}, {0, 1, 4, 0xFF}, {0, 3, 4, 0xFF},
                                         {0, 2, 4, 5},    {0, 2, 4, 8}};   /* scale degrees above the key */
static const uint8_t CT_SEMI[NCT][4] = {{0, 4, 7, 0xFF}, {0, 4, 7, 11}, {0, 2, 7, 0xFF}, {0, 5, 7, 0xFF},
                                        {0, 4, 7, 9},    {0, 4, 7, 14}};   /* the same, major, in semitones */

static int chord_on(uint32_t lane)
{
    return lane != L_DRUMS && lane < NSLN && set.chord[lane][CH_MODE] != CM_OFF && snd.syn[lane - 1u][SP_MODE];
}

static uint32_t scale_up(uint32_t note, uint32_t steps)   /* the scale's note `steps` degrees above note */
{
    while (steps && note < 127u)
        if (in_scale(++note))
            steps--;
    return note;
}

static void sort_notes(int32_t *v, uint32_t n)  /* insertion sort, n <= NCHORD */
{
    uint32_t i, j;
    for (i = 1; i < n; i++) {
        int32_t t = v[i];
        for (j = i; j > 0u && v[j - 1u] > t; j--)
            v[j] = v[j - 1u];
        v[j] = t;
    }
}

static __attribute__((noinline)) uint32_t chord_notes(uint32_t lane, uint32_t root, uint8_t *out)
{
    const uint8_t *c;
    int32_t v[NCHORD];
    uint32_t n = 0, i, inv;
    if (!chord_on(lane)) {
        out[0] = (uint8_t)root;
        return 1;
    }
    c = set.chord[lane];
    if (c[CH_MODE] == CM_MEM && c[CH_N] >= 2u) {
        v[n++] = (int32_t)root;
        for (i = 0; i + 1u < c[CH_N] && i < NCHORD - 1u; i++)
            v[n++] = (int32_t)root + c[CH_I1 + i];
    } else if (c[CH_MODE] == CM_SCALE && set.scale != SC_CHROM) {
        const uint8_t *s = CT_STEPS[c[CH_TYPE] % NCT];
        for (i = 0; i < NCHORD && s[i] != 0xFFu; i++)
            v[n++] = (int32_t)scale_up(root, s[i]);
    } else {
        const uint8_t *s = CT_SEMI[c[CH_MODE] == CM_MEM ? CT_TRIAD : c[CH_TYPE] % NCT];
        for (i = 0; i < NCHORD && s[i] != 0xFFu; i++)
            v[n++] = (int32_t)root + s[i];
    }
    inv = c[CH_INV] < n ? c[CH_INV] : n - 1u;    /* (3RD on three notes: the 2ND) */
    sort_notes(v, n);
    for (i = 0; i < inv; i++) {                  /* each inversion: the lowest an octave up */
        v[0] += 12;
        sort_notes(v, n);
    }
    if (c[CH_VOIC] == CV_DROP2 && n >= 3u)
        v[n - 2u] -= 12;
    else if (c[CH_VOIC] == CV_WIDE && n >= 2u)
        v[0] -= 12;
    for (i = 0; i < n; i++) {
        while (v[i] > 127)
            v[i] -= 12;
        while (v[i] < 0)
            v[i] += 12;
    }
    sort_notes(v, n);                            /* lowest first again (DROP 2 moved one below) */
    for (i = 0; i < n; i++)
        out[i] = (uint8_t)v[i];
    return n;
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
#define ARR_V5_SIZE (4u + NSLN * NPLACE * sizeof(place_t))   /* the record before the AUTO lane */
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

static int clip_users(uint32_t c)                /* placements and THE TABLE's slots that show clip c */
{
    uint32_t l, i;
    int n = 0;
    for (l = 0; l < NLANES; l++) {
        for (i = 0; i < NPLACE; i++)
            n += arr.pl[l][i].clip == c + 1u;
        for (i = 0; i < NSLOT; i++)              /* (a clip only a slot holds is kept: recorded into a slot) */
            n += TBL(l, i) == c + 1u;
    }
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
    if (k->lane == L_DRUMS || k->lane == L_AUTO)
        for (i = 0; i < k->n; i++)
            if (k->ev[i].vel && k->ev[i].tick == tick && k->ev[i].key == key) {
                if (k->lane == L_AUTO)           /* (an AUTO event's value is its len) */
                    k->ev[i].len = (uint16_t)len;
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
        if (e->tick >= bars * TPB_MAX || e->vel > 127u ||
            (k->lane == L_DRUMS ? e->key >= NDRUM : k->lane == L_AUTO ? e->key >= NAUTO : e->key > 127u))
            e->vel = 0;                          /* dropped at the next compaction */
        if (k->lane == L_AUTO) {                 /* its value + 1 */
            if (e->len < 1u || e->len > AUTO_MAX[e->key % NAUTO] + 1u)
                e->vel = 0;
        } else if (k->lane != L_DRUMS && (e->len < 1u || e->len > bars * TPB_MAX))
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

static void model_fix(void);

static void model_load(void)                     /* defaults, then each record over them, checked */
{
    uint32_t s, c;
    model_defaults();
    if (store_load(SLOT_SET, APP_ID, &set, sizeof set) < 8)
        set_defaults();
    set_check();
    meter_now();
    if (store_load(SLOT_SND, APP_ID, &snd, sizeof snd) < 8)
        snd_defaults();
    snd_check();
    for (s = 0; s < NCLIPS / CLIPS_PER_SLOT; s++)
        if (store_load(SLOT_CLIP0 + s, APP_ID, &clips[s * CLIPS_PER_SLOT], CLIPS_PER_SLOT * sizeof(clip_t)) !=
            (int32_t)(CLIPS_PER_SLOT * sizeof(clip_t)))
            memset(&clips[s * CLIPS_PER_SLOT], 0, CLIPS_PER_SLOT * sizeof(clip_t));
    for (c = 0; c < NCLIPS; c++)
        clip_check(&clips[c]);
    {                                            /* v0.5's record has five lanes: the AUTO lane's placements, appended
                                                  * at its end, load empty (model_defaults zeroed them) */
        int32_t n = store_load(SLOT_ARR, APP_ID, &arr, sizeof arr);
        if (n != (int32_t)sizeof arr && n != (int32_t)ARR_V5_SIZE)
            memset(&arr, 0, sizeof arr);
    }
    model_fix();
    dirty = 0;
}

static void model_fix(void)                      /* the clips and placements made consistent, after a load */
{
    uint32_t l, i, c;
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
    for (l = 0; l < NLANES; l++)                 /* a slot must hold a live clip of its lane */
        for (i = 0; i < NSLOT; i++) {
            c = TBL(l, i);
            if (c && (c > NCLIPS || !clips[c - 1u].used || clips[c - 1u].lane != l))
                TBL(l, i) = 0;
        }
    for (c = 0; c < NCLIPS; c++)                 /* a clip no placement or slot shows is free */
        if (clips[c].used && !clip_users(c))
            clips[c].used = 0;
    arr_gen++;
    model_gen++;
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
/* the mixer and the FX as a new song has them (the Mixer and FX views' HOME+EDIT twice, and song_new) */
static void mix_reset(void)                      /* every lane's level, pan, mute and solo */
{
    uint32_t l;
    for (l = 0; l < NSLN; l++) {
        set.lvl[l] = 100;
        set.pan[l] = 64;
        set.mute[l] = set.solo[l] = 0;
    }
}
static void fx_reset(void)                       /* the delay, the reverb, every lane's FX and sends */
{
    uint32_t l;
    for (l = 0; l < NSLN; l++) {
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
}

/* Every clip and placement gone, the loop back to bars 1..4, the cursor home (song_new below starts the rest over
 * too; lib_load fills its song in after this). Nothing is stored until SAVE (the whole project is marked to be), so a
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
    memset(set.tbl, 0, sizeof set.tbl);          /* THE TABLE's slots: the clips they held are gone */
    memset(set.tbl_hi, 0, sizeof set.tbl_hi);
    memset(set.tbl_auto, 0, sizeof set.tbl_auto);
    for (c = 0; c < NCLIPS; c++)
        clips[c].used = 0;
    arr_gen++;
    model_gen++;
    set.loop_a = 0;
    set.loop_b = 4;
    set.cursor = 0;
    set.song = 0;                                /* (not a library song until it is stored as one) */
    dirty = ~0u >> 13;                           /* all of it, for SAVE */
}

/* HOME+EDIT twice, or NEW SONG in the loader: a new song is a new song, so nothing of the last one carries over into
 * it: no clips, the sounds back to the defaults (the drum kit, BASS, LEAD, PAD, PLUCK), the mixer and the FX at their
 * defaults, 120 BPM in 4/4 with no swing, scale lock, arps and chords off, THE TABLE empty. The unit's own setup
 * stays (as for the demo): the MIDI channels, clock source, notes out, key velocity, count-in, Bluetooth, USB host,
 * the metronome, the octave and the zoom. The performance FX are turned off by the caller (dbx_pfx.c). */
static void song_new(void)
{
    uint8_t ch[NSLN], keep[11] = {set.clock, set.notes_out, set.key_vel, set.countin, set.BUSTED, set.bt, set.uhost,
                                    set.metro, set.oct, set.zoom, set.keyoff};
    song_clear();                                /* (the clips emptied first, as a block may be reading them) */
    memcpy(ch, set.ch, sizeof ch);
    set_defaults();
    memcpy(set.ch, ch, sizeof ch);
    set.clock = keep[0];
    set.notes_out = keep[1];
    set.key_vel = keep[2];
    set.countin = keep[3];
    set.BUSTED = keep[4];
    set.bt = keep[5];
    set.uhost = keep[6];
    set.metro = keep[7];
    set.oct = keep[8];
    set.zoom = keep[9];
    set.keyoff = keep[10];
    meter_now();
    snd_defaults();
    arr_gen++;
    model_gen++;
    dirty = ~0u >> 13;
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
    uint8_t ch[NSLN], keep[8] = {set.clock, set.notes_out, set.key_vel, set.countin, set.BUSTED, set.bt, set.uhost,
                                   set.keyoff};
    int c;
    uint32_t i, k;
    memcpy(ch, set.ch, sizeof ch);
    model_defaults();
    meter_now();                                 /* 4/4 (before the clips: their lengths are in its bars) */
    memcpy(set.ch, ch, sizeof ch);
    set.clock = keep[0];
    set.notes_out = keep[1];
    set.key_vel = keep[2];
    set.countin = keep[3];
    set.BUSTED = keep[4];
    set.bt = keep[5];
    set.uhost = keep[6];
    set.keyoff = keep[7];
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
    {                                            /* THE TABLE dealt for it: four hands of the song's parts (the
                                                  * groove; with the pad; everything; a break, pad and piano) */
        static const uint8_t ROWS[4] = {0x03, 0x0B, 0x1F, 0x18};   /* bit l: lane l plays in the row */
        for (k = 0; k < 4u; k++)
            for (i = 0; i < NLANES; i++)
                TBL(i, k) = (uint8_t)(ROWS[k] >> i & 1u ? arr.pl[i][0].clip : 0u);
    }
    arr_gen++;
    model_gen++;
    dirty = ~0u >> 13;                           /* all of it, for SAVE */
}

/* ------------------------------------------------------- the song library --- */
/* More songs than the one in memory: the store's slots 19..35 (17 blocks of 4 KB, NLIB) hold saved songs, each as
 * one stream (song_stream: the settings, the sounds, the placements, the used clips with only their events) cut
 * into parts of LIB_DATA bytes, a part a block. A short song is one block; the largest possible (64 full clips)
 * fits the 17. Every part starts with a lib_head_t: the song's number (1..NSONG; 0 marks a free block), the part,
 * how many there are, and the save they belong to (gen): a song is the newest gen whose parts are all there, so a
 * save cut off by a power loss falls back to the one before when it went to free blocks (it takes free blocks
 * first, the song's own old ones only when it must). The song in memory and its working records (slots 0..18)
 * stay as they were: power-on loads those; set.song says which library song it is, so SAVE updates that copy.
 * The same stream, framed in SysEx, is what the loader's SEND puts out over USB (OpenMelodies SongMaker imports
 * it: docs/SPEC.md "The song stream"). */
#define SLOT_LIB0 19u
#define NLIB 17u
#define NSONG 17u
#define LIB_MAGIC 0x31584243u    /* "CBX1" */
#define LIB_HEAD 16u
#define LIB_DATA (STORE_MAX - LIB_HEAD)   /* 4060 B of the stream a block */
#define LIB_ALL ((1u << NLIB) - 1u)
typedef struct {
    uint32_t magic;
    uint8_t song, part, nparts, meter;   /* song 1..NSONG, 0: a free block; part 0 .. nparts - 1; MT_* */
    uint16_t gen, len;                   /* the save it is from; the stream bytes in this block */
    uint8_t bpm, bars, nclips, _r;       /* what the loader lists (each part carries them) */
} lib_head_t;
_Static_assert(sizeof(lib_head_t) == LIB_HEAD, "the library's block head is 16 bytes");
_Static_assert(SLOT_LIB0 + NLIB <= STORE_SLOTS, "the library fits the store");
_Static_assert(NCLIPS * (4u + CLIPEV * sizeof(ev_t)) + NLANES * NPLACE * 4u + 512u <= NLIB * LIB_DATA,
               "the largest song fits the library");
typedef struct {
    uint8_t parts, bpm, bars, meter, nclips, _r;   /* parts 0: no such song */
    uint16_t gen;
    uint32_t slots;              /* its blocks (bit i: slot SLOT_LIB0 + i) */
} lib_song_t;
static lib_song_t lib[NSONG + 1u];   /* [1..NSONG] */
static uint8_t lib_part[NLIB];       /* the part each used block holds */
static uint32_t lib_used;            /* the blocks songs hold */
static uint8_t lib_scanned;
static uint8_t lib_buf[STORE_MAX] __attribute__((section(".pool")));

static uint32_t popc(uint32_t v) { return (uint32_t)__builtin_popcount(v); }
static uint32_t lib_free(void) { return NLIB - popc(lib_used); }

static void lib_scan(void)                       /* every block's head; each song its newest whole save */
{
    lib_head_t h[NLIB];
    uint32_t i, j, k;
    memset(lib, 0, sizeof lib);
    lib_used = 0;
    for (i = 0; i < NLIB; i++) {
        memset(&h[i], 0, sizeof h[i]);
        if (store_load(SLOT_LIB0 + i, APP_ID, &h[i], LIB_HEAD) < (int32_t)LIB_HEAD || h[i].magic != LIB_MAGIC ||
            h[i].song > NSONG || !h[i].nparts || h[i].nparts > NLIB || h[i].part >= h[i].nparts ||
            h[i].len > LIB_DATA)
            h[i].song = 0;
    }
    for (i = 0; i < NLIB; i++) {                 /* each (song, gen) seen: whole? the newer of two whole ones */
        uint32_t got = 0, slots = 0;
        lib_song_t *s;
        if (!h[i].song)
            continue;
        for (j = 0; j < NLIB; j++)
            if (h[j].song == h[i].song && h[j].gen == h[i].gen && h[j].nparts == h[i].nparts &&
                !(got >> h[j].part & 1u)) {
                got |= 1u << h[j].part;
                slots |= 1u << j;
            }
        if (got != (1u << h[i].nparts) - 1u)
            continue;
        s = &lib[h[i].song];
        if (s->parts && (int16_t)(h[i].gen - s->gen) <= 0)
            continue;
        s->parts = h[i].nparts;
        s->gen = h[i].gen;
        s->slots = slots;
        s->bpm = h[i].bpm;
        s->bars = h[i].bars;
        s->meter = h[i].meter < NMETER ? h[i].meter : 0u;
        s->nclips = h[i].nclips;
    }
    for (k = 1; k <= NSONG; k++)
        lib_used |= lib[k].slots;
    for (i = 0; i < NLIB; i++)
        lib_part[i] = h[i].part;
    lib_scanned = 1;
}

static uint32_t song_bars(void)                  /* the song's length: the end of its last placement */
{
    uint32_t l, i, e = 0;
    for (l = 0; l < NLANES; l++)
        for (i = 0; i < NPLACE; i++)
            if (arr.pl[l][i].clip && (uint32_t)arr.pl[l][i].start + arr.pl[l][i].len > e)
                e = (uint32_t)arr.pl[l][i].start + arr.pl[l][i].len;
    return e;
}

static uint32_t song_clips(void)
{
    uint32_t c, n = 0;
    for (c = 0; c < NCLIPS; c++)
        n += clips[c].used;
    return n;
}

/* the writer: counts (lw.count), cuts the stream into blocks, or hands each piece to lw.sink (the SysEx dump) */
static struct {
    uint32_t size, fill, part, nparts, err, count;
    void (*sink)(const uint8_t *p, uint32_t n);
    uint8_t song, bars, nclips;
    uint16_t gen;
    uint8_t slot[NLIB];
} lw;

static void lw_flush(void)
{
    lib_head_t h;
    if (lw.count || lw.sink || !lw.fill)
        return;
    h.magic = LIB_MAGIC;
    h.song = lw.song;
    h.part = (uint8_t)lw.part;
    h.nparts = (uint8_t)lw.nparts;
    h.meter = set.meter;
    h.gen = lw.gen;
    h.len = (uint16_t)lw.fill;
    h.bpm = set.bpm;
    h.bars = lw.bars;
    h.nclips = lw.nclips;
    h._r = 0;
    memcpy(lib_buf, &h, LIB_HEAD);
    if (lw.part >= lw.nparts || store_save(SLOT_LIB0 + lw.slot[lw.part], APP_ID, lib_buf, LIB_HEAD + lw.fill))
        lw.err = 1;
    lw.part++;
    lw.fill = 0;
}

static void lw_put(const void *src, uint32_t n)
{
    const uint8_t *p = (const uint8_t *)src;
    lw.size += n;
    if (lw.count)
        return;
    if (lw.sink) {
        lw.sink(p, n);
        return;
    }
    while (n) {
        uint32_t k = LIB_DATA - lw.fill;
        if (k > n)
            k = n;
        memcpy(lib_buf + LIB_HEAD + lw.fill, p, k);
        lw.fill += k;
        p += k;
        n -= k;
        if (lw.fill == LIB_DATA)
            lw_flush();
    }
}

/* The stream, version 1 (docs/SPEC.md "The song stream"; append-only, all little-endian):
 *   u16 n, then n bytes of set_t      (a reader takes what it knows and skips the rest)
 *   u16 n, then n bytes of snd_t
 *   u16 placements, each: lane, clip index, start bar, length in bars (4 bytes)
 *   u8 clips, each: index, lane, bars, events n, then n x ev_t (8 bytes: tick u16, key, vel, len u16, 0 u16) */
static void song_stream(void)
{
    uint32_t l, i, c;
    uint16_t n;
    uint8_t b[4];
    n = (uint16_t)sizeof set;
    lw_put(&n, 2);
    lw_put(&set, sizeof set);
    n = (uint16_t)sizeof snd;
    lw_put(&n, 2);
    lw_put(&snd, sizeof snd);
    n = 0;
    for (l = 0; l < NLANES; l++)
        for (i = 0; i < NPLACE; i++)
            n = (uint16_t)(n + (arr.pl[l][i].clip != 0u));
    lw_put(&n, 2);
    for (l = 0; l < NLANES; l++)
        for (i = 0; i < NPLACE; i++)
            if (arr.pl[l][i].clip) {
                b[0] = (uint8_t)l;
                b[1] = (uint8_t)(arr.pl[l][i].clip - 1u);
                b[2] = arr.pl[l][i].start;
                b[3] = arr.pl[l][i].len;
                lw_put(b, 4);
            }
    b[0] = (uint8_t)song_clips();
    lw_put(b, 1);
    for (c = 0; c < NCLIPS; c++)
        if (clips[c].used) {
            b[0] = (uint8_t)c;
            b[1] = clips[c].lane;
            b[2] = clips[c].bars;
            b[3] = clips[c].n;
            lw_put(b, 4);
            lw_put(clips[c].ev, (uint32_t)clips[c].n * sizeof(ev_t));
        }
}

static void lib_compact(void)                    /* the deleted events out first: they are not stored */
{
    uint32_t c;
    for (c = 0; c < NCLIPS; c++)
        if (clips[c].used)
            clip_compact(c);
}

static uint32_t lib_blocks(void)                 /* the blocks the song in memory takes as it is */
{
    memset(&lw, 0, sizeof lw);
    lw.count = 1;
    song_stream();
    return (lw.size + LIB_DATA - 1u) / LIB_DATA;
}

static int lib_clear_block(uint32_t i)           /* a block marked free (a head of song 0, nothing after it) */
{
    lib_head_t h;
    memset(&h, 0, sizeof h);
    h.magic = LIB_MAGIC;
    return store_save(SLOT_LIB0 + i, APP_ID, &h, LIB_HEAD);
}

/* the song in memory as library song k (1..NSONG): 0 = stored, -1 no room (nothing written), -2 a flash error */
static int lib_store(uint32_t k)
{
    uint32_t np, mine, avail, i, n = 0, old = set.song;
    if (k < 1u || k > NSONG)
        return -1;
    if (!lib_scanned)
        lib_scan();
    lib_compact();
    set.song = (uint8_t)k;                       /* (in the stream: a loaded song knows its number) */
    np = lib_blocks();
    mine = lib[k].slots;
    avail = (~lib_used & LIB_ALL) | mine;
    if (popc(avail) < np) {
        set.song = (uint8_t)old;
        return -1;
    }
    memset(&lw, 0, sizeof lw);
    for (i = 0; i < NLIB && n < np; i++)         /* free blocks first, then the song's own */
        if (avail >> i & 1u && !(mine >> i & 1u))
            lw.slot[n++] = (uint8_t)i;
    for (i = 0; i < NLIB && n < np; i++)
        if (mine >> i & 1u)
            lw.slot[n++] = (uint8_t)i;
    lw.nparts = np;
    lw.song = (uint8_t)k;
    lw.gen = (uint16_t)(lib[k].gen + 1u);
    lw.bars = (uint8_t)(song_bars() > 255u ? 255u : song_bars());
    lw.nclips = (uint8_t)song_clips();
    song_stream();
    lw_flush();
    if (!lw.err)                                 /* the old save's blocks this one did not reuse: free */
        for (i = 0; i < NLIB; i++)
            if (mine >> i & 1u) {
                uint32_t j, reused = 0;
                for (j = 0; j < np; j++)
                    reused |= lw.slot[j] == i;
                if (!reused)
                    lib_clear_block(i);
            }
    if (set.song != old)
        dirty |= DIRTY_SET;
    lib_scan();
    return lw.err ? -2 : 0;
}

static int lib_delete(uint32_t k)
{
    uint32_t i;
    int err = 0;
    if (k < 1u || k > NSONG || !lib[k].parts)
        return -1;
    for (i = 0; i < NLIB; i++)
        if (lib[k].slots >> i & 1u)
            err |= lib_clear_block(i);
    if (set.song == k) {
        set.song = 0;
        dirty |= DIRTY_SET;
    }
    lib_scan();
    return err ? -2 : 0;
}

static uint32_t lib_new_number(void)             /* the lowest song number not taken, 0: all are */
{
    uint32_t k;
    if (!lib_scanned)
        lib_scan();
    for (k = 1; k <= NSONG; k++)
        if (!lib[k].parts)
            return k;
    return 0;
}

/* the reader: the parts of song k in order */
static struct {
    uint32_t part, nparts, pos, len, err;
    uint8_t slot[NLIB];
    uint8_t song;
    uint16_t gen;
} lr;

static int lr_next(void)
{
    lib_head_t h;
    int32_t n;
    if (lr.part >= lr.nparts)
        return -1;
    n = store_load(SLOT_LIB0 + lr.slot[lr.part], APP_ID, lib_buf, STORE_MAX);
    memcpy(&h, lib_buf, LIB_HEAD);
    if (n < (int32_t)LIB_HEAD || h.magic != LIB_MAGIC || h.song != lr.song || h.gen != lr.gen ||
        h.part != lr.part || (uint32_t)n < LIB_HEAD + h.len)
        return -1;
    lr.len = h.len;
    lr.pos = 0;
    lr.part++;
    return 0;
}

static void lr_get(void *dst, uint32_t n)        /* n bytes (zeros past the end: lr.err); dst 0: skip them */
{
    uint8_t *d = (uint8_t *)dst;
    while (n) {
        uint32_t k;
        if (lr.pos >= lr.len && lr_next() < 0) {
            if (d)
                memset(d, 0, n);
            lr.err = 1;
            return;
        }
        k = lr.len - lr.pos < n ? lr.len - lr.pos : n;
        if (d) {
            memcpy(d, lib_buf + LIB_HEAD + lr.pos, k);
            d += k;
        }
        lr.pos += k;
        n -= k;
    }
}

static void lr_read_into(void *dst, uint32_t have)   /* a u16 length, then that many bytes: what fits into dst */
{
    uint8_t b[2];
    uint32_t n;
    lr_get(b, 2);
    n = (uint32_t)b[0] | (uint32_t)b[1] << 8;
    lr_get(dst, n < have ? n : have);
    if (n > have)
        lr_get(0, n - have);
}

/* library song k in place of the song in memory: 0 = loaded, -1 none, -2 damaged (what was readable is loaded).
 * The MIDI and Global setup (channels, clock, notes out, key velocity, count-in, octave) stay, as for the demo.
 * Nothing is stored until SAVE. */
static int lib_load(uint32_t k)
{
    uint8_t ch[NSLN], keep[9], b[4];
    uint32_t i, n, nl[NLANES], c;
    if (!lib_scanned)
        lib_scan();
    if (k < 1u || k > NSONG || !lib[k].parts)
        return -1;
    memset(&lr, 0, sizeof lr);
    memset(nl, 0, sizeof nl);
    lr.song = (uint8_t)k;
    lr.gen = lib[k].gen;
    lr.nparts = lib[k].parts;
    for (i = 0; i < NLIB; i++)
        if (lib[k].slots >> i & 1u && lib_part[i] < lr.nparts)
            lr.slot[lib_part[i]] = (uint8_t)i;
    memcpy(ch, set.ch, sizeof ch);
    keep[0] = set.clock;
    keep[1] = set.notes_out;
    keep[2] = set.key_vel;
    keep[3] = set.countin;
    keep[4] = set.oct;
    keep[5] = set.BUSTED;
    keep[6] = set.bt;
    keep[7] = set.uhost;
    keep[8] = set.keyoff;
    song_clear();                                /* the clips emptied first: a block may be reading them */
    model_defaults();
    lr_read_into(&set, sizeof set);
    memcpy(set.ch, ch, sizeof ch);
    set.clock = keep[0];
    set.notes_out = keep[1];
    set.key_vel = keep[2];
    set.countin = keep[3];
    set.oct = keep[4];
    set.BUSTED = keep[5];
    set.bt = keep[6];
    set.uhost = keep[7];
    set.keyoff = keep[8];
    set_check();
    set.song = (uint8_t)k;
    meter_now();
    lr_read_into(&snd, sizeof snd);
    if (snd.ver != SND_VER)
        snd_defaults();
    snd_check();
    lr_get(b, 2);
    n = (uint32_t)b[0] | (uint32_t)b[1] << 8;
    for (i = 0; i < n && !lr.err; i++) {
        lr_get(b, 4);
        if (b[0] < NLANES && b[1] < NCLIPS && nl[b[0]] < NPLACE) {
            place_t *p = &arr.pl[b[0]][nl[b[0]]++];
            p->clip = (uint8_t)(b[1] + 1u);
            p->start = b[2];
            p->len = b[3];
        }
    }
    lr_get(b, 1);
    n = b[0];
    for (i = 0; i < n && !lr.err; i++) {
        lr_get(b, 4);
        c = b[0];
        if (c >= NCLIPS || b[3] > CLIPEV || clips[c].used) {
            lr_get(0, (uint32_t)b[3] * sizeof(ev_t));
            continue;
        }
        lr_get(clips[c].ev, (uint32_t)b[3] * sizeof(ev_t));
        clips[c].lane = b[1];
        clips[c].bars = b[2];
        clips[c].used = 1;
        RING_PUBLISH();                          /* the events whole before the count shows them */
        clips[c].n = b[3];
        clip_check(&clips[c]);
    }
    model_fix();
    dirty = ~0u >> 13;                           /* all of it, for SAVE */
    return lr.err ? -2 : 0;
}
