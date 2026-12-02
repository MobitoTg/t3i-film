"""Pixel-honest mock renderer for the t3i-film on-camera UI.

Draws into an 8-bit index buffer (720x480) exactly like the camera would:
- every pixel is one palette index; 0 = transparent, 3 = semi-transparent black
- text is 1-bit (FreeType mono rendering, no anti-aliasing)
- then composites the index buffer over a live-view stand-in for review PNGs

Palette RGB values are Magic Lantern's indexed2rgbLUT (src/bmp.c), which is
ML's own approximation of the DIGIC 4 bitmap palette. Real LCD output differs a
little; the indices are what matter.

Design tool only. Not product code.
"""
import os
import numpy as np
from PIL import Image, ImageDraw, ImageFont

W, H = 720, 480
FONT_DIR = os.environ.get("T3I_FONT_DIR", os.path.expanduser("~/ryan-work/t3i-film/fonts"))

# ---- palette (ML indexed2rgbLUT, indices 0..79) ----------------------------
_LUT = [
    0x000000, 0xebebeb, 0x000000, 0x000000, 0xa33800,
    0x20bbd9, 0x009900, 0x01ad01, 0xea0001, 0x0042d4,
    0xb9bb8c, 0x1c237e, 0xc80000, 0x0000a8, 0xc9009a,
    0xd1c000, 0xe800e8, 0xd95e4c, 0x003e4b, 0xe76d00,
] + [0xe800e8] * 18 + [
    0x090909, 0x121212, 0x1b1b1b, 0x242424, 0x292929, 0x2e2e2e, 0x323232, 0x373737,
    0x3b3b3b, 0x404040, 0x454545, 0x494949, 0x525252, 0x5c5c5c, 0x656565, 0x6e6e6e,
    0x757575, 0x777777, 0x7c7c7c, 0x818181, 0x858585, 0x8a8a8a, 0x8e8e8e, 0x939393,
    0x989898, 0x9c9c9c, 0xa1a1a1, 0xa5a5a5, 0xaaaaaa, 0xafafaf, 0xb3b3b3, 0xb8b8b8,
    0xbcbcbc, 0xc1c1c1, 0xc6c6c6, 0xcacaca, 0xcfcfcf, 0xd3d3d3, 0xd8d8d8, 0xdddddd,
    0xe1e1e1, 0xe6e6e6,
]
assert len(_LUT) == 80
FIXED_RGB = {i: ((v >> 16) & 255, (v >> 8) & 255, v & 255) for i, v in enumerate(_LUT)}
BANNED = set(range(20, 38))
GUARANTEED = {0, 1, 2, 3, 5, 6, 7, 8, 9, 11, 12, 14, 15, 19} | set(range(38, 80))

# ---- design tokens -> fixed palette index (the fallback that must always work)
TOK = {
    "clear": 0,
    "ink": 1,        # white #EBEBEB, all primary text
    "ink2": 66,      # grey #AAAAAA, secondary text (9.0:1 on black)
    "ink3": 56,      # grey #7C7C7C, tertiary / disabled (4.9:1 on black)
    "rule": 45,      # grey #373737, tracks and unlit LEDs (non-text only)
    "unlit": 47,     # grey #404040, unlit meter glyphs
    "black": 2,
    "veil": 3,       # semi-transparent black
    "trix": 15,      # yellow  (Tri-X box)
    "portra": 19,    # orange  (Kodak warm family)
    "fuji": 6,       # green   (Fujicolor box green, the darker of the two)
    "led": 8,        # red     (meter LEDs, Leica + Fujica)
    "safe": 12,      # dark red (darkroom safelight; graphics only, 3.4:1)
    "asa": 7,        # green   (AE-1 film-speed window)
    "warn": 8,       # red     (errors; always with a glyph and a word)
}

# Custom palette proposal (M2, up to 16 entries at indices >= 80). Used only for
# the "-custom" variants. Each maps back to the token above if M2 fails.
CUSTOM = {
    "ink": (0xF2, 0xF0, 0xEA),
    "trix": (0xF6, 0xC3, 0x00),
    "trixgreen": (0x0B, 0x5D, 0x3B),
    "portra": (0xE0, 0x8A, 0x1E),
    "fuji": (0x2E, 0x9E, 0x5B),
    "led": (0xFF, 0x30, 0x1E),
    "safe": (0xD0, 0x1A, 0x10),
    "asa": (0x3D, 0xB8, 0x4A),
}

# ---- fonts: three bitmap sizes, one family (IBM Plex Sans Condensed, OFL) ---
FONTS = {
    "S": ("ibmplexsanscondensed_IBMPlexSansCondensed-SemiBold.ttf", 17),
    "M": ("ibmplexsanscondensed_IBMPlexSansCondensed-SemiBold.ttf", 25),
    "L": ("ibmplexsanscondensed_IBMPlexSansCondensed-Bold.ttf", 54),
}
_fcache = {}


def font(size):
    if size not in _fcache:
        f, px = FONTS[size]
        _fcache[size] = ImageFont.truetype(os.path.join(FONT_DIR, f), px)
    return _fcache[size]


class Canvas:
    def __init__(self, fill="clear"):
        self.buf = np.full((H, W), TOK[fill], dtype=np.uint16)  # uint16 so custom >=80 fits
        self.custom_used = {}

    # tokens resolve to an index; in custom mode some tokens get index >= 80
    def idx(self, tok):
        if isinstance(tok, int):
            return tok
        if getattr(self, "custom", False) and tok in CUSTOM:
            if tok not in self.custom_used:
                self.custom_used[tok] = 80 + len(self.custom_used)
            return self.custom_used[tok]
        return TOK[tok]

    def rect(self, x, y, w, h, tok):
        x0, y0 = max(0, x), max(0, y)
        x1, y1 = min(W, x + w), min(H, y + h)
        if x1 > x0 and y1 > y0:
            self.buf[y0:y1, x0:x1] = self.idx(tok)

    def frame(self, x, y, w, h, t, tok):
        self.rect(x, y, w, t, tok); self.rect(x, y + h - t, w, t, tok)
        self.rect(x, y, t, h, tok); self.rect(x + w - t, y, t, h, tok)

    def mask(self, x, y, m, tok):
        """Paint a boolean mask (2D numpy) at x,y."""
        h, w = m.shape
        sub = self.buf[y:y + h, x:x + w]
        mm = m[: sub.shape[0], : sub.shape[1]]
        sub[mm] = self.idx(tok)

    # ---- text --------------------------------------------------------------
    def text_mask(self, s, size, track=0):
        f = font(size)
        asc, desc = f.getmetrics()
        widths = [int(round(f.getlength(ch))) for ch in s]
        total = sum(widths) + track * max(0, len(s) - 1) + 4
        img = Image.new("L", (max(total, 1), asc + desc + 2), 0)
        d = ImageDraw.Draw(img)
        d.fontmode = "1"  # FreeType mono: no anti-aliasing
        if track == 0:
            d.text((0, 0), s, font=f, fill=255)
        else:
            cx = 0
            for ch, wch in zip(s, widths):
                d.text((cx, 0), ch, font=f, fill=255)
                cx += wch + track
        m = np.array(img) > 127
        cols = np.where(m.any(axis=0))[0]
        if len(cols) == 0:
            return m[:, :1], 0
        m = m[:, : cols[-1] + 1]
        return m, asc

    def text(self, x, y, s, size, tok="ink", track=0, align="left", baseline=True):
        """y is the baseline when baseline=True. Returns advance width."""
        m, asc = self.text_mask(s, size, track)
        w = m.shape[1]
        if align == "right":
            x = x - w
        elif align == "center":
            x = x - w // 2
        yy = y - asc if baseline else y
        self.mask(x, yy, m, tok)
        return w

    def tw(self, s, size, track=0):
        return self.text_mask(s, size, track)[0].shape[1]

    # ---- glyphs drawn on the pixel grid (no diagonals except 45/stepped) ---
    def tri(self, x, y, h, direction, tok):
        """Solid triangle, h px tall, pointing 'right' or 'left' (LED style)."""
        half = h // 2
        for r in range(h):
            k = half - abs(r - half)  # 0..half..0
            wdt = k + 1
            if direction == "right":
                self.rect(x, y + r, wdt, 1, tok)
            else:
                self.rect(x + half - k, y + r, wdt, 1, tok)

    def disc(self, cx, cy, r, tok):
        for yy in range(-r, r + 1):
            for xx in range(-r, r + 1):
                if xx * xx + yy * yy <= r * r + r * 0.6:
                    self.rect(cx + xx, cy + yy, 1, 1, tok)

    def battery(self, x, y, level, tok="ink"):
        """28x14 battery, 2px stroke, 3 segments. level 0..3"""
        self.frame(x, y, 25, 14, 2, tok)
        self.rect(x + 25, y + 4, 3, 6, tok)
        for i in range(level):
            self.rect(x + 4 + i * 6, y + 4, 5, 6, tok)

    def bolt(self, x, y, tok):
        """Flash bolt, 10x16, stepped pixels."""
        rows = ["....######", "...######.", "...#####..", "..#####...", ".########.",
                "..######..", "....###...", "...###....", "..###.....", "..##......",
                ".##.......", ".#........"]
        for r, row in enumerate(rows):
            for c, ch in enumerate(row):
                if ch == "#":
                    self.rect(x + c, y + r, 1, 1, tok)

    # ---- output ------------------------------------------------------------
    def compose(self, bg_rgb=None, veil=0.5):
        """bg_rgb: HxWx3 uint8 live-view stand-in (None = black)."""
        if bg_rgb is None:
            bg = np.zeros((H, W, 3), np.float32)
        else:
            bg = bg_rgb.astype(np.float32)
        out = bg.copy()
        b = self.buf
        out[b == 3] = bg[b == 3] * (1 - veil)
        pal = dict(FIXED_RGB)
        for tok, i in self.custom_used.items():
            pal[i] = CUSTOM[tok]
        for i in np.unique(b):
            if i in (0, 3):
                continue
            out[b == i] = pal[int(i)]
        return Image.fromarray(np.clip(out, 0, 255).astype(np.uint8), "RGB")

    def check(self):
        used = set(int(i) for i in np.unique(self.buf))
        banned = used & BANNED
        nonguar = {i for i in used if i < 80 and i not in GUARANTEED}
        custom = {i for i in used if i >= 80}
        return {"indices": sorted(used), "banned": sorted(banned),
                "outside_guaranteed": sorted(nonguar), "custom": sorted(custom),
                "n_custom": len(custom)}


def save(img, path):
    assert img.size == (W, H)
    img.save(path)
    root, ext = os.path.splitext(path)
    img.resize((W * 2, H * 2), Image.NEAREST).save(root + "@2x" + ext)
