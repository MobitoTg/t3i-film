#ifndef T3I_FONT_H
#define T3I_FONT_H

/* Bitmap fonts rasterized at build time by tools/mkfont.py (data in font_data.c), and the
 * renderer that draws them into a byte-per-pixel buffer (gfx.c). No Canon or ML font code. */

#define TF_FONT_FIRST 0x20
#define TF_FONT_LAST  0x7E

struct tf_glyph {
    unsigned short off;      /* byte offset of this glyph's 2-bit bitmap */
    unsigned char w, h;      /* ink box; 0x0 for blanks such as the space */
    signed char xo, yo;      /* ink box top-left relative to the pen on the baseline (yo < 0: above) */
    unsigned char adv;       /* pen advance in pixels */
};

struct tf_font {
    unsigned char height;    /* line height: ascent + descent */
    unsigned char ascent;    /* top of the line to the baseline */
    const struct tf_glyph *glyphs;   /* TF_FONT_LAST - TF_FONT_FIRST + 1 entries */
    const unsigned char *bits;
};

extern const struct tf_font tf_font_title, tf_font_body, tf_font_small;

/* Colour per coverage level 0..3 (0 = left alone, i.e. transparent). Entry 3 is the solid colour.
 * Canon palette indices; no palette is written. */
struct tf_ramp { unsigned char c[4]; };

/* A drawing target: w*h bytes, row after row. */
struct tf_surface { unsigned char *buf; int w, h; };

/* Pixel width of s (sum of advances). Characters outside ASCII 0x20-0x7E count as '?'. */
int tf_text_width(const struct tf_font *f, const char *s);

/* Draw s with its line box's top-left at (x,y), clipped to the surface. Returns the width drawn. */
int tf_draw_text(const struct tf_surface *s, const struct tf_font *f, int x, int y,
                 const char *str, const struct tf_ramp *ramp);

/* Anti-aliased light text for solid dark backgrounds (greys from Canon's 42-step ramp), and
 * 1-bit versions for text over live view or a coloured fill. */
#define TF_RAMP_WHITE_ON_BLACK { { 0, 51, 65, 1 } }   /* 38 + 33%*41/100, 38 + 66%*41/100, white */
#define TF_RAMP_SOLID(color)   { { 0, 0, (color), (color) } }

#endif
