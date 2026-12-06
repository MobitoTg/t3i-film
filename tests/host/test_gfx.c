/* Font table sanity, string measure and clipping of the real renderer + generated font data. */
#include <string.h>
#include "t3i_test.h"
#include "../../src/app/gfx.c"
#include "../../src/app/font_data.c"

static const struct tf_font *fonts[3] = { &tf_font_title, &tf_font_body, &tf_font_small };

static void tables_are_sane(void)
{
    for (int k = 0; k < 3; k++) {
        const struct tf_font *f = fonts[k];
        CHECK(f->height > f->ascent && f->ascent > 0 && f->height < 60);
        const struct tf_glyph *sp = &f->glyphs[' ' - TF_FONT_FIRST];
        CHECK_EQ(sp->w, 0);                              /* space has no ink but has an advance */
        CHECK(sp->adv > 0);
        for (int c = TF_FONT_FIRST; c <= TF_FONT_LAST; c++) {
            const struct tf_glyph *g = &f->glyphs[c - TF_FONT_FIRST];
            CHECK(g->adv > 0 && g->adv < 60);
            if (c != ' ')
                CHECK(g->w > 0 && g->h > 0);
            CHECK(g->yo + g->h <= f->height - f->ascent + 1);          /* ink stays near the line box */
            CHECK(-g->yo <= f->ascent + 1);
        }
    }
    CHECK(tf_font_title.height > tf_font_body.height && tf_font_body.height > tf_font_small.height);
}

static void proportional_measure(void)
{
    const struct tf_font *f = &tf_font_body;
    CHECK_EQ(tf_text_width(f, ""), 0);
    CHECK(tf_text_width(f, "i") < tf_text_width(f, "W"));        /* proportional */
    CHECK_EQ(tf_text_width(f, "ab"), tf_text_width(f, "a") + tf_text_width(f, "b"));
    CHECK_EQ(tf_text_width(f, "\x01\xff"), 2 * tf_text_width(f, "?"));   /* non-ASCII counts as '?' */
    CHECK(tf_text_width(&tf_font_title, "t3i-film") > tf_text_width(&tf_font_small, "t3i-film"));
}

static unsigned char buf[720 * 480];
static const struct tf_surface surf = { buf, 720, 480 };
static const struct tf_ramp white = TF_RAMP_SOLID(1);
static const struct tf_ramp aa = TF_RAMP_WHITE_ON_BLACK;

static int ink(int x0, int y0, int w, int h)
{
    int n = 0;
    for (int y = y0; y < y0 + h; y++)
        for (int x = x0; x < x0 + w; x++)
            n += buf[y * 720 + x] != 0;
    return n;
}

static void draws_inside_its_box_and_returns_width(void)
{
    memset(buf, 0, sizeof buf);
    int w = tf_draw_text(&surf, &tf_font_body, 100, 100, "Hello", &white);
    CHECK_EQ(w, tf_text_width(&tf_font_body, "Hello"));
    CHECK(ink(100, 100, w + 2, tf_font_body.height) > 80);
    CHECK_EQ(ink(0, 0, 720, 96), 0);                              /* nothing above the line box */
    CHECK_EQ(ink(0, 130, 720, 350), 0);                           /* or below it */
    CHECK_EQ(ink(0, 0, 96, 480), 0);                              /* or to the left */
    CHECK_EQ(ink(100 + w + 3, 0, 720 - 100 - w - 3, 480), 0);     /* or right of the string */
}

static void anti_aliased_ramp_uses_the_grey_indices(void)
{
    memset(buf, 0, sizeof buf);
    tf_draw_text(&surf, &tf_font_title, 40, 40, "o", &aa);
    int seen[256] = { 0 };
    for (unsigned i = 0; i < sizeof buf; i++)
        seen[buf[i]]++;
    CHECK(seen[1] > 0 && seen[51] > 0 && seen[65] > 0);           /* white core, two greys */
    for (int v = 2; v < 256; v++)
        if (v != 51 && v != 65)
            CHECK_EQ(seen[v], 0);
}

static void clipping_never_touches_memory_outside_the_surface(void)
{
    static unsigned char guarded[8 + 720 * 480 + 8];
    memset(guarded, 0xEE, sizeof guarded);
    struct tf_surface s = { guarded + 8, 720, 480 };
    memset(s.buf, 0, 720 * 480);
    const char *txt = "Wide text that runs off the edges";
    tf_draw_text(&s, &tf_font_title, -30, -10, txt, &white);      /* off top-left */
    tf_draw_text(&s, &tf_font_title, 600, 460, txt, &white);      /* off bottom-right */
    tf_draw_text(&s, &tf_font_body, 5000, 5000, txt, &white);     /* completely outside */
    tf_draw_text(&s, &tf_font_body, -5000, 100, txt, &white);
    for (int i = 0; i < 8; i++)
        CHECK_EQ(guarded[i], 0xEE);
    for (int i = 0; i < 8; i++)
        CHECK_EQ(guarded[8 + 720 * 480 + i], 0xEE);
    memcpy(buf, s.buf, sizeof buf);
    CHECK(ink(0, 0, 100, 40) > 0);                                /* the clipped parts still draw */
    CHECK(ink(600, 460, 120, 20) > 0);
}

int main(void)
{
    RUN(tables_are_sane);
    RUN(proportional_measure);
    RUN(draws_inside_its_box_and_returns_width);
    RUN(anti_aliased_ramp_uses_the_grey_indices);
    RUN(clipping_never_touches_memory_outside_the_surface);
    return TEST_RESULT;
}
