/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 * Copyright (C) 2026 M-Vave-OP1 contributors */
/* What the platform files share and an app may use: the audio clock and block sizes, the millisecond clock, the
 * boot-loop guard, the ring publish barrier and the FPU mark. These were part of Felucca's core.h; the platform keeps
 * Felucca's names (FELUCCA_* build options, felucca_dbg) so code and notes from Felucca and M-Vave-OP1 still match. */
#include <stdint.h>

#define FS 44100                 /* the engines' sample rate (the I2S clock runs at ~44,117.6 Hz, audio.c DAC_TICKS) */
#define CTL 32                   /* app_audio's block: frames per call (a half buffer is HALF_FRAMES / CTL blocks) */
#define HALF_FRAMES 128          /* I2S half buffer: 2.9 ms at 44.1 kHz (a key waits 0..1 half, then plays 1 half later) */
_Static_assert(HALF_FRAMES % CTL == 0, "a half buffer is whole blocks");

#define RING_PUBLISH() __asm__ volatile("" ::: "memory")   /* slot store before the index update */

/* The chip's FPU (JieLi's SDK builds WL82 with -mfprev1; this build does not, its code is integer only). A function
 * marked FM1_FPU computes its floats with it; every float helper it calls needs the mark too, else that helper is not
 * inlined and runs as soft float. Host and browser builds: plain float */
#ifdef __PI32V2__
#define FM1_FPU __attribute__((target("fprev1")))
#else
#define FM1_FPU
#endif

static volatile uint32_t fm1_ms;  /* milliseconds since boot (TIMER4-based, TIMER5 ISR in main.c) */

/* boot-loop guard (main.c): two boots in a row that die in the first 30 s -> UBOOT. Never remove it: with one
 * firmware bank and no recovery button it is what lets a broken image still be replaced over USB */
#define BOOTGUARD_MAGIC 0x42475244u
struct { uint32_t magic, failed, pending; } bootguard __attribute__((section(".noinit")));

/* Bluetooth MIDI (ble.c on the FM-1; host_platform.h simulates it for the host tests and the browser emulator).
 * Off until bt_enable(1); one link at a time: a computer or phone connected to the FM-1 (bt_computer), or the FM-1
 * connected to a BLE-MIDI device it found (bt_scan, bt_found, bt_connect: bt_device BT_DEV_READY). MIDI from either
 * arrives in midi_in_take as source 3; midi_out sends to the link as well as to USB. */
enum { BT_OFF, BT_ON };                                      /* bt_state */
enum { BT_DEV_IDLE, BT_DEV_SCANNING, BT_DEV_CONNECTING, BT_DEV_READY };   /* bt_device */
#define BT_NAME_MAX 16u                                      /* a device's name, characters */
#define MIDI_SRC_BT 3u                                       /* midi_in_take's source: Bluetooth */
static void bt_enable(int on);
static int bt_state(void);
static int bt_computer(void);                                /* a computer's MIDI link is up */
static void bt_scan(int on);
static int bt_found(int i, char *name);                      /* the i-th device found (name: BT_NAME_MAX + 1); 0: none */
static int bt_connect(int i);                                /* 0: connecting */
static void bt_disconnect(void);
static int bt_device(void);
static int bt_device_failed(void);                           /* the last connection out failed */
static int bt_device_needs_pairing(void);                    /* ... because the device wants pairing */
static const char *bt_device_name(void);                     /* the device connected to (or last tried) */
static void bt_midi_out(uint32_t pkt);                       /* midi.c: a USB-MIDI event packet to the link */
static uint8_t bt_skipped;                                   /* 1: left off this run, the last one crashed with it on */

/* USB MIDI host (uhost.c over usb.c / usb_host.c on the FM-1; host_platform.h simulates it). The port starts every
 * run as the computer-facing device; uhost_enable(1) makes it the host of a USB-MIDI controller (which needs outside
 * power: a powered hub), uhost_enable(0) the device again. A controller's MIDI arrives as source 1 (USB), and
 * midi_out goes to it while it is connected. */
enum { UHOST_OFF, UHOST_WAITING, UHOST_READY };                     /* uhost_state */
enum { UHOST_NEWS_NONE, UHOST_NEWS_MIDI, UHOST_NEWS_NOT_MIDI, UHOST_NEWS_LOW_SPEED, UHOST_NEWS_LOST };
static void uhost_enable(int on);
static int uhost_state(void);
static int uhost_computer(void);                  /* the port is the device and a computer configured it */
static const char *uhost_name(void);              /* the controller's product name ("" if none) */
static int uhost_news(void);
