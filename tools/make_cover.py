#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Alex Wang
"""The repository's cover (docs/images/cover.png, 1280 x 640: GitHub's social preview size) and the README's banner
strips, drawn in the firmware's heist look: poker felt, bone type in Bebas Neue, gunshot red, gold, and three of the
unit's real screens (docs/screenshots, from tests/run_tests.sh) dealt as a hand of cards.
  python tools/make_cover.py        (needs Pillow)"""
import math
import os
import random

from PIL import Image, ImageDraw, ImageFilter, ImageFont

SHOTS = "docs/screenshots"
OUT = "docs/images"
BEBAS = "assets/fonts/BebasNeue-Regular.ttf"
INTER = "assets/fonts/InterTight[wght].ttf"

INK = (12, 13, 16)
FELT = (18, 92, 62)
FELT_DARK = (8, 44, 30)
BONE = (246, 238, 222)
RED = (226, 38, 46)
GOLD = (232, 186, 74)
BLUE = (59, 130, 246)
GREEN = (34, 197, 94)


def font(path, size, weight=None):
    f = ImageFont.truetype(path, size)
    if weight is not None:
        try:
            f.set_variation_by_axes([weight])
        except (OSError, ValueError):
            pass
    return f


def suit_font(size):
    for p in ("C:/Windows/Fonts/seguisym.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
              "/System/Library/Fonts/Apple Symbols.ttf"):
        if os.path.exists(p):
            return ImageFont.truetype(p, size)
    return ImageFont.load_default()


def felt(w, h, seed=7):
    """green baize: a radial light from above-left, a fine noise, a dark vignette"""
    rnd = random.Random(seed)
    im = Image.new("RGB", (w, h), FELT)
    px = im.load()
    cx, cy, r = w * 0.32, h * 0.38, math.hypot(w, h) * 0.75
    for y in range(h):
        for x in range(w):
            t = min(1.0, math.hypot(x - cx, y - cy) / r)
            k = 1.0 - 0.62 * t * t
            n = rnd.randint(-7, 7)
            px[x, y] = tuple(max(0, min(255, int(FELT_DARK[i] + (FELT[i] - FELT_DARK[i]) * k * 1.25) + n))
                             for i in range(3))
    return im


def card(shot, scale, border=14, radius=26):
    """a screen as a playing card: bone border, rounded corners, a soft shadow (RGBA, shadow included)"""
    s = Image.open(shot).convert("RGB").resize((int(240 * scale), int(240 * scale)), Image.LANCZOS)
    w, h = s.width + 2 * border, s.height + 2 * border + int(28 * scale / 1.6)
    face = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    d = ImageDraw.Draw(face)
    d.rounded_rectangle((0, 0, w - 1, h - 1), radius, fill=BONE + (255,))
    mask = Image.new("L", s.size, 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, s.width - 1, s.height - 1), radius // 2, fill=255)
    face.paste(s, (border, border), mask)
    pad = 40
    out = Image.new("RGBA", (w + 2 * pad, h + 2 * pad), (0, 0, 0, 0))
    sh = Image.new("RGBA", out.size, (0, 0, 0, 0))
    ImageDraw.Draw(sh).rounded_rectangle((pad + 6, pad + 14, pad + w + 6, pad + h + 14), radius, fill=(0, 0, 0, 150))
    out = Image.alpha_composite(out, sh.filter(ImageFilter.GaussianBlur(14)))
    out.alpha_composite(face, (pad, pad))
    return out


def deal(base, shots, cx, cy, scale, spread=150, angle=11):
    n = len(shots)
    order = sorted(range(n), key=lambda i: -abs(i - (n - 1) / 2))   # the middle card last, on top
    for i in order:
        s = shots[i]
        t = i - (n - 1) / 2
        c = card(s, scale).rotate(-t * angle, resample=Image.BICUBIC, expand=True)
        x = int(cx + t * spread - c.width / 2)
        y = int(cy + abs(t) * 26 - c.height / 2)
        base.alpha_composite(c, (x, y))


def bullet_hole(d, x, y, r):
    d.ellipse((x - r * 1.6, y - r * 1.6, x + r * 1.6, y + r * 1.6), fill=(70, 12, 14))
    d.ellipse((x - r, y - r, x + r, y + r), fill=(10, 6, 6))
    for a in (20, 140, 250, 320):
        rad = math.radians(a)
        d.line((x + math.cos(rad) * r * 1.7, y + math.sin(rad) * r * 1.7,
                x + math.cos(rad) * r * 3.2, y + math.sin(rad) * r * 3.2), fill=(10, 6, 6), width=2)


def chip(d, x, y, text, f, fg, bg):
    w = d.textlength(text, font=f)
    d.rounded_rectangle((x, y, x + w + 28, y + 38), 19, fill=bg)
    d.text((x + 14, y + 19), text, font=f, fill=fg, anchor="lm")
    return x + w + 28 + 10


def cover():
    W, H = 1280, 640
    im = felt(W, H).convert("RGBA")
    d = ImageDraw.Draw(im)
    # the red slab on the left, as the opening's last shot
    d.rectangle((0, 0, 560, H), fill=RED)
    d.polygon([(560, 0), (610, 0), (560, H)], fill=RED)
    title = font(BEBAS, 168)
    d.text((58, 118), "CARDBOX", font=title, fill=BONE)
    bullet_hole(d, 516, 164, 9)
    # the name as an acronym: C.A.R.D, the initials in ink
    af = font(BEBAS, 40)
    x = 62
    for i, word in enumerate(("COMPOSE", "ARRANGE", "RECORD", "DESIGN")):
        if i:
            d.text((x, 306), "·", font=af, fill=BONE)
            x += d.textlength("·", font=af) + 10
        d.text((x, 306), word[0], font=af, fill=INK)
        x += d.textlength(word[0], font=af)
        d.text((x, 306), word[1:], font=af, fill=BONE)
        x += d.textlength(word[1:], font=af) + 10
    sub = font(INTER, 28, 600)
    d.text((62, 372), "A clip groovebox for the", font=sub, fill=BONE)
    d.text((62, 404), "M-VAVE FM-1", font=font(BEBAS, 44), fill=INK)
    sf = suit_font(36)
    x = 62
    for s, c in (("★", GOLD), ("♠", BONE), ("♥", INK), ("♦", BLUE), ("♣", GREEN)):
        d.text((x, 462), s, font=sf, fill=c)
        x += 46
    cf = font(INTER, 19, 650)
    x = 62
    x = chip(d, x, 528, "PLAY → TIMELINE", cf, BONE, INK)
    x = chip(d, x, 528, "NO PATTERNS", cf, INK, GOLD)
    chip(d, 62, 574, "DAW SYNC · 5 LANES OUT", cf, BONE, INK)
    deal(im, [os.path.join(SHOTS, n + ".png") for n in ("05_note_cards", "04_arrangement_playing", "18b_fx_reverb")],
         930, 330, 1.02)
    d = ImageDraw.Draw(im)
    d.text((W - 24, H - 18), "open-source firmware · GPL-3.0", font=font(INTER, 17, 500), fill=(220, 230, 222),
           anchor="rs")
    return im.convert("RGB")


def strip(names, path, scale=1.08):
    """a row of screens dealt on felt, for the README: four cards side by side, a slight tilt each"""
    W, H = 1280, 400
    im = felt(W, H, seed=len(names)).convert("RGBA")
    deal(im, [os.path.join(SHOTS, n + ".png") for n in names], W // 2, H // 2 - 4, scale, spread=312, angle=3)
    im.convert("RGB").save(path, optimize=True)


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    cover().save(os.path.join(OUT, "cover.png"), optimize=True)
    strip(["04_arrangement_playing", "05_note_cards", "07_piano_roll", "08_drum_editor"], os.path.join(OUT, "strip_play.png"))
    strip(["09_sound_fm_engine", "10_sound_supersaw", "13_sound_organ", "14_drum_sweep_choke"],
          os.path.join(OUT, "strip_sound.png"))
    strip(["17_mixer", "18_fx_delay", "18b_fx_reverb", "15_arp"], os.path.join(OUT, "strip_mix.png"))
    print("docs/images: cover.png, strip_play.png, strip_sound.png, strip_mix.png")
