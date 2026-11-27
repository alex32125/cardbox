#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Alex Wang
"""docs/screenshots/*.png (tests/app_test.c demo) -> docs/screenshots/cardbox_features.png: a captioned sheet.
  python tools/contact_sheet.py        (needs Pillow)"""
import glob
import os

from PIL import Image, ImageDraw, ImageFont

D = "docs/screenshots"
CAPTION = {
    "01_opening_deal": "Opening: the lanes rise", "02_opening": "Opening: five lanes",
    "03_arrangement": "Arrangement: the timeline", "04_arrangement_playing": "Playing: the playhead",
    "05_note_cards": "Note cards: step input", "06_note_cards_chord": "Note cards: a chord",
    "07_piano_roll": "Piano roll (zoomed out)", "08_drum_editor": "Drum editor",
    "09_sound_fm_engine": "Engine: FM", "10_sound_supersaw": "Engine: SUPERSAW",
    "11_sound_filter_modes": "Filter types, drive, velocity", "12_sound_mod_env": "Mod envelope",
    "13_sound_organ": "Engine: ORGAN drawbars", "14_drum_sweep_choke": "Drums: sweep, noise, choke",
    "15_arp": "Arpeggiator", "16_arp_pattern": "Arp: pattern and held notes", "17_mixer": "Mixer",
    "18_fx_delay": "FX: ping-pong delay", "18b_fx_reverb": "FX: reverb", "19_scale_lock": "Scale lock", "20_global": "Global settings",
    "21_help": "Help (hold HOME)", "22_saved": "Saved!",
}
shots = sorted(p for p in glob.glob(os.path.join(D, "[0-9][0-9]*_*.png")))
ims = [Image.open(p).convert("RGB") for p in shots]
w, h = ims[0].size
cols, pad, cap = 4, 16, 34
rows = (len(ims) + cols - 1) // cols
sheet = Image.new("RGB", (cols * (w + pad) + pad, rows * (h + cap + pad) + pad + 70), (10, 11, 14))
dr = ImageDraw.Draw(sheet)
try:
    big = ImageFont.truetype("arialbd.ttf", 40)
    small = ImageFont.truetype("arial.ttf", 22)
except OSError:                                  # no Arial (Linux): the firmware's own face
    face = "assets/fonts/InterTight[wght].ttf"
    big, small = ImageFont.truetype(face, 40), ImageFont.truetype(face, 22)
dr.text((pad, 14), "CARDBOX  -  a clip groovebox for the M-VAVE FM-1", fill=(45, 212, 191), font=big)
for i, (p, im) in enumerate(zip(shots, ims)):
    x = pad + (i % cols) * (w + pad)
    y = 70 + pad + (i // cols) * (h + cap + pad)
    sheet.paste(im, (x, y))
    name = os.path.splitext(os.path.basename(p))[0]
    dr.text((x, y + h + 6), CAPTION.get(name, name), fill=(146, 152, 166), font=small)
out = os.path.join(D, "cardbox_features.png")
sheet.save(out)
print(out, sheet.size)
