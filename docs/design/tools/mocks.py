"""Render the t3i-film direction mocks ("Loaded").

usage: python mocks.py OUTDIR [--custom]
Needs Pillow + numpy, the fonts in $T3I_FONT_DIR, and the live-view stand-ins
in $T3I_LV_DIR (lv_trix.png, lv_portra.png, lv_fuji.png, all 720x480).
"""
import json
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(__file__))
from pixui import Canvas, save, W, H  # noqa: E402

LV_DIR = os.environ.get("T3I_LV_DIR", os.path.expanduser("~/ryan-work/t3i-film/lv"))
MINUS = "-"  # the shipped bitmap font draws a true minus at this code point

# box: the film's box-end lockup. num = box speed, word = the film's own name.
RECIPES = {
    "leica": dict(camera="LEICA M6", track=5, dot=True, num="400", word="Tri-X", chipword="Tri-X", flag="trix",
                  maker="Kodak", kind="black & white", lv="lv_trix.png",
                  mode="Av", tv="1/125", av="f5.6", iso="400", ev=-1),
    "ae1": dict(camera="CANON AE-1", track=3, num="400", word="Portra", chipword="Portra", flag="portra",
                maker="Kodak", kind="color", lv="lv_portra.png",
                mode="Tv", tv="1/250", av="f8", iso="400", ev=0),
    "fuji": dict(camera="FUJICA ST801", track=3, num="400H", word="Pro", word_first=True, chipword="400H", flag="fuji",
                 maker="Fujicolor", kind="color", lv="lv_fuji.png",
                 mode="Av", tv="1/500", av="f4", iso="400", ev=2),
}


def lv(name):
    return np.array(Image.open(os.path.join(LV_DIR, name)).convert("RGB"))


def ev_text(ev):  # ev in thirds of a stop
    if ev == 0:
        return "±0"
    sign = "+" if ev > 0 else MINUS
    whole, third = divmod(abs(ev), 3)
    if third == 0:
        return f"{sign}{whole}"
    return f"{sign}{whole} {third}/3" if whole else f"{sign}{third}/3"


def keyline(c, y, pairs):
    """Button legend: the key's name as on the body (inverse), then the action."""
    x = 24
    for k, v in pairs:
        kw = c.tw(k, "S") + 12
        c.rect(x, y - 17, kw, 23, "ink")
        c.text(x + 6, y, k, "S", "black")
        x += kw + 8
        x += c.text(x, y, v, "S", "ink2") + 26


def down_key(c, x, y, tok):
    """Down-arrow key glyph, 15x8, stepped."""
    for i in range(8):
        c.rect(x + i, y + i, 15 - 2 * i, 1, tok)


# ---------------------------------------------------------------- the box-end lockup
def box_end(c, x, y, r, big=True):
    """Film as its box end: speed numerals first, then the film's name,
    camera name engraved underneath. Flat colour, black type. Returns (w, h)."""
    nsz = "L" if big else "M"
    nw = c.tw(r["num"], nsz)
    ww = c.tw(r["word"], "M")
    dot = 14 if r.get("dot") else 0
    cw = c.tw(r["camera"], "S", track=r["track"]) + dot
    w = max(nw + 8 + ww, cw) + 28
    fh = 62 if big else 40           # colour field
    bh = 28                          # the band
    c.rect(x, y, w, fh, r["flag"])
    c.rect(x, y + fh, w, bh, "black")
    c.rect(x, y + fh, w, 2, r["flag"])   # band sits inside the box's edge
    c.rect(x, y + fh, 2, bh, r["flag"]); c.rect(x + w - 2, y + fh, 2, bh, r["flag"])
    c.rect(x, y + fh + bh - 2, w, 2, r["flag"])
    base = y + (50 if big else 30)
    if r.get("word_first"):
        c.text(x + 14, base, r["word"], "M", "black")
        c.text(x + 14 + ww + 8, base, r["num"], nsz, "black")
    else:
        c.text(x + 14, base, r["num"], nsz, "black")
        c.text(x + 14 + nw + 8, base, r["word"], "M", "black")
    if dot:
        c.disc(x + 18, y + fh + 13, 4, "led")
    c.text(x + 14 + dot, y + fh + 20, r["camera"], "S", "ink", track=r["track"])
    return w, fh + bh


# ---------------------------------------------------------------- meter nods
def meter_leica(c, cx, cy, ev, h=17):
    """M6: two triangles and a dot, red LEDs. Dot lit within +-1/3 stop."""
    gap = h + 8

    def t(x, d, on):
        c.tri(x, cy - h // 2, h, d, "led" if on else "unlit")
    t(cx - gap - h // 2, "right", ev < 0)
    rr = h // 4 + 1
    c.disc(cx, cy, rr, "led" if abs(ev) <= 1 else "unlit")
    t(cx + gap - h // 2 + 1, "left", ev > 0)


def meter_fujica(c, cx, cy, ev, cell=12, step=19):
    """ST801: seven red LEDs, -3..+3 stops; a third-stop lights two neighbours."""
    x0 = cx - (6 * step + cell) // 2
    for i in range(7):
        on = abs((i - 3) - ev / 3.0) < 0.67
        c.rect(x0 + i * step, cy - cell // 2, cell, cell, "led" if on else "unlit")
    c.rect(x0 + 3 * step + cell // 2 - 1, cy + cell // 2 + 3, 2, 4, "ink2")  # centre mark


def meter_ae1(c, x, y, av, h=300):
    """AE-1: vertical aperture scale at the right edge of the frame, as in its
    finder, with a needle on the aperture in use and a red zone at the top."""
    stops = ["16", "11", "8", "5.6", "4", "2.8"]
    c.rect(x, y, 52, h, "black")
    step = (h - 24) // len(stops)
    cur = av.replace("f", "")
    for i, s in enumerate(stops):
        by = y + 30 + i * step
        on = s == cur
        if on:  # needle: a solid bar across the scale, value inverted on it
            c.rect(x - 14, by - 19, 66, 24, "ink")
            c.text(x + 46, by, s, "M" if len(s) < 3 else "S", "black", align="right")
        else:
            c.text(x + 46, by, s, "S", "ink2", align="right")


# ---------------------------------------------------------------- S01 live-view overlay
def shooting(key, custom=False, outdir="."):
    r = RECIPES[key]
    c = Canvas("clear")
    c.custom = custom

    box_end(c, 16, 16, r, big=True)

    # darkroom count, top right, neutral
    lab = "3 developing"
    bw = c.tw(lab, "S") + 20
    c.rect(W - 16 - bw, 16, bw, 30, "black")
    c.text(W - 16 - bw + 10, 16 + 21, lab, "S", "ink")

    if key == "ae1":
        meter_ae1(c, W - 16 - 52, 150, r["av"], h=230)

    # exposure strip (Canon's LV bar hidden, S2-05): fixed columns
    y = 420
    c.rect(0, y, W, H - y, "black")
    base = 462
    c.text(24, base, r["mode"], "S", "ink2")
    c.text(74, base, r["tv"], "M", "ink")
    c.text(166, base, r["av"], "M", "ink")
    mid = 316
    if key == "leica":
        meter_leica(c, mid, base - 9, r["ev"])
        c.text(mid + 46, base, ev_text(r["ev"]), "M", "ink")
    elif key == "fuji":
        meter_fujica(c, mid - 6, base - 11, r["ev"], cell=14, step=19)
        c.text(mid + 70, base, ev_text(r["ev"]), "M", "ink")
    else:
        c.text(mid - 14, base, ev_text(r["ev"]), "M", "ink")
    c.text(452, base, "ISO", "S", "ink2")
    c.text(484, base, r["iso"], "M", "ink")
    c.battery(W - 24 - 28, base - 14, 3)
    c.text(W - 24 - 28 - 14, base, "RAW+J", "S", "ink", align="right")

    img = c.compose(lv(r["lv"]))
    name = f"shoot-{key}" + ("-custom" if custom else "")
    save(img, os.path.join(outdir, name + ".png"))
    return name, c.check()


# ---------------------------------------------------------------- SF1 viewfinder info screen
def viewfinder(key, custom=False, outdir="."):
    """The opaque 'film camera' screen shown while shooting through the finder."""
    r = RECIPES[key]
    c = Canvas("black")
    c.custom = custom
    c.text(24, 40, r["mode"], "M", "ink2")
    c.battery(W - 24 - 28, 26, 3)
    c.text(W - 24 - 28 - 14, 40, "RAW+J", "S", "ink2", align="right")

    base = 150
    x = 24
    x += c.text(x, base - 28, "1/", "M", "ink2") + 4
    x += c.text(x, base, r["tv"].replace("1/", ""), "L", "ink") + 44
    x += c.text(x, base - 28, "f", "M", "ink2") + 4
    x += c.text(x, base, r["av"].replace("f", ""), "L", "ink") + 44
    x += c.text(x, base - 28, "ISO", "S", "ink2") + 6
    c.text(x, base, r["iso"], "L", "ink")

    my = 214
    if key == "leica":
        meter_leica(c, 24 + 40, my, r["ev"], h=27)
        c.text(24 + 100, my + 9, ev_text(r["ev"]), "M", "ink")
    elif key == "fuji":
        meter_fujica(c, 24 + 70, my, r["ev"], cell=16, step=24)
        c.text(24 + 180, my + 9, ev_text(r["ev"]), "M", "ink")

    bw, bh = box_end(c, 24, 290, r, big=True)
    c.text(24 + bw + 16, 290 + 26, f'{r["maker"]}, {r["kind"]}', "S", "ink2")

    c.text(24, 456, "3 developing", "M", "ink")
    dx = W - 24 - c.tw("Recipes", "S")
    c.text(dx, 456, "Recipes", "S", "ink2")
    down_key(c, dx - 24, 445, "ink2")
    img = c.compose(None)
    name = f"viewfinder-{key}" + ("-custom" if custom else "")
    save(img, os.path.join(outdir, name + ".png"))
    return name, c.check()


# ---------------------------------------------------------------- S02 picker
PICKER_ROWS = [
    dict(cam="Stock Canon", film="No recipe: Canon's own settings", flag=None),
    dict(r="leica", cam="Leica M6", film="Kodak Tri-X 400, black & white", loaded=True),
    dict(r="ae1", cam="Canon AE-1", film="Kodak Portra 400, color"),
    dict(r="fuji", cam="Fujica ST801", film="Fujicolor Pro 400H, color"),
    dict(cam="Canon F-1", film="Can't load: contrast 9, allowed -4 to 4", bad=True),
]


def chip(c, x, y, row, on):
    """Row chip: the film name on its box colour over the band. 60x40."""
    if row.get("r"):
        rr = RECIPES[row["r"]]
        c.rect(x, y, 60, 28, rr["flag"])
        c.rect(x, y + 28, 60, 12, "black")
        c.frame(x, y + 28, 60, 12, 2, rr["flag"])
        c.text(x + 30, y + 22, rr["chipword"], "S", "black", align="center")
    elif row.get("bad"):
        c.rect(x, y, 60, 40, "warn" if not on else "black")
        col = "black" if not on else "warn"
        c.rect(x + 28, y + 8, 4, 16, col)
        c.rect(x + 28, y + 28, 4, 4, col)
    else:
        c.frame(x, y, 60, 40, 2, "ink2" if not on else "black")
        c.text(x + 30, y + 27, "C", "S", "ink2" if not on else "black", align="center")


def picker(custom=False, outdir=".", sel=2):
    c = Canvas("black")
    c.custom = custom
    c.text(24, 44, "Recipes", "M", "ink")
    c.text(24 + c.tw("Recipes", "M") + 12, 44, "5 on the card", "S", "ink2")

    top, rh = 66, 68
    for i, row in enumerate(PICKER_ROWS):
        y = top + i * rh
        on = i == sel
        bad = row.get("bad")
        if on:
            c.rect(16, y, 424, rh - 6, "ink")
            c.tri(22, y + 23, 15, "right", "black")
        fg = "black" if on else ("ink2" if bad else "ink")
        fg2 = "black" if on else "ink2"
        chip(c, 40, y + 11, row, on)
        tx = 116
        w = c.text(tx, y + 30, row["cam"], "M", fg)
        c.text(tx, y + 52, row["film"], "S", fg2)
        if row.get("loaded"):
            lx = tx + w + 12
            lw = c.tw("Loaded", "S") + 12
            c.rect(lx, y + 12, lw, 22, "ink" if not on else "black")
            c.text(lx + 6, y + 29, "Loaded", "S", "black" if not on else "ink")

    # right column: the highlighted recipe's box end, then what it sets
    R = RECIPES[PICKER_ROWS[sel]["r"]]
    rx = 464
    bw, bh = box_end(c, rx, 66, R, big=True)
    specs = [("Tone", "Soft, contrast -1"), ("Color", "Warm, saturation +1"),
             ("Grain", "Fine"), ("Glow", "Light halation")]
    yy = 66 + bh + 36
    for k, v in specs:
        c.text(rx, yy, k, "S", "ink2")
        c.text(rx + 60, yy, v, "S", "ink")
        yy += 30

    keyline(c, 462, [("SET", "Load"), ("INFO", "All settings"), ("MENU", "Back")])
    img = c.compose(None)
    name = "picker" + ("-custom" if custom else "")
    save(img, os.path.join(outdir, name + ".png"))
    return name, c.check()


# ---------------------------------------------------------------- S03 darkroom
def darkroom(custom=False, outdir="."):
    c = Canvas("black")
    c.custom = custom
    c.text(24, 44, "Darkroom", "M", "ink")

    # the queue count is the hero: photos waiting, never frames left
    r = RECIPES["leica"]
    x = 24
    x += c.text(x, 140, "16", "L", "ink") + 16
    c.text(x, 108, "waiting to develop", "M", "ink")
    c.rect(x, 118, 12, 22, r["flag"])
    c.text(x + 20, 138, "Now: IMG_4821, Leica M6 + Tri-X", "S", "ink2")

    # the session's photos under the safelight: developed = filled white,
    # in the developer = safelight red, waiting = outline in its film's colour.
    # No numbering of any kind.
    order = ["leica"] * 6 + ["leica"] + ["leica"] * 9 + ["ae1"] * 7
    done = 6
    fx, fy, fw, fh, step = 24, 168, 25, 46, 29
    for i, rk in enumerate(order):
        x = fx + i * step
        if i < done:
            c.rect(x, fy, fw, fh, "ink")
        elif i == done:
            c.rect(x, fy, fw, fh, "safe")
        else:
            c.frame(x, fy, fw, fh, 3, RECIPES[rk]["flag"])

    y = 248
    x = 24
    for rk, left in (("leica", "9"), ("ae1", "7")):
        rr = RECIPES[rk]
        c.frame(x, y - 15, 12, 16, 3, rr["flag"])
        x += 20
        x += c.text(x, y, f'{left} {rr["word"]}', "S", "ink") + 24
    x += c.text(x, y, "6 developed", "S", "ink2")

    c.text(24, 330, "Pauses when you shoot.", "M", "ink2")

    # failure, only when there is one: compact, white, its own glyph
    c.rect(24, 386, 22, 24, "ink")
    c.rect(33, 390, 4, 10, "black"); c.rect(33, 403, 4, 3, "black")
    c.text(58, 405, "1 photo couldn't be developed", "S", "ink")

    keyline(c, 462, [("SET", "Stop"), ("INFO", "Failed list"), ("MENU", "Back")])
    img = c.compose(None)
    name = "darkroom" + ("-custom" if custom else "")
    save(img, os.path.join(outdir, name + ".png"))
    return name, c.check()


if __name__ == "__main__":
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    custom = "--custom" in sys.argv
    report = {}
    for k in RECIPES:
        n_, chk = shooting(k, custom, out); report[n_] = chk
    n_, chk = picker(custom, out); report[n_] = chk
    n_, chk = darkroom(custom, out); report[n_] = chk
    for k in RECIPES:
        n_, chk = viewfinder(k, custom, out); report[n_] = chk
    print(json.dumps({k: {kk: v[kk] for kk in ("banned", "outside_guaranteed", "n_custom")}
                      for k, v in report.items()}))
