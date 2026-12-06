/* The speed work (slice 4) must not change a single output bit. These tests run the old formulas next to the fast code
 * on random input: grain noise, halation per MCU (old copy in ref_halation.h), the box blur, the integer square root. */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "t3i_test.h"
#include "../../src/codec/jpegc.c"
#include "../../src/codec/grain.c"
#include "../../src/codec/halation.c"
#include "ref_halation.h"

static uint32_t rs = 12345;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }

static void isqrt_is_exact(void)
{
    for (uint32_t v = 0; v < (1u << 20); v++) CHECK_EQ(isqrt32(v), (uint32_t)sqrt((double)v));
    for (uint32_t k = 1; k < 65536; k += (k < 3000 ? 1 : 97)) {
        CHECK_EQ(isqrt32(k * k), k); CHECK_EQ(isqrt32(k * k - 1), k - 1);
    }
    for (int i = 0; i < 200000; i++) { uint32_t v = rnd(); uint32_t r = isqrt32(v); CHECK((uint64_t)r * r <= v && (uint64_t)(r + 1) * (r + 1) > v); }
    CHECK_EQ(isqrt32(0xFFFFFFFFu), 65535u);
}

static void reciprocal_division_by_the_box_window_is_exact(void)
{
    for (int w = 3; w <= 255; w += 2) {
        uint32_t m = (uint32_t)(0x100000000ull / (uint32_t)w) + 1;
        int bad = 0;
        for (uint32_t sum = 0; sum <= 255u * w; sum++)
            if ((uint32_t)(((uint64_t)(sum + (uint32_t)(w / 2)) * m) >> 32) != (sum + (uint32_t)(w / 2)) / (uint32_t)w) bad++;
        CHECK_EQ(bad, 0);
    }
}

static void box_blur_matches_the_old_one_on_every_length_and_radius(void)
{
    uint8_t s[300], a[300], b[300];
    for (int len = 1; len <= 40; len++)
        for (int r = 1; r <= 30; r++)
            for (int t = 0; t < 6; t++) {
                for (int i = 0; i < len; i++) s[i] = t == 0 ? 255 : t == 1 ? 0 : (uint8_t)rnd();
                ref_box(s, a, len, r);
                box(s, b, len, r, (uint32_t)(0x100000000ull / (uint32_t)(2 * r + 1)) + 1);
                CHECK(!memcmp(a, b, (size_t)len));
            }
    for (int i = 0; i < 300; i++) s[i] = (uint8_t)rnd();
    for (int r = 1; r <= 127; r += 7) { ref_box(s, a, 300, r); box(s, b, 300, r, (uint32_t)(0x100000000ull / (uint32_t)(2 * r + 1)) + 1); CHECK(!memcmp(a, b, 300)); }
}

/* the grain loop as it was: every coefficient up to the last with any noise, a 64-bit product, clamp always */
static void ref_grain_block(const grain_t *g, int bx, int by, int16_t *b)
{
    uint32_t s = mix(g->seed ^ mix((uint32_t)bx * 0x9E3779B1u + (uint32_t)by * 0x85EBCA6Bu + 1u));
    if (!s) s = 1;
    int p = b[0] * g->dc_q / 8 + 128;
    p = p < 0 ? 0 : p > 255 ? 255 : p;
    int tw = 90 + (4 * p * (255 - p) / 255) * 166 / 255;
    for (int z = 0; z < 64; z++) {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        int r = (int)(s & 255) + (int)(s >> 8 & 255) + (int)(s >> 16 & 255) + (int)(s >> 24) - 510;
        int64_t t = (int64_t)g->sig[z] * r * tw;
        int d = (int)((t + ((int64_t)1 << 31)) >> 32);
        int v = b[z] + d, lim = z ? g->lim_ac : g->lim_dc;
        b[z] = (int16_t)(v < -lim ? -lim : v > lim ? lim : v);
    }
}

static void fill_info_422(jc_info *in, int mx, int my)
{
    memset(in, 0, sizeof *in);
    in->ncomp = 3; in->hmax = 2; in->vmax = 1; in->mcus_x = (uint16_t)mx; in->mcus_y = (uint16_t)my;
    in->comp[0].h = 2; in->comp[0].v = 1; in->comp[1].h = in->comp[1].v = in->comp[2].h = in->comp[2].v = 1;
    in->comp[1].tq = in->comp[2].tq = 1;
    in->nblk = 4; in->blk_comp[0] = 0; in->blk_comp[1] = 0; in->blk_comp[2] = 1; in->blk_comp[3] = 2; in->blk_dx[1] = 1;
}

static void grain_equals_the_old_loop(void)
{
    jc_info in; fill_info_422(&in, 4, 4);
    float strengths[] = { 0.f, 0.3f, 2.f, 5.f, 9.f, 25.f }, sizes[] = { 1.f, 1.5f, 3.f };
    for (int qs = 0; qs < 4; qs++) {
        for (int z = 0; z < 64; z++) in.dqt[0][z] = (uint16_t)(qs == 0 ? 1u : qs == 1 ? 255u : qs == 2 ? (unsigned)(1 + z / 2) : 1 + rnd() % 40);
        for (unsigned si = 0; si < 6; si++) for (unsigned zi = 0; zi < 3; zi++) {
            grain_t g; grain_init(&g, &in, rnd(), strengths[si], sizes[zi]);
            for (int t = 0; t < 400; t++) {
                int16_t a[64], b[64];
                for (int k = 0; k < 64; k++) a[k] = k < 3 || rnd() % 5 == 0 ? (int16_t)((int)(rnd() % 1800) - 900) : 0;
                a[0] = (int16_t)((int)(rnd() % 4000) - 2000);
                if (t % 50 == 0) for (int k = 1; k < 64; k++) a[k] = (int16_t)(rnd() % 2 ? 1023 : -1023);   /* clamp at the limit */
                memcpy(b, a, sizeof a);
                int bx = (int)(rnd() % 600), by = (int)(rnd() % 400);
                grain_block(&g, bx, by, a); ref_grain_block(&g, bx, by, b);
                CHECK(!memcmp(a, b, sizeof a));
            }
        }
    }
}

static void set_layout(jc_info *in, int kind)       /* 0: 4:2:2  1: 4:2:0  2: 4:4:4 */
{
    fill_info_422(in, 9, 6);
    if (kind == 1) {
        in->comp[0].h = 2; in->comp[0].v = 2; in->hmax = in->vmax = 2; in->nblk = 6;
        uint8_t c[6] = { 0, 0, 0, 0, 1, 2 }, dx[6] = { 0, 1, 0, 1, 0, 0 }, dy[6] = { 0, 0, 1, 1, 0, 0 };
        memcpy(in->blk_comp, c, 6); memcpy(in->blk_dx, dx, 6); memcpy(in->blk_dy, dy, 6);
    } else if (kind == 2) {
        in->comp[0].h = in->comp[0].v = 1; in->hmax = in->vmax = 1; in->nblk = 3;
        uint8_t c[3] = { 0, 1, 2 }, dx[3] = { 0, 0, 0 };
        memcpy(in->blk_comp, c, 3); memcpy(in->blk_dx, dx, 3);
    }
}

static void halation_mcu_equals_the_old_one(void)
{
    static uint8_t pa[4096], pb[4096];
    float strengths[] = { 0.f, 0.3f, 0.6f, 1.f, 2.5f }, radii[] = { 8.f, 24.f, 60.f };
    long compared = 0, changed = 0;
    for (int layout = 0; layout < 3; layout++) {
        jc_info in; set_layout(&in, layout);
        for (int qs = 0; qs < 3; qs++) {
            for (int t = 0; t < 3; t++) for (int z = 0; z < 64; z++)
                in.dqt[t][z] = (uint16_t)(qs == 0 ? 1u : qs == 1 ? 1 + rnd() % 60 : (z == 0 ? 255u : 1 + rnd() % 255));
            for (int si = 0; si < 5; si++) for (int ri = 0; ri < 3; ri++) for (int rep = 0; rep < 2; rep++) {
                hal_t h; ref_hal_t r; uint32_t seed = rnd();
                float thr = (float)(rnd() % 255);
                CHECK_EQ(hal_init(&h, &in, pa, strengths[si], thr, radii[ri], seed), 0);
                CHECK_EQ(ref_hal_init(&r, &in, pb, strengths[si], thr, radii[ri], seed), 0);
                size_t cells = hal_cells(&in);
                int mode = (si + ri + layout) % 3;            /* random, mostly dark with patches, all glowing */
                for (size_t i = 0; i < cells; i++) pa[i] = pb[i] = mode == 0 ? (uint8_t)rnd() : mode == 1 ? (uint8_t)((rnd() % 7 == 0) ? rnd() : 0) : 255;
                for (int my = 0; my < in.mcus_y; my++) for (int mx = 0; mx < in.mcus_x; mx++) {
                    int16_t a[JC_MAX_BLK][64], b[JC_MAX_BLK][64];
                    memset(a, 0, sizeof a);
                    for (int k = 0; k < in.nblk; k++) {
                        int busy = rnd() % 3;
                        for (int j = 1; j < 64; j++) if (busy == 0 ? rnd() % 4 == 0 : busy == 1 ? j < 6 && rnd() % 2 : 0)
                            a[k][j] = (int16_t)((int)(rnd() % (rnd() % 8 == 0 ? 1000 : 90)) - 40);   /* AC magnitude stays <= 1023 (baseline) */
                        a[k][0] = (int16_t)((int)(rnd() % 4095) - 2047);
                        if (rnd() % 4 == 0) a[k][0] = (int16_t)(1000 + rnd() % 1047);               /* bright blocks clip */
                    }
                    memcpy(b, a, sizeof a);
                    for (int k = 0; k < in.nblk; k++) {
                        uint64_t e2 = 0;
                        for (int j = 1; j < 64; j++) { uint64_t c = (uint64_t)abs(a[k][j]) * in.dqt[in.blk_comp[k] ? 1 : 0][j]; e2 += c * c; }
                        in.e2[k] = e2;                           /* what the decoder reports for luma blocks */
                    }
                    hal_mcu(&h, &in, mx, my, a); ref_hal_mcu(&r, &in, mx, my, b);
                    int same = !memcmp(a, b, (size_t)in.nblk * sizeof a[0]);
                    CHECK(same);
                    compared++; changed += !same;
                }
            }
        }
    }
    CHECK(compared > 10000); CHECK_EQ(changed, 0);
}

int main(void)
{
    RUN(isqrt_is_exact);
    RUN(reciprocal_division_by_the_box_window_is_exact);
    RUN(box_blur_matches_the_old_one_on_every_length_and_radius);
    RUN(grain_equals_the_old_loop);
    RUN(halation_mcu_equals_the_old_one);
    return TEST_RESULT;
}
