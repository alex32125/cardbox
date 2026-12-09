/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Cardbox contributors
 * After fm1-base's device/bt_own.c and device/bt_own_central.c (Copyright (C) 2026 Charles Vestal, MPL-2.0). */
/* Bluetooth MIDI on Optimist's own BLE stack (firmware/ble/, Henri David's, GPL-3.0-only OR MPL-2.0, taken here under
 * the GPL) and felucca-bsp's radio driver (hal/fm1_ble.h, fm1_ble_rf.h, fm1_rf_cal.h, hal/ble_hw_wl82.c). No JieLi
 * library, no tasks: the stack runs in the radio's two interrupts (IRQ 45 event, IRQ 29 RX, priority 2: below the
 * audio (3) and TIMER5 (4), so BLE waits for the sound, never the other way) and talks to the main loop through
 * single-producer rings. What the app sees is platform.h's bt_* calls.
 *
 * Two roles on one link at a time (the stack's limit):
 *   - the peripheral: the FM-1 advertises as "Cardbox XXXX" (XXXX from the flash's unique ID: the same name every start)
 *     and a computer or a phone connects to it, as to USB-MIDI;
 *   - the central (BLE_CENTRAL 3, the stack's minimal level: no pairing, no encryption): the FM-1 scans for BLE-MIDI
 *     devices (a keyboard, a controller) and connects to one. A device that insists on pairing is left (NEEDS
 *     PAIRING). While a device is connected a computer cannot connect.
 * Nothing is stored: the address comes from the flash's unique ID at every start, and no bond is kept (macOS, iOS and
 * controllers connect without one).
 *
 * MIDI: in, the interrupts fill bi[] and the main loop (bt_frame) moves it into usb.c's ring as source 3 (the TIMER5
 * ISR is that ring's other producer: the move runs with interrupts held for the few words it takes). Out, midi.c's
 * midi_out calls bt_midi_out (the audio ISR or the main loop, as for USB) into bo[], which the event interrupt sends
 * (the stack's ble_app_midi_peek / pop), each with its millisecond for the BLE-MIDI timestamp.
 *
 * Safety (one firmware bank, no recovery button): a run that ends with Bluetooth on and without a clean exit (a crash,
 * the watchdog) leaves bt_run set in .noinit; the next start then leaves Bluetooth off for that run (bt_skipped, the
 * app says so) instead of starting it again, so a radio that kills the firmware cannot loop it into the boot guard.
 * The radio's calibration (~0.5 s of high current) runs with the sound faded out, as for a flash erase. */
#define BLE_API static
#ifndef BLE_DEVICE_NAME
#define BLE_DEVICE_NAME "Cardbox"
#endif
#ifndef BLE_CENTRAL
#define BLE_CENTRAL 3            /* the central without pairing (ble_cfg.h) */
#endif
#ifndef BLE_DIAG
#define BLE_DIAG 0               /* the link layer's counters and rings left out (~2.4 KB of RAM) */
#endif
#include "ble_stack.c"

#define BT_RUN_MAGIC 0x42544F4Eu /* "BTON": Bluetooth was on when this run ended (see above) */
static struct { uint32_t magic; } bt_run __attribute__((section(".noinit")));

enum { BTS_OFF, BTS_READY };
static uint8_t bts, bt_want;

/* ---- the rings */
#define BTQ 64u
static struct { uint32_t pkt; uint16_t ms; } bo[BTQ];   /* out: midi_out writes, the BLE interrupts read */
static volatile uint32_t bo_w, bo_r;
static uint32_t bi[BTQ];                                 /* in: the BLE interrupts write, the main loop reads */
static volatile uint32_t bi_w, bi_r;
static volatile uint8_t bt_role;                         /* 0 none, 1 a computer connected to us, 2 we to a device */

static void bt_midi_out(uint32_t pkt)            /* a USB-MIDI event packet to the link (dropped when it is full) */
{
    if (!bt_role || !ble_midi_ready() || bo_w - bo_r >= BTQ)
        return;
    bo[bo_w % BTQ].pkt = pkt & ~0xF0u;           /* (cable 0) */
    bo[bo_w % BTQ].ms = (uint16_t)fm1_ms;
    RING_PUBLISH();
    bo_w++;
}

BLE_API int ble_app_midi_peek(uint32_t *pkt, uint32_t *t_ms)
{
    if (bo_r == bo_w)
        return 0;
    *pkt = bo[bo_r % BTQ].pkt;
    *t_ms = bo[bo_r % BTQ].ms & 0x1FFFu;
    return 1;
}
BLE_API void ble_app_midi_pop(void)
{
    if (bo_r != bo_w)
        bo_r++;
}
BLE_API void ble_app_midi_in(uint32_t pkt, uint16_t ts, uint16_t last_ts)
{
    (void)ts, (void)last_ts;
    if (bi_w - bi_r >= BTQ)
        return;                                  /* (full: the main loop is minutes late; a held note is let go by
                                                  * the next MIDI_LOST from usb.c's ring, or the next note-off) */
    bi[bi_w % BTQ] = pkt & ~0xF0u;
    RING_PUBLISH();
    bi_w++;
}
BLE_API void ble_app_state(void)
{
    bt_role = ble_central_state() != BLE_CS_IDLE ? 2u : ble_connected() ? 1u : 0u;
}

/* ---- the address: static random (Core Vol 6 Part B 1.3.2.1: the top two bits 11) from the flash's unique ID */
static void bt_addr(uint8_t a[6])
{
    uint8_t u[16];
    uint32_t h = 2166136261u, g = 0x9E3779B9u, i = 1, f = fm1_icfg();
    int ok;
    fm1_irq_off();                               /* (the flash's RAM entry points want interrupts off) */
    ok = flash_ok && FL_FAR(fl_uid_ram)(u) == 0;
    fm1_icfg_set(f);
    while (ok && i < 16u && u[i] == u[0])
        i++;
    if (ok && i < 16u) {
        for (i = 0; i < 16u; i++) {
            h = (h ^ u[i]) * 16777619u;
            g = (g ^ u[i]) * 2246822519u;
        }
        h ^= h >> 16;
    } else {                                     /* no ID (a blank answer): one for this run */
        h = fm1_ticks();
        g = fm1_ticks() * 2654435761u;
    }
    a[0] = (uint8_t)h;
    a[1] = (uint8_t)(h >> 8);
    a[2] = (uint8_t)g;
    a[3] = (uint8_t)(g >> 8);
    a[4] = (uint8_t)(g >> 16);
    a[5] = (uint8_t)((g >> 24) | 0xC0u);
}

static void bt_held(int hold) { fm1_ble_irqs_hold(hold); }   /* the BLE interrupts held while the main loop changes
                                                               * the stack */

/* the SDK board's constants for the radio's records 106, 107, 108 (fm1-base bt_own.c); 187 is measured
 * (fm1_rf_cal_on) */
static const struct ble_rf_trims BT_TRIMS = {{0x0B, 0x0B}, {1, 7, 4, 7, 11, 1, 7}, {0}, {0}};

static void bt_start(void)                       /* the radio up, calibrated, advertising (once per run) */
{
    uint8_t addr[6];
    uint32_t f;
    if (bts != BTS_OFF)
        return;
    bt_addr(addr);
    audio_fade_out();                            /* the trim's current: no flash-heavy render meanwhile; the main loop
                                                  * gives the sound back (aud_mute 0) on its next pass */
    bt_run.magic = BT_RUN_MAGIC;
    ble_init(addr, 1);
    f = fm1_icfg();
    fm1_irq_off();
    fm1_guard_unlock_top();
    fm1_ble_irq_attach(BLE_HW_IRQ_PRIO);         /* the two vectors, masked until the radio runs */
    fm1_ble_irqs_hold(1);
    fm1_guard_lock_top();
    fm1_icfg_set(f);
    fm1_rf_cal_on = 1;                           /* (our own measurement, not a stored 187) */
    ble_hw_wl82_start(&BT_TRIMS);
    bt_held(1);
    ble_enable(1);
    bt_held(0);
    bts = BTS_READY;
}

/* ---- platform.h */
static void bt_enable(int on)
{
    bt_want = (uint8_t)(on != 0);
    if (on && bts == BTS_OFF) {
        bt_skipped = 0;
        bt_start();
    } else if (bts == BTS_READY) {
        bt_held(1);
        if (!on)
            ble_central_cancel();
        ble_enable(on);
        bt_held(0);
        if (!on) {
            bt_role = 0;
            bt_run.magic = 0;                    /* (off: a crash now is not the radio's) */
        } else
            bt_run.magic = BT_RUN_MAGIC;
    }
}
static int bt_state(void) { return bt_want && bts == BTS_READY ? BT_ON : BT_OFF; }
static int bt_computer(void) { return bt_state() == BT_ON && bt_role == 1u && ble_midi_ready(); }

static struct ble_scan_tab bt_scan_tab;
static uint32_t bt_scan_aged;
static char bt_dev_name[BT_NAME_MAX + 1];

static void bt_scan(int on)
{
    if (bt_state() != BT_ON)
        return;
    if (on)
        ble_scan_clear(&bt_scan_tab);
    bt_held(1);
    ble_ll_scan(on);
    bt_held(0);
}
static int bt_found(int i, char *name)
{
    uint8_t idx[BLE_SCAN_N];
    uint32_t n = bt_state() == BT_ON ? ble_scan_list(&bt_scan_tab, idx) : 0u, k;
    const struct ble_found *e;
    if (i < 0 || (uint32_t)i >= n)
        return 0;
    e = &bt_scan_tab.e[idx[i]];
    if (name) {
        for (k = 0; k < BT_NAME_MAX && e->name[k]; k++)
            name[k] = e->name[k] >= 0x20 && e->name[k] < 0x7F ? e->name[k] : '?';   /* (the fonts' ASCII) */
        name[k] = 0;
    }
    return 1;
}
static int bt_connect(int i)
{
    uint8_t idx[BLE_SCAN_N];
    uint32_t n = bt_state() == BT_ON ? ble_scan_list(&bt_scan_tab, idx) : 0u;
    struct ble_peer p;
    int ok;
    if (i < 0 || (uint32_t)i >= n)
        return -1;
    ble_zero((uint8_t *)&p, sizeof p);
    ble_cpy(p.addr, bt_scan_tab.e[idx[i]].addr, 6);
    p.addr_rand = bt_scan_tab.e[idx[i]].addr_rand;
    bt_found(i, bt_dev_name);
    bt_held(1);
    ble_ll_scan(0);
    ok = ble_central_connect(&p);
    bt_held(0);
    return ok ? 0 : -1;
}
static void bt_disconnect(void)
{
    if (bt_state() != BT_ON)
        return;
    bt_held(1);
    ble_central_cancel();
    bt_held(0);
}
static int bt_device(void)
{
    if (bt_state() != BT_ON)
        return BT_DEV_IDLE;
    switch (ble_central_state()) {
    case BLE_CS_CONNECTING:
        return BT_DEV_CONNECTING;
    case BLE_CS_SETUP:
        return BT_DEV_CONNECTING;
    case BLE_CS_READY:
        return BT_DEV_READY;
    default:
        return ble_ll_scanning() ? BT_DEV_SCANNING : BT_DEV_IDLE;
    }
}
static int bt_device_failed(void) { return bt_state() == BT_ON && ble_central_fail() != BLE_CF_NONE; }
static int bt_device_needs_pairing(void)
{
    uint8_t f = ble_central_fail();
    return bt_state() == BT_ON && (f == BLE_CF_NEED_PAIR || f == BLE_CF_PAIRING || f == BLE_CF_NEED_MITM);
}
static const char *bt_device_name(void) { return bt_dev_name; }

/* ---- the main loop, every pass (main.c) */
static void bt_boot(void)                        /* power-on: was the last run cut with Bluetooth on? */
{
    bt_skipped = bt_run.magic == BT_RUN_MAGIC;
    bt_run.magic = 0;
}
static void bt_clean_exit(void) { bt_run.magic = 0; }   /* an intentional reset (an update, UBOOT) */
static void bt_resume(void)                      /* the update did not happen: Bluetooth's mark back if it is on */
{
    if (bt_state() == BT_ON)
        bt_run.magic = BT_RUN_MAGIC;
}

static void bt_frame(void)
{
    uint8_t pdu[40];
    uint16_t rssi;
    uint8_t n;
    if (bts != BTS_READY)
        return;
    while (bi_r != bi_w) {                       /* MIDI in, into usb.c's ring beside USB and TRS */
        uint32_t f = fm1_icfg();
        fm1_irq_off();                           /* (TIMER5 is that ring's other producer) */
        midi_enqueue(bi[bi_r % BTQ], 3u);
        fm1_icfg_set(f);
        RING_PUBLISH();
        bi_r++;
    }
    if (!bt_role || !ble_midi_ready())
        bo_r = bo_w;                             /* (nothing stale for the next link: the ISR side is quiet) */
    while ((n = ble_ll_scan_take(pdu, &rssi)) != 0)   /* the scan's reports into the table */
        ble_scan_add(&bt_scan_tab, pdu, n, rssi, fm1_ms);
    if (fm1_ms - bt_scan_aged > 1000u) {
        bt_scan_aged = fm1_ms;
        ble_scan_age(&bt_scan_tab, bt_scan_aged);
    }
}
