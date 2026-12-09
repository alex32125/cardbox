#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Alex Wang
"""Cardbox's built-in sounds: 128 synth presets and 10 drum kits, as change lists over the parameters' defaults.

  gen_presets.py OUT.h

Each preset names the parameters that differ from their defaults (SPAR / ENG_PAR in firmware/app/dbx_model.c) by
their C names without the SP_ / DP_ prefix, so this file never repeats the enums' order: a wrong name fails the
build. snd_load_preset sets the defaults, the engine (its own parameters at their defaults), then the changes.

Preset and kit numbers are stored (snd.preset): the first 13 presets and the first 2 kits are the ones Cardbox has
always had, at the same numbers, with the same values (tests/app_test.c checks them against the old tables). New
ones go at the end; never reorder or reuse a number. Names: capitals, digits and " +-./", at most 8 characters (the
dialog's large face has no Z; tests lint the Sound view with each one).

Ranges (dbx_dsp.c): times are 1 ms x 2^(v x 13/127) (64 ~ 0.13 s, 85 ~ 0.6 s, 100 ~ 1.2 s, 127 ~ 8 s), so a
release is kept <= 100 (the test wants exact silence within 4 s) and an attack <= 85 (it wants sound in 0.5 s).
CUTOFF is 20 Hz x 2^(v x 9.64/127); ENV AMT, DETUNE, M AMOUNT and the other bipolar ones are centred on 64; COARSE
on 24 (semitones); WAVE 0 saw, 1 square, 2 triangle, 3 sine; LFO WAVE 0 tri, 1 square, 2 S+H; TYPE 0 low 2-pole,
1 high, 2 band, 3 low 4-pole; M DEST 0 pitch, 1 cutoff, 2 PW, 3 timbre; LFO2 DEST the same and 3 level, 4 timbre.
Engine parameters E1..E7: ANALOG SUB, SUB OCT, SYNC, RING; FM RATIO (0..15: x0.5 x1 x1.5 x2 x2.5 x3 x3.5 x4 x5 x6
x7 x8 x9 x10 x12 x14), INDEX, IDX ENV, FEEDBACK, FINE; PLUCK RING, BRIGHT, PICK, BODY; SUPERSAW SPREAD, CENTER,
SUB; ORGAN 16', 8', 4', 2', PERC, VIBRATO.
"""
import sys

# the parameters this file may name, with their largest value (the rest 127)
SP_MAX = {
    "WAVE1": 3, "WAVE2": 3, "DETUNE": 127, "COARSE": 48, "MIX": 127, "NOISE": 127, "MODE": 1, "GLIDE": 127,
    "CUT": 127, "RES": 127, "FENV": 127, "KEYTRK": 127, "A": 127, "D": 127, "S": 127, "R": 127,
    "FA": 127, "FD": 127, "FS": 127, "FR": 127, "LSHAPE": 2, "LRATE": 127, "LPITCH": 127, "LCUT": 127,
    "LEVEL": 127, "VELO": 127, "PW": 127, "LPW": 127,
    "E1": 127, "E2": 127, "E3": 127, "E4": 127, "E5": 127, "E6": 127, "E7": 127,
    "FTYPE": 3, "FDRIVE": 127, "VCUT": 127, "MA": 127, "MD": 127, "MAMT": 127, "MDEST": 3,
    "L2SHAPE": 2, "L2RATE": 127, "L2AMT": 127, "L2DEST": 4,
}
ENG_MAX = {  # the engines' own parameters that are not 0..127
    "ANALOG": {"E2": 1, "E3": 1, "E5": 0, "E6": 0, "E7": 0},
    "FM": {"E1": 15, "E6": 0, "E7": 0},
    "PLUCK": {"E5": 0, "E6": 0, "E7": 0},
    "SUPER": {"E4": 0, "E5": 0, "E6": 0, "E7": 0},
    "ORGAN": {"E7": 0},
}
ENGINE_C = {"ANALOG": "EN_ANALOG", "FM": "EN_FM", "PLUCK": "EN_PLUCK", "SUPER": "EN_SUPER", "ORGAN": "EN_ORGAN"}

# the first five presets' 28 version-1 parameters, in the order the old SPRESET table had them
OLD28 = ["WAVE1", "WAVE2", "DETUNE", "COARSE", "MIX", "NOISE", "MODE", "GLIDE", "CUT", "RES", "FENV", "KEYTRK",
         "A", "D", "S", "R", "FA", "FD", "FS", "FR", "LSHAPE", "LRATE", "LPITCH", "LCUT", "LEVEL", "VELO", "PW", "LPW"]
BASE = [dict(zip(OLD28, v)) for v in (
    [0, 1, 66, 12, 50, 0, 0, 10, 50, 50, 100, 64, 0, 50, 70, 30, 0, 45, 20, 30, 0, 60, 0, 0, 110, 70, 64, 0],
    [0, 0, 74, 24, 64, 0, 0, 30, 85, 40, 80, 80, 2, 60, 100, 50, 0, 60, 60, 50, 0, 70, 6, 0, 95, 64, 64, 0],
    [0, 0, 76, 24, 64, 8, 0, 0, 60, 20, 72, 64, 70, 80, 110, 85, 70, 90, 80, 85, 0, 30, 0, 20, 90, 40, 64, 0],
    [1, 0, 64, 36, 40, 0, 0, 0, 45, 60, 110, 90, 0, 45, 0, 40, 0, 40, 0, 40, 0, 60, 0, 0, 105, 90, 50, 0],
    [2, 3, 68, 36, 50, 0, 0, 0, 70, 20, 80, 90, 1, 70, 60, 55, 0, 65, 40, 55, 0, 75, 3, 0, 100, 80, 64, 0],
)]


def on(base, **ch):
    """a base preset's 28 values, then changes"""
    d = dict(BASE[base])
    d.update(ch)
    return d


P = []  # (name, engine, changes)


def mk(*shapes, **ch):
    """shared shapes (OPEN, HOLD, STRING) merged in order, then this preset's own values over them"""
    d = {}
    for x in shapes:
        d.update(x)
    d.update(ch)
    return d


def p(name, engine, ch):
    P.append((name, engine, ch))


# ---- 0 .. 12: Cardbox's original sounds (never change these: songs store the numbers)
p("BASS", "ANALOG", on(0))
p("LEAD", "ANALOG", on(1))
p("PAD", "ANALOG", on(2))
p("PLUCK", "ANALOG", on(3))
p("KEYS", "ANALOG", on(4))
p("E.PIANO", "FM", on(4, E1=1, E2=30, E3=110, CUT=115, RES=0, FENV=64, FA=0, FD=60, FS=0, A=0, D=78, S=40, R=62))
p("BELL", "FM", on(4, E1=6, E2=50, E3=90, CUT=127, RES=0, FENV=64, FD=85, FS=0, D=98, S=0, R=88))
p("FM BASS", "FM", on(0, E1=1, E2=45, E3=100, E4=30, CUT=100, RES=10, FENV=64, FD=42, FS=10, S=110, R=30))
p("GUITAR", "PLUCK", on(3, E1=84, E2=70, E3=30, E4=64, CUT=112, RES=0, FENV=64, D=0, S=127, R=40))
p("HARP", "PLUCK", on(3, E1=98, E2=46, E3=14, E4=84, CUT=100, RES=0, FENV=64, D=0, S=127, R=82))
p("SUPER", "SUPER", on(1, E1=60, E2=64, E3=0, CUT=96, RES=20, FENV=74, A=4, S=110, R=60, L2RATE=40, L2AMT=10,
                       L2DEST=1))
p("ORGAN", "ORGAN", on(4, E1=90, E2=127, E3=60, E4=30, E5=50, E6=30, A=0, D=0, S=127, R=12, CUT=127, RES=0,
                       FENV=64))
p("JAZZ ORG", "ORGAN", on(4, E1=127, E2=127, E3=0, E4=0, E5=84, E6=64, A=0, D=0, S=127, R=16, CUT=120, RES=0,
                          FENV=64))
N_OLD = len(P)

# A style label for each preset, for the Sound view's PRESET page (a list to browse by style: BASS, LEAD, ...). The
# first 13 are labelled one by one; the rest by their section above (the ranges in the comments there). Labels are
# up to 5 letters (a chip's face) and the numbers of the styles are not stored: only a preset's number is.
STYLES = ["BASS", "LEAD", "PAD", "KEYS", "PLUCK", "BELL", "ORGAN", "SUPER", "FX"]
STYLE_OLD = ["BASS", "LEAD", "PAD", "PLUCK", "KEYS", "KEYS", "BELL", "BASS", "PLUCK", "PLUCK", "SUPER", "ORGAN",
             "ORGAN"]
STYLE_RANGES = [(13, "BASS"), (31, "LEAD"), (49, "PAD"), (65, "KEYS"), (77, "PLUCK"), (89, "BELL"), (99, "ORGAN"),
                (108, "SUPER"), (116, "FX")]   # (first preset, style)


def style_of(i):
    if i < N_OLD:
        return STYLE_OLD[i]
    st = None
    for first, name in STYLE_RANGES:
        if i >= first:
            st = name
    return st

# common shapes for the new ones
OPEN = dict(CUT=127, RES=0, FENV=64)                        # the filter out of the way
HOLD = dict(A=0, D=0, S=127)                                # an organ-like gate
STRING = dict(D=0, S=127, CUT=110, RES=0, FENV=64)          # a plucked string: the engine decays, the amp holds

# ---- 13 .. 30: basses (ANALOG unless said; COARSE 12 = an octave down)
p("SUB BASS", "ANALOG", mk(WAVE1=3, WAVE2=3, COARSE=24, MIX=0, CUT=60, RES=0, FENV=70, D=60, S=110, R=30,
                             E1=60, LEVEL=110))
p("ACID", "ANALOG", mk(WAVE1=0, MIX=0, COARSE=24, CUT=40, RES=105, FENV=110, FD=48, FS=0, D=55, S=100, R=25,
                         GLIDE=30, FTYPE=3, FDRIVE=40, VCUT=40))
p("RUBBER", "ANALOG", mk(WAVE1=1, WAVE2=1, COARSE=12, MIX=45, CUT=48, RES=60, FENV=100, FD=40, FS=0, D=50, S=90,
                           R=30, PW=40))
p("WOBBLE", "ANALOG", mk(WAVE1=0, WAVE2=1, COARSE=12, MIX=60, CUT=50, RES=80, FENV=70, LSHAPE=0, LRATE=70,
                           LCUT=80, S=120, R=30, FTYPE=3, E1=50))
p("REESE", "ANALOG", mk(WAVE1=0, WAVE2=0, DETUNE=76, COARSE=24, MIX=64, CUT=62, RES=20, FENV=70, S=120, R=35,
                          L2RATE=20, L2AMT=20, L2DEST=1, FTYPE=3, FDRIVE=30))
p("SYNC BAS", "ANALOG", mk(WAVE1=0, WAVE2=0, COARSE=31, MIX=100, CUT=70, RES=30, FENV=90, D=55, S=90, R=30,
                             E3=1, MAMT=90, MDEST=0, MD=55))
p("PICK BAS", "ANALOG", mk(WAVE1=0, WAVE2=1, COARSE=12, MIX=40, CUT=55, RES=30, FENV=110, FD=38, FS=10, D=50,
                             S=60, R=25, NOISE=10, VELO=90))
p("DEEP FM", "FM", mk(E1=1, E2=30, E3=90, E4=10, CUT=80, RES=0, FENV=70, D=60, S=110, R=30, LEVEL=110))
p("TECH BAS", "ANALOG", mk(WAVE1=1, WAVE2=0, COARSE=24, MIX=30, CUT=46, RES=70, FENV=100, FD=42, FS=0, D=45,
                             S=40, R=20, FDRIVE=60, FTYPE=3))
p("FAT BASS", "ANALOG", mk(WAVE1=0, WAVE2=0, DETUNE=68, COARSE=12, MIX=64, CUT=56, RES=40, FENV=96, FD=55,
                             FS=20, S=110, R=30, E1=70, FTYPE=3))
p("SQR BASS", "ANALOG", mk(WAVE1=1, WAVE2=1, COARSE=12, MIX=50, CUT=64, RES=20, FENV=84, PW=50, S=110, R=30))
p("TRI BASS", "ANALOG", mk(WAVE1=2, WAVE2=3, COARSE=12, MIX=40, CUT=80, RES=0, FENV=64, S=120, R=30, E1=40))
p("GROWL", "ANALOG", mk(WAVE1=0, WAVE2=1, COARSE=24, MIX=64, CUT=52, RES=75, FENV=80, LSHAPE=1, LRATE=72,
                          LCUT=50, FDRIVE=90, FTYPE=2, S=120, R=30, E4=40))
p("SLAP FM", "FM", mk(E1=3, E2=55, E3=110, E4=20, CUT=105, RES=0, FENV=64, D=55, S=60, R=25, VELO=100))
p("DUB BASS", "ANALOG", mk(WAVE1=3, WAVE2=2, COARSE=12, MIX=30, CUT=45, RES=10, FENV=70, A=6, S=120, R=45,
                             LEVEL=115, GLIDE=40))
p("PLUCK BS", "PLUCK", mk(STRING, E1=70, E2=50, E3=20, E4=90, CUT=90, R=30, LEVEL=115))
p("LADDER", "ANALOG", mk(WAVE1=0, WAVE2=0, DETUNE=66, COARSE=24, MIX=64, CUT=50, RES=60, FENV=96, FD=50, FS=30,
                            S=110, R=30, FTYPE=3, GLIDE=20))
p("SUPER BS", "SUPER", mk(E1=30, E2=80, E3=90, CUT=58, RES=30, FENV=90, FD=50, FS=20, S=110, R=30, FTYPE=3))

# ---- 31 .. 48: leads
p("SAW LEAD", "ANALOG", mk(WAVE1=0, WAVE2=0, DETUNE=72, MIX=64, CUT=88, RES=40, FENV=80, S=110, R=45, LRATE=75,
                             LPITCH=4))
p("SQR LEAD", "ANALOG", mk(WAVE1=1, WAVE2=1, DETUNE=70, MIX=64, PW=48, CUT=90, RES=30, FENV=76, S=110, R=45,
                             LRATE=75, LPITCH=4))
p("SYNC LD", "ANALOG", mk(WAVE1=0, WAVE2=0, COARSE=36, MIX=110, E3=1, CUT=96, RES=30, FENV=70, S=110, R=45,
                            MAMT=100, MD=70, MDEST=0))
p("SINE LD", "ANALOG", mk(WAVE1=3, WAVE2=3, COARSE=36, MIX=20, CUT=127, RES=0, FENV=64, A=4, S=120, R=50,
                            GLIDE=25, LRATE=78, LPITCH=6))
p("WHISTLE", "ANALOG", mk(WAVE1=3, WAVE2=3, MIX=0, NOISE=12, CUT=127, RES=0, FENV=64, A=30, S=120, R=55,
                            LRATE=80, LPITCH=8, COARSE=48))
p("FM LEAD", "FM", mk(E1=3, E2=50, E3=80, E4=40, CUT=110, RES=10, FENV=70, S=110, R=45, LRATE=76, LPITCH=4))
p("SCREAM", "ANALOG", mk(WAVE1=0, WAVE2=1, DETUNE=74, MIX=64, CUT=78, RES=100, FENV=90, FDRIVE=110, FTYPE=2,
                           S=120, R=40, VCUT=40))
p("SOFT LD", "ANALOG", mk(WAVE1=2, WAVE2=3, MIX=40, CUT=80, RES=10, FENV=70, A=20, S=110, R=55, GLIDE=30,
                            LRATE=74, LPITCH=4))
p("CHIP", "ANALOG", mk(WAVE1=1, WAVE2=1, PW=30, MIX=0, CUT=127, RES=0, FENV=64, D=0, S=127, R=10, LSHAPE=1,
                         LRATE=95, LPITCH=0, LPW=40))
p("PORTA LD", "ANALOG", mk(WAVE1=0, WAVE2=1, DETUNE=68, MIX=50, CUT=86, RES=40, FENV=80, S=110, R=45, GLIDE=60,
                             MODE=0))
p("BRASS LD", "ANALOG", mk(WAVE1=0, WAVE2=0, DETUNE=70, MIX=64, CUT=64, RES=20, FENV=95, FA=30, FD=60, FS=60,
                             A=12, S=110, R=45, VCUT=40))
p("RING LD", "ANALOG", mk(WAVE1=0, WAVE2=3, COARSE=31, MIX=40, E4=90, CUT=100, RES=20, FENV=70, S=110, R=45))
p("DIST LD", "ANALOG", mk(WAVE1=1, WAVE2=0, DETUNE=72, MIX=64, CUT=90, RES=40, FENV=70, FDRIVE=127, S=120,
                            R=40, LEVEL=90))
p("FLUTE", "ANALOG", mk(WAVE1=3, WAVE2=2, COARSE=36, MIX=30, NOISE=20, CUT=100, RES=0, FENV=70, A=35, S=110,
                          R=50, LRATE=76, LPITCH=4, L2SHAPE=0, L2RATE=60, L2AMT=10, L2DEST=3))
p("REED", "ANALOG", mk(WAVE1=1, WAVE2=1, PW=22, MIX=30, CUT=76, RES=30, FENV=70, FTYPE=2, A=20, S=110, R=45,
                         LRATE=76, LPITCH=3))
p("TRANCE", "SUPER", mk(E1=75, E2=64, CUT=100, RES=30, FENV=76, S=110, R=55))
p("MONO SAW", "ANALOG", mk(WAVE1=0, WAVE2=0, MIX=0, CUT=96, RES=30, FENV=70, S=120, R=40))
p("HOOVER", "SUPER", mk(E1=110, E2=50, E3=60, CUT=80, RES=20, FENV=80, GLIDE=50, MAMT=40, MD=70, MDEST=0,
                          S=120, R=45))

# ---- 49 .. 64: pads
p("WARM PAD", "ANALOG", mk(WAVE1=0, WAVE2=0, DETUNE=74, MIX=64, CUT=58, RES=10, FENV=72, A=70, D=80, S=110,
                             R=85, FA=70, FD=90, FS=70, FR=85, LRATE=30, LCUT=15))
p("STRINGS", "SUPER", mk(E1=55, E2=60, CUT=74, RES=10, FENV=70, A=65, S=120, R=82, FA=60, FS=80, LRATE=78,
                           LPITCH=2))
p("CHOIR", "ANALOG", mk(WAVE1=2, WAVE2=0, DETUNE=72, MIX=40, NOISE=8, FTYPE=2, CUT=72, RES=50, FENV=64, A=60,
                          S=120, R=80, LRATE=74, LPITCH=3))
p("GLASS PD", "FM", mk(E1=7, E2=30, E3=70, CUT=110, RES=0, FENV=64, A=60, S=110, R=85, L2RATE=30, L2AMT=30,
                         L2DEST=4))
p("SWEEP PD", "ANALOG", mk(WAVE1=0, WAVE2=0, DETUNE=74, MIX=64, CUT=64, RES=60, FENV=64, A=60, S=120, R=82,
                             LRATE=20, LCUT=70))
p("DARK PAD", "ANALOG", mk(WAVE1=0, WAVE2=1, DETUNE=72, COARSE=12, MIX=60, CUT=45, RES=20, FENV=70, A=70, S=120,
                             R=85, FTYPE=3))
p("FM PAD", "FM", mk(E1=3, E2=35, E3=80, E4=10, CUT=90, RES=0, FENV=64, A=60, S=120, R=82, LRATE=74, LPITCH=2))
p("HALO", "SUPER", mk(E1=90, E2=40, CUT=100, RES=0, FENV=64, A=75, S=120, R=90, FTYPE=1, KEYTRK=0))
p("SLOW SAW", "ANALOG", mk(WAVE1=0, WAVE2=0, DETUNE=76, MIX=64, CUT=64, RES=30, FENV=90, A=80, FA=80, FD=95,
                             FS=50, S=120, R=88))
p("NOISE PD", "ANALOG", mk(WAVE1=3, MIX=0, NOISE=80, FTYPE=2, CUT=80, RES=95, KEYTRK=127, FENV=64, A=60, S=120,
                             R=82, LEVEL=115))
p("PWM PAD", "ANALOG", mk(WAVE1=1, WAVE2=1, DETUNE=72, MIX=64, CUT=70, RES=10, FENV=70, A=60, S=120, R=82,
                            LRATE=40, LPW=70))
p("ORGAN PD", "ORGAN", mk(OPEN, E1=60, E2=127, E3=80, E4=60, E5=0, E6=70, A=60, D=0, S=127, R=80))
p("AIR", "ANALOG", mk(WAVE1=3, WAVE2=2, COARSE=36, MIX=50, NOISE=30, CUT=95, RES=10, FENV=64, FTYPE=1, A=75,
                        S=120, R=90))
p("DREAM", "FM", mk(E1=4, E2=25, E3=64, E5=72, CUT=100, RES=0, FENV=64, A=70, S=120, R=90, LRATE=80, LPITCH=3,
                      L2RATE=25, L2AMT=40, L2DEST=4))
p("SPACE", "SUPER", mk(E1=100, E2=30, E3=40, CUT=70, RES=40, FENV=64, A=80, S=120, R=95, LSHAPE=0, LRATE=15,
                         LCUT=60))
p("ANA PAD", "ANALOG", mk(WAVE1=0, WAVE2=2, DETUNE=70, MIX=50, CUT=66, RES=20, FENV=76, A=50, S=115, R=80))

# ---- 65 .. 76: keys
p("CLAV", "ANALOG", mk(WAVE1=1, WAVE2=1, PW=24, MIX=0, FTYPE=1, CUT=60, RES=30, FENV=90, FD=40, FS=0, D=55,
                         S=0, R=30, VELO=100, KEYTRK=100))
p("DX KEYS", "FM", mk(OPEN, E1=1, E2=40, E3=110, E4=10, D=80, S=30, R=60, VELO=100))
p("TINE", "FM", mk(OPEN, E1=13, E2=25, E3=120, D=85, S=20, R=60, VELO=100))
p("REED EP", "ANALOG", mk(WAVE1=1, WAVE2=3, PW=40, MIX=60, CUT=74, RES=10, FENV=84, FD=55, FS=20, D=78, S=40,
                            R=55, VELO=100, LSHAPE=0, LRATE=70, LCUT=0, L2RATE=78, L2AMT=20, L2DEST=3))
p("HARPSI", "PLUCK", mk(STRING, E1=72, E2=120, E3=8, E4=40, CUT=127, R=40))
p("CELESTA", "FM", mk(OPEN, E1=7, E2=30, E3=110, D=85, S=0, R=70, COARSE=36))
p("VIBES", "FM", mk(OPEN, E1=7, E2=20, E3=100, D=95, S=0, R=82, L2RATE=78, L2AMT=40, L2DEST=3))
p("MARIMBA", "FM", mk(OPEN, E1=7, E2=40, E3=120, D=68, S=0, R=55, VELO=100))
p("KALIMBA", "FM", mk(OPEN, E1=11, E2=30, E3=120, D=72, S=0, R=60))
p("TOY PNO", "FM", mk(OPEN, E1=9, E2=45, E3=110, D=70, S=0, R=55, COARSE=36))
p("STAB", "ANALOG", mk(WAVE1=0, WAVE2=0, DETUNE=72, MIX=64, CUT=70, RES=30, FENV=100, FD=45, FS=0, D=55, S=0,
                         R=40))
p("CHORD", "SUPER", mk(E1=50, E2=64, CUT=80, RES=20, FENV=90, FD=55, FS=10, D=65, S=40, R=55))

# ---- 77 .. 88: plucked strings
p("KOTO", "PLUCK", mk(STRING, E1=80, E2=95, E3=12, E4=50, R=50))
p("NYLON", "PLUCK", mk(STRING, E1=82, E2=50, E3=30, E4=80, CUT=96, R=45))
p("BANJO", "PLUCK", mk(STRING, E1=70, E2=110, E3=10, E4=30, R=35))
p("CLEAN GT", "PLUCK", mk(STRING, E1=90, E2=75, E3=25, E4=64, R=45))
p("MUTED", "PLUCK", mk(STRING, E1=45, E2=60, E3=30, E4=70, CUT=90, R=20))
p("SITAR", "PLUCK", mk(STRING, E1=100, E2=127, E3=5, E4=20, R=60, FTYPE=2, CUT=100, RES=40))
p("HARP 2", "PLUCK", mk(STRING, E1=104, E2=40, E3=50, E4=96, CUT=96, R=88))
p("DULCIMER", "PLUCK", mk(STRING, E1=96, E2=100, E3=18, E4=50, R=60, L2RATE=86, L2AMT=6, L2DEST=0))
p("PLUCKED", "PLUCK", mk(STRING, E1=55, E2=55, E3=40, E4=96, CUT=88, R=30))
p("STEEL", "PLUCK", mk(STRING, E1=96, E2=110, E3=20, E4=40, R=50))
p("MUSICBOX", "FM", mk(OPEN, E1=11, E2=20, E3=100, D=80, S=0, R=70, COARSE=36))
p("BASS GTR", "PLUCK", mk(STRING, E1=86, E2=60, E3=24, E4=80, CUT=86, R=30, COARSE=12, LEVEL=115))

# ---- 89 .. 98: bells and FM
p("TUBULAR", "FM", mk(OPEN, E1=10, E2=50, E3=90, D=100, S=0, R=90))
p("GONG", "FM", mk(OPEN, E1=2, E2=70, E3=80, E4=50, E5=74, D=100, S=0, R=95, COARSE=12))
p("GLOCK", "FM", mk(OPEN, E1=12, E2=40, E3=110, D=84, S=0, R=70, COARSE=36))
p("CHIME", "FM", mk(OPEN, E1=6, E2=35, E3=100, E5=76, D=92, S=0, R=85))
p("METAL", "FM", mk(OPEN, E1=15, E2=80, E3=90, E4=60, D=80, S=0, R=60))
p("FM BRASS", "FM", mk(E1=1, E2=60, E3=64, CUT=100, RES=0, FENV=64, A=14, S=110, R=45, MA=30, MD=60, MAMT=100,
                         MDEST=3))
p("BELL PAD", "FM", mk(OPEN, E1=6, E2=45, E3=90, A=40, D=100, S=60, R=90))
p("CRYSTAL", "FM", mk(OPEN, E1=14, E2=35, E3=100, D=88, S=0, R=80, COARSE=36, L2RATE=90, L2AMT=20, L2DEST=4))
p("TEMPLE", "FM", mk(OPEN, E1=8, E2=60, E3=110, E4=20, E5=70, D=96, S=0, R=90))
p("RING MOD", "ANALOG", mk(OPEN, WAVE1=3, WAVE2=3, COARSE=41, MIX=0, E4=127, D=85, S=20, R=60))

# ---- 99 .. 107: organs
p("ROCK ORG", "ORGAN", mk(OPEN, HOLD, E1=127, E2=127, E3=100, E4=40, E5=60, E6=60, R=12, FDRIVE=60))
p("GOSPEL", "ORGAN", mk(OPEN, HOLD, E1=127, E2=127, E3=127, E4=80, E5=40, E6=80, R=16))
p("CHURCH", "ORGAN", mk(OPEN, HOLD, E1=127, E2=110, E3=90, E4=90, E5=0, E6=0, A=20, R=70))
p("FLUTEORG", "ORGAN", mk(OPEN, HOLD, E1=0, E2=127, E3=40, E4=0, E5=0, E6=50, R=20))
p("PERC ORG", "ORGAN", mk(OPEN, HOLD, E1=60, E2=127, E3=0, E4=0, E5=127, E6=20, R=12))
p("CHEESE", "ORGAN", mk(OPEN, HOLD, E1=40, E2=127, E3=127, E4=127, E5=60, E6=100, R=14))
p("THEATER", "ORGAN", mk(OPEN, HOLD, E1=127, E2=127, E3=60, E4=30, E5=0, E6=110, R=60))
p("REED ORG", "ORGAN", mk(HOLD, E1=80, E2=127, E3=60, E4=20, E5=0, E6=30, R=30, FTYPE=0, CUT=84, RES=40,
                            FENV=64))
p("SOFT ORG", "ORGAN", mk(OPEN, HOLD, E1=40, E2=110, E3=0, E4=0, E5=0, E6=40, A=10, R=30, LEVEL=110))

# ---- 108 .. 115: supersaws
p("ANTHEM", "SUPER", mk(E1=85, E2=60, E3=40, CUT=100, RES=20, FENV=70, A=4, S=120, R=70))
p("RAVE", "SUPER", mk(E1=80, E2=64, CUT=74, RES=50, FENV=100, FD=50, FS=0, D=60, S=30, R=45))
p("SAW CHRD", "SUPER", mk(E1=60, E2=70, CUT=86, RES=20, FENV=84, FD=60, FS=40, S=110, R=60))
p("SHIMMER", "SUPER", mk(E1=70, E2=40, COARSE=36, CUT=110, RES=10, FENV=64, A=40, S=120, R=85, FTYPE=1,
                           L2RATE=88, L2AMT=40, L2DEST=3))
p("MEGA", "SUPER", mk(E1=127, E2=50, E3=80, CUT=96, RES=20, FENV=70, FDRIVE=60, S=120, R=60))
p("SOFTSAW", "SUPER", mk(E1=40, E2=64, CUT=70, RES=0, FENV=70, A=30, S=120, R=70, FTYPE=3))
p("SWEEPSAW", "SUPER", mk(E1=70, E2=64, CUT=68, RES=50, FENV=64, LRATE=25, LCUT=60, S=120, R=70, FTYPE=3))
p("WIDE LD", "SUPER", mk(E1=50, E2=90, CUT=96, RES=30, FENV=76, S=120, R=45, GLIDE=25, LRATE=76, LPITCH=4))

# ---- 116 .. 127: effects and sequence sounds
p("LASER", "ANALOG", mk(WAVE1=0, MIX=0, CUT=110, RES=90, FENV=64, D=60, S=0, R=40, MA=0, MD=55, MAMT=127,
                          MDEST=0))
p("PEW", "ANALOG", mk(OPEN, WAVE1=3, WAVE2=3, MIX=0, D=55, S=0, R=30, MD=48, MAMT=0, MDEST=0))
p("RISER", "ANALOG", mk(WAVE1=0, WAVE2=0, DETUNE=76, MIX=64, NOISE=30, CUT=50, RES=50, FENV=64, A=85, S=127,
                          R=60, MA=85, MD=127, MAMT=90, MDEST=1))
p("WIND", "ANALOG", mk(MIX=0, WAVE1=3, NOISE=127, FTYPE=2, CUT=70, RES=90, FENV=64, KEYTRK=127, A=50, S=120,
                         R=85, LRATE=20, LCUT=80, LEVEL=120))
p("BUBBLES", "ANALOG", mk(OPEN, WAVE1=3, WAVE2=3, MIX=0, D=0, S=127, R=30, LSHAPE=2, LRATE=95, LPITCH=60))
p("S+H BLIP", "ANALOG", mk(WAVE1=1, WAVE2=0, MIX=40, CUT=70, RES=90, FENV=64, LSHAPE=2, LRATE=90, LCUT=100,
                             S=120, R=30))
p("SIREN", "ANALOG", mk(OPEN, WAVE1=1, WAVE2=1, MIX=0, D=0, S=127, R=40, LSHAPE=0, LRATE=55, LPITCH=90))
p("NOISEHIT", "ANALOG", mk(WAVE1=3, MIX=0, NOISE=127, FTYPE=1, CUT=80, RES=20, FENV=100, FD=50, FS=0, D=55,
                             S=0, R=40, LEVEL=110))
p("DRONE", "ANALOG", mk(WAVE1=0, WAVE2=0, DETUNE=78, COARSE=12, MIX=64, E1=60, CUT=55, RES=60, FENV=64, A=60,
                          S=127, R=90, LRATE=8, LCUT=70, FTYPE=3))
p("ARP SEQ", "ANALOG", mk(WAVE1=0, WAVE2=1, MIX=40, CUT=64, RES=70, FENV=100, FD=40, FS=0, D=48, S=0, R=30,
                            VCUT=60))
p("PERC SYN", "FM", mk(OPEN, E1=5, E2=70, E3=120, D=55, S=0, R=35, MD=40, MAMT=40, MDEST=0))
p("ROBOT", "ANALOG", mk(WAVE1=1, WAVE2=0, COARSE=19, MIX=64, E4=100, FTYPE=2, CUT=80, RES=80, FENV=64, S=120,
                          R=40, LSHAPE=1, LRATE=80, LCUT=40))

# ---- drum kits: (drum, parameter, value); drum ALL = every drum
DRUMS = ["KICK", "SNARE", "CLAP", "CH", "OH", "LT", "HT", "RIM"]
DP_MAX = {"TUNE": 127, "DECAY": 127, "TONE": 127, "LEVEL": 127, "SNAP": 127, "DRIVE": 127, "PAN": 127,
          "VELO": 127, "SWEEP": 127, "STIME": 127, "NCOL": 127, "CHOKE": 3, "T2LVL": 127, "T2PITCH": 127}
ALL = "ALL"
K = []


def kit(name, *ch):
    K.append((name, list(ch)))


kit("ANALOG")                                             # 0: the voices at their defaults
kit("TIGHT", (ALL, "DECAY", 40))                          # 1: the same, shorter (never change 0 and 1)
kit("BOOM", ("KICK", "TUNE", 52), ("KICK", "DECAY", 104), ("KICK", "SWEEP", 76), ("KICK", "STIME", 80),
    ("SNARE", "DECAY", 72), ("SNARE", "TONE", 50), ("CLAP", "DECAY", 74), ("OH", "DECAY", 74),
    ("LT", "DECAY", 90), ("HT", "DECAY", 86), ("LT", "TUNE", 56))
kit("PUNCH", ("KICK", "DECAY", 56), ("KICK", "DRIVE", 50), ("KICK", "TUNE", 70), ("KICK", "SWEEP", 92),
    ("SNARE", "DRIVE", 40), ("SNARE", "TONE", 90), ("SNARE", "SNAP", 60), ("CLAP", "LEVEL", 110),
    (ALL, "VELO", 90))
kit("TECHNO", ("KICK", "DECAY", 72), ("KICK", "DRIVE", 70), ("KICK", "TUNE", 60), ("CH", "TONE", 110),
    ("CH", "NCOL", 90), ("OH", "TONE", 110), ("OH", "NCOL", 90), ("OH", "DECAY", 52), ("CLAP", "DECAY", 70),
    ("RIM", "TUNE", 80), ("SNARE", "SNAP", 70))
kit("HOUSE", ("KICK", "DECAY", 60), ("KICK", "TUNE", 66), ("CLAP", "LEVEL", 115), ("CLAP", "DECAY", 72),
    ("OH", "DECAY", 62), ("OH", "TONE", 100), ("CH", "DECAY", 50), ("SNARE", "TONE", 76), ("RIM", "LEVEL", 110))
kit("LO-FI", (ALL, "TONE", 40), (ALL, "NCOL", 40), (ALL, "DRIVE", 30), ("KICK", "DECAY", 54), ("CH", "TONE", 30),
    ("OH", "TONE", 30), ("SNARE", "TUNE", 56))
kit("ELECTRO", ("KICK", "SWEEP", 110), ("KICK", "STIME", 70), ("KICK", "DECAY", 80), ("SNARE", "TUNE", 80),
    ("SNARE", "SNAP", 80), ("LT", "SWEEP", 100), ("HT", "SWEEP", 100), ("LT", "TUNE", 72), ("HT", "TUNE", 72),
    ("RIM", "TONE", 100), ("CH", "DECAY", 44))
kit("IRON", (ALL, "DRIVE", 100), ("KICK", "DECAY", 70), ("SNARE", "SNAP", 90), ("LT", "T2LVL", 70),
    ("HT", "T2LVL", 70), ("LT", "T2PITCH", 75), ("HT", "T2PITCH", 75), ("CLAP", "DECAY", 80),
    ("RIM", "T2LVL", 90), (ALL, "LEVEL", 85))
kit("MINIMAL", (ALL, "DECAY", 46), ("KICK", "TUNE", 70), ("KICK", "DRIVE", 20), ("CH", "LEVEL", 80),
    ("OH", "LEVEL", 80), ("CH", "TONE", 110), ("SNARE", "SNAP", 20), ("SNARE", "T2LVL", 40), ("LT", "TUNE", 80),
    ("HT", "TUNE", 84))

NAME_CHARS = set(" #+-./0123456789ABCDEFGHIJKLMNOPQRSTUVWXY")


def check_name(n, seen, what, old=False):
    if not n or len(n) > 8 or set(n) - NAME_CHARS - ({"Z"} if old else set()):   # (JAZZ ORG: from before)
        raise SystemExit(f"gen_presets: {what} name {n!r}: capitals (no Z), digits and ' +-./', 1..8 characters")
    if n in seen:
        raise SystemExit(f"gen_presets: {what} name {n!r} twice")
    seen.add(n)


def main():
    if len(P) != 128 or len(K) != 10 or N_OLD != 13:
        raise SystemExit(f"gen_presets: {len(P)} presets and {len(K)} kits (want 128 and 10)")
    out, ch, at, seen = [], [], [], set()
    for i, (name, eng, d) in enumerate(P):
        check_name(name, seen, "preset", i < N_OLD)
        mx = dict(SP_MAX, **ENG_MAX[eng])
        at.append(len(ch))
        for k, v in d.items():
            if k not in mx or not 0 <= v <= mx[k]:
                raise SystemExit(f"gen_presets: {name}: {k}={v} (not a parameter of {eng}, or out of 0..{mx.get(k)})")
            ch.append(f"{{SP_{k}, {v}}}")
    at.append(len(ch))
    kch, kat, kseen = [], [], set()
    for name, lst in K:
        check_name(name, kseen, "kit")
        kat.append(len(kch))
        for dr, k, v in lst:
            if (dr != ALL and dr not in DRUMS) or k not in DP_MAX or not 0 <= v <= DP_MAX[k]:
                raise SystemExit(f"gen_presets: kit {name}: {dr} {k}={v}")
            kch.append(f"{{{0xFF if dr == ALL else DRUMS.index(dr)}, DP_{k}, {v}}}")
    kat.append(len(kch))

    def rows(items, per):
        return ",\n".join("    " + ", ".join(items[i:i + per]) for i in range(0, len(items), per))

    out.append("/* generated by tools/gen_presets.py (the sounds are written there): do not edit */")
    out.append(f"#define NSPRESET {len(P)}u")
    out.append(f"#define NSPRESET_OLD {N_OLD}u        /* the first ones, from before 128 (tests: unchanged) */")
    out.append("static const char *const SPRESET_NAME[NSPRESET] = {\n" +
               rows([f'"{n}"' for n, _, _ in P], 8) + "};")
    out.append(f"#define NSTYLE {len(STYLES)}u        /* style 0 of the PRESET page is ALL; these are 1..NSTYLE */")
    out.append("static const char *const STYLE_NAME[NSTYLE] = {" + ", ".join(f'"{n}"' for n in STYLES) + "};")
    out.append("static const uint8_t SPRESET_STYLE[NSPRESET] = {   /* 1..NSTYLE: the style of each preset (STYLE_NAME + 1) */\n" +
               rows([str(STYLES.index(style_of(i)) + 1) for i in range(len(P))], 16) + "};")
    out.append("static const uint8_t SPRESET_ENG[NSPRESET] = {\n" + rows([ENGINE_C[e] for _, e, _ in P], 8) + "};")
    out.append("static const uint16_t SPRESET_AT[NSPRESET + 1u] = {\n" + rows([str(a) for a in at], 16) + "};")
    out.append("static const uint8_t SPRESET_CH[][2] = {   /* (parameter, value), each preset's from SPRESET_AT */\n"
               + rows(ch, 6) + "};")
    out.append(f"#define NKIT {len(K)}u")
    out.append("static const char *const KIT_NAME[NKIT] = {\n" + rows([f'"{n}"' for n, _ in K], 10) + "};")
    out.append("static const uint16_t KIT_AT[NKIT + 1u] = {" + ", ".join(map(str, kat)) + "};")
    out.append("static const uint8_t KIT_CH[][3] = {   /* (drum or 0xFF all, parameter, value) */\n"
               + rows(kch, 6) + "};")
    open(sys.argv[1], "w").write("\n".join(out) + "\n")
    print(f"presets: {len(P)} synth ({len(ch)} changes), {len(K)} kits ({len(kch)} changes) -> {sys.argv[1]}")


if __name__ == "__main__":
    main()
