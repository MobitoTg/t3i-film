/*
 * gfx.c - draw tf_font text into an off-screen byte buffer. Pure C: host tests link it unchanged.
 */
#include "font.h"

static const struct tf_glyph *glyph_of(const struct tf_font *f, char ch)
{
    unsigned c = (unsigned char)ch;
    if (c < TF_FONT_FIRST || c > TF_FONT_LAST)
        c = '?';
    return &f->glyphs[c - TF_FONT_FIRST];
}

int tf_text_width(const struct tf_font *f, const char *s)
{
    int w = 0;
    for (; *s; s++)
        w += glyph_of(f, *s)->adv;
    return w;
}

int tf_draw_text(const struct tf_surface *s, const struct tf_font *f, int x, int y,
                 const char *str, const struct tf_ramp *ramp)
{
    int pen = x;
    int base = y + f->ascent;
    for (; *str; str++) {
        const struct tf_glyph *g = glyph_of(f, *str);
        const unsigned char *bits = f->bits + g->off;
        for (int r = 0; r < g->h; r++) {
            int py = base + g->yo + r;
            if (py < 0 || py >= s->h)
                continue;
            for (int c = 0; c < g->w; c++) {
                int px = pen + g->xo + c;
                if (px < 0 || px >= s->w)
                    continue;
                int i = r * g->w + c;
                int cov = (bits[i >> 2] >> (6 - 2 * (i & 3))) & 3;
                if (ramp->c[cov])
                    s->buf[py * s->w + px] = ramp->c[cov];
            }
        }
        pen += g->adv;
    }
    return pen - x;
}
