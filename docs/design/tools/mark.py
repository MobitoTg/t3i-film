"""Signature-mark candidates on top of the v3 system (docs/design-system.md).

Three candidates, each applied to the viewfinder screen and the shoot overlay:
  cut       - "The Cut": every plate loses the corner that faces into the screen,
              a 45-degree chamfer, one grid-based size per plate.
  datum     - "The Datum": the red index bar does not stop at the plate; it runs on
              as a 2 px line to the screen edge, one register line through the frame.
  waterline - "The Footing" (files renamed footing-* in v3/mark/): the live value stands ON its index with no air
              between; at L the red bar overprints the last 2 px of the numerals'
              feet, at M the baseline is the bar's top edge.

Later rounds (see docs/design-mark.md):
  split     - value straddles the plate's top edge, inverting across it (r05, rejected: clarity).
  render_system(cw, ch) - fixed-size corner cut on every v3 live plate (r06).
  render_lean(slope)    - WINNER, "The Lean": every live plate's free right edge leans
              back at one fixed slope (1 in 4), on every v3 screen (r07).

usage: python mark.py OUTDIR [base,cut,datum,waterline,split]
       python -c "import mark; mark.render_lean('OUTDIR', 4, 'lean')"
"""
import json
import os
import sys

sys.path.insert(0, os.path.dirname(__file__))
import v3  # noqa: E402  (sets fonts, tokens, atlas spacing)
from v3 import (Canvas, W, H, M, INDEX_H, SHOT, lv, ev_text, finish, unit_value,  # noqa: E402
                uv_width, scale, battery, recipes_hint)

CUT = {"vf": 64, "bar": 32, "top": 0}   # r04: live plate only, bigger   # chamfer sizes, multiples of the 8 px grid


def chamfer(c, x, y, n, corner, tok):
    """Remove a 45-degree triangle of n px from a plate corner by painting the
    ground behind it (tok). corner in tr, br, tl, bl. Pixel staircase, 1 px steps."""
    for r in range(n):
        w = n - r
        if corner == "tr":
            c.rect(x - w, y + r, w, 1, tok)
        elif corner == "br":
            c.rect(x - w, y - 1 - r, w, 1, tok)


def plate(c, x, y, w, h, mark, cut_corner=None, cut=0, behind="ground"):
    """Live plate with the candidate mark's plate-level behaviour."""
    c.rect(x, y, w, h, "plate")
    if mark == "waterline":
        return  # index is drawn after the value, so it overprints the numerals
    c.rect(x, y + h - INDEX_H, w, INDEX_H, "index")
    if mark == "cut" and cut_corner:
        chamfer(c, x + w, y, cut, cut_corner, behind)


def index_after(c, x, y, w, h):
    c.rect(x, y + h - INDEX_H, w, INDEX_H, "index")


def datum_line(c, x0, x1, y_bottom):
    """The index runs on: 2 px, bottom-aligned with the 6 px bar."""
    c.rect(x0, y_bottom - 2, x1 - x0, 2, "index")


def split_uv(c, x, base, unit, val, size, rect, gap=None):
    """The Split: one value drawn across the live plate's top edge. Pixels inside
    the plate are onplate/onplate2; pixels outside are ink/ink2. Same glyph, full
    contrast on both sides; the edge runs through the numerals."""
    px, py, pw, ph = rect
    g = gap if gap is not None else (3 if len(unit) == 1 else 8)
    parts = []
    if unit:
        parts.append((unit, "ink2", "onplate2"))
    parts.append((val, "ink", "onplate"))
    xx = x
    for txt, out_t, in_t in parts:
        m, asc = c.text_mask(txt, size)
        y = base - asc
        h, w = m.shape
        for yy in range(h):
            for xx2 in range(w):
                if not m[yy, xx2]:
                    continue
                X, Y = xx + xx2, y + yy
                if not (0 <= X < W and 0 <= Y < H):
                    continue
                inside = px <= X < px + pw and py <= Y < py + ph
                c.buf[Y, X] = c.idx(in_t if inside else out_t)
        xx += w + g
    return xx - g - x


# ------------------------------------------------------------------ screens
def shoot(outdir, mark=None, name="shoot"):
    c = Canvas("clear")
    r = SHOT
    ph, tb = 40, 28
    dev = f"{r['developing']} photos developing"
    nw = M + c.tw(r["recipe"], "S") + 32 + c.tw(dev, "S") + M
    c.rect(0, 0, nw, ph, "ground")
    if mark == "cut" and CUT["top"]:
        chamfer(c, nw, ph, CUT["top"], "br", "clear")
    x = M + c.text(M, tb, r["recipe"], "S", "ink") + 32
    c.text(x, tb, dev, "S", "ink2")

    bh = 48 if mark == "waterline" else 72  # Footing: type on the floor, air above
    y0 = H - bh
    c.rect(0, y0, W, bh, "ground")
    # Footing: every value in the bar stands on the same line, the top of the
    # index; the live value stands ON the red bar, its siblings level with it.
    base = H - INDEX_H if mark == "waterline" else y0 + 46
    x = M
    x += c.text(x, base, r["mode"], "M", "ink") + 24
    x += c.text(x, base, r["tv"], "M", "ink") + 24
    pw = uv_width(c, "f", r["av"]) + 40
    if mark == "datum":
        datum_line(c, 0, W, H)
    if mark == "split":
        st = y0 + 36  # plate top runs through the middle of the numerals
        plate(c, x, st, pw, H - st, None)
        split_uv(c, x + 20, base, "f", r["av"], "M", (x, st, pw, H - st))
    else:
        plate(c, x, y0, pw, bh, mark, "tr", CUT["bar"])
        vbase = H - INDEX_H if mark == "waterline" else base
        unit_value(c, x + 20, vbase, "f", r["av"], ufg="onplate2", vfg="onplate")
    if mark == "waterline":
        index_after(c, x, y0, pw, bh)
    x += pw + 24
    evw = c.tw(ev_text(r["ev"]), "M") + 6 + c.tw("EV", "M")
    right = W - M - 28 - 24 - uv_width(c, "ISO", r["iso"]) - 24 - evw - 16
    scale(c, x, (base - 12) if mark == "waterline" else y0 + 38, right - x, r["ev"], labels=False)
    unit_value(c, right + 16, base, "EV", ev_text(r["ev"]), after=True)
    xi = W - M - 28 - 24 - uv_width(c, "ISO", r["iso"])
    unit_value(c, xi, base, "ISO", r["iso"])
    battery(c, W - M - 28, base - 16, 3)
    return finish(c, lv(), outdir, name)


def viewfinder(outdir, mark=None, name="viewfinder"):
    c = Canvas("ground")
    r = SHOT
    c.text(M, 44, r["recipe"], "M", "ink")
    c.text(M + c.tw(r["recipe"], "M") + 24, 43, f"{r['developing']} photos developing", "S", "ink")
    battery(c, W - M - 28, 28, 3)

    py, pw, ph = 64, 456, 232
    if mark == "datum":
        datum_line(c, pw, W, py + ph)
    if mark == "split":
        st = 208  # plate top: runs through the hero numerals
        c.text(M, 144, "Aperture", "S", "ink2")
        plate(c, 0, st, pw, py + ph - st, None)
        split_uv(c, M - 4, 252, "f", r["av"], "L", (0, st, pw, py + ph - st), gap=2)
    else:
        plate(c, 0, py, pw, ph, mark, "tr", CUT["vf"])
        c.text(M, py + 40, "Aperture", "S", "onplate2")
    if mark == "split":
        pass
    elif mark == "waterline":
        # numerals stand in the index: baseline 2 px below the bar's top edge
        unit_value(c, M - 4, py + ph - INDEX_H + 2, "f", r["av"], size="L",
                   ufg="onplate2", vfg="onplate", gap=2)
        # anything of the glyphs below the plate is black on black: the plate edge
        # is the crop. Repaint ground below the plate to be explicit.
        c.rect(0, py + ph, pw, 24, "ground")
        index_after(c, 0, py, pw, ph)
    else:
        unit_value(c, M - 4, py + 180, "f", r["av"], size="L", ufg="onplate2", vfg="onplate", gap=2)

    x = pw + 32
    rows = [("", r["mode"]), ("", r["tv"]), ("ISO", r["iso"]), ("", "Single shot")]
    for i, (k, v) in enumerate(rows):
        unit_value(c, x, 112 + 56 * i, k, v)

    unit_value(c, M, 344, "EV", ev_text(r["ev"]), after=True)
    scale(c, M + 8, 384, W - 2 * M - 16, r["ev"], big=True)
    recipes_hint(c)
    return finish(c, None, outdir, name)


if __name__ == "__main__":
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    rep = {}
    for mk in (sys.argv[2].split(",") if len(sys.argv) > 2 else (None, "cut", "datum", "waterline")):
        mk = None if mk in (None, "base") else mk
        tag = mk or "base"
        for fn, scr in ((viewfinder, "viewfinder"), (shoot, "shoot")):
            n, chk = fn(out, mark=mk, name=f"{tag}-{scr}")
            rep[n] = {k: chk[k] for k in ("indices", "banned", "outside_guaranteed")}
    print(json.dumps(rep, indent=0))


# ------------------------------------------------------------------ final: the Cut, system-wide
def cut_corner(c, x, y, cw, ch, tok="ground"):
    """Remove the plate's top-right corner: a triangle cw wide, ch tall, painted in
    the ground behind the plate. Steps are whole pixels (slope ch/cw)."""
    for r in range(ch):
        w = cw - (r * cw) // ch
        c.rect(x - w, y + r, w, 1, tok)


def render_system(outdir, cw=24, ch=24, tag="cut24"):
    """Every live plate in v3 gets the same fixed cut, top-right: the corner that
    faces the camera's main dial (top right of the body, by the shutter)."""
    orig = v3.live_plate

    def live_plate(c, x, y, w, h):
        orig(c, x, y, w, h)
        cut_corner(c, x + w, y, cw, ch)

    v3.live_plate = live_plate
    try:
        os.makedirs(outdir, exist_ok=True)
        rep = {}
        for fn, nm in ((v3.viewfinder, "viewfinder"), (v3.shoot, "shoot"), (v3.picker, "picker"),
                       (v3.darkroom, "darkroom")):
            n, chk = fn(outdir) if nm == "darkroom" else fn(outdir, name=f"{tag}-{nm}")
            if nm == "darkroom":
                os.replace(os.path.join(outdir, "darkroom.png"), os.path.join(outdir, f"{tag}-darkroom.png"))
                os.replace(os.path.join(outdir, "darkroom@2x.png"), os.path.join(outdir, f"{tag}-darkroom@2x.png"))
            rep[f"{tag}-{nm}"] = {k: chk[k] for k in ("banned", "outside_guaranteed")}
        return rep
    finally:
        v3.live_plate = orig


def lean_edge(c, x, y, h, slope=4, tok="ground"):
    """The Lean: the plate's free right edge leans back, one fixed slope everywhere
    (1 px in for every `slope` px up). Bottom-right corner stays square on the
    index bar; the top is inset h/slope."""
    for r in range(h):
        w = (h - 1 - r) // slope
        if w:
            c.rect(x - w, y + r, w, 1, tok)


def render_lean(outdir, slope=4, tag="lean"):
    orig = v3.live_plate

    def live_plate(c, x, y, w, h):
        orig(c, x, y, w, h)
        lean_edge(c, x + w, y, h, slope)

    v3.live_plate = live_plate
    try:
        os.makedirs(outdir, exist_ok=True)
        rep = {}
        for fn, nm in ((v3.viewfinder, "viewfinder"), (v3.shoot, "shoot"), (v3.picker, "picker"),
                       (v3.darkroom, "darkroom"),
                       (lambda o, name: v3.viewfinder(o, live="tv", name=name), "viewfinder-tv"),
                       (lambda o, name: v3.picker(o, sel=4, name=name), "picker-invalid")):
            if nm == "darkroom":
                n, chk = fn(outdir)
                for suf in (".png", "@2x.png"):
                    os.replace(os.path.join(outdir, "darkroom" + suf), os.path.join(outdir, f"{tag}-darkroom{suf}"))
            else:
                n, chk = fn(outdir, name=f"{tag}-{nm}")
            rep[f"{tag}-{nm}"] = {k: chk[k] for k in ("banned", "outside_guaranteed")}
        return rep
    finally:
        v3.live_plate = orig
