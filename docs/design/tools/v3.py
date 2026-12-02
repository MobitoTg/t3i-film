"""v3: the unified system (mbito 2026-12-02 06:26: MIX = A "Datum" shoot overlay +
B "Field" viewfinder screen, one system). Spec: docs/design-system.md.

One idea runs through every screen: the light plate with a red index bar under it
marks the one thing the dial is moving right now (the live exposure value, the
selected recipe, the selected darkroom action). Everything else is white or grey
type on black. One family: IBM Plex Sans Condensed Bold, three sizes.

usage: python v3.py OUTDIR
"""
import json
import os
import sys

import numpy as np
from PIL import Image, ImageDraw

sys.path.insert(0, os.path.dirname(__file__))
import pixui  # noqa: E402
from pixui import Canvas, save, W, H  # noqa: E402

LV_DIR = os.environ.get("T3I_LV_DIR", os.path.expanduser("~/ryan-work/t3i-film/lv"))

BOLD = "ibmplexsanscondensed_IBMPlexSansCondensed-Bold.ttf"
SIZES = {"S": 19, "M": 28, "L": 116}
pixui.FONTS.clear()
pixui.FONTS.update({k: (BOLD, v) for k, v in SIZES.items()})
pixui._fcache.clear()

# roles -> fixed palette indices (see design-system.md, "Palette")
pixui.TOK.update({
    "ground": 2,     # black
    "ink": 1,        # white #EBEBEB: values, names
    "ink2": 66,      # grey #AAAAAA: units, secondary text (9.0:1 on black)
    "ink3": 56,      # grey #7C7C7C: disabled, minor ticks (5.0:1 on black)
    "rule": 45,      # grey #373737: tracks (non-text only)
    "plate": 1,      # light plate = live
    "onplate": 2,    # text on plate
    "onplate2": 47,  # grey #404040 on plate (8.7:1)
    "index": 8,      # red #EA0001: index bar under the plate, nothing else
})


TRACK = {"S": 0, "M": 0, "L": -2}
SPACE_EXTRA = {"S": 1, "M": 1, "L": 0}


def _text_mask(self, s, size, track=0):
    """Per-glyph 1-bit placement at rounded cumulative advances (with the font's
    kerning), the way the on-camera bitmap font will place glyphs. Fixes the
    whole-string hinting gaps ("whe never", "Con trast")."""
    f = pixui.font(size)
    asc, desc = f.getmetrics()
    # integer advance per glyph (advance + pair kerning, rounded), like a bitmap
    # font atlas; S gets 1 px tracking and a wider word space for 1-bit legibility
    tr = track + TRACK.get(size, 0)
    xs, x = [0], 0
    for i, ch in enumerate(s):
        adv = f.getlength(ch)
        if i + 1 < len(s):
            adv += f.getlength(s[i:i + 2]) - f.getlength(ch) - f.getlength(s[i + 1])
        x += int(round(adv)) + tr + (SPACE_EXTRA.get(size, 0) if ch == " " else 0)
        xs.append(x)
    img = Image.new("L", (xs[-1] + 8, asc + desc + 2), 0)
    d = ImageDraw.Draw(img)
    d.fontmode = "1"
    for ch, x in zip(s, xs):
        if ch != " ":
            d.text((x, 0), ch, font=f, fill=255)
    m = np.array(img) > 127
    cols = np.where(m.any(axis=0))[0]
    if len(cols) == 0:
        return m[:, :1], asc
    return m[:, : cols[-1] + 1], asc


Canvas.text_mask = _text_mask

G = 8          # grid unit
M = 24         # outer margin
INDEX_H = 6    # red index bar height, everywhere

SHOT = dict(recipe="Leica M6 + Tri-X 400", mode="Av", mode_long="Aperture priority",
            tv="1/125", av="5.6", iso="400", ev=-1, developing=3)

RECIPES = [
    dict(name="Stock Canon", look="Canon's own settings, nothing changed."),
    dict(name="Leica M6 + Tri-X 400", look="Black and white, hard and gritty.", loaded=True,
         p=[("Contrast", "hard"), ("Grain", "coarse"), ("Glow", "light")]),
    dict(name="Canon AE-1 + Portra 400", look="Warm, soft color, kind to skin.",
         p=[("Contrast", "soft"), ("Grain", "fine"), ("Glow", "light")]),
    dict(name="Fuji + Pro 400H", look="Cool, airy color, gentle greens.",
         p=[("Contrast", "soft"), ("Grain", "fine"), ("Glow", "none")]),
    dict(name="Canon F-1 + Ektar 100", bad="Can't load: contrast is 9, allowed -4 to 4."),
]


def lv(name="lv_trix.png"):
    return np.array(Image.open(os.path.join(LV_DIR, name)).convert("RGB"))


def ev_text(ev):
    if ev == 0:
        return "0"
    sign = "+" if ev > 0 else "-"
    whole, third = divmod(abs(ev), 3)
    if third == 0:
        return f"{sign}{whole}"
    return f"{sign}{whole} {third}/3" if whole else f"{sign}{third}/3"


def finish(c, bg, outdir, name):
    img = c.compose(bg)
    save(img, os.path.join(outdir, name + ".png"))
    return name, c.check()


# ------------------------------------------------------------------ components
def live_plate(c, x, y, w, h):
    """The live signal: light plate, red index bar along its bottom edge."""
    c.rect(x, y, w, h, "plate")
    c.rect(x, y + h - INDEX_H, w, INDEX_H, "index")


def unit_value(c, x, base, unit, val, size="M", ufg="ink2", vfg="ink", gap=None, after=False):
    """Grammar, everywhere: units, not names. The unit is grey, the value white,
    SAME size, one line, where photographers write it: f5.6, ISO 400, -1/3 EV.
    Returns width."""
    if after:
        w = c.text(x, base, val, size, vfg) + 6
        return w + c.text(x + w, base, unit, size, ufg)
    w = 0
    if unit:
        g = gap if gap is not None else (3 if len(unit) == 1 else 8)
        w = c.text(x, base, unit, size, ufg) + g
    return w + c.text(x + w, base, val, size, vfg)


def uv_width(c, unit, val, size="M", gap=None):
    if not unit:
        return c.tw(val, size)
    g = gap if gap is not None else (3 if len(unit) == 1 else 8)
    return c.tw(unit, size) + g + c.tw(val, size)


def needle(c, cx, y, w, tok="ink"):
    """Meter needle: a solid wedge pointing down onto the baseline at y."""
    half = w // 2
    for r in range(half + 1):
        c.rect(cx - half + r, y - half - 1 + r, w - 2 * r, 1, tok)


def scale(c, x, y, w, value, big=False, labels=True, lo=-9, hi=9):
    """Exposure scale, -3..+3 in thirds, agreeing with the printed value.
    A 2 px grey baseline at y; ticks hang below it (thirds short, stops taller,
    zero tallest and white); a solid wedge needle points down at the reading.
    A needle on a ruler, never filled cells, so it can't read as a count (R1)."""
    n = hi - lo
    k = 2 if big else 1
    c.rect(x, y, w, 2, "ink3")
    for i in range(n + 1):
        s = lo + i
        tx = x + round(i * (w - 3) / n)
        if s == 0:
            c.rect(tx, y, 3, 14 * k, "ink")
        elif s % 3 == 0:
            c.rect(tx, y, 3, 10 * k, "ink2")
        else:
            c.rect(tx, y, 3, 5 * k, "ink3")
        if labels and s % 3 == 0:
            t = "0" if s == 0 else (("+" if s > 0 else "-") + str(abs(s) // 3))
            c.text(tx + 1, y + 14 * k + 24, t, "S", "ink2" if s else "ink", align="center")
    if value is not None:
        px = x + round((value - lo) * (w - 3) / n) + 1
        needle(c, px, y - 3, 23 if big else 17)


def bang(c, x, y, s=24, on_plate=False):
    """Error sign: a solid square with a cut-out '!'. On black it is white with a
    black mark (the only bright part of an error); on the plate it inverts."""
    fg, cut = ("onplate", "plate") if on_plate else ("ink", "onplate")
    c.rect(x, y, s, s, fg)
    bw = max(4, s // 6)
    c.rect(x + (s - bw) // 2, y + 4, bw, s - 13, cut)
    c.rect(x + (s - bw) // 2, y + s - 7, bw, 4, cut)


def keys(c, items, base=464):
    x = M
    for k, v in items:
        x += c.text(x, base, k, "S", "ink") + 8
        x += c.text(x, base, v, "S", "ink2") + 32


def battery(c, x, y, level, tok="ink"):
    c.battery(x, y, level, tok)


def recipes_hint(c, base=464):
    """OUR-KEY hint in the footer key grammar: key name white, action grey."""
    w = c.tw("Down", "S") + 8 + c.tw("Recipes", "S")
    x = W - M - w
    x += c.text(x, base, "Down", "S", "ink") + 8
    c.text(x, base, "Recipes", "S", "ink2")


# ------------------------------------------------------------------ screens
# Layout rule: plates never float. Every plate (black over live view, or the light
# live plate) runs flush to at least one screen edge, so it reads as part of the
# frame, not as a card or chip.

def shoot(outdir, name="shoot", bgname="lv_trix.png"):
    """S2-01 / S2-05: live view, Canon's bar hidden, ours along the bottom."""
    c = Canvas("clear")
    r = SHOT
    # one top plate, flush top-left: the look, and what is still developing
    ph, tb = 40, 28
    dev = f"{r['developing']} photos developing"
    nw = M + c.tw(r["recipe"], "S") + 32 + c.tw(dev, "S") + M
    c.rect(0, 0, nw, ph, "ground")
    x = M + c.text(M, tb, r["recipe"], "S", "ink") + 32
    c.text(x, tb, dev, "S", "ink2")

    # bottom bar: flush, opaque, 72 px (9 grid units)
    bh = 72
    y0 = H - bh
    c.rect(0, y0, W, bh, "ground")
    base = y0 + 46
    x = M
    x += c.text(x, base, r["mode"], "M", "ink") + 24
    x += c.text(x, base, r["tv"], "M", "ink") + 24
    # live value: the plate fills the bar's height; red index on the frame edge
    pw = uv_width(c, "f", r["av"]) + 40
    live_plate(c, x, y0, pw, bh)
    unit_value(c, x + 20, base, "f", r["av"], ufg="onplate2", vfg="onplate")
    x += pw + 24
    evw = c.tw(ev_text(r["ev"]), "M") + 6 + c.tw("EV", "M")
    right = W - M - 28 - 24 - uv_width(c, "ISO", r["iso"]) - 24 - evw - 16
    scale(c, x, y0 + 38, right - x, r["ev"], labels=False)
    unit_value(c, right + 16, base, "EV", ev_text(r["ev"]), after=True)
    xi = W - M - 28 - 24 - uv_width(c, "ISO", r["iso"])
    unit_value(c, xi, base, "ISO", r["iso"])
    battery(c, W - M - 28, base - 16, 3)
    return finish(c, lv(bgname), outdir, name)


def viewfinder(outdir, live="av", name="viewfinder"):
    """SF1 / S1-01: the info screen we fully cover while shooting through the finder."""
    c = Canvas("ground")
    r = dict(SHOT)
    if live == "tv":
        r.update(mode="Tv")
    c.text(M, 44, r["recipe"], "M", "ink")
    c.text(M + c.tw(r["recipe"], "M") + 24, 43, f"{r['developing']} photos developing", "S", "ink")
    battery(c, W - M - 28, 28, 3)

    # hero: the value the main dial moves, huge, on the light plate, flush left
    py, pw, ph = 64, 456, 232
    live_plate(c, 0, py, pw, ph)
    if live == "av":
        c.text(M, py + 40, "Aperture", "S", "onplate2")
        unit_value(c, M - 4, py + 180, "f", r["av"], size="L", ufg="onplate2", vfg="onplate", gap=2)
    else:
        c.text(M, py + 40, "Shutter", "S", "onplate2")
        c.text(M - 4, py + 180, r["tv"], "L", "onplate")

    # everything else, stepped back: grey label + white value, one size, one line
    x = pw + 32
    rows = [("", r["mode"])]
    rows.append(("", r["tv"]) if live == "av" else ("f", r["av"]))
    rows += [("ISO", r["iso"]), ("", "Single shot")]
    for i, (k, v) in enumerate(rows):
        unit_value(c, x, 112 + 56 * i, k, v)

    # exposure: one label, one value, one scale (third stops, agrees with value)
    unit_value(c, M, 344, "EV", ev_text(r["ev"]), after=True)
    scale(c, M + 8, 384, W - 2 * M - 16, r["ev"], big=True)
    recipes_hint(c)
    return finish(c, None, outdir, name)


def picker(outdir, sel=2, name="picker"):
    """S3-01/S3-04: list; the selected row opens in place and carries its own detail."""
    c = Canvas("ground")
    c.text(M, 44, "Recipes", "M", "ink")
    y = 72
    rh, oh = 48, 112
    for i, rc in enumerate(RECIPES):
        on = i == sel
        h = oh if on else rh
        bad = rc.get("bad")
        x = M
        if on:
            live_plate(c, 0, y, W, h)
            fg = "onplate"
        else:
            fg = "ink3" if bad else "ink"
        base = y + 34
        if bad:
            bang(c, x, y + 12, 24, on_plate=on)
            x += 36
        c.text(x, base, rc["name"], "M", fg)
        if rc.get("loaded"):
            c.text(W - M, base - 1, "In use", "S", "onplate" if on else "ink", align="right")
        if on:
            c.text(x, base + 32, rc.get("bad") or rc["look"], "S", "onplate")
            if rc.get("p"):
                xx = x
                for k, v in rc["p"]:
                    xx += c.text(xx, base + 60, k, "S", "onplate2") + 6
                    xx += c.text(xx, base + 60, v, "S", "onplate") + 24
        elif bad:
            c.text(x, base + 26, rc["bad"], "S", "ink2")
            h += 24
        y += h + 8
    sel_bad = RECIPES[sel].get("bad")
    keys(c, [("SET", "Why" if sel_bad else "Load"), ("INFO", "All settings"), ("MENU", "Back")])
    return finish(c, None, outdir, name)


def darkroom(outdir):
    """S4 D-02 (develops between shots, running) with one failed photo (D-12)."""
    c = Canvas("ground")
    c.text(M, 44, "Darkroom", "M", "ink")

    # status in words; the number lives inside a sentence, never alone (R1)
    c.text(M, 104, "16 photos waiting to develop", "M", "ink")
    c.text(M, 136, "Developing goes on between shots and stops when you half-press.", "S", "ink2")

    # progress of what's queued: one continuous track, never cells
    c.rect(M, 160, W - 2 * M, 8, "ink3")
    c.rect(M, 160, int((W - 2 * M) * 6 / 22), 8, "ink")
    c.text(M, 196, "6 done", "S", "ink")
    c.text(M + c.tw("6 done", "S") + 16, 196, "Now IMG_4821, Leica M6 + Tri-X 400", "S", "ink2")

    # actions: the selected one is the live plate (full width, flush)
    y = 224
    live_plate(c, 0, y, W, 64)
    c.text(M, y + 40, "Develop all now", "M", "onplate")
    c.text(W - M, y + 39, "Camera is busy until done", "S", "onplate", align="right")
    y += 72
    c.text(M, y + 36, "Develop between shots", "M", "ink")
    c.text(W - M, y + 36, "On", "M", "ink", align="right")
    y += 56
    bang(c, M, y + 16, 24)
    c.text(M + 36, y + 34, "1 photo couldn't be developed", "S", "ink")
    keys(c, [("SET", "Develop"), ("INFO", "Why it failed"), ("MENU", "Back")])
    return finish(c, None, outdir, "darkroom")


if __name__ == "__main__":
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    rep = {}
    for fn in (shoot, viewfinder, picker, darkroom,
               lambda o: viewfinder(o, live="tv", name="viewfinder-tv"),
               lambda o: picker(o, sel=4, name="picker-invalid")):
        n, chk = fn(out)
        rep[n] = {k: chk[k] for k in ("indices", "banned", "outside_guaranteed")}
    print(json.dumps(rep))
