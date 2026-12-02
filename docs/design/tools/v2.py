"""v2 directions for the t3i-film UI (after mbito's 2026-12-02 reset: no nostalgia,
no camera nod; the legacy names describe the image only).

A "Datum": a calm measuring instrument. Values sit in ruled cells with their unit
           beneath; exposure and recipe settings are calibrated scales; one signal
           colour (cyan) marks only what the dial is moving right now.
B "Field": built for sun at arm's length. The value the dial moves is printed huge
           on a white plate; everything else defers. One red index mark for "now".

usage: python v2.py OUTDIR
"""
import json
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(__file__))
import pixui  # noqa: E402
from pixui import Canvas, save, W, H  # noqa: E402

LV_DIR = os.environ.get("T3I_LV_DIR", os.path.expanduser("~/ryan-work/t3i-film/lv"))
MINUS = "-"

FONTSETS = {
    "A": {"S": ("ibmplexsanscondensed_IBMPlexSansCondensed-SemiBold.ttf", 17),
          "M": ("ibmplexsanscondensed_IBMPlexSansCondensed-SemiBold.ttf", 25),
          "L": ("ibmplexsanscondensed_IBMPlexSansCondensed-Bold.ttf", 58)},
    "B": {"S": ("atkinsonhyperlegible_AtkinsonHyperlegible-Bold.ttf", 18),
          "M": ("atkinsonhyperlegible_AtkinsonHyperlegible-Bold.ttf", 27),
          "L": ("atkinsonhyperlegible_AtkinsonHyperlegible-Bold.ttf", 92)},
}

pixui.TOK.update({"signal": 5,    # cyan #20BBD9, 9.2:1 on black (A only)
                  "index": 8,     # red #EA0001 (B only, graphics)
                  "plate": 1,     # white plate (B)
                  "onplate2": 47, # #404040 on #EBEBEB = 8.7:1 (B secondary text)
                  })

SHOT = dict(recipe="Leica M6 + Tri-X 400", mode="Av", tv="1/125", av="5.6",
            iso="400", ev=-1, live="av")

RECIPES = [
    dict(name="Stock Canon", kind="Canon's own settings", stock=True),
    dict(name="Leica M6 + Tri-X 400", kind="Black and white", loaded=True,
         desc=["Black and white,", "hard and gritty."],
         p=dict(Contrast=2, Saturation=None, Warmth=0, Grain=3, Glow=1)),
    dict(name="Canon AE-1 + Portra 400", kind="Color, warm",
         desc=["Warm, soft color,", "kind to skin."],
         p=dict(Contrast=-1, Saturation=1, Warmth=2, Grain=1, Glow=1)),
    dict(name="Fuji + Pro 400H", kind="Color, cool",
         desc=["Cool, airy color,", "gentle greens."],
         p=dict(Contrast=-1, Saturation=0, Warmth=-2, Grain=1, Glow=0)),
    dict(name="Canon F-1 + Ektar 100", kind="Can't load: contrast 9, allowed -4 to 4", bad=True),
]
SEL = 2


def use_fonts(d):
    pixui.FONTS.clear()
    pixui.FONTS.update(FONTSETS[d])
    pixui._fcache.clear()


def lv():
    return np.array(Image.open(os.path.join(LV_DIR, "lv_trix.png")).convert("RGB"))


def ev_text(ev):
    if ev == 0:
        return "0"
    sign = "+" if ev > 0 else MINUS
    whole, third = divmod(abs(ev), 3)
    if third == 0:
        return f"{sign}{whole}"
    return f"{sign}{whole} {third}/3" if whole else f"{sign}{third}/3"


def finish(c, bg, outdir, name):
    img = c.compose(bg)
    save(img, os.path.join(outdir, name + ".png"))
    return name, c.check()


# =============================================================== A: Datum
def a_scale(c, x, y, w, value, lo=-9, hi=9, major=3, pointer="signal", labels=True,
            tick="ink3", majortick="ink2", big=False):
    """Calibrated horizontal scale. value/lo/hi in steps (thirds for exposure)."""
    n = hi - lo
    for i in range(n + 1):
        s = lo + i
        tx = x + round(i * (w - 2) / n)
        k = 2 if big else 1
        if s == 0:
            c.rect(tx, y - 4, 3, 18 * k, "ink")
        elif s % major == 0:
            c.rect(tx, y, 3, 14 * k, majortick)
        else:
            c.rect(tx, y + 4, 2, 8 * k, tick)
        if labels and s % major == 0:
            t = "0" if s == 0 else (("+" if s > 0 else MINUS) + str(abs(s) // major))
            c.text(tx + 1, y + (50 if big else 32), t, "S", "ink2", align="center")
    if value is not None:
        px = x + round((value - lo) * (w - 2) / n)
        c.rect(px - 3, y - (20 if big else 16), 8 if not big else 10, 20 if big else 16, pointer)


def a_cell(c, x, val, label, base, lab_base, live=False, size="M"):
    w = c.text(x, base, val, size, "signal" if live else "ink")
    c.text(x, lab_base, label, "S", "ink2")
    if live:
        c.rect(x, base + 6, w, 4, "signal")
    return w


def a_shoot(outdir):
    use_fonts("A")
    c = Canvas("clear")
    r = SHOT
    nw = c.tw(r["recipe"], "M") + 44
    c.rect(0, 0, nw, 44, "black")
    c.text(22, 31, r["recipe"], "M", "ink")
    lab = "3 developing"
    bw = c.tw(lab, "S") + 44
    c.rect(W - bw, 0, bw, 44, "black")
    c.text(W - 22, 29, lab, "S", "ink", align="right")

    y0 = 400
    c.rect(0, y0, W, H - y0, "black")
    base, lab_base = 438, 466
    for rx in (80, 186, 276, 540, 618):
        c.rect(rx, y0 + 10, 2, 60, "rule")
    a_cell(c, 22, r["mode"], "mode", base, lab_base)
    a_cell(c, 96, r["tv"], "shutter", base, lab_base)  # white: still read every shot
    a_cell(c, 202, r["av"], "aperture", base, lab_base, live=True)
    # exposure scale, -3..+3 in thirds
    a_scale(c, 296, 426, 224, r["ev"], labels=False)
    c.text(296, lab_base, "exposure", "S", "ink2")
    c.text(520, lab_base, ev_text(r["ev"]), "S", "ink", align="right")
    a_cell(c, 556, r["iso"], "ISO", base, lab_base)
    c.battery(636, base - 16, 3)
    c.text(636, lab_base, "RAW+J", "S", "ink2")
    return finish(c, lv(), outdir, "A-shoot")


def a_viewfinder(outdir):
    use_fonts("A")
    c = Canvas("black")
    r = SHOT
    c.text(24, 42, r["recipe"], "M", "ink")
    c.battery(W - 24 - 28, 26, 3)
    c.text(W - 24 - 28 - 14, 42, "RAW+J", "S", "ink2", align="right")

    # three ruled cells of large values, unit beneath
    top, bot = 74, 214
    for rx in (260, 470):
        c.rect(rx, top, 2, bot - top, "rule")
    base, lab = 160, 196
    c.text(24, base, r["tv"], "L", "ink2"); c.text(24, lab, "shutter", "S", "ink2")
    w = c.text(282, base, r["av"], "L", "signal"); c.text(282, lab, "aperture", "S", "ink2")
    c.rect(282, base + 8, w, 5, "signal")
    c.text(282 + w + 10, lab, "on the dial", "S", "signal")
    c.text(492, base, r["iso"], "L", "ink2"); c.text(492, lab, "ISO", "S", "ink2")

    # exposure: the one graphic, value at the right, unit beneath like every cell
    a_scale(c, 24, 276, 672, r["ev"], big=True)
    px = 24 + round((r["ev"] + 9) * 670 / 18)
    c.text(px + 10, 250, ev_text(r["ev"]), "M", "ink")
    c.text(W - 24, 250, "exposure", "S", "ink2", align="right")

    top2, bot2 = 346, 420
    for rx in (260, 470):
        c.rect(rx, top2, 2, bot2 - top2, "rule")
    c.text(24, 384, "Av", "M", "ink"); c.text(24, 410, "aperture priority", "S", "ink2")
    c.text(282, 384, "3", "M", "ink"); c.text(282, 410, "developing", "S", "ink2")
    c.text(492, 384, "Single", "M", "ink"); c.text(492, 410, "drive", "S", "ink2")
    dx = W - 24 - c.tw("Recipes", "S")
    c.text(dx, 456, "Recipes", "S", "ink2")
    for i in range(8):
        c.rect(dx - 24 + i, 445 + i, 15 - 2 * i, 1, "ink2")
    return finish(c, None, outdir, "A-viewfinder")


def a_picker(outdir):
    use_fonts("A")
    c = Canvas("black")
    c.text(24, 44, "Recipes", "M", "ink")
    c.text(24 + c.tw("Recipes", "M") + 12, 44, "5 on the card", "S", "ink2")
    top, rh = 70, 64
    for i, rc in enumerate(RECIPES):
        y = top + i * rh
        on = i == SEL
        if on:
            c.rect(16, y, 400, rh - 8, "ink")
            c.rect(16, y, 8, rh - 8, "signal")
        fg = "black" if on else ("ink3" if rc.get("bad") else "ink")
        fg2 = "black" if on else "ink2"
        x = 36
        if rc.get("bad"):
            c.rect(36, y + 8, 18, 22, "ink")
            c.rect(43, y + 11, 4, 10, "black"); c.rect(43, y + 24, 4, 3, "black")
            x = 64
        c.text(x, y + 27, rc["name"], "M", fg)
        c.text(x, y + 49, rc["kind"], "S", fg2)
        if rc.get("loaded"):
            c.rect(330, y + 14, 10, 10, "ink" if not on else "black")
            c.text(404, y + 27, "in use", "S", "ink" if not on else "black", align="right")

    # right: what the highlighted recipe sets, as calibrated scales
    R = RECIPES[SEL]
    rx = 448
    c.text(rx, 92, "What it sets", "S", "ink")
    y = 140
    rng = dict(Contrast=(-4, 4), Saturation=(-4, 4), Warmth=(-4, 4), Grain=(0, 4), Glow=(0, 4))
    for k in ("Contrast", "Warmth", "Grain", "Glow"):
        v = R["p"][k]
        lo, hi = rng[k]
        c.text(rx, y, k, "S", "ink")
        a_scale(c, rx + 96, y - 12, 118, v, lo=lo, hi=hi, major=hi, pointer="ink", labels=False,
                tick="rule", majortick="ink3")
        c.text(704, y, "-" if v is None else (f"+{v}" if v > 0 and lo < 0 else str(v)), "S", "ink2",
               align="right")
        y += 52
    x = 24
    for k, v in [("SET", "Load"), ("INFO", "Details"), ("MENU", "Back")]:
        x += c.text(x, 462, k, "S", "ink") + 8
        x += c.text(x, 462, v, "S", "ink2") + 28
    return finish(c, None, outdir, "A-picker")


# =============================================================== B: Field
def b_plate(c, x, y, w, h):
    """White plate with a 2px black keyline so it holds its edge on a bright sky."""
    c.rect(x - 2, y - 2, w + 4, h + 4, "black")
    c.rect(x, y, w, h, "plate")


def b_meter(c, x, y, ev, cell, step, on="black", off="onplate2"):
    """Seven blocks, -3..+3 stops; the block nearest the reading is solid,
    the centre block is taller so zero is findable."""
    k = round(ev / 3)
    for i in range(7):
        s = i - 3
        hh = cell + (6 if s == 0 else 0)
        yy = y - (6 if s == 0 else 0)
        if s == k or (s == 0 and k == 0):
            c.rect(x + i * step, yy, cell, hh, on)
        else:
            c.frame(x + i * step, yy, cell, hh, 2, off)


def b_shoot(outdir):
    use_fonts("B")
    c = Canvas("clear")
    r = SHOT
    nw = c.tw(r["recipe"], "M") + 28
    b_plate(c, 18, 18, nw, 44)
    c.text(32, 18 + 32, r["recipe"], "M", "black")
    lab = "3 developing"
    bw = c.tw(lab, "S") + 24
    b_plate(c, W - 18 - bw, 18, bw, 32)
    c.text(W - 18 - bw + 12, 18 + 23, lab, "S", "black")

    # one plate along the bottom; values only, the live one carries the index mark
    y0, h = 416, 64
    c.rect(0, y0 - 2, W, 2, "black")
    c.rect(0, y0, W, h, "plate")
    base = y0 + 42
    x = 24
    x += c.text(x, base, r["mode"], "M", "onplate2") + 30
    x += c.text(x, base, r["tv"], "M", "black") + 30
    w = c.text(x, base, "f" + r["av"], "M", "black")
    c.rect(x, base + 7, w, 6, "index")
    x += w + 30
    x += c.text(x, base, ev_text(r["ev"]), "M", "black") + 6
    x += c.text(x, base, "EV", "S", "onplate2") + 30
    x += c.text(x, base, r["iso"], "M", "black") + 6
    c.text(x, base, "ISO", "S", "onplate2")
    c.battery(W - 36 - 28, base - 15, 3, "black")
    c.text(W - 36 - 40, base, "RAW+J", "S", "onplate2", align="right")
    return finish(c, lv(), outdir, "B-shoot")


def b_viewfinder(outdir):
    use_fonts("B")
    c = Canvas("black")
    r = SHOT
    c.text(24, 44, r["recipe"], "M", "ink")
    c.battery(W - 24 - 28, 28, 3)
    c.text(W - 24 - 40, 44, "RAW+J", "S", "ink2", align="right")

    # the value under the dial, huge, on the one white plate
    px, py, pw, ph = 24, 74, 392, 236
    c.rect(px, py, pw, ph, "plate")
    c.text(px + 20, py + 46, "Aperture", "S", "onplate2")
    fw = c.text(px + 22, py + 168, "f", "M", "black") + 2
    c.text(px + 20 + fw + 6, py + 168, r["av"], "L", "black")
    c.rect(px, py + ph - 10, pw, 10, "index")
    c.text(px + 20, py + ph - 22, "Main dial", "S", "onplate2")

    # the rest, stacked, smaller
    x = 448
    for val, lab, y in (("Av", "Aperture priority", 104), (r["tv"], "Shutter", 172),
                        (ev_text(r["ev"]) + " EV", "Exposure", 240), (r["iso"], "ISO", 308)):
        c.text(x, y, val, "M", "ink")
        c.text(x, y + 24, lab, "S", "ink2")
    b_meter(c, 24, 336, r["ev"], 40, 52, on="ink", off="ink3")
    for i, t in enumerate(["-3", "", "", "0", "", "", "+3"]):
        if t:
            c.text(24 + i * 52 + 20, 404, t, "S", "ink2", align="center")
    c.text(24 + 6 * 52 + 56, 366, "Exposure", "S", "ink2")


    c.text(24, 456, "3 developing", "S", "ink")
    dx = W - 24 - c.tw("Recipes", "S")
    c.text(dx, 456, "Recipes", "S", "ink2")
    for i in range(8):
        c.rect(dx - 24 + i, 444 + i, 15 - 2 * i, 1, "ink2")
    return finish(c, None, outdir, "B-viewfinder")


def b_picker(outdir):
    use_fonts("B")
    c = Canvas("black")
    c.text(24, 46, "Recipes", "M", "ink")
    top, rh = 74, 56
    for i, rc in enumerate(RECIPES):
        y = top + i * rh
        on = i == SEL
        if on:
            c.rect(16, y, 420, rh - 6, "plate")
            c.rect(16, y, 8, rh - 6, "index")
        bad = rc.get("bad")
        fg = "black" if on else ("ink3" if bad else "ink")
        c.text(40, y + 34, rc["name"], "M", fg)
        if rc.get("loaded"):
            c.text(424, y + 34, "In use", "S", "ink2" if not on else "onplate2", align="right")
        if bad and not on:
            bx = 40 + c.tw(rc["name"], "M") + 14
            c.rect(bx, y + 10, 24, 26, "ink")
            c.rect(bx + 10, y + 14, 4, 12, "black"); c.rect(bx + 10, y + 29, 4, 3, "black")

    c.text(40, top + 5 * rh + 4, "Can't load: contrast 9 is outside -4 to 4.", "S", "ink")
    R = RECIPES[SEL]
    rx = 464
    y = 108
    for line in R["desc"]:
        c.text(rx, y, line, "S", "ink")
        y += 27
    y += 20
    for k in ("Contrast", "Grain", "Glow"):
        v = R["p"][k]
        word = {"Contrast": {-1: "soft", 0: "normal", 2: "hard"},
                "Grain": {0: "none", 1: "fine", 3: "coarse"},
                "Glow": {0: "none", 1: "light"}}[k].get(v, str(v))
        c.text(rx, y, k, "S", "ink2")
        steps = {"Contrast": {-1: 0, 0: 1, 2: 2}, "Grain": {0: 0, 1: 1, 3: 2}, "Glow": {0: 0, 1: 1}}[k].get(v, 1)
        for i in range(3):
            if i <= steps and not (k != "Contrast" and v == 0):
                c.rect(rx + 96 + i * 22, y - 14, 18, 14, "ink")
            else:
                c.frame(rx + 96 + i * 22, y - 14, 18, 14, 2, "ink3")
        c.text(rx + 170, y, word, "S", "ink")
        y += 32
    x = 24
    for k, v in [("SET", "Load"), ("INFO", "Details"), ("MENU", "Back")]:
        x += c.text(x, 462, k, "S", "ink") + 8
        x += c.text(x, 462, v, "S", "ink2") + 28
    return finish(c, None, outdir, "B-picker")


if __name__ == "__main__":
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    rep = {}
    for fn in (a_shoot, a_viewfinder, a_picker, b_shoot, b_viewfinder, b_picker):
        n, chk = fn(out)
        rep[n] = {k: chk[k] for k in ("banned", "outside_guaranteed")}
    print(json.dumps(rep))
