/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Alex Wang */
/* The audio ISR's side of Cardbox: the transport and its sample-counting clock, the arrangement's playback, the
 * keys and MIDI played live, what a take records, MIDI out, then dsp_render. The main loop talks to it through sq's
 * volatile fields (requests it takes at a block start, values it publishes) and reads takes from the record queue;
 * it never edits the voices.
 *
 * The clock: TPQ ticks a quarter, a tick every FS * 60 / (bpm * TPQ) samples, counted in whole samples per block with
 * the remainder kept (acc), so the tempo is exact over time; at 240 BPM a tick is 2.6 ms, so a block (0.73 ms) holds
 * at most one. Events play on the tick they sit on (block-accurate: 0.73 ms). */

static const uint8_t WHITE[16] = {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26};   /* white keys F3..G5 */
#define NKEYS 27u
#define KEY0 53u                 /* note key 0 is F3 */
#define CLK_THR ((uint32_t)FS * 60u)

static int pad_of_key(uint32_t k)                /* the drum a key plays (the 8 lowest white keys), -1: none */
{
    uint32_t i;
    for (i = 0; i < NDRUM; i++)
        if (WHITE[i] == k)
            return (int)i;
    return -1;
}

static int step_of_key(uint32_t k)               /* the step 0..15 a white key edits, -1: a black key */
{
    uint32_t i;
    for (i = 0; i < 16u; i++)
        if (WHITE[i] == k)
            return (int)i;
    return -1;
}

/* MIDI in on the drum lane: the GM drum notes 35..50, the ones Cardbox has no voice for played by their nearest
 * (35 kick, 40 snare, 41 / 43 low tom, 44 closed hat, 47 / 48 high tom, 49 crash as the open hat), then the FM-1's own
 * key layout (the 8 white keys F3..F4, notes 53..65, as on the panel), so a keyboard around middle C plays the pads
 * too. The two ranges do not overlap. -1: no drum. */
static const int8_t GM_DRUM[16] = {0, 0, 7, 1, 2, 1, 5, 3, 5, 3, 5, 4, 6, 6, 4, 6};   /* notes 35..50 */

static int drum_of_note(uint32_t note)
{
    if (note >= 35u && note <= 50u)
        return GM_DRUM[note - 35u];
    if (note >= KEY0 && note < KEY0 + NKEYS)
        return pad_of_key(note - KEY0);
    return -1;
}

/* takes: what was played while recording, for the main loop to write into clips (dbx_ui.c rec_drain) */
typedef struct {
    uint32_t abs;                /* song tick where it was played (not quantized yet) */
    uint32_t mono;               /* the same moment on the clock that never wraps (sq.mono: a slot's take) */
    uint16_t len;                /* synth notes: ticks held */
    uint8_t lane, key, vel, _r;
} rec_t;
#define RQ 64u
static rec_t recq[RQ];
static volatile uint32_t rq_w, rq_r;

static struct {
    /* main loop -> ISR */
    volatile uint8_t play_req, stop_req, silence_req;
    volatile uint32_t start_tick;
    volatile uint8_t lane;       /* the lane the keys and MIDI play */
    volatile uint8_t keys_play;  /* 0: the keys edit (the Clip view's steps), they do not play */
    volatile uint8_t rec;        /* REC armed */
    volatile uint8_t sfx_req;    /* the opening's sounds: drums to hit (bit d), taken at a block start */
    volatile uint8_t sfx_vel;
    /* ISR -> main loop */
    volatile uint8_t playing;
    volatile uint32_t pos;       /* the next tick */
    volatile uint32_t clock_out; /* MIDI clocks sent (for the tests and a future display) */
    volatile uint32_t count;     /* the count-in: ticks left before the take (0: none) */
    volatile uint32_t ext_dt;    /* the clock in: samples between clocks, averaged (0: none yet) */
    /* the ISR's own */
    uint32_t acc, prev_keys;
    uint32_t cur_bar;
    uint8_t was_rec;             /* recording at the end of the last block (rec_flush when a take ends) */
    uint8_t gen;
    int16_t cur_pl[NLANES];
    uint8_t key_on[NKEYS], key_lane[NKEYS], key_note[NKEYS][NCHORD], key_n[NKEYS];   /* a key's notes (its chord) */
    uint32_t key_start[NKEYS];
    uint8_t midi_on[128];        /* lane + 1 a MIDI note plays, 0: off */
    uint8_t midi_vel[128];       /* its note-on velocity, for the take */
    uint32_t midi_start[128];
    uint32_t live_tick[NLANES + NDRUM];   /* the last live hit per drum (0..7) and per synth lane (8..11) */
    uint8_t seq_note[NSYN][NPOLY];   /* the notes the arrangement plays per synth lane (MONO: [0]), 0xFF: none */
    uint32_t seq_off[NSYN][NPOLY];
    /* count-in and the clock in */
    uint32_t ext;                /* ticks owed by MIDI clocks in (4 a clock), taken by transport_block */
    uint32_t samples, f8_at;     /* samples since boot; the last clock's */
    uint32_t count_beat;         /* the count-in: ticks to its next click */
    uint32_t bar_len;            /* the ticks a bar the playhead counts in (meter_take moves it to a new meter) */
    uint8_t meter;               /* the meter it is in */
    /* the take's pre-roll (pre_take): when each drum, key and MIDI note was last struck while not recording, in
     * units of 256 samples (5.8 ms, bit 0 set: 0 is never), and the drum's velocity */
    uint16_t drum_at[NDRUM], key_at[NKEYS], midi_at[128];
    uint8_t drum_vel[NDRUM];
    /* THE TABLE (tb_tick): main loop -> ISR */
    volatile uint8_t tb_q[NLANES];     /* queued for the next launch point: slot + 1, TB_STOP, TB_HOME; 0 none (the
                                        * ISR clears it as it fires: a byte, and the ISR is not interrupted by the
                                        * main loop, so a request written meanwhile is never lost) */
    volatile uint8_t tb_recl[NLANES];  /* the lane's slot is being recorded into: its clip runs on to 8 bars */
    volatile uint8_t no_take;          /* THE TABLE is up and nothing is recorded into a slot: no takes */
    /* ISR -> main loop */
    volatile uint8_t tb_mode[NLANES];  /* TBM_ARR the arrangement, TBM_CLIP a slot's clip, TBM_STOP silent */
    volatile uint8_t tb_slot[NLANES];  /* the slot playing + 1 */
    volatile uint32_t tb_lt[NLANES];   /* where it is in its clip (ticks) */
    volatile uint32_t mono;            /* ticks played since boot: never wraps with the loop (a slot's take) */
    uint8_t tb_clip[NLANES];           /* its clip + 1 */
    uint8_t tb_first;                  /* the transport has just started: what is queued fires on the first tick */
    uint8_t auto_chase;                /* the AUTO lane takes its values at the next tick from its clip (a jump) */
} sq;

/* THE TABLE's launches, for the main loop (dbx_ui.c table_follow: the performance into the arrangement, a slot's
 * take): what fired or started over, where. */
#define TB_STOP 0x80u
#define TB_HOME 0x81u
#define TB_WRAP 0x40u            /* | the slot: its clip started over (its end, or the loop's) */
enum { TBM_ARR, TBM_CLIP, TBM_STOP };
typedef struct {
    uint32_t pos, mono;
    uint8_t lane, what, _r[2];
} tbe_t;
#define TBQ 32u
static tbe_t tbeq[TBQ];
static volatile uint32_t tbe_w, tbe_r;

static int recording(void) { return sq.rec && sq.playing && !sq.count; }

/* A take's pre-roll: a hit up to PRE_UNITS (34 x 256 samples, ~200 ms) before recording began counts as played on
 * its first tick. Players hit the downbeat a little early (after the count-in's clicks), or press a pad together
 * with PLAY, and the main loop takes PLAY a frame later than the ISR sees the key (a full redraw is ~75 ms): that
 * first note used to sound and not be recorded. */
#define PRE_UNITS 34u
static uint16_t pre_stamp(void) { return (uint16_t)((sq.samples >> 8) | 1u); }
static int pre_fresh(uint16_t at) { return at && (uint16_t)(pre_stamp() - at) <= PRE_UNITS; }

static uint32_t span(uint32_t from, uint32_t to);

static __attribute__((noinline)) void rec_push(uint32_t lane, uint32_t key, uint32_t vel, uint32_t abs, uint32_t len)
{
    rec_t *r;
    if (rq_w - rq_r >= RQ || sq.no_take)
        return;                                  /* the main loop is behind: a hit is lost, never a crash; THE
                                                  * TABLE up and no slot recording: nothing is a take */
    r = &recq[rq_w % RQ];
    r->abs = abs;
    r->mono = sq.mono - span(abs, sq.pos);       /* (abs is now, or a held note's start) */
    r->len = (uint16_t)(len > 0xFFFFu ? 0xFFFFu : len);
    r->lane = (uint8_t)lane;
    r->key = (uint8_t)key;
    r->vel = (uint8_t)vel;
    RING_PUBLISH();
    rq_w++;
}

/* A take ends (STOP, REC off, PLAY again) with synth notes still held: they go into it as long as they were held up
 * to now, and are not recorded again when they let go (their start forgotten). Without this the last held note of
 * a take, or a chord held through STOP, was lost. A rare path: noinline, out of the block's loop. */
static __attribute__((noinline)) void rec_flush(void)
{
    uint32_t k, len, i;
    for (k = 0; k < NKEYS; k++)
        if (sq.key_on[k] && sq.key_lane[k] != L_DRUMS && sq.key_start[k] != 0xFFFFFFFFu) {
            len = span(sq.key_start[k], sq.pos);
            for (i = 0; i < sq.key_n[k]; i++)    /* (a chord: each of its notes) */
                rec_push(sq.key_lane[k], sq.key_note[k][i], set.key_vel, sq.key_start[k], len ? len : 1u);
            sq.key_start[k] = 0xFFFFFFFFu;
        }
    for (k = 0; k < 128u; k++)
        if (sq.midi_on[k] && sq.midi_on[k] - 1u != L_DRUMS && sq.midi_start[k] != 0xFFFFFFFFu) {
            len = span(sq.midi_start[k], sq.pos);
            rec_push(sq.midi_on[k] - 1u, k, sq.midi_vel[k], sq.midi_start[k], len ? len : 1u);
            sq.midi_start[k] = 0xFFFFFFFFu;
        }
}

/* Recording has just begun (PLAY with REC, the count-in's end, REC while playing): the pre-roll's hits into the take
 * at the playhead (a drum as a hit; a synth note still held from here, as if struck now). A rare path: noinline. */
static __attribute__((noinline)) void pre_take(void)
{
    uint32_t k;
    for (k = 0; k < NDRUM; k++) {
        if (pre_fresh(sq.drum_at[k])) {
            rec_push(L_DRUMS, k, sq.drum_vel[k], sq.pos, 0);
            sq.live_tick[k] = sq.pos;
        }
        sq.drum_at[k] = 0;
    }
    for (k = 0; k < NKEYS; k++) {
        if (sq.key_on[k] && sq.key_lane[k] != L_DRUMS && sq.key_start[k] == 0xFFFFFFFFu && pre_fresh(sq.key_at[k])) {
            sq.key_start[k] = sq.pos;
            sq.live_tick[NDRUM + sq.key_lane[k] - 1u] = sq.pos;
        }
        sq.key_at[k] = 0;
    }
    for (k = 0; k < 128u; k++) {
        if (sq.midi_on[k] && sq.midi_on[k] - 1u != L_DRUMS && sq.midi_start[k] == 0xFFFFFFFFu &&
            pre_fresh(sq.midi_at[k])) {
            sq.midi_start[k] = sq.pos;
            sq.live_tick[NDRUM + sq.midi_on[k] - 2u] = sq.pos;
        }
        sq.midi_at[k] = 0;
    }
}

/* End of a block: whether a take is running now; one that has just begun gets the pre-roll's hits. Its own call
 * (not inlined into app_audio): there the compiler laid the rare branch out before the block's loop and jumped back
 * to it, which made the whole loop count twice in the ISR's cost (tests/target_budget.py). */
static __attribute__((noinline)) void rec_edge(void)
{
    uint8_t r = (uint8_t)recording();
    if (r && !sq.was_rec)
        pre_take();
    sq.was_rec = r;
}

/* the loader's SysEx dump (dbx_ui.c dump_frame): bytes from the main loop, sent from here as USB-MIDI SysEx packets
 * (CIN 4: three bytes on, 5..7: the end with 1..3), at most 8 a block and only while the USB ring has room for the
 * clock and notes besides. While it runs (dump_active) no notes go out: they would land inside the message. */
#define DUMPQ 512u
static uint8_t dumpq[DUMPQ];
static volatile uint32_t dumpq_w, dumpq_r;
static volatile uint8_t dump_active;

static __attribute__((noinline)) void sysex_block(void)
{
    uint32_t k;
    for (k = 0; k < 8u && dumpq_r != dumpq_w && usb.config && mo_w - mo_r < MQ - 16u; k++) {
        uint32_t n = 0, avail = dumpq_w - dumpq_r, end = 0, pkt;
        uint8_t b[3] = {0, 0, 0};
        while (n < 3u && n < avail) {
            b[n] = dumpq[(dumpq_r + n) % DUMPQ];
            if (b[n++] == 0xF7u) {
                end = 1;
                break;
            }
        }
        if (!end && n < 3u)
            break;                               /* a whole packet next time */
        pkt = (end ? 4u + n : 4u) | (uint32_t)b[0] << 8 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 24;
        midi_out_event(pkt);
        RING_PUBLISH();
        dumpq_r += n;
    }
}

static void midi_note(uint32_t lane, uint32_t note, uint32_t vel)   /* to the USB host, the lane's channel */
{
    if (set.notes_out && !dump_active)
        midi_out((vel ? 0x90u : 0x80u) | set.ch[lane], note, vel);
}

static uint32_t span(uint32_t from, uint32_t to)  /* ticks from a start to now, across a loop's wrap */
{
    if (to >= from)
        return to - from;
    if (loop_on())
        return (uint32_t)set.loop_b * TPB - from + to - (uint32_t)set.loop_a * TPB;
    return 1;
}

/* ------------------------------------------------------------- the arp --- */
/* Per synth lane: every note that would start or stop the voice (the keys, MIDI, the arrangement) goes through
 * lane_on / lane_off. With the lane's ARP on, they only fill its held set (the order played kept; LATCH keeps a chord
 * after the keys let go, until a new one starts), and arp_tick plays one note of it per RATE step: UP, DOWN, UP+DOWN,
 * RANDOM or AS PLAYED, over 1..4 octaves, each held GATE % of the step. Its clock is the song's ticks while playing
 * (on the grid), its own from the first note while stopped. A take records the notes held, not the arp's: a clip
 * keeps the chord, and the arp plays it again. MIDI out sends what the arp plays. */
#define NARPN 16u
static const uint8_t ARP_RATE_T[NARATE] = {96, 48, 32, 24, 16, 12};
static struct {
    uint8_t note[NARPN], vel[NARPN], n;   /* held, in the order played */
    uint8_t phys;                         /* of them, notes really down (LATCH keeps the others) */
    uint8_t cur, on;                      /* the note it sounds (0xFF: none); ARP on at the last block */
    uint32_t step, off, t0;               /* notes played; when this one ends; the free clock's first step */
} arp[NSYN];
static uint32_t arp_acc, arp_free;        /* the free clock (transport stopped): its remainder, its ticks */

static int arp_live(uint32_t s) { return set.arp[s + 1u][ARP_ON] != 0u; }

static void arp_quiet(uint32_t s)                /* the arp's note off */
{
    if (arp[s].cur != 0xFFu) {
        syn_note_off(s, arp[s].cur);
        midi_note(s + 1u, arp[s].cur, 0);
        arp[s].cur = 0xFFu;
    }
}

static __attribute__((noinline)) void lane_on(uint32_t s, uint32_t note, uint32_t vel)
{
    uint32_t i, j;
    if (!arp_live(s)) {
        syn_note_on(s, note, vel);
        return;
    }
    if (set.arp[s + 1u][ARP_LATCH] && !arp[s].phys)
        arp[s].n = 0;                            /* latched: a new chord after all were let go replaces the old */
    for (i = 0; i < arp[s].n; i++)               /* again: to the end */
        if (arp[s].note[i] == note) {
            for (j = i; j + 1u < arp[s].n; j++) {
                arp[s].note[j] = arp[s].note[j + 1u];
                arp[s].vel[j] = arp[s].vel[j + 1u];
            }
            arp[s].n--;
            break;
        }
    if (!arp[s].n) {                             /* the first note: stopped, the arp starts on the next tick */
        arp[s].step = 0;
        arp[s].t0 = arp_free + 1u;
    }
    if (arp[s].n < NARPN) {
        arp[s].note[arp[s].n] = (uint8_t)note;
        arp[s].vel[arp[s].n] = (uint8_t)vel;
        arp[s].n++;
    }
    if (arp[s].phys < 255u)
        arp[s].phys++;
}

static __attribute__((noinline)) void lane_off(uint32_t s, uint32_t note)
{
    uint32_t i, j;
    if (!arp_live(s)) {
        syn_note_off(s, note);
        return;
    }
    if (arp[s].phys)
        arp[s].phys--;
    if (set.arp[s + 1u][ARP_LATCH])
        return;
    for (i = 0; i < arp[s].n; i++)
        if (arp[s].note[i] == note) {
            for (j = i; j + 1u < arp[s].n; j++) {
                arp[s].note[j] = arp[s].note[j + 1u];
                arp[s].vel[j] = arp[s].vel[j + 1u];
            }
            arp[s].n--;
            break;
        }
    if (!arp[s].n)
        arp_quiet(s);
}

static __attribute__((noinline)) void arp_tick(uint32_t s, uint32_t t, uint32_t t0)   /* a tick of its clock */
{
    const uint8_t *p = set.arp[s + 1u];
    uint32_t rate = ARP_RATE_T[p[ARP_RATE] % NARATE], oct = (uint32_t)(p[ARP_OCT] & 3u) + 1u, n = arp[s].n, total,
             k, i, idx, note, gate;
    uint8_t ord[NARPN];
    if (arp[s].cur != 0xFFu && t >= arp[s].off)
        arp_quiet(s);
    if (!n || t < t0 || (t - t0) % rate)
        return;
    for (i = 0; i < n; i++)                      /* the order: as played, or by pitch */
        ord[i] = (uint8_t)i;
    if (p[ARP_MODE] != ARP_PLAYED)
        for (i = 1; i < n; i++) {
            uint8_t v = ord[i];
            for (k = i; k > 0u && arp[s].note[ord[k - 1u]] > arp[s].note[v]; k--)
                ord[k] = ord[k - 1u];
            ord[k] = v;
        }
    total = n * oct;
    k = arp[s].step++;
    switch (p[ARP_MODE]) {
    case ARP_DOWN: idx = total - 1u - k % total; break;
    case ARP_UPDN: {
        uint32_t per = total > 1u ? 2u * total - 2u : 1u, q = k % per;
        idx = q < total ? q : per - q;
        break;
    }
    case ARP_RAND:
        dsp_rng ^= dsp_rng << 13;
        dsp_rng ^= dsp_rng >> 17;
        dsp_rng ^= dsp_rng << 5;
        idx = dsp_rng % total;
        break;
    default: idx = k % total; break;             /* UP, AS PLAYED */
    }
    i = ord[idx % n];
    note = arp[s].note[i] + 12u * (idx / n);
    if (note > 127u)
        note = arp[s].note[i];
    arp_quiet(s);
    syn_note_on(s, note, arp[s].vel[i]);
    midi_note(s + 1u, note, arp[s].vel[i]);
    arp[s].cur = (uint8_t)note;
    gate = rate * (10u + (uint32_t)p[ARP_GATE] * 90u / 127u) / 100u;   /* 10 .. 100 % of the step */
    arp[s].off = t + (gate ? gate : 1u);
}

static void arp_block(uint32_t n)                /* once a block: ARP switched, and the free clock when stopped */
{
    uint32_t s;
    for (s = 0; s < NSYN; s++) {
        uint8_t on = (uint8_t)arp_live(s);
        if (on != arp[s].on) {
            if (on)
                syn_release_all(s);              /* notes the voice had on its own: off */
            else {
                arp_quiet(s);
                arp[s].n = arp[s].phys = 0;
            }
            arp[s].on = on;
        }
    }
    if (sq.playing)
        return;
    arp_acc += (uint32_t)set.bpm * TPQ * n;
    while (arp_acc >= CLK_THR) {
        arp_acc -= CLK_THR;
        arp_free++;
        for (s = 0; s < NSYN; s++)
            if (arp[s].on)
                arp_tick(s, arp_free, arp[s].t0);
    }
}

static void arp_restart(void)                    /* the transport started or stopped: the arp's notes from fresh */
{
    uint32_t s;
    for (s = 0; s < NSYN; s++) {
        arp_quiet(s);
        arp[s].step = 0;
        arp[s].t0 = arp_free + 1u;
    }
}

/* ------------------------------------------------------------ live --- */
static __attribute__((noinline)) void live_drum(uint32_t d, uint32_t vel)
{
    drum_trig(d, vel);
    midi_note(L_DRUMS, DRUM_GM[d], vel);
    midi_note(L_DRUMS, DRUM_GM[d], 0);
    if (recording()) {
        rec_push(L_DRUMS, d, vel, sq.pos, 0);
        sq.live_tick[d] = sq.pos;
    } else {
        sq.drum_at[d] = pre_stamp();             /* the pre-roll, in case recording starts right after */
        sq.drum_vel[d] = (uint8_t)vel;
    }
}

static __attribute__((noinline)) void live_on(uint32_t lane, uint32_t note, uint32_t vel)   /* a synth lane */
{
    lane_on(lane - 1u, note, vel);
    if (!arp_live(lane - 1u))
        midi_note(lane, note, vel);
    if (recording())
        sq.live_tick[NDRUM + lane - 1u] = sq.pos;
}

static __attribute__((noinline)) void live_off(uint32_t lane, uint32_t note, uint32_t vel, uint32_t start)
{
    lane_off(lane - 1u, note);
    if (!arp_live(lane - 1u))
        midi_note(lane, note, 0);
    if (recording() && start != 0xFFFFFFFFu) {
        uint32_t len = span(start, sq.pos);
        rec_push(lane, note, vel, start, len ? len : 1u);
    }
}

/* A key on a synth lane: its note (octave and scale lock: dbx_model.c key_map_build), or with the lane's CHORD on
 * the chord built on it (chord_notes); each note through the arp and to MIDI out as if played on its own, and kept
 * with the key so its release ends exactly those (the settings may change while it is held). */
static __attribute__((noinline)) void key_down(uint32_t k, uint32_t lane)
{
    uint32_t i, n = chord_notes(lane, key_map[k], sq.key_note[k]);
    sq.key_n[k] = (uint8_t)n;
    sq.key_on[k] = 1;
    sq.key_lane[k] = (uint8_t)lane;
    sq.key_start[k] = recording() ? sq.pos : 0xFFFFFFFFu;
    sq.key_at[k] = pre_stamp();
    for (i = 0; i < n; i++)
        live_on(lane, sq.key_note[k][i], set.key_vel);
}

static __attribute__((noinline)) void key_up(uint32_t k)
{
    uint32_t i;
    sq.key_on[k] = 0;
    if (sq.key_lane[k] != L_DRUMS)
        for (i = 0; i < sq.key_n[k]; i++)
            live_off(sq.key_lane[k], sq.key_note[k][i], set.key_vel, sq.key_start[k]);
}

static void keys_block(void)
{
    uint32_t keys = fm1_in.notes & ((1u << NKEYS) - 1u), pressed = keys & ~sq.prev_keys,
             released = sq.prev_keys & ~keys, k;
    sq.prev_keys = keys;
    while (released) {
        k = (uint32_t)__builtin_ctz(released);
        released &= released - 1u;
        if (sq.key_on[k])
            key_up(k);
    }
    if (!sq.keys_play)
        return;
    while (pressed) {
        uint32_t lane = sq.lane;
        k = (uint32_t)__builtin_ctz(pressed);
        pressed &= pressed - 1u;
        if (lane >= NSLN)                        /* the AUTO lane: the keys play nothing (they edit its steps) */
            continue;
        if (lane == L_DRUMS) {
            int d = pad_of_key(k);
            if (d >= 0)
                live_drum((uint32_t)d, set.key_vel);
        } else
            key_down(k, lane);
    }
}

/* Notes play the selected lane, except on the drum lane's channel (ch 10 by default, as a DAW's drum track or most
 * pad controllers send): those always play the drums, whatever lane is selected. */
/* MIDI clock in (Global: MIDI CLOCK USB or TRS): 24 clocks a quarter drive the transport (4 ticks each), START plays
 * from the top, CONTINUE from where it stopped, STOP stops, SONG POSITION (in 16ths) moves it while stopped. The
 * time between clocks, averaged, gives the tempo the main loop shows and the delay follows (ext_dt) */
static __attribute__((noinline)) void clock_in(uint32_t st, uint32_t d1, uint32_t d2)
{
    switch (st) {
    case 0xF8u:
        if (sq.playing)
            sq.ext += TPQ / 24u;
        {                                        /* (the first clock has no interval: f8_at 0) */
            uint32_t dt = sq.samples - sq.f8_at;
            if (sq.f8_at && dt > 0u && dt < FS / 2u)
                sq.ext_dt = sq.ext_dt ? (sq.ext_dt * 7u + dt + 4u) / 8u : dt;
            sq.f8_at = sq.samples ? sq.samples : 1u;
        }
        break;
    case 0xFAu:
        sq.start_tick = 0;
        sq.ext = 0;
        sq.play_req = 1;
        break;
    case 0xFBu:
        sq.start_tick = sq.pos;
        sq.ext = 0;
        sq.play_req = 1;
        break;
    case 0xFCu:
        sq.stop_req = 1;
        break;
    default:                                     /* F2: the song position, in 16ths */
        if (!sq.playing) {
            uint32_t p = (d1 | d2 << 7) * (TPQ / 4u);
            sq.pos = sq.start_tick = p < MAXBARS * TPB ? p : 0u;
        }
        break;
    }
}

static __attribute__((noinline)) void midi_in_one(uint32_t pkt, uint32_t src)
{
    uint32_t st = (pkt >> 8) & 0xF0u, ch = (pkt >> 8) & 15u, d1 = (pkt >> 16) & 0x7Fu, d2 = (pkt >> 24) & 0x7Fu, i;
    uint32_t b1 = (pkt >> 8) & 0xFFu;
    if (pkt == MIDI_LOST) {                      /* note-offs may be gone: release every MIDI note */
        for (i = 0; i < 128u; i++)
            if (sq.midi_on[i]) {
                if (sq.midi_on[i] - 1u != L_DRUMS)
                    lane_off(sq.midi_on[i] - 2u, i);
                sq.midi_on[i] = 0;
            }
        return;
    }
    if (b1 == 0xF8u || b1 == 0xFAu || b1 == 0xFBu || b1 == 0xFCu || b1 == 0xF2u) {
        if (set.clock != CLK_INT && src == set.clock)   /* (CLK_USB 1, CLK_TRS 2: midi_in_take's sources) */
            clock_in(b1, d1, d2);
        return;
    }
    if (st == 0x90u && d2) {
        uint32_t lane = ch == set.ch[L_DRUMS] ? (uint32_t)L_DRUMS : sq.lane;
        if (lane >= NSLN)                        /* the AUTO lane selected: a note plays nothing */
            return;
        if (lane == L_DRUMS) {
            int d = drum_of_note(d1);
            if (d >= 0)
                live_drum((uint32_t)d, d2);
        } else {
            if (sq.midi_on[d1] && sq.midi_on[d1] - 1u != lane)   /* the same note on another lane: off there */
                lane_off(sq.midi_on[d1] - 2u, d1);
            sq.midi_on[d1] = (uint8_t)(lane + 1u);
            sq.midi_vel[d1] = (uint8_t)d2;
            sq.midi_start[d1] = recording() ? sq.pos : 0xFFFFFFFFu;
            sq.midi_at[d1] = pre_stamp();
            live_on(lane, d1, d2);
        }
    } else if (st == 0x80u || st == 0x90u) {
        if (sq.midi_on[d1]) {
            uint32_t lane = sq.midi_on[d1] - 1u;
            sq.midi_on[d1] = 0;
            if (lane != L_DRUMS)
                live_off(lane, d1, sq.midi_vel[d1], sq.midi_start[d1]);
        }
    }
}

/* ------------------------------------------------------------ playback --- */
static __attribute__((noinline)) void seq_release_lane(uint32_t s)   /* synth lane s: what its clips play, off */
{
    uint32_t k;
    for (k = 0; k < NPOLY; k++)
        if (sq.seq_note[s][k] != 0xFFu) {
            lane_off(s, sq.seq_note[s][k]);
            if (!arp_live(s))
                midi_note(s + 1u, sq.seq_note[s][k], 0);
            sq.seq_note[s][k] = 0xFFu;
        }
}

static __attribute__((noinline)) void seq_release(void)   /* the clips' synth notes off (stop, loop wrap) */
{
    uint32_t s;
    for (s = 0; s < NSYN; s++)
        seq_release_lane(s);
}

static __attribute__((noinline)) void seq_resolve(uint32_t bar)   /* the placement under the playhead, per lane */
{
    uint32_t l;
    int16_t a = sq.cur_pl[L_AUTO];
    for (l = 0; l < NLANES; l++)
        sq.cur_pl[l] = (int16_t)pl_at(l, bar);
    if (sq.cur_pl[L_AUTO] != a || bar != sq.cur_bar + 1u || sq.gen != arr_gen)
        sq.auto_chase = 1;                       /* (a jump, an edit, another placement: the AUTO lane chases) */
    sq.cur_bar = bar;
    sq.gen = arr_gen;
}

/* swing: every second 16th plays later by sw ticks. Worked out once a tick, not per event (no divides there): an
 * event plays now if it sits on now and now is not a swung position, or it sits sw ticks before now on one */
static uint32_t swing_ticks(void) { return set.swing > 50u ? ((uint32_t)set.swing - 50u) * 2u * T16 / 100u : 0u; }

/* ------------------------------------------------------------ the AUTO lane --- */
/* Its events set a target (the performance FX, the lane levels: AT_*) to a value, which holds until the next one for
 * that target; the mix reads auto_v (dbx_dsp.c). Where the playhead jumps (the start, the loop going round, a new
 * placement) the lane chases: each target takes the last value its clip set at or before that point, so a step
 * lock holds through a loop as it would played straight. Where no AUTO clip plays, and at a stop, the knobs and
 * faders have it again. A target turned by hand right now (auto_touch) is left alone. Rare paths: noinline. */
static __attribute__((noinline)) void auto_release(void)
{
    uint32_t k;
    for (k = 0; k < NAUTO; k++)
        auto_v[k] = 0xFFu;
}

static void auto_event(const ev_t *e)
{
    uint32_t k = e->key, v = e->len - 1u;
    if (k >= NAUTO || (auto_touch >> k & 1u))
        return;
    auto_v[k] = (uint8_t)(v > AUTO_MAX[k] ? AUTO_MAX[k] : v);
}

static __attribute__((noinline)) void auto_chase(const clip_t *c, uint32_t lt)
{
    uint16_t at[NAUTO];
    uint32_t i, k, n = c->n;
    for (k = 0; k < NAUTO; k++)
        at[k] = 0xFFFFu;
    auto_release();
    for (i = 0; i < n && i < CLIPEV; i++) {
        const ev_t *e = &c->ev[i];
        k = e->key;
        if (e->vel && k < NAUTO && e->tick <= lt && (at[k] == 0xFFFFu || e->tick >= at[k])) {
            at[k] = e->tick;
            auto_event(e);
        }
    }
}

static __attribute__((noinline)) void seq_event(uint32_t lane, const ev_t *e, uint32_t t)
{
    uint32_t q = QUANT_TICKS[set.quant];
    if (lane == L_AUTO) {
        auto_event(e);
        return;
    }
    if (lane == L_DRUMS) {
        if (recording() && sq.lane == L_DRUMS && t - sq.live_tick[e->key] < q)
            return;                              /* just played live (and recorded): not twice */
        drum_trig(e->key, e->vel);
        midi_note(L_DRUMS, DRUM_GM[e->key], e->vel);
        midi_note(L_DRUMS, DRUM_GM[e->key], 0);
    } else {
        uint32_t s = lane - 1u, k = 0, slot = 0;
        if (recording() && sq.lane == lane && t - sq.live_tick[NDRUM + s] < q)
            return;
        if (snd.syn[s][SP_MODE]) {               /* POLY: a slot per note (the same note's, a free one, else the
                                                  * one ending first); MONO: one */
            for (slot = NPOLY, k = 0; k < NPOLY; k++)
                if (sq.seq_note[s][k] == e->key)
                    slot = k;
            for (k = 0; slot == NPOLY && k < NPOLY; k++)
                if (sq.seq_note[s][k] == 0xFFu)
                    slot = k;
            if (slot == NPOLY)
                for (slot = 0, k = 1; k < NPOLY; k++)
                    if (sq.seq_off[s][k] < sq.seq_off[s][slot])
                        slot = k;
        }
        if (sq.seq_note[s][slot] != 0xFFu) {
            lane_off(s, sq.seq_note[s][slot]);
            if (!arp_live(s))
                midi_note(lane, sq.seq_note[s][slot], 0);
        }
        lane_on(s, e->key, e->vel);
        if (!arp_live(s))
            midi_note(lane, e->key, e->vel);
        sq.seq_note[s][slot] = e->key;
        sq.seq_off[s][slot] = t + (e->len ? e->len : 1u);
    }
}

/* the events of clip c that play at its tick lt (song tick t), with swing (seq_tick's rule) */
static __attribute__((noinline)) void clip_events(uint32_t l, const clip_t *c, uint32_t lt, uint32_t t)
{
    uint32_t sw = swing_ticks(), here = sw && lt % (2u * T16) == T16 ? 0xFFFFFFFFu : lt,
             from = sw && lt >= sw && (lt - sw) % (2u * T16) == T16 ? lt - sw : 0xFFFFFFFFu, n = c->n, i;
    for (i = 0; i < n && i < CLIPEV; i++)
        if (c->ev[i].vel && (c->ev[i].tick == here || c->ev[i].tick == from))
            seq_event(l, &c->ev[i], t);
}

/* ------------------------------------------------------------ THE TABLE --- */
/* A lane follows THE TABLE from a slot's launch (dbx_ui.c queues it in tb_q) until it is handed back (TB_HOME) or
 * the transport stops: it plays that slot's clip from its start, looping, in place of the arrangement (TBM_STOP:
 * nothing). What is queued fires at the next launch point (set.tq: now, a beat, 1, 2 or 4 bars, counted from the
 * song's start, so clips launched apart stay in time). Every launch and every new pass of a clip goes to the main
 * loop (tbeq), which writes a performance into the arrangement and times a slot's take. Rare paths: noinline. */
static __attribute__((noinline)) void tb_push(uint32_t lane, uint32_t what, uint32_t pos, uint32_t mono)
{
    tbe_t *e;
    if (tbe_w - tbe_r >= TBQ)
        return;                                  /* the main loop is behind: a launch is not written, never a crash */
    e = &tbeq[tbe_w % TBQ];
    e->pos = pos;                                /* the song tick where it plays its start */
    e->mono = mono;
    e->lane = (uint8_t)lane;
    e->what = (uint8_t)what;
    RING_PUBLISH();
    tbe_w++;
}

static __attribute__((noinline)) void tb_fire(uint32_t l)
{
    uint32_t v = sq.tb_q[l], c;
    sq.tb_q[l] = 0;
    if (l == L_AUTO) {
        auto_release();                          /* (a slot's clip sets its own from its start) */
        sq.auto_chase = 1;
    } else if (l != L_DRUMS)
        seq_release_lane(l - 1u);                /* what it played: off (the arrangement's or the last slot's) */
    if (v == TB_HOME) {
        sq.tb_mode[l] = TBM_ARR;
        sq.gen = (uint8_t)(arr_gen + 1u);        /* its placements looked up again */
    } else if (v == TB_STOP || v > NSLOT) {
        sq.tb_mode[l] = TBM_STOP;
        sq.tb_slot[l] = 0;
    } else {
        c = TBL(l, v - 1u);
        if (!c || c > NCLIPS || !clips[c - 1u].used) {
            sq.tb_mode[l] = TBM_STOP;            /* (emptied since it was queued) */
            sq.tb_slot[l] = 0;
        } else {
            sq.tb_clip[l] = (uint8_t)c;
            sq.tb_slot[l] = (uint8_t)v;
            sq.tb_lt[l] = 0;
            sq.tb_mode[l] = TBM_CLIP;
        }
    }
    tb_push(l, v, sq.pos, sq.mono);              /* (in seq_tick of the tick sq.pos: it plays from this one) */
}

static const uint8_t TQ_BARS[NTQ] = {0, 0, 1, 2, 4};

static __attribute__((noinline)) void tb_launch(uint32_t t)   /* a tick with something queued */
{
    uint32_t q = set.tq < NTQ ? set.tq : TQ_BAR, l;
    if (!sq.tb_first && q != TQ_NOW && t % (q == TQ_BEAT ? TPBEAT : TQ_BARS[q] * TPB))
        return;
    for (l = 0; l < NLANES; l++)
        if (sq.tb_q[l])
            tb_fire(l);
}

static __attribute__((noinline)) void tb_play(uint32_t l, uint32_t t)   /* a lane playing a slot's clip: a tick */
{
    const clip_t *c = &clips[(sq.tb_clip[l] - 1u) % NCLIPS];
    uint32_t len, lt = sq.tb_lt[l];
    if (!c->used || !c->bars || c->bars > MAXCLIPBARS) {
        sq.tb_mode[l] = TBM_STOP;
        return;
    }
    len = (sq.tb_recl[l] ? MAXCLIPBARS : (uint32_t)c->bars) * TPB;
    if (lt >= len)
        lt %= len;                               /* (a slot's take just ended shorter than it ran) */
    if (!(dsp_mute_mask & (1u << l)))
        clip_events(l, c, lt, t);
    if (++lt >= len) {                           /* its next pass starts on the next tick (unless the loop goes round
                                                  * there: tb_wrap_all says so, where it is) */
        lt = 0;
        if (!(loop_on() && sq.pos + 1u == (uint32_t)set.loop_b * TPB) && sq.pos + 1u < MAXBARS * TPB)
            tb_push(l, TB_WRAP | (sq.tb_slot[l] - 1u), sq.pos + 1u, sq.mono + 1u);
    }
    sq.tb_lt[l] = lt;
}

static __attribute__((noinline)) void tb_wrap_all(void)   /* the loop (or the song's end) went round */
{
    uint32_t l;
    for (l = 0; l < NLANES; l++)
        if (sq.tb_mode[l] == TBM_CLIP && !sq.tb_recl[l]) {   /* from their starts again, in step with the bar */
            sq.tb_lt[l] = 0;
            tb_push(l, TB_WRAP | (sq.tb_slot[l] - 1u), sq.pos, sq.mono);
        }
}

static void tb_reset(void)                       /* the transport stopped: every lane the arrangement's again */
{
    uint32_t l;
    auto_release();                              /* (and the AUTO lane's values: the knobs and faders have it) */
    for (l = 0; l < NLANES; l++) {
        sq.tb_mode[l] = TBM_ARR;
        sq.tb_slot[l] = 0;
        sq.tb_q[l] = 0;
    }
}

/* the AUTO lane's tick: THE TABLE's slot, or its placement here (chasing after a jump), or nothing (the knobs) */
static __attribute__((noinline)) void auto_tick(uint32_t bar, uint32_t in_bar, uint32_t t)
{
    const place_t *p;
    const clip_t *c;
    uint32_t lt;
    if (sq.tb_mode[L_AUTO]) {
        if (sq.tb_mode[L_AUTO] == TBM_CLIP) {
            if (sq.auto_chase) {                 /* (launched: its values from the clip's start) */
                sq.auto_chase = 0;
                auto_chase(&clips[(sq.tb_clip[L_AUTO] - 1u) % NCLIPS], sq.tb_lt[L_AUTO]);
            }
            tb_play(L_AUTO, t);
        }
        return;
    }
    p = sq.cur_pl[L_AUTO] >= 0 ? &arr.pl[L_AUTO][sq.cur_pl[L_AUTO]] : 0;
    c = p && p->clip && bar >= p->start ? &clips[p->clip - 1u] : 0;
    if (!c || !c->used || !c->bars || c->bars > MAXCLIPBARS) {
        if (sq.auto_chase) {                     /* no AUTO clip here: the knobs and faders have it */
            sq.auto_chase = 0;
            auto_release();
        }
        return;
    }
    lt = ((bar - p->start) % c->bars) * TPB + in_bar;
    if (sq.auto_chase) {
        sq.auto_chase = 0;
        auto_chase(c, lt);
    }
    clip_events(L_AUTO, c, lt, t);
}

static __attribute__((noinline)) void seq_tick(uint32_t t)
{
    uint32_t bar = t / TPB, in_bar = t % TPB, l, s, i;
    if (t % TPBEAT == 0u && set.metro)
        click_trig(in_bar == 0u);
    if (set.clock == CLK_INT && t % (TPQ / 24u) == 0u) {
        midi_out(0xF8u, 0, 0);
        sq.clock_out++;
    }
    for (s = 0; s < NSYN; s++)
        for (i = 0; i < NPOLY; i++)
            if (sq.seq_note[s][i] != 0xFFu && t >= sq.seq_off[s][i]) {
                lane_off(s, sq.seq_note[s][i]);
                if (!arp_live(s))
                    midi_note(s + 1u, sq.seq_note[s][i], 0);
                sq.seq_note[s][i] = 0xFFu;
            }
    if (bar != sq.cur_bar || sq.gen != arr_gen)
        seq_resolve(bar);
    if (sq.tb_q[0] | sq.tb_q[1] | sq.tb_q[2] | sq.tb_q[3] | sq.tb_q[4] | sq.tb_q[L_AUTO])
        tb_launch(t);
    sq.tb_first = 0;
    auto_tick(bar, in_bar, t);                   /* the AUTO lane (its own, so this loop stays the sound lanes') */
    for (l = 0; l < NSLN; l++) {
        const place_t *p;
        const clip_t *c;
        if (sq.tb_mode[l]) {                     /* THE TABLE has the lane */
            if (sq.tb_mode[l] == TBM_CLIP)
                tb_play(l, t);
            continue;
        }
        if (sq.cur_pl[l] < 0 || (dsp_mute_mask & (1u << l)))
            continue;
        p = &arr.pl[l][sq.cur_pl[l]];
        if (!p->clip || bar < p->start)
            continue;
        c = &clips[p->clip - 1u];
        if (!c->used || !c->bars || c->bars > MAXCLIPBARS)
            continue;
        clip_events(l, c, ((bar - p->start) % c->bars) * TPB + in_bar, t);
    }
}

/* The song's time signature changed (Global's TIME SIG, a song loaded): the bar and beat for it, and a playing
 * playhead to the same place in its bar (or the bar's start, past a shorter bar's end). A rare path. */
static __attribute__((noinline)) void meter_take(void)
{
    uint32_t m = set.meter < NMETER ? set.meter : 0u, nb = (uint32_t)METER_BEATS[m] * METER_UNIT[m];
    if (sq.playing && sq.bar_len) {
        uint32_t bar = sq.pos / sq.bar_len, in = sq.pos % sq.bar_len;
        sq.pos = bar * nb + (in < nb ? in : 0u);
        if (sq.pos >= MAXBARS * nb)
            sq.pos = 0;
        seq_release();
        sq.gen = (uint8_t)(arr_gen + 1u);
    }
    tpbeat_now = METER_UNIT[m];
    tpb_now = nb;
    sq.bar_len = nb;
    sq.meter = (uint8_t)m;
}

static void transport_block(uint32_t n)
{
    if (set.meter != sq.meter)
        meter_take();
    if (sq.stop_req) {
        sq.stop_req = 0;
        sq.count = 0;
        if (sq.playing) {
            sq.playing = 0;
            seq_release();
            tb_reset();
            arp_restart();
            if (set.clock == CLK_INT)
                midi_out(0xFCu, 0, 0);
        }
    }
    if (sq.play_req) {
        sq.play_req = 0;
        seq_release();
        arp_restart();
        sq.pos = sq.start_tick;
        sq.acc = CLK_THR;                        /* the first tick in this block */
        sq.gen = (uint8_t)(arr_gen + 1u);        /* look the placements up */
        sq.count = sq.rec && set.countin ? TPB : 0u;   /* REC + PLAY with COUNT-IN: a bar of clicks first (its beats) */
        sq.count_beat = 0;
        sq.tb_first = 1;                         /* THE TABLE: what was queued while stopped starts with the song */
        sq.playing = 1;
        if (set.clock == CLK_INT && !sq.count)
            midi_out(0xFAu, 0, 0);
    }
    if (!sq.playing)
        return;
    if (set.clock == CLK_INT)
        sq.acc += (uint32_t)set.bpm * TPQ * n;
    for (;;) {
        uint32_t t = sq.pos;
        if (set.clock == CLK_INT) {              /* the own clock: samples counted against the tempo */
            if (sq.acc < CLK_THR)
                break;
            sq.acc -= CLK_THR;
        } else {                                 /* following: the ticks the clocks in brought */
            if (!sq.ext)
                break;
            sq.ext--;
        }
        if (sq.count) {                          /* the count-in: clicks on the beats, the song waits (a countdown
                                                  * to the next beat: no divide in the ISR) */
            if (!sq.count_beat) {
                click_trig(sq.count == TPB);
                sq.count_beat = TPBEAT;
            }
            sq.count_beat--;
            if (!--sq.count && set.clock == CLK_INT)
                midi_out(0xFAu, 0, 0);
            continue;
        }
        seq_tick(t);
        {
            uint32_t s;
            for (s = 0; s < NSYN; s++)
                if (arp[s].on)
                    arp_tick(s, t, 0);           /* playing: the arp on the song's grid */
        }
        t++;
        sq.mono++;
        if (loop_on() && t == (uint32_t)set.loop_b * TPB) {   /* reaching its end (a start past it plays on) */
            t = (uint32_t)set.loop_a * TPB;
            seq_release();
            sq.pos = t;
            tb_wrap_all();
            sq.auto_chase = 1;                   /* (the AUTO lane takes its values for here) */
        } else if (t >= MAXBARS * TPB) {
            t = 0;
            seq_release();
            sq.pos = t;
            tb_wrap_all();
            sq.auto_chase = 1;                   /* (the AUTO lane takes its values for here) */
        }
        sq.pos = t;
    }
}

/* ------------------------------------------------------------ the hooks --- */
static void app_audio(int32_t *out, uint32_t n)
{
    uint32_t pkt, l, solo = 0, mask = 0, src = 0;
    if (sq.silence_req) {                        /* app_audio_stop: silence, every note forgotten, transport off */
        uint32_t s;
        sq.silence_req = 0;
        sq.playing = 0;
        sq.count = 0;
        while (midi_in_take(&pkt, 0))
            ;
        memset(sq.key_on, 0, sizeof sq.key_on);
        memset(sq.midi_on, 0, sizeof sq.midi_on);
        memset(sq.seq_note, 0xFF, sizeof sq.seq_note);
        tb_reset();
        sq.prev_keys = fm1_in.notes;             /* keys held now do not start a note */
        memset(arp, 0, sizeof arp);
        for (s = 0; s < NSYN; s++)
            arp[s].cur = 0xFFu;
        dsp_silence();
    }
    if (sq.was_rec && (!sq.rec || sq.stop_req || sq.play_req))
        rec_flush();                             /* the take ends this block: held notes into it first */
    sq.samples += n;
    while (midi_in_take(&pkt, &src))
        midi_in_one(pkt, src);
    if (sq.sfx_req) {                            /* the opening's sounds (dbx_ui.c splash_sfx) */
        uint32_t d, m = sq.sfx_req;
        sq.sfx_req = 0;
        for (d = 0; d < NDRUM; d++)
            if (m >> d & 1u)
                drum_trig(d, sq.sfx_vel);
    }
    keys_block();
    arp_block(n);
    for (l = 0; l < NSLN; l++)                   /* (the AUTO lane has no strip: never muted) */
        solo |= set.solo[l];
    for (l = 0; l < NSLN; l++)
        if (set.mute[l] || (solo && !set.solo[l]))
            mask |= 1u << l;
    dsp_mute_mask = (uint8_t)mask;
    transport_block(n);
    if (dumpq_r != dumpq_w)
        sysex_block();
    rec_edge();
    pfx_clock(sq.pos, sq.playing);                /* the performance FX's grid (GLITCH's lines) */
    dsp_render(out, n);
}

static void app_audio_stop(void) { sq.silence_req = 1; }

static void seq_init(void)                       /* app_init, before the audio starts */
{
    uint32_t s;
    memset(&sq, 0, sizeof sq);
    memset(sq.seq_note, 0xFF, sizeof sq.seq_note);
    for (s = 0; s < NVOICE; s++)
        sv[s].lane = (uint8_t)(s < NSYN ? s : 0u);   /* each lane's own voice */
    memset(arp, 0, sizeof arp);
    for (s = 0; s < NSYN; s++)
        arp[s].cur = 0xFFu;
    sq.keys_play = 1;
    sq.cur_bar = 0xFFFFFFFFu;
    sq.meter = set.meter;                        /* (model_load set the bar for it: meter_now) */
    sq.bar_len = TPB;
    rq_r = rq_w;
    tbe_r = tbe_w;
}
