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
SIZES = {"S": 20, "M": 28, "L": 116}
pixui.FONTS.clear()
pixui.FONTS.update({k: (BOLD, v) for k, v in SIZES.items()})
# S (status, units, keys, explanations) in SemiBold: at 20 px 1-bit the Bold
# counters clot. Still one face per size, so no extra atlas.
pixui.FONTS["S"] = ("ibmplexsanscondensed_IBMPlexSansCondensed-SemiBold.ttf", SIZES["S"])
pixui._fcache.clear()

# roles -> fixed palette indices (see design-system.md, "Palette")
pixui.TOK.update({
    "ground": 2,     # black
    "ink": 1,        # white #EBEBEB: values, names
    "ink2": 66,      # grey #AAAAAA: DESCRIBES only: units, key names, explanations,
                     # scale graphics (9.0:1). Values and names are white. Never "disabled".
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
    dict(name="Canon F-1 + Ektar 100", bad="Can't load: contrast is 9, allowed -4 to +4."),
]
RECIPES_LONG = RECIPES + [
    dict(name="Leica M6 + HP5 Plus", look="Black and white, softer than Tri-X."),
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
def plate(c, x, y, w, h, live=True):
    """The cursor plate. live=True adds the red index bar along its bottom edge:
    'the dial / SET acts on this now'. A selected row that SET cannot act on
    (an unloadable recipe, a disabled action) gets the plate without the bar."""
    c.rect(x, y, w, h, "plate")
    if live:
        c.rect(x, y + h - INDEX_H, w, INDEX_H, "index")


live_plate = plate


def unit_value(c, x, base, unit, val, size="M", ufg="ink", vfg="ink", gap=None, after=False):
    """Grammar, everywhere: units, not names. Unit and value are ONE token in
    one tone, same size, one line, as photographers write it: f5.6, ISO 400,
    -1/3 EV (a grey unit drops out in sun and leaves a bare "400").
    Returns width."""
    if after:
        w = c.text(x, base, val, size, vfg) + 6
        return w + c.text(x + w, base, unit, size, ufg)
    w = 0
    if unit:
        g = gap if gap is not None else (3 if len(unit) == 1 else 8)
        w = c.text(x, base, unit, size, ufg) + g
    return w + c.text(x + w, base, val, size, vfg)


def uv_width(c, unit, val, size="M", gap=None, after=False):
    if not unit:
        return c.tw(val, size)
    if after:
        return c.tw(val, size) + 6 + c.tw(unit, size)
    g = gap if gap is not None else (3 if len(unit) == 1 else 8)
    return c.tw(unit, size) + g + c.tw(val, size)


def needle(c, cx, y, w, tok="ink"):
    """Meter needle: a solid wedge pointing down onto the baseline at y."""
    half = w // 2
    for r in range(half + 1):
        c.rect(cx - half + r, y - half - 1 + r, w - 2 * r, 1, tok)


TICKS = {"bar": (10, 16, 24, 21), "big": (10, 20, 28, 23)}  # third, stop, zero, needle


def scale(c, x, y, w, value, big=False, labels=True, lo=-9, hi=9):
    """Exposure scale, -3..+3 in thirds, agreeing with the printed value.
    2 px baseline; 3 px ticks hang below it (thirds, taller stops, tallest zero
    in white); a solid wedge needle points down at the reading. Graphics in
    ink2/ink only. A needle on a ruler, never cells, so it can't read as a count."""
    t3, ts, t0, nw = TICKS["big" if big else "bar"]
    n = hi - lo
    c.rect(x, y, w, 2, "ink2")
    for i in range(n + 1):
        s = lo + i
        tx = x + round(i * (w - 3) / n)
        if s == 0:
            c.rect(tx, y, 3, t0, "ink")
        elif s % 3 == 0:
            c.rect(tx, y, 3, ts, "ink2")
        else:
            c.rect(tx, y, 3, t3, "ink2")
        if labels and s % 3 == 0:
            t = "0" if s == 0 else (("+" if s > 0 else "-") + str(abs(s) // 3))
            c.text(tx + 1, y + t0 + 24, t, "S", "ink2" if s else "ink", align="center")
    if value is not None:
        px = x + round((value - lo) * (w - 3) / n) + 1
        needle(c, px, y - 3, nw)
    return [x, x + w]


def bang(c, x, y, s=24, on_plate=False):
    """Error sign: a solid square with a cut-out '!'. On black it is white with a
    black mark (the only bright part of an error); on the plate it inverts."""
    fg, cut = ("onplate", "plate") if on_plate else ("ink", "onplate")
    c.rect(x, y, s, s, fg)
    bw = max(4, s // 6)
    c.rect(x + (s - bw) // 2, y + 4, bw, s - 13, cut)
    c.rect(x + (s - bw) // 2, y + s - 7, bw, 4, cut)


def tri(c, x, y, h, d, tok):
    """Solid triangle h px tall; d = 'left' | 'right' | 'down'."""
    half = h // 2
    for r in range(h):
        k = half - abs(r - half)
        if d == "right":
            c.rect(x, y + r, k + 1, 1, tok)
        elif d == "left":
            c.rect(x + half - k, y + r, k + 1, 1, tok)
    if d == "down":
        for r in range(half + 1):
            c.rect(x + r, y + r, h - 2 * r, 1, tok)


def stepper(c, xr, base, val, fg="ink"):
    """A value Left/Right changes, right-aligned at xr: the value between two
    small grey arrows (the same cue Canon's own menus use). No switch widget."""
    x = xr - 8
    tri(c, x - 2, base - 18, 17, "right", "ink2")
    x -= 16
    w = c.text(x, base, val, "M", fg, align="right")
    tri(c, x - w - 20, base - 18, 17, "left", "ink2")


KEY_X = {"SET": M, "INFO": 200, "MENU": 424}


def keys(c, items, base=464, dim=()):
    """Footer key line in fixed slots (a key never moves when another is absent).
    Same grammar as unit + value: key name grey, action white."""
    x = M
    for k, v in items:
        if k == "Down":
            tri(c, x, base - 13, 13, "down", "ink2")
            x += 13 + 8
        else:
            x += c.text(x, base, k, "S", "ink2") + 8
        # an action that isn't available is described, not offered: grey
        if k in dim:
            # SET keeps its place but offers nothing: the key name alone, grey
            x += 40 - 8
            continue
        x += c.text(x, base, v, "S", "ink") + 40


BATT_W = 36


def battery(c, x, y, level, tok="ink"):
    """36x18 battery, 2 px stroke, 3 segments (bigger than pixui's 28x14 so it
    reads at arm's length beside M values)."""
    c.frame(x, y - 2, 32, 18, 2, tok)
    c.rect(x + 32, y + 3, 4, 8, tok)
    for i in range(level):
        c.rect(x + 4 + i * 8, y + 2, 7, 10, tok)


def dev_text(n):
    return f"Developing {n} photo" + ("" if n == 1 else "s")


def status_line(c, base, recipe, dev, warn=None, x=M):
    """Recipe (white) then ONE status: a warning (sign + white words) beats the
    developing note (grey). Both S."""
    x += c.text(x, base, recipe, "S", "ink") + 48
    if warn:
        w = c.text(x, base, warn, "S", "ink")
        bang(c, x + w + 10, base - 17, 20)
    elif dev:
        c.text(x, base, dev, "S", "ink2")


# ------------------------------------------------------------------ screens
# Layout rules: value plates (the viewfinder hero, the shoot chip) sit inside
# the 24 px margin and touch no screen edge; list selection rows run full width
# (a row highlight); black bands (shoot tab, shoot bar) touch edges. Plate edges
# sit on the 8 px grid at fixed widths, never at the end of the text.
DATUM = 456          # the one vertical: hero plate edge, shoot tab edge
COL2 = DATUM + 24    # right column text
HERO = (M, 64, DATUM - M, 232)   # inset to the text margin (mbito: clean lines)


def foot_state(c, base, drive=None):
    """Camera state, always bottom-right: drive (S white) then battery."""
    battery(c, W - M - BATT_W, base - 16, 3)
    if drive:
        x = W - M - BATT_W - 32 - c.tw("Drive", "S") - 8 - c.tw(drive, "S")
        x += c.text(x, base, "Drive", "S", "ink2") + 8
        c.text(x, base, drive, "S", "ink")


def shoot(outdir, name="shoot", bgname="lv_trix.png", fmt=None):
    """S2-01 / S2-05: live view, Canon's bar hidden, ours along the bottom.
    fmt: None when RAW+JPEG (nothing shown), else 'RAW off' / 'JPEG off'."""
    c = Canvas("clear")
    r = SHOT
    dev = "Developing" if r["developing"] else None   # no count up here (R1); the count lives in the darkroom
    # the tab ends on the datum (the viewfinder hero's edge) in every state, so
    # it never changes width with its message; longer text snaps out by 8 px
    tw_ = M + c.tw(r["recipe"], "S") + 48 + (c.tw(fmt, "S") + 30 if fmt else c.tw(dev or "", "S")) + M
    tw_ = max(DATUM, -(-tw_ // G) * G)
    c.rect(0, 0, tw_, 40, "ground")
    status_line(c, 28, r["recipe"], dev, fmt)

    # bottom bar, 104 px: a full-width exposure scale (the viewfinder's scale,
    # unlabelled) over one row of values. Thirds are 37 px apart, readable at 1x.
    bh = 112
    y0 = H - bh
    c.rect(0, y0, W, bh, "ground")
    scale(c, M + 16, y0 + 24, W - 2 * M - 32, r["ev"], labels=False)
    base = H - 25   # centres the cap height in the chip's light part (424-466)
    # values row: six groups spread evenly between the margins (equal gaps)
    pw = uv_width(c, "f", r["av"]) + 40
    widths = [c.tw(r["mode"], "M"), c.tw(r["tv"], "M"), pw,
              uv_width(c, "EV", ev_text(r["ev"]), after=True), uv_width(c, "ISO", r["iso"]), BATT_W]
    gap = (W - 2 * M - sum(widths)) / (len(widths) - 1)
    xs, x = [], M
    for w in widths:
        xs.append(round(x)); x += w + gap
    c.text(xs[0], base, r["mode"], "M", "ink")
    c.text(xs[1], base, r["tv"], "M", "ink")
    plate(c, xs[2], H - 56, pw, 48)   # live chip ends 8 px above the screen edge: no plate touches an edge
    unit_value(c, xs[2] + 20, base, "f", r["av"], ufg="onplate", vfg="onplate")
    unit_value(c, xs[3], base, "EV", ev_text(r["ev"]), after=True)
    unit_value(c, xs[4], base, "ISO", r["iso"])
    foot_state(c, base)
    return finish(c, lv(bgname), outdir, name)


def viewfinder(outdir, live="av", name="viewfinder"):
    """SF1 / S1-01: the info screen we fully cover while shooting through the finder.
    live: 'av' (aperture on the dial), 'tv' (shutter; also M), 'p' (program: no plate)."""
    c = Canvas("ground")
    r = dict(SHOT)
    r["mode"] = {"av": "Av", "tv": "Tv", "p": "P"}[live]
    status_line(c, 40, r["recipe"], "Developing" if r["developing"] else None)

    hx, hy, hw, hh = HERO
    cx = hx + hw // 2
    if live in ("av", "tv"):
        # hero: the value the main dial moves, centred on the light plate. At L
        # the unit takes the value's tone: a grey "f" this big reads as a glitch.
        plate(c, hx, hy, hw, hh)
        word, val = ("Aperture priority", "f" + r["av"]) if live == "av" else ("Shutter priority", r["tv"])
        c.text(cx, hy + 44, word, "S", "onplate2", align="center")
        c.text(cx, hy + 172, val, "L", "onplate", align="center")
        other = ("", r["tv"]) if live == "av" else ("f", r["av"])
    else:
        # P: the dial shifts the pair together, so neither is singled out: no
        # plate, both at hero size, white, stacked in the hero's place
        # stacked on the text margin; each named in grey after it, on its
        # baseline, the way "EV" trails its value
        # the pair sits closer to each other (23 px) than to the header (47 px)
        for base, val in ((hy + 104, r["tv"]), (hy + 224, "f" + r["av"])):
            c.text(M - 4, base, val, "L", "ink")
        other = None

    # the mode is said in words (it describes how the values are set), never
    # as a value: on the plate's top line in Av/Tv, at the top of the column in P.
    # Right column, two rows across the hero's height: the other value, then ISO
    # (ISO never moves between modes).
    if other:
        unit_value(c, COL2, 144, *other)
    else:
        c.text(COL2, hy + 44, "Program", "S", "ink2")
    unit_value(c, COL2, 256, "ISO", r["iso"])

    unit_value(c, M, 344, "EV", ev_text(r["ev"]), after=True)
    scale(c, M + 16, 376, W - 2 * M - 32, r["ev"], big=True)
    keys(c, [("Down", "Recipes")])
    foot_state(c, 464, "Single")
    return finish(c, None, outdir, name)


def header(c, text):
    """Every full screen opens with the same S band at baseline 40: the screen's
    name (or, on the viewfinder, the recipe and its status)."""
    c.text(M, 40, text, "S", "ink")


def picker(outdir, sel=2, name="picker", items=None):
    """S3-01/S3-04: list; the selected row opens in place and carries its own detail."""
    items = items or RECIPES
    c = Canvas("ground")
    header(c, "Recipes")
    y = 64
    rh, oh = 48, 112
    for i, rc in enumerate(items):
        on = i == sel
        bad = rc.get("bad")
        h = (88 if bad else oh) if on else rh
        if on:
            plate(c, 0, y, W, h)
        fg = "onplate" if on else "ink"
        base = y + 34
        w = c.text(M, base, rc["name"], "M", fg)
        if bad:
            bang(c, M + w + 12, y + 12, 24, on_plate=on)
        if rc.get("loaded"):
            c.text(W - M, base - 1, "In use", "S", "onplate" if on else "ink", align="right")
        if on:
            c.text(M, base + 32, rc.get("bad") or rc["look"], "S", "onplate")
            if rc.get("p"):
                xx = M
                for k, v in rc["p"]:
                    xx += c.text(xx, base + 60, k, "S", "onplate2") + 6
                    xx += c.text(xx, base + 60, v, "S", "onplate") + 24
        elif bad:
            c.text(M, base + 26, rc["bad"], "S", "ink2")
            h += 24
        y += h + 8
    sel_bad = items[sel].get("bad")
    ks = [("INFO", "All settings"), ("MENU", "Back")]
    keys(c, ks if sel_bad else [("SET", "Load")] + ks)
    return finish(c, None, outdir, name)


def darkroom(outdir):
    """S4 D-02 (develops between shots, running) with one failed photo (D-12)."""
    c = Canvas("ground")
    header(c, "Darkroom")
    c.text(M, 96, "16 photos waiting to develop", "M", "ink")
    c.text(M, 128, "Stops whenever you half-press.", "S", "ink2")

    tw_ = W - 2 * M
    c.frame(M, 152, tw_, 12, 2, "ink2")  # outline + white fill: a solid grey remainder is 1.4:1 against the white
    c.rect(M, 152, int(tw_ * 6 / 23), 12, "ink")  # 6 done of 6 + 16 waiting + 1 failed
    c.text(M, 192, "6 developed so far", "S", "ink2")
    w = c.text(M, 224, "1 photo couldn't be developed", "S", "ink")
    bang(c, M + w + 10, 224 - 17, 20)

    y = 264
    plate(c, 0, y, W, 80)
    c.text(M, y + 36, "Develop all now", "M", "onplate")
    c.text(M, y + 62, "The camera is busy until all 16 are done.", "S", "onplate")
    y += 88
    c.text(M, y + 36, "Develop between shots", "M", "ink")
    stepper(c, W - M, y + 36, "On")
    keys(c, [("SET", "Develop all now"), ("INFO", "Why it failed"), ("MENU", "Back")])
    return finish(c, None, outdir, "darkroom")


if __name__ == "__main__":
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    rep = {}
    for fn in (shoot, viewfinder, picker, darkroom,
               lambda o: viewfinder(o, live="tv", name="viewfinder-tv"),
               lambda o: picker(o, sel=4, name="picker-invalid"),
               lambda o: viewfinder(o, live="p", name="viewfinder-p"),
               lambda o: shoot(o, name="shoot-jpeg", fmt="Saving JPEG only")):
        n, chk = fn(out)
        rep[n] = {k: chk[k] for k in ("indices", "banned", "outside_guaranteed")}
    print(json.dumps(rep))
