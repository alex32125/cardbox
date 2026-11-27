#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Alex Wang
"""Cardbox's heist art, drawn once at build time: the suits (4-bit alpha masks) and the opening's pictures
(16-colour run-length images), so the firmware only copies pixels.

  gen_heist_art.py OUT.h

Suits (the lanes: joker = drums, spade, heart, diamond, club = SYN 1..4) at 10, 14 and 20 px: SUIT<px>[5][...],
w x h nibbles back to back (gfx.c cv_alpha). Pictures (himg_t): w, h, a palette of up to 16 RGB565 colours and
runs of one byte each, colour << 4 | (length - 1), row after row: the spy card (the opening's flip), the close-up
of the drawn pistol, the muzzle flash and three steps of the red burst (all 240 x 240 but the card).

Drawn here in the canvas design's units (Design canvas "Cardbox Heist UI", Spy and Intro): the card is 260 x 364,
the screens 480 x 480 (the FM-1's 240 x 240 at 2x), supersampled 4x and reduced, then quantised to 16 colours.
"""
import math
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
BEBAS = ROOT / "assets" / "fonts" / "BebasNeue-Regular.ttf"
INK, BONE, RED, DEEP, RAIL = (11, 11, 13), (237, 230, 214), (224, 36, 46), (90, 18, 22), (42, 42, 46)
SS = 4   # supersampling


def cubic(p0, p1, p2, p3, n=16):
    out = []
    for i in range(1, n + 1):
        t = i / n
        a = (1 - t) ** 3
        b = 3 * (1 - t) ** 2 * t
        c = 3 * (1 - t) * t * t
        d = t ** 3
        out.append((a * p0[0] + b * p1[0] + c * p2[0] + d * p3[0], a * p0[1] + b * p1[1] + c * p2[1] + d * p3[1]))
    return out


class Pen:
    """draws design-unit shapes onto a supersampled image through a transform (scale, dx, dy)"""

    def __init__(self, w, h, bg, scale=1.0, dx=0.0, dy=0.0):
        self.im = Image.new("RGB", (w * SS, h * SS), bg)
        self.d = ImageDraw.Draw(self.im)
        self.s, self.dx, self.dy = scale, dx, dy

    def pt(self, x, y):
        return ((x * self.s + self.dx) * SS, (y * self.s + self.dy) * SS)

    def poly(self, pts, fill, outline=None, width=0):
        q = [self.pt(*p) for p in pts]
        self.d.polygon(q, fill=fill)
        if outline:
            self.d.line(q + [q[0]], fill=outline, width=max(1, int(width * self.s * SS)), joint="curve")

    def ellipse(self, cx, cy, rx, ry, fill, outline=None, width=0):
        a, b = self.pt(cx - rx, cy - ry), self.pt(cx + rx, cy + ry)
        self.d.ellipse([a, b], fill=fill, outline=outline, width=max(0, int(width * self.s * SS)) if outline else 0)

    def rrect(self, x, y, w, h, r, fill, outline=None, width=0):
        a, b = self.pt(x, y), self.pt(x + w, y + h)
        self.d.rounded_rectangle([a, b], radius=r * self.s * SS, fill=fill, outline=outline,
                                 width=max(0, int(width * self.s * SS)) if outline else 0)

    def text(self, x, y, s, px, fill):
        f = ImageFont.truetype(str(BEBAS), int(px * self.s * SS))
        self.d.text(self.pt(x, y), s, font=f, fill=fill)

    def text_rot(self, x, y, s, px, fill):   # turned half round, as a card's lower corner
        f = ImageFont.truetype(str(BEBAS), int(px * self.s * SS))
        box = f.getbbox(s)
        g = Image.new("L", (box[2] + 4, box[3] + 4), 0)
        ImageDraw.Draw(g).text((2, 2), s, font=f, fill=255)
        g = g.rotate(180)
        self.im.paste(Image.new("RGB", g.size, fill), (int(self.pt(x, y)[0]), int(self.pt(x, y)[1])), g)

    def done(self):
        return self.im.resize((self.im.width // SS, self.im.height // SS), Image.LANCZOS)


def path(*segs):
    """M then L / C segments as tuples: ('L', x, y) or ('C', x1, y1, x2, y2, x, y); starts at segs[0] (x, y)"""
    pts = [segs[0]]
    for s in segs[1:]:
        if s[0] == "L":
            pts.append((s[1], s[2]))
        else:
            pts += cubic(pts[-1], (s[1], s[2]), (s[3], s[4]), (s[5], s[6]))
    return pts


def spade_small(pen, cx, cy, k, fill):   # the card's corner pip, ~18 x 22 units at k = 1
    pen.ellipse(cx - 4 * k, cy + 1.5 * k, 4.4 * k, 4.4 * k, fill)
    pen.ellipse(cx + 4 * k, cy + 1.5 * k, 4.4 * k, 4.4 * k, fill)
    pen.poly([(cx - 8.2 * k, cy), (cx + 8.2 * k, cy), (cx, cy - 10 * k)], fill)
    pen.poly([(cx - 1.4 * k, cy + 3 * k), (cx + 1.4 * k, cy + 3 * k), (cx + 3 * k, cy + 10 * k), (cx - 3 * k, cy + 10 * k)], fill)


def spy(pen, armed):
    """the jack of spades (Spy.dc.html): 260 x 364 units"""
    pen.rrect(0, 0, 260, 364, 16, BONE)
    pen.rrect(10, 10, 240, 344, 10, None, outline=(206, 200, 186), width=2)
    pen.text(20, 10, "J", 40, INK)
    spade_small(pen, 28, 64, 1.0, INK)
    pen.text_rot(222, 302, "J", 40, INK)
    pen.poly(path((38, 354), ("C", 42, 246, 72, 194, 130, 184), ("C", 188, 194, 218, 246, 222, 354)), INK)
    pen.poly([(112, 186), (130, 240), (148, 186)], BONE)
    pen.poly([(130, 192), (138, 208), (130, 262), (122, 208)], RED)
    pen.poly([(108, 150), (152, 150), (158, 186), (102, 186)], INK)
    pen.ellipse(130, 124, 30, 34, INK)
    pen.rrect(111, 122, 11, 3, 1.5, BONE)
    pen.rrect(138, 122, 11, 3, 1.5, BONE)
    pen.poly(path((90, 98), ("C", 90, 56, 170, 56, 170, 98)), INK)
    pen.rrect(90, 86, 80, 10, 0, RED)
    pen.ellipse(130, 99, 74, 12, INK)
    if armed:   # seen from the muzzle's end: the slide (tall, the hole near its top, a front sight), the fist below
        pen.poly(path((198, 212), ("C", 216, 246, 204, 284, 168, 296), ("L", 158, 316),
                      ("C", 204, 312, 238, 274, 228, 230)), INK, outline=BONE, width=2.5)
        pen.rrect(98, 268, 72, 48, 14, INK, outline=BONE, width=3)
        for x in (114, 130, 146):
            pen.rrect(x, 276, 3, 14, 1.5, BONE)
        pen.rrect(112, 222, 44, 58, 6, INK, outline=BONE, width=3)
        pen.rrect(130, 214, 8, 10, 2, INK, outline=BONE, width=2.5)
        pen.ellipse(134, 242, 11, 11, (0, 0, 0), outline=BONE, width=2.5)
        pen.ellipse(134, 242, 4, 4, RAIL)


def star(cx, cy, r1, r0, n, rot=-90):
    pts = []
    for i in range(2 * n):
        r = r1 if i % 2 == 0 else r0
        a = math.radians(rot + i * 180 / n)
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


SPLASH = [(476, 240), (423.5, 289.2), (456.5, 365), (381.4, 381.4), (370, 465.2), (287.9, 418.7), (240, 485),
          (189.5, 428.4), (112.5, 460.8), (107.1, 372.9), (32.2, 360), (46.8, 291.8), (-10, 240), (54.5, 190.3),
          (27.8, 117.5), (101.4, 101.4), (111, 16.6), (190.8, 56.5), (240, -8), (291.2, 48.7), (366, 21.8),
          (377.2, 102.8), (451.3, 118), (438, 186.9)]
SHARDS = [(60, 60, 44, 62, -28), (380, 50, 38, 54, 22), (396, 372, 48, 66, 40), (40, 370, 34, 48, -50),
          (226, 20, 26, 36, 12), (218, 420, 30, 42, -16)]
DROPS = [(448, 40, 10), (26, 450, 14), (462, 430, 7), (20, 30, 6)]


def rot_rect(x, y, w, h, deg):
    cx, cy = x + w / 2, y + h / 2
    a = math.radians(deg)
    out = []
    for px, py in ((x, y), (x + w, y), (x + w, y + h), (x, y + h)):
        dx, dy = px - cx, py - cy
        out.append((cx + dx * math.cos(a) - dy * math.sin(a), cy + dx * math.sin(a) + dy * math.cos(a)))
    return out


def burst(k):
    """the red blast at k (0..1) of its size, from the screen's centre (480-unit screen)"""
    pen = Pen(240, 240, INK, 0.5)
    pen.poly([(240 + (x - 240) * k, 240 + (y - 240) * k) for x, y in SPLASH], RED)
    if k > 0.6:
        for x, y, w, h, d in SHARDS:
            cx, cy = 240 + (x + w / 2 - 240) * k, 240 + (y + h / 2 - 240) * k
            pen.poly(rot_rect(cx - w / 2, cy - h / 2, w, h, d * k), BONE)
        for x, y, r in DROPS:
            pen.ellipse(240 + (x - 240) * k, 240 + (y - 240) * k, r, r, RED)
    return pen.done()


ZS, ZX, ZY = 0.75, 19.5, -38.0   # the close-up: hat to waist, the muzzle low and centred (real pixels)


def zoom(flash):
    pen = Pen(240, 240, INK, ZS, ZX, ZY)
    spy(pen, True)
    im = pen.done()
    if flash:
        im = Image.blend(im, Image.new("RGB", im.size, BONE), 0.35)
        pen = Pen(240, 240, INK, 1.0)
        pen.im = im.resize((240 * SS, 240 * SS))
        pen.d = ImageDraw.Draw(pen.im)
        mx, my = 134 * ZS + ZX, 242 * ZS + ZY
        pen.poly(star(mx, my, 80, 20, 16, 0), BONE)
        pen.ellipse(mx, my, 17, 17, RED)
        pen.ellipse(mx, my, 8, 8, BONE)
        im = pen.done()
    return im


def card_small():
    pen = Pen(130, 182, INK, 0.5)
    spy(pen, False)
    return pen.done()


def rgb565(c):
    r, g, b = c[:3]
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def mix(a, b, t):
    return tuple(round(a[i] + (b[i] - a[i]) * t) for i in range(3))


# the card's colours and their anti-aliasing blends: a fixed palette keeps the small red (the tie, the hat band)
CARD_PAL = [INK, BONE, RED, (0, 0, 0), RAIL, (206, 200, 186), mix(INK, BONE, 0.2), mix(INK, BONE, 0.4),
            mix(INK, BONE, 0.6), mix(INK, BONE, 0.8), mix(INK, RED, 0.5), mix(BONE, RED, 0.5), mix(INK, RED, 0.25),
            mix(BONE, RED, 0.25), mix((0, 0, 0), BONE, 0.5), DEEP]

FLASH_PAL = [mix(c, BONE, 0.35) for c in CARD_PAL[:12]] + [RED, BONE, mix(RED, BONE, 0.5), mix(RED, INK, 0.5)]


def encode(name, im, pal=None):
    if pal:
        p = Image.new("P", (1, 1))
        p.putpalette([v for c in pal for v in c] + [0] * (768 - 3 * len(pal)))
        q = im.quantize(palette=p, dither=Image.Dither.NONE)
    else:
        q = im.quantize(colors=16, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    pal = q.getpalette()[:48]
    pal += [0] * (48 - len(pal))
    px = list(q.get_flattened_data() if hasattr(q, "get_flattened_data") else q.getdata())
    runs, i = [], 0
    while i < len(px):
        j = i + 1
        while j < len(px) and px[j] == px[i] and j - i < 16:
            j += 1
        runs.append(px[i] << 4 | (j - i - 1))
        i = j
    cols = ", ".join(f"0x{rgb565(pal[3 * k:3 * k + 3]):04x}" for k in range(16))
    body = ",".join(str(b) for b in runs)
    return (f"static const uint16_t {name}_PAL[16] = {{{cols}}};\n"
            f"static const uint8_t {name}_RLE[{len(runs)}] = {{{body}}};\n"
            f"static const himg_t {name} = {{{im.width}, {im.height}, {name}_PAL, {name}_RLE, {len(runs)}}};\n"), len(runs)


SUITS = {
    "joker": lambda p: p.poly(star(12, 12.6, 10.6, 4.4, 5), 255),
    "spade": lambda p: (p.ellipse(7.6, 13.4, 4.5, 4.5, 255), p.ellipse(16.4, 13.4, 4.5, 4.5, 255),
                        p.poly([(3.2, 12.2), (20.8, 12.2), (12, 1.8)], 255),
                        p.poly([(10.6, 15), (13.4, 15), (15, 22.4), (9, 22.4)], 255)),
    "heart": lambda p: (p.ellipse(7.6, 8.8, 4.7, 4.7, 255), p.ellipse(16.4, 8.8, 4.7, 4.7, 255),
                        p.poly([(3.1, 10.6), (20.9, 10.6), (12, 21.6)], 255)),
    "diamond": lambda p: p.poly([(12, 1.5), (20.5, 12), (12, 22.5), (3.5, 12)], 255),
    "club": lambda p: (p.ellipse(12, 7, 4.5, 4.5, 255), p.ellipse(6.8, 13.4, 4.5, 4.5, 255),
                       p.ellipse(17.2, 13.4, 4.5, 4.5, 255),
                       p.poly([(10.6, 13), (13.4, 13), (14.8, 22.2), (9.2, 22.2)], 255)),
}
ORDER = ["joker", "spade", "heart", "diamond", "club"]


def suit_mask(kind, px):
    pen = Pen(px, px, 0, px / 24)
    pen.im = Image.new("L", (px * SS, px * SS), 0)
    pen.d = ImageDraw.Draw(pen.im)
    SUITS[kind](pen)
    m = pen.im.resize((px, px), Image.LANCZOS)
    v = [min(15, (a * 15 + 127) // 255) for a in (m.get_flattened_data() if hasattr(m, "get_flattened_data") else m.getdata())]
    if len(v) % 2:
        v.append(0)
    return [v[i] << 4 | v[i + 1] for i in range(0, len(v), 2)]


def main():
    out = ["/* generated by tools/gen_heist_art.py: the heist look's suits and the opening's pictures (Bebas Neue,",
           " * SIL OFL 1.1, Copyright 2010 Dharma Type, for the card's J) */", "#pragma once", "#include <stdint.h>",
           "typedef struct { uint16_t w, h; const uint16_t *pal; const uint8_t *rle; uint32_t n; } himg_t;", ""]
    total = 0
    for px in (10, 14, 20):
        masks = [suit_mask(k, px) for k in ORDER]
        n = len(masks[0])
        rows = ",\n    ".join("{" + ",".join(str(b) for b in m) + "}" for m in masks)
        out.append(f"static const uint8_t SUIT{px}[5][{n}] = {{\n    {rows}}};")
        total += 5 * n
    for name, im, pal in (("IMG_SPYCARD", card_small(), CARD_PAL), ("IMG_SPYZOOM", zoom(False), CARD_PAL),
                          ("IMG_FLASH", zoom(True), FLASH_PAL), ("IMG_BURST0", burst(0.42), None),
                          ("IMG_BURST1", burst(0.72), None), ("IMG_BURST2", burst(1.0), None)):
        text, n = encode(name, im, pal)
        out.append(text)
        total += n + 32
    out.append("static const himg_t *const IMG_BURST[3] = {&IMG_BURST0, &IMG_BURST1, &IMG_BURST2};")
    Path(sys.argv[1]).write_text("\n".join(out) + "\n")
    print(f"heist art: suits at 10/14/20 px, 6 pictures, {total} B -> {sys.argv[1]}")


if __name__ == "__main__":
    main()
