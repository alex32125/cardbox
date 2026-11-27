/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Alex Wang */
/* CARDBOX: a clip-based groovebox for the M-VAVE FM-1 (docs/SPEC.md). One drum lane (eight analog-style drums) and
 * four subtractive synth lanes, recorded from the keys or MIDI straight into an arrangement of clips.
 *
 * The app contract (app.h) is met across these files, included in dependency order (unity build):
 *   dbx_model.c  the data: lanes, sound parameters, settings, clips, placements, the records in flash
 *   dbx_dsp.c    the sound engines and the mixer (audio ISR, on the FPU)
 *   dbx_seq.c    the transport, playback, live keys and MIDI, takes (audio ISR): app_audio, app_audio_stop
 *   dbx_ui.c     the views, the controls, the LEDs (main loop): app_init, app_frame, app_fault_name */
#ifndef APP_NAME
#define APP_NAME "CARDBOX"
#endif
#ifndef APP_VERSION
#define APP_VERSION "v0.2"       /* build.py --release X.Y */
#endif
#define APP_ID 0xCACA0DA8u       /* this app's records in the store (store.c): every app its own (setup/new_project.py
                                  * draws one), so another firmware's data in the same flash reads as empty */

#include "dbx_model.c"
#include "dbx_dsp.c"
#include "dbx_seq.c"
#include "dbx_ui.c"
